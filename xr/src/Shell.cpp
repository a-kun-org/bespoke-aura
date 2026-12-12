// The XR shell: the thread that owns the EGL context and the OpenXR session, and ties them to bespoke (XRSeams.h).
//
// threads
//   message thread (JUCE)  runs the engine's Poll (loads the layout, updates the modules), starts and stops the shell
//   audio thread           the engine's audio callback
//   XR render thread       everything here: OpenXR, GL, nanovg (the panels), hand input. it only touches the engine
//                          between ModularSynth::XRBeginFrame() and XREndFrame(), which hold the engine's render lock,
//                          with two exceptions that never wait: BespokeXR::InjectPointer() (a lock-free queue that the
//                          message thread drains: mouse events are made there, like JUCE's, holding the render lock for
//                          the call) and BespokeXR::HitTest() (try_lock on the render lock, "busy" is asked again next frame)
//
// order at startup
//   message thread: engine set up + audio device opened -> ShellStart() -> permission request, thread started
//   XR thread: wait for the permission -> OpenXR instance -> EGL context -> BespokeXR::InitGraphics() (nanovg, fonts;
//              this also lets the message thread load the layout) -> session -> frames; panels appear once the layout is in
#include <juce_events/juce_events.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

#include "Egl.h"
#include "CableRenderer.h"
#include "GlUtil.h"
#include "JniGlue.h"
#include "Log.h"
#include "Overlay.h"
#include "PanelRenderer.h"
#include "PointerInput.h"
#include "UiLayer.h"
#include "Wall.h"
#include "XrApp.h"

#include "ModularSynth.h"
#include "XRSeams.h"

namespace
{
   const float kPanelPixelScale = 2.0f; //texels per canvas pixel
   const float kWallHeightBelowHead = 0.15f; //h0: the wall's y = y0 line, below the eyes
   const float kRayLength = 3.0f; //m, when nothing is hit
   const float kCursorInset = 0.004f; //m in front of the wall
   const float kWallMmSteps[] = { 1.0f, 1.25f, 1.5f, 1.75f, 2.0f }; //the wall's size (mm per canvas px) that the hand menu steps through

   using Clock = std::chrono::steady_clock;
   double SecondsSince(Clock::time_point start) { return std::chrono::duration<double>(Clock::now() - start).count(); }
}

namespace xr
{
   class Shell
   {
   public:
      void Start()
      {
         mPointer.mLog = [](const std::string& text)
         { XR_LOGI("pointer: %s", text.c_str()); };
         mPointer.mOnEmptyPressEnd = [](const EmptyPress& press)
         { XR_LOGI("pointer: empty-canvas press ended: held %.2f s, moved %.0f px, at canvas (%.0f, %.0f), hand %d", press.mHeldSeconds, press.mMovedPixels, press.mStartX, press.mStartY, press.mHand); };
         mUi.mRecenter = [this]
         { RecenterWall(); };
         mUi.mChangeWallScale = [this](int direction)
         { ChangeWallScale(direction); };
         mUi.mGetWallMmPerPixel = [this]
         { return mWall.mMetersPerPixel * 1000.0f; };
         mThread = std::thread([this]
                               { Run(); });
      }

      void Stop()
      {
         mStop = true;
         if (mThread.joinable())
            mThread.join();
      }

   private:
      //pointer input -> the engine
      class EngineSink : public IPointerSink
      {
      public:
         void Inject(const BespokeXR::PointerEvent& event) override { BespokeXR::InjectPointer(event); }
         bool HitTest(float x, float y, BespokeXR::HitInfo& out) override { return BespokeXR::HitTest(x, y, out); }
      };

      struct HandHit
      {
         bool mValid{ false };
         Vec3 mPoint;
         float mDistance{ 0 };
         float mCanvasX{ 0 };
         float mCanvasY{ 0 };
      };

      void Run()
      {
         jni::AttachCurrentThread();
         XR_LOGI("XR thread started");

         RunSession();

         XR_LOGI("XR thread ends%s", mXrFailed ? " (OpenXR failed, see above; the engine keeps running without a view)" : "");
         jni::DetachCurrentThread();
      }

