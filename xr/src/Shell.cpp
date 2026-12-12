// The XR shell: the thread that owns the EGL context and the OpenXR session, and ties them to bespoke (XRSeams.h).
//
// threads
//   message thread (JUCE)  runs the engine's Poll (loads the layout, updates the modules), starts and stops the shell
//   audio thread           the engine's audio callback
//   XR render thread       everything here: OpenXR, GL, nanovg (the panels), hand input. it only touches the engine
//                          between ModularSynth::XRBeginFrame() and XREndFrame(), which hold the engine's render lock
//
// order at startup
//   message thread: engine set up + audio device opened -> ShellStart() -> permission request, thread started
//   XR thread: wait for the permission -> OpenXR instance -> EGL context -> BespokeXR::InitGraphics() (nanovg, fonts;
//              this also lets the message thread load the layout) -> session -> frames; panels appear once the layout is in
#include <juce_events/juce_events.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>

#include "Egl.h"
#include "GlUtil.h"
#include "JniGlue.h"
#include "Log.h"
#include "Overlay.h"
#include "PanelRenderer.h"
#include "Wall.h"
#include "XrApp.h"

#include "ModularSynth.h"
#include "XRSeams.h"

namespace
{
   const float kPanelPixelScale = 2.0f; //texels per canvas pixel
   const float kWallHeightBelowHead = 0.15f; //h0: the wall's y = y0 line, below the eyes
   const float kRayLength = 3.0f; //m, when nothing is hit
   const float kPinchDown = 0.8f;
   const float kPinchUp = 0.5f;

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
         if (!mPanels.Init() || !mOverlay.Init())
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
         mOverlay.Shutdown();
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

         if (BespokeXR::IsLayoutReady())
         {
            PanelRenderer::Stats stats;
            if (mPanels.Update(kPanelPixelScale, stats))
            {
               mStats = stats;
               if (!mLoggedLayout)
               {
                  mLoggedLayout = true;
                  XR_LOGI("layout is in: %d modules, %d cables", stats.mModules, stats.mCables);
               }
            }
         }

         if (!mWallReady && info.mHeadValid && mPanels.HasModules())
            InitialiseWall(info);
         if (mWallReady)
            mPanels.BuildMesh(mWall);

         UpdateHands(info);
         ++mFrameCount;
         LogStats();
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
         for (int hand = 0; hand < 2; ++hand)
         {
            const HandState& state = info.mHands[hand];
            HandHit& hit = mHits[hand];
            hit.mValid = false;
            mHandActive[hand] = state.mActive;
            mHandPos[hand] = state.mPos;
            mHandPinch[hand] = state.mPinch;
            if (!state.mActive)
            {
               mPinching[hand] = false;
               continue;
            }

            mHandDir[hand] = Normalize(Rotate(state.mRot, Vec3(0, 0, -1))); //aim pose points along -Z
            if (mWallReady)
            {
               float t = 0;
               hit.mValid = mWall.Raycast(state.mPos, mHandDir[hand], t, hit.mPoint, hit.mCanvasX, hit.mCanvasY);
               hit.mDistance = t;
            }

            bool wasPinching = mPinching[hand];
            if (!wasPinching && state.mPinch > kPinchDown)
               mPinching[hand] = true;
            else if (wasPinching && state.mPinch < kPinchUp)
               mPinching[hand] = false;

            const char* name = hand == 0 ? "left" : "right";
            if (mPinching[hand] && !wasPinching)
            {
               if (hit.mValid)
                  XR_LOGI("pinch start %s: ray hits the wall at canvas (%.1f, %.1f), %.2f m away", name, hit.mCanvasX, hit.mCanvasY, hit.mDistance);
               else
                  XR_LOGI("pinch start %s: the ray doesn't hit the wall", name);
            }
            else if (!mPinching[hand] && wasPinching)
               XR_LOGI("pinch end %s", name);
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
         for (int hand = 0; hand < 2; ++hand)
            if (mHandActive[hand])
               AddHandOverlay(hand, view.mPos);
         mOverlay.Draw(viewProjection);

         glDisable(GL_BLEND);
         glBindFramebuffer(GL_FRAMEBUFFER, 0);
         (void)eye;
      }

      void AddHandOverlay(int hand, const Vec3& eyePos)
      {
         const HandHit& hit = mHits[hand];
         bool pinching = mPinching[hand];
         //left cyan, right orange; white while pinched
         Color base = hand == 0 ? Color{ 0.25f, 0.85f, 1.0f, 1.0f } : Color{ 1.0f, 0.65f, 0.2f, 1.0f };
         Color color = pinching ? Color{ 1.0f, 1.0f, 1.0f, 1.0f } : base;

         Vec3 origin = mHandPos[hand];
         float length = hit.mValid ? hit.mDistance : kRayLength;
         length = std::min(length, kRayLength);
         Vec3 end = origin + mHandDir[hand] * length;
         Vec3 mid = origin + mHandDir[hand] * (length * 0.3f);

         Color c0 = color, c1 = color, c2 = color;
         c0.a = 0.0f; //fades in from the hand
         c1.a = 0.25f;
         c2.a = pinching ? 0.9f : 0.6f;
         mOverlay.AddRibbon(origin, mid, 0.0025f, c0, c1, eyePos);
         mOverlay.AddRibbon(mid, end, 0.0025f, c1, c2, eyePos);

         if (hit.mValid && hit.mDistance <= kRayLength)
         {
            //the cursor lies on the wall, a little in front of it
            Vec3 outward = Normalize(Vec3(hit.mPoint.x, 0, hit.mPoint.z));
            Vec3 up(0, 1, 0);
            Vec3 right = Normalize(Cross(up, outward)); //tangent along the wall
            Vec3 center = hit.mPoint - outward * 0.004f;
            float radius = pinching ? 0.007f : 0.012f;
            Color dot = color;
            dot.a = pinching ? 1.0f : 0.8f;
            mOverlay.AddRing(center, right, up, radius - 0.003f, radius, dot);
            mOverlay.AddDisc(center, right, up, 0.0035f, dot);
         }
      }

      std::thread mThread;
      std::atomic<bool> mStop{ false };
      bool mXrFailed{ false };

      XrApp mXr;
      PanelRenderer mPanels;
      Overlay mOverlay;
      PanelRenderer::Stats mStats;
      Wall mWall;
      bool mWallReady{ false };
      bool mLoggedLayout{ false };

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