      void RunSession()
      {
         EglContext egl;
         if (!egl.Create() || !egl.MakeCurrent())
         {
            XR_LOGE("EGL setup failed");
            mXrFailed = true;
            return;
         }

         //nanovg contexts and fonts, on this thread with this context. this also starts the engine's own setup on the
         //message thread (it needs the fonts), and after that the message thread can load the layout
         if (!BespokeXR::InitGraphics())
         {
            XR_LOGE("bespoke graphics (nanovg) setup failed");
            mXrFailed = true;
            return;
         }
         XR_LOGI("bespoke graphics ready");

         //the engine's setup: audio device, singletons. OpenXR starts after it, so the first frames have an engine
         for (int i = 0; i < 1200 && !mStop && !BespokeXR::IsEngineReady(); ++i)
         {
            if (i == 0)
               XR_LOGI("waiting for the engine");
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
         }
         if (mStop)
         {
            BespokeXR::ShutdownGraphics();
            return;
         }
         if (!BespokeXR::IsEngineReady())
            XR_LOGW("the engine isn't ready after 60 s, starting OpenXR anyway");
         else
            XR_LOGI("engine ready");

         //the permission dialog is up (or it was granted before). the session works without hands, so don't wait forever
         for (int i = 0; i < 75 && !mStop && !jni::HasHandTrackingPermission(); ++i)
         {
            if (i == 0)
               XR_LOGI("waiting for the hand tracking permission");
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
         }
         XR_LOGI("hand tracking permission: %s", jni::HasHandTrackingPermission() ? "granted" : "NOT granted, continuing (no hands until it is)");

         if (mStop || !mXr.CreateInstance())
         {
            if (!mStop)
            {
               XR_LOGE("OpenXR instance creation failed");
               mXrFailed = true;
            }
            mXr.Destroy();
            BespokeXR::ShutdownGraphics();
            return;
         }

         if (!mXr.CreateSession(egl))
         {
            XR_LOGE("OpenXR session creation failed");
            mXrFailed = true;
            mXr.Destroy();
            BespokeXR::ShutdownGraphics();
            return;
         }
         if (!mPanels.Init() || !mOverlay.Init() || !mHandOverlay.Init() || !mUi.Init())
         {
            XR_LOGE("renderer setup failed");
            mXrFailed = true;
         }

         auto prepare = [this](const FrameInfo& info)
         { Prepare(info); };
         auto renderEye = [this](int eye, const EyeView& view, GLuint framebuffer)
         { RenderEye(eye, view, framebuffer); };

         int failures = 0;
         while (!mStop && !mXrFailed && !mXr.IsExitRequested())
         {
            mXr.PumpEvents();
            if (!mXr.IsSessionRunning())
            {
               std::this_thread::sleep_for(std::chrono::milliseconds(20));
               continue;
            }
            if (!mXr.RunFrame(prepare, renderEye))
            {
               if (++failures > 30)
               {
                  XR_LOGE("too many frame failures, stopping");
                  break;
               }
               std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            else
               failures = 0;
         }

         if (mXr.IsExitRequested())
         {
            XR_LOGI("the session is exiting: closing the activity");
            juce::MessageManager::callAsync([]
                                            { jni::FinishActivity(); });
         }

         //GL objects go while the context is still current
         mPanels.Shutdown();
         mUi.Shutdown();
         mOverlay.Shutdown();
         mHandOverlay.Shutdown();
         mXr.Destroy();
         BespokeXR::ShutdownGraphics();
         egl.Destroy();
      }

      //once per frame, before the eyes. the engine is drawn (panels) and the hands are evaluated here
      void Prepare(const FrameInfo& info)
      {
         if (mFirstFrameTime.time_since_epoch().count() == 0)
         {
            mFirstFrameTime = Clock::now();
            XR_LOGI("first frame (%s display, %s)", mXr.IsAdditive() ? "additive" : "opaque", mXr.IsLocalFloor() ? "LOCAL_FLOOR" : "LOCAL");
         }

         bool panelsUpdated = false;
         if (BespokeXR::IsLayoutReady())
         {
            PanelRenderer::Stats stats;
            if (mPanels.Update(kPanelPixelScale, stats))
            {
               panelsUpdated = true;
               mStats = stats;
               if (!mLoggedLayout)
               {
                  mLoggedLayout = true;
                  XR_LOGI("layout is in: %d modules, %d cables", stats.mModules, stats.mCables);
               }
            }
         }

         if (info.mHeadValid)
         {
            mHeadPos = info.mHeadPos;
            mHeadForward = Normalize(Rotate(info.mHeadRot, Vec3(0, 0, -1)));
            mHeadKnown = true;
         }
         if (!mWallReady && info.mHeadValid && mPanels.HasModules())
         {
            InitialiseWall(info);
            mLayoutSerial = BespokeXR::GetLayoutSerial();
         }
         if (mWallReady)
         {
            //a patch was loaded (or cleared): the wall goes to its middle
            int serial = BespokeXR::GetLayoutSerial();
            if (serial != mLayoutSerial)
            {
               mLayoutSerial = serial;
               mCenterOnNextLayout = true;
            }
            if (mCenterOnNextLayout && panelsUpdated && mPanels.HasModules())
            {
               mCenterOnNextLayout = false;
               CenterWallOnContent();
            }
            mPanels.BuildMesh(mWall);
         }

         UpdateHands(info);
         mUi.RenderTextures();
         ++mFrameCount;
         LogStats();
      }

      //the wall in front of where the head is looking now: the canvas' middle straight ahead, the height to match
      void RecenterWall()
      {
         if (!mHeadKnown || !mWallReady)
            return;
         float x, y, width, height;
         if (!mPanels.GetBounds(x, y, width, height))
            return;
         mWall.mCenterX = x + width * 0.5f;
         mWall.mCenterY = y + height * 0.5f;
         mWall.mYaw = YawOf(mHeadForward);
         mWall.mHeight0 = mHeadPos.y - kWallHeightBelowHead;
         XR_LOGI("recentered: yaw %.0f deg, canvas centre (%.0f, %.0f), h0 %.3f", mWall.mYaw * 180.0f / kPi, mWall.mCenterX, mWall.mCenterY, mWall.mHeight0);
      }

      //a new patch is in: its middle goes where the old one's was (the direction and height stay)
      void CenterWallOnContent()
      {
         float x, y, width, height;
         if (!mPanels.GetBounds(x, y, width, height))
            return;
         mWall.mCenterX = x + width * 0.5f;
         mWall.mCenterY = y + height * 0.5f;
         XR_LOGI("wall centred on the new patch: bounds (%.0f, %.0f) %.0f x %.0f, centre (%.0f, %.0f)", x, y, width, height, mWall.mCenterX, mWall.mCenterY);
      }

      //the wall's mm per px one step up or down. what the head looks at stays where it is
      void ChangeWallScale(int direction)
      {
         float currentMm = mWall.mMetersPerPixel * 1000.0f;
         int index = 0;
         for (int i = 0; i < (int)(sizeof(kWallMmSteps) / sizeof(kWallMmSteps[0])); ++i)
         {
            if (std::fabs(kWallMmSteps[i] - currentMm) < std::fabs(kWallMmSteps[index] - currentMm))
               index = i;
         }
         int last = (int)(sizeof(kWallMmSteps) / sizeof(kWallMmSteps[0])) - 1;
         int next = std::clamp(index + direction, 0, last);
         if (next == index && std::fabs(kWallMmSteps[index] - currentMm) < 1e-3f)
            return;

         float oldScale = mWall.mMetersPerPixel;
         float newScale = kWallMmSteps[next] * 0.001f;
         float gazeX = mWall.mCenterX, gazeY = mWall.mCenterY;
         float t;
         Vec3 hit;
         if (mHeadKnown)
            mWall.Raycast(mHeadPos, mHeadForward, t, hit, gazeX, gazeY);
         //keep the canvas point under the gaze at the same place in the world
         mWall.mCenterX = gazeX - (gazeX - mWall.mCenterX) * oldScale / newScale;
         mWall.mCenterY = gazeY - (gazeY - mWall.mCenterY) * oldScale / newScale;
         mWall.mMetersPerPixel = newScale;
         XR_LOGI("wall size: %.2f mm/px", kWallMmSteps[next]);
      }

      //where the wall goes: the middle of all modules in front of the user, a bit below the eyes
      void InitialiseWall(const FrameInfo& info)
      {
         float x, y, width, height;
         if (!mPanels.GetBounds(x, y, width, height))
            return;
         mWall.mCenterX = x + width * 0.5f;
         mWall.mCenterY = y + height * 0.5f;
         mWall.mHeight0 = info.mHeadPos.y - kWallHeightBelowHead;
         mWallReady = true;
         XR_LOGI("wall: canvas bounds (%.0f, %.0f) %.0f x %.0f, center (%.0f, %.0f), R %.2f m, %.2f mm/px, h0 %.3f m (head y %.3f), %.0f px around",
                 x, y, width, height, mWall.mCenterX, mWall.mCenterY, mWall.mRadius, mWall.mMetersPerPixel * 1000.0f, mWall.mHeight0, info.mHeadPos.y,
                 2 * kPi * mWall.mRadius / mWall.mMetersPerPixel);

         //self-check of the mapping: canvas -> wall -> canvas
         float backX, backY;
         Vec3 point = mWall.CanvasToWorld(mWall.mCenterX + 300, mWall.mCenterY - 100);
         mWall.WorldToCanvas(point, backX, backY);
         XR_LOGI("wall check: canvas (%.1f, %.1f) -> world (%.3f, %.3f, %.3f) -> canvas (%.1f, %.1f)", mWall.mCenterX + 300, mWall.mCenterY - 100, point.x, point.y, point.z, backX, backY);
      }

      void UpdateHands(const FrameInfo& info)
      {
         Clock::time_point now = Clock::now();
         float dt = mLastHandTime.time_since_epoch().count() == 0 ? 0.0f : std::chrono::duration<float>(now - mLastHandTime).count();
         mLastHandTime = now;
         dt = std::clamp(dt, 0.0f, 0.1f);

         HandSample samples[2];
         for (int hand = 0; hand < 2; ++hand)
         {
            const HandState& state = info.mHands[hand];
            HandHit& hit = mHits[hand];
            hit.mValid = false;
            mHandActive[hand] = state.mActive;
            mHandPinch[hand] = state.mPinch;
            if (!state.mActive)
            {
               mAimFilters[hand].Reset();
               continue;
            }

            //the aim pose is smoothed: a hand shakes, and the ray is a lever
            Vec3 dir = Normalize(Rotate(state.mRot, Vec3(0, 0, -1))); //aim pose points along -Z
            mAimFilters[hand].Filter(state.mPos, dir, dt, mHandPos[hand], mHandDir[hand]);
            if (mWallReady)
            {
               float t = 0;
               hit.mValid = mWall.Raycast(mHandPos[hand], mHandDir[hand], t, hit.mPoint, hit.mCanvasX, hit.mCanvasY);
               hit.mDistance = t;
            }

            HandSample& sample = samples[hand];
            sample.mActive = true;
            sample.mPinch = state.mPinch;
            sample.mReady = state.mPinchReady;
            sample.mHit = hit.mValid;
            sample.mCanvasX = hit.mCanvasX;
            sample.mCanvasY = hit.mCanvasY;
            sample.mPos = mHandPos[hand];
         }

         double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();

         //the fixed panels (bar, hand menu, menus) are in front of the wall: they get the hands first. a hand that points at
         //a panel doesn't point at the wall, and a pinch that starts on a panel is the panel's until it is let go
         UiHandSample uiHands[2];
         for (int hand = 0; hand < 2; ++hand)
         {
            uiHands[hand].mTracked = info.mHands[hand].mActive;
            uiHands[hand].mPointerBusy = mPointer.ActiveHand() == hand && mPointer.Mode() != PointerMode::Idle;
            uiHands[hand].mOrigin = mHandPos[hand];
            uiHands[hand].mDir = mHandDir[hand];
            uiHands[hand].mPinch = info.mHands[hand].mPinch;
            uiHands[hand].mReady = info.mHands[hand].mPinchReady;
         }
         mUi.Update(seconds, dt, info, uiHands, mUiResults);
         for (int hand = 0; hand < 2; ++hand)
         {
            if (mUiResults[hand].mOwnsPress)
               samples[hand] = HandSample(); //not there, as far as the wall is concerned
            else if (mUiResults[hand].mCoversWall)
               samples[hand].mHit = false;
         }

         //pinch -> clicks, value drags, ...; the layout has to be in (before that there's nothing to hit)
         if (mWallReady && BespokeXR::IsLayoutReady())
         {
            mPointer.Update(seconds, samples);
            mUi.UpdateLongPress(seconds, mPointer.GetEmptyPress(), mWall);
         }
         for (int hand = 0; hand < 2; ++hand)
         {
            mSamples[hand] = samples[hand];
            mPinching[hand] = mPointer.ActiveHand() == hand && mPointer.Mode() != PointerMode::Idle;
         }
      }

      void LogStats()
      {
         double now = SecondsSince(mFirstFrameTime);
         if (now - mLastStatsTime < 5.0)
            return;
         double elapsed = now - mLastStatsTime;
         mLastStatsTime = now;
         int frames = mFrameCount - mLastStatsFrame;
         mLastStatsFrame = mFrameCount;

         char hands[160];
         hands[0] = 0;
         for (int hand = 0; hand < 2; ++hand)
         {
            const char* name = hand == 0 ? "L" : "R";
            size_t len = strlen(hands);
            if (!mHandActive[hand])
               snprintf(hands + len, sizeof(hands) - len, " %s: none", name);
            else if (mHits[hand].mValid)
               snprintf(hands + len, sizeof(hands) - len, " %s: canvas (%.0f, %.0f) pinch %.2f", name, mHits[hand].mCanvasX, mHits[hand].mCanvasY, mHandPinch[hand]);
            else
               snprintf(hands + len, sizeof(hands) - len, " %s: no hit pinch %.2f", name, mHandPinch[hand]);
         }
         XR_LOGI("%.1f fps, %d modules, %d cables, layout %s, wall %s |%s", frames / elapsed, mStats.mModules, mStats.mCables,
                 BespokeXR::IsLayoutReady() ? "ready" : "loading", mWallReady ? "ready" : "not yet", hands);
      }

      void RenderEye(int eye, const EyeView& view, GLuint framebuffer)
      {
         glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
         glViewport(0, 0, view.mWidth, view.mHeight);

         //nanovg and the panel pass leave their own state behind
         glDisable(GL_SCISSOR_TEST);
         glDisable(GL_DEPTH_TEST);
         glDisable(GL_CULL_FACE);
         glDisable(GL_STENCIL_TEST);
         glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
         glClearColor(0, 0, 0, 0); //black is transparent on an additive display
         glClear(GL_COLOR_BUFFER_BIT);

         glEnable(GL_BLEND);
         glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

         Mat4 viewProjection = view.mProjection * view.mView;
         if (mWallReady)
            mPanels.Draw(viewProjection);

         mOverlay.Clear();
         if (mWallReady)
            mCables.Build(mOverlay, mPanels.GetCables(), mWall, view.mPos);
         mOverlay.Draw(viewProjection);

         //the fixed panels and menus are in front of the wall and its cables (drawn later, no depth), the rays and cursors on top of everything
         mUi.Draw(viewProjection);

         mHandOverlay.Clear();
         for (int hand = 0; hand < 2; ++hand)
            if (mHandActive[hand])
               AddHandOverlay(hand, view.mPos);
         mHandOverlay.Draw(viewProjection);

         glDisable(GL_BLEND);
         glBindFramebuffer(GL_FRAMEBUFFER, 0);
         (void)eye;
      }

      void AddHandOverlay(int hand, const Vec3& eyePos)
      {
         Overlay& overlay = mHandOverlay;
         const UiHandResult& ui = mUiResults[hand];
         if (ui.mHasCursor)
         {
            //pointing at one of the shell's panels
            Color base = hand == 0 ? Color{ 0.25f, 0.85f, 1.0f, 1.0f } : Color{ 1.0f, 0.65f, 0.2f, 1.0f };
            Color color = ui.mPressed ? Color{ 1.0f, 1.0f, 1.0f, 1.0f } : base;
            Vec3 normal = Cross(ui.mRight, ui.mUp);
            Vec3 end = ui.mPoint + normal * 0.003f;
            Vec3 origin = mHandPos[hand];
            Vec3 mid = origin + (end - origin) * 0.3f;
            Color c0 = color, c1 = color, c2 = color;
            c0.a = 0.0f;
            c1.a = 0.25f;
            c2.a = ui.mPressed ? 0.9f : 0.6f;
            overlay.AddRibbon(origin, mid, 0.0025f, c0, c1, eyePos);
            overlay.AddRibbon(mid, end, 0.0025f, c1, c2, eyePos);
            float radius = ui.mPressed ? 0.006f : 0.009f;
            color.a = 0.9f;
            overlay.AddRing(end, ui.mRight, ui.mUp, radius - 0.0025f, radius, color);
            overlay.AddDisc(end, ui.mRight, ui.mUp, 0.003f, color);
            return;
         }

         CursorView cursor = mPointer.GetCursor(hand, mSamples[hand]);
         bool pinching = mPointer.ActiveHand() == hand && mPointer.Mode() != PointerMode::Idle;
         //left cyan, right orange; white while pressed, green for a value drag, dim amber on empty canvas
         Color base = hand == 0 ? Color{ 0.25f, 0.85f, 1.0f, 1.0f } : Color{ 1.0f, 0.65f, 0.2f, 1.0f };
         Color color = base;
         if (cursor.mVisible)
         {
            switch (cursor.mStyle)
            {
               case CursorView::Style::Hover:
                  break;
               case CursorView::Style::Pressed:
                  color = Color{ 1.0f, 1.0f, 1.0f, 1.0f };
                  break;
               case CursorView::Style::ValueDrag:
                  color = Color{ 0.5f, 1.0f, 0.35f, 1.0f };
                  break;
               case CursorView::Style::EmptyHold:
                  color = Color{ 1.0f, 0.8f, 0.3f, 1.0f };
                  break;
            }
         }

         Vec3 origin = mHandPos[hand];
         Vec3 end;
         bool hasEnd = false;
         if (cursor.mVisible && mWallReady)
         {
            end = mWall.CanvasToWorld(cursor.mX, cursor.mY, kCursorInset);
            hasEnd = true;
         }
         else
            end = origin + mHandDir[hand] * kRayLength;
         float length = Length(end - origin);
         Vec3 rayDir = length > 1e-4f ? (end - origin) * (1.0f / length) : mHandDir[hand];
         if (length > kRayLength)
         {
            length = kRayLength;
            end = origin + rayDir * length;
            hasEnd = false;
         }
         Vec3 mid = origin + rayDir * (length * 0.3f);

         Color c0 = color, c1 = color, c2 = color;
         c0.a = 0.0f; //fades in from the hand
         c1.a = 0.25f;
         c2.a = pinching ? 0.9f : 0.6f;
         overlay.AddRibbon(origin, mid, 0.0025f, c0, c1, eyePos);
         overlay.AddRibbon(mid, end, 0.0025f, c1, c2, eyePos);

         if (hasEnd)
         {
            //the cursor lies on the wall, a little in front of it
            Vec3 outward = Normalize(Vec3(end.x, 0, end.z));
            Vec3 up(0, 1, 0);
            Vec3 right = Normalize(Cross(up, outward)); //tangent along the wall
            float radius = 0.012f;
            float alpha = 0.8f;
            switch (cursor.mStyle)
            {
               case CursorView::Style::Hover:
                  break;
               case CursorView::Style::Pressed:
                  radius = 0.007f;
                  alpha = 1.0f;
                  break;
               case CursorView::Style::ValueDrag:
                  radius = 0.016f;
                  alpha = 1.0f;
                  break;
               case CursorView::Style::EmptyHold:
                  radius = 0.014f;
                  alpha = 0.55f;
                  break;
            }
            Color dot = color;
            dot.a = alpha;
            overlay.AddRing(end, right, up, radius - 0.003f, radius, dot);
            if (cursor.mStyle != CursorView::Style::EmptyHold)
               overlay.AddDisc(end, right, up, 0.0035f, dot);
            else if (!mUi.LongPressCancelled() && mUi.LongPressProgress() > 0.0f)
            {
               //the ring fills clockwise from the top: at the end of it the menu opens
               Color progress = Color{ 1.0f, 0.85f, 0.3f, 0.95f };
               overlay.AddArc(end, right, up, radius + 0.004f, radius + 0.009f, kPi * 0.5f, -2.0f * kPi * mUi.LongPressProgress(), progress, 40);
            }

            if (cursor.mStyle == CursorView::Style::ValueDrag)
            {
               //an arrow up and one down: this is moved up and down. the bar beside it shows the value
               Vec3 above = end + up * (radius + 0.012f);
               Vec3 below = end - up * (radius + 0.012f);
               overlay.AddDisc(above, up, right * -1.0f, 0.008f, dot, 3); //triangle pointing up
               overlay.AddDisc(below, up * -1.0f, right, 0.008f, dot, 3); //pointing down
               float barHeight = 0.06f;
               Vec3 barBottom = end + right * (radius + 0.012f) - up * (barHeight * 0.5f);
               Color dim = dot;
               dim.a = 0.35f;
               overlay.AddRibbon(barBottom, barBottom + up * barHeight, 0.003f, dim, dim, eyePos);
               overlay.AddRibbon(barBottom, barBottom + up * (barHeight * std::clamp(cursor.mValue, 0.0f, 1.0f)), 0.005f, dot, dot, eyePos);
            }
         }
      }

      std::thread mThread;
      std::atomic<bool> mStop{ false };
      bool mXrFailed{ false };

      XrApp mXr;
      PanelRenderer mPanels;
      CableRenderer mCables;
      Overlay mOverlay;
      Overlay mHandOverlay;
      UiLayer mUi;
      UiHandResult mUiResults[2];
      EngineSink mSink;
      PointerInput mPointer{ mSink };
      AimFilter mAimFilters[2];
      HandSample mSamples[2];
      Clock::time_point mLastHandTime{};
      PanelRenderer::Stats mStats;
      Wall mWall;
      bool mWallReady{ false };
      bool mLoggedLayout{ false };
      int mLayoutSerial{ 0 };
      bool mCenterOnNextLayout{ false };
      bool mHeadKnown{ false };
      Vec3 mHeadPos;
      Vec3 mHeadForward;

      bool mHandActive[2]{ false, false };
      Vec3 mHandPos[2];
      Vec3 mHandDir[2];
      float mHandPinch[2]{ 0, 0 };
      bool mPinching[2]{ false, false };
      HandHit mHits[2];

      Clock::time_point mFirstFrameTime{};
      double mLastStatsTime{ 0 };
      int mFrameCount{ 0 };
      int mLastStatsFrame{ 0 };
   };
}

namespace
{
   std::unique_ptr<xr::Shell> sShell;
}

namespace BespokeXR
{
   void ShellStart()
   {
      if (sShell != nullptr)
         return;
      if (!xr::jni::Initialise())
      {
         XR_LOGE("couldn't get the JavaVM/activity from JUCE: no XR");
         return;
      }
      xr::jni::RequestHandTrackingPermission();
      sShell = std::make_unique<xr::Shell>();
      sShell->Start();
   }

   void ShellStop()
   {
      if (sShell == nullptr)
         return;
      sShell->Stop();
      sShell.reset();
   }
}
