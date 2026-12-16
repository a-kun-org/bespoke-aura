#include "UiLayer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Log.h"

namespace xr
{
   namespace
   {
      const float kBarWidth = 0.66f; //m
      const float kBarHeight = 0.06f; //at 0.8 m and 15 degrees below the gaze: +-2.15 degrees, inside the +-17.5 of the vertical field of view
      const float kBarPpm = 2000.0f;
      const float kListOffsetUp = 0.25f; //the load list's centre above the bar's
      const float kPalmMenuWidth = 0.12f;
      const float kPalmMenuHeight = 0.08f;
      const float kPalmMenuLift = 0.05f; //m above the back of the hand
      const float kRadialSize = 0.64f;
      const float kRadialInset = 0.05f; //m in front of the wall
      const double kStatusSeconds = 4.0;
      const double kMenuIdleSeconds = 12.0;
      const double kNewPatchConfirmSeconds = 3.0;
      //the joint's +Y points out of the back of the hand (XR_EXT_hand_tracking). if a device turns out to have it the other way, -1
      const float kBackAxisSign = 1.0f;

      UiButton MakeRect(int id, float x, float y, float w, float h, const std::string& label, float textMm)
      {
         UiButton b;
         b.mId = id;
         b.mX = x;
         b.mY = y;
         b.mW = w;
         b.mH = h;
         b.mLabel = label;
         b.mTextMm = textMm;
         return b;
      }

      std::string FormatMm(float mm)
      {
         char text[32];
         snprintf(text, sizeof(text), "Wall %.2fmm", mm);
         return text;
      }
   }

   bool UiLayer::Init() { return mRenderer.Init(); }

   void UiLayer::Shutdown()
   {
      mRenderer.Shutdown();
      mPanels.clear();
   }

   UiPanelModel* UiLayer::FindPanel(int id)
   {
      for (UiPanelModel& panel : mPanels)
      {
         if (panel.mId == id)
            return &panel;
      }
      return nullptr;
   }

   const UiButton* UiLayer::FindButton(int panel, int button) const
   {
      for (const UiPanelModel& p : mPanels)
      {
         if (p.mId != panel)
            continue;
         for (const UiButton& b : p.mButtons)
         {
            if (b.mId == button)
               return &b;
         }
      }
      return nullptr;
   }

   void UiLayer::ShowStatus(const std::string& text, bool ok)
   {
      mStatusText = text;
      mStatusOk = ok;
      mStatusUntil = mNow + kStatusSeconds;
      mDirty = true;
   }

   void UiLayer::CloseMenus()
   {
      mLoadOpen = false;
      mMenu = MenuState::Closed;
      mDirty = true;
   }

   void UiLayer::OpenLoadList()
   {
      mMenu = MenuState::Closed;
      mLoadOpen = true;
      mLoadPage = 0;
      BespokeXR::ListSaveStates(mSaveFiles);
      mMenuLastActive = mNow;
      mDirty = true;
   }

   void UiLayer::UpdatePalm(double now, float dt, const FrameInfo& info)
   {
      const HandState& left = info.mHands[0];
      bool tracked = info.mHeadValid && left.mJointsValid;
      if (!tracked)
      {
         for (OneEuro& f : mPalmFilter)
            f.Reset();
         mPalmValid = false;
         mBackOfHand.Update(now, false, 180.0f);
         return;
      }
      mPalmPos = Vec3(mPalmFilter[0].Filter(left.mPalmPos.x, dt), mPalmFilter[1].Filter(left.mPalmPos.y, dt), mPalmFilter[2].Filter(left.mPalmPos.z, dt));
      mPalmBack = Normalize(Rotate(left.mPalmRot, Vec3(0, kBackAxisSign, 0)));
      float angle = BackOfHandAngleDeg(mPalmBack, info.mHeadPos - mPalmPos);
      bool visible = mBackOfHand.Update(now, true, angle);
      mPalmValid = visible;
      if (now - mPalmLogTime > 2.0 && angle < 100.0f)
      {
         mPalmLogTime = now;
         XR_LOGI("left hand: back of the hand %.0f deg from the head (menu %s)", angle, visible ? "shown" : "hidden");
      }
   }

   void UiLayer::Update(double now, float dt, const FrameInfo& info, const UiHandSample hands[2], UiHandResult results[2])
   {
      mNow = now;
      mHeadValid = info.mHeadValid;
      mDirty = false;
      for (int i = 0; i < 2; ++i)
         results[i] = UiHandResult();
      if (!mHeadValid)
      {
         mPanels.clear();
         return;
      }
      mHeadPos = info.mHeadPos;

      //the result of the last save / load / new patch
      BespokeXR::OperationResult result = BespokeXR::GetLastResult();
      if (mSeenResultSerial < 0)
         mSeenResultSerial = result.mSerial; //what happened before the UI was there isn't news
      else if (result.mSerial != mSeenResultSerial)
      {
         mSeenResultSerial = result.mSerial;
         ShowStatus(result.mText, result.mOk);
      }
      if (!mStatusText.empty() && now > mStatusUntil)
      {
         mStatusText.clear();
         mDirty = true;
      }

      Vec3 forward = Normalize(Rotate(info.mHeadRot, Vec3(0, 0, -1)));
      mTag.Update(YawOf(forward), PitchOf(forward), dt);

      UpdatePalm(now, dt, info);
      if (mNewPatchConfirmUntil > 0 && now > mNewPatchConfirmUntil)
         mNewPatchConfirmUntil = 0;

      BuildPanels();

      //pointer
      UiHandInput input[2];
      for (int i = 0; i < 2; ++i)
      {
         input[i].mActive = hands[i].mTracked && !hands[i].mPointerBusy;
         input[i].mRayValid = hands[i].mTracked;
         input[i].mOrigin = hands[i].mOrigin;
         input[i].mDir = hands[i].mDir;
         input[i].mPinch = hands[i].mPinch;
         input[i].mReady = hands[i].mReady;
      }
      mEvents.clear();
      mPointer.Update(input, *this, mEvents);

      for (int i = 0; i < 2; ++i)
      {
         const UiHit& live = mPointer.Live(i);
         if (live.mPanel >= 0 && IsMenuPanel(live.mPanel))
            mMenuLastActive = now;
      }
      for (const UiEvent& event : mEvents)
      {
         mMenuLastActive = now;
         HandleEvent(event);
      }
      if (IsMenuOpen() && now - mMenuLastActive > kMenuIdleSeconds)
         CloseMenus();

      if (mDirty)
         BuildPanels();

      //which button each hand is on
      for (UiPanelModel& panel : mPanels)
      {
         for (int i = 0; i < 2; ++i)
         {
            UiHit target = mPointer.Target(i);
            if (target.mPanel != panel.mId || target.mButton < 0)
               continue;
            panel.mHoverButton = target.mButton;
            if (mPointer.IsPressing(i))
               panel.mPressedButton = target.mButton;
         }
      }

      for (int i = 0; i < 2; ++i)
      {
         results[i].mOwnsPress = mPointer.Owns(i);
         results[i].mCoversWall = mPointer.Covers(i);
         const UiHit& live = mPointer.Live(i);
         if (hands[i].mTracked && !hands[i].mPointerBusy && live.mPanel >= 0)
         {
            results[i].mHasCursor = true;
            results[i].mPoint = live.mPoint;
            results[i].mRight = live.mRight;
            results[i].mUp = live.mUp;
            results[i].mPressed = mPointer.IsPressing(i);
         }
      }
   }

   void UiLayer::UpdateLongPress(double now, const EmptyPress& press, const Wall& wall)
   {
      if (!mLongPress.Update(press))
         return;
      mCategories.clear();
      BespokeXR::GetModuleCategories(mCategories);
      if (mCategories.empty())
      {
         ShowStatus("no modules to add", false);
         return;
      }
      mLoadOpen = false;
      mMenu = MenuState::Categories;
      mMenuCanvasX = press.mStartX;
      mMenuCanvasY = press.mStartY;
      mMenuCenter = wall.CanvasToWorld(press.mStartX, press.mStartY, kRadialInset);
      mMenuLastActive = now;
      XR_LOGI("radial menu at canvas (%.0f, %.0f), %d categories", press.mStartX, press.mStartY, (int)mCategories.size());
      BuildPanels();
   }

   bool UiLayer::Raycast(int hand, const Vec3& origin, const Vec3& dir, UiHit& out)
   {
      float bestT = 1e30f;
      bool found = false;
      for (const UiPanelModel& panel : mPanels)
      {
         if ((panel.mHandMask & (1u << hand)) == 0)
            continue;
         float t, px, py;
         if (!RayHitsPanel(panel, origin, dir, t, px, py) || t >= bestT)
            continue;
         bestT = t;
         found = true;
         out.mPanel = panel.mId;
         out.mButton = panel.ButtonAt(px, py);
         out.mT = t;
         out.mPoint = origin + dir * t;
         out.mRight = panel.mRight;
         out.mUp = panel.mUp;
      }
      return found;
   }

   void UiLayer::BuildPanels()
   {
      mPanels.clear();
      if (!mHeadValid)
         return;
      AddBar();
      if (mLoadOpen)
         AddLoadList();
      if (mPalmValid)
         AddPalmMenu();
      if (mMenu == MenuState::Categories)
         AddRadialMenu();
      else if (mMenu == MenuState::Modules)
         AddModuleList();
   }

   void UiLayer::AddBar()
   {
      UiPanelModel p;
      p.mId = kPanelBar;
      p.mCenter = mTag.Position(mHeadPos);
      FacePoint(p.mCenter, mHeadPos, p.mRight, p.mUp);
      p.mWidth = kBarWidth;
      p.mHeight = kBarHeight;
      p.mPixelsPerMeter = kBarPpm;

      bool paused = BespokeXR::IsAudioPaused();
      float x = 8, y = 8, w = 230, h = 104, gap = 8;
      UiButton play = MakeRect(kBarPlay, x, y, w, h, paused ? "PLAY" : "STOP", 13.0f);
      play.mWarn = paused;
      p.mButtons.push_back(play);
      x += w + gap;
      p.mButtons.push_back(MakeRect(kBarSave, x, y, w, h, "SAVE", 13.0f));
      x += w + gap;
      UiButton load = MakeRect(kBarLoad, x, y, w, h, "LOAD", 13.0f);
      load.mOn = mLoadOpen;
      p.mButtons.push_back(load);
      x += w + gap;
      p.mButtons.push_back(MakeRect(kBarRecenter, x, y, w, h, "RECENTER", 13.0f));
      x += w + gap;

      if (!mStatusText.empty())
      {
         UiText text;
         text.mX = x;
         text.mY = y;
         text.mW = p.WidthPx() - x - 8;
         text.mH = h;
         text.mText = mStatusText;
         text.mTextMm = 11.0f;
         if (mStatusOk)
         {
            text.mR = 0.55f;
            text.mG = 1.0f;
            text.mB = 0.65f;
         }
         else
         {
            text.mR = 1.0f;
            text.mG = 0.5f;
            text.mB = 0.45f;
         }
         p.mTexts.push_back(text);
      }
      mPanels.push_back(p);
   }

   void UiLayer::AddLoadList()
   {
      UiPanelModel p;
      p.mId = kPanelLoad;
      p.mCenter = mTag.Position(mHeadPos) + Vec3(0, kListOffsetUp, 0);
      FacePoint(p.mCenter, mHeadPos, p.mRight, p.mUp);
      p.mWidth = 0.56f;
      p.mHeight = 0.40f;
      p.mPixelsPerMeter = 1000.0f;

      int total = (int)mSaveFiles.size();
      int pages = PageCount(total, kLoadRows);
      mLoadPage = ClampPage(mLoadPage, total, kLoadRows);
      char title[48];
      snprintf(title, sizeof(title), "Load patch   %d/%d", mLoadPage + 1, pages);
      p.mTitle = title;

      for (int row = 0; row < kLoadRows; ++row)
      {
         int index = mLoadPage * kLoadRows + row;
         if (index >= total)
            break;
         p.mButtons.push_back(MakeRect(kListItem + row, 8, 50.0f + row * 48.0f, 544, 44, mSaveFiles[index].mName, 18.0f));
      }
      if (total == 0)
      {
         UiText text;
         text.mX = 8;
         text.mY = 120;
         text.mW = 544;
         text.mH = 80;
         text.mText = "no .bsk files in the savestate folder";
         text.mTextMm = 16.0f;
         text.mA = 0.8f;
         p.mTexts.push_back(text);
      }
      UiButton prev = MakeRect(kListPrev, 8, 346, 170, 48, "< Prev", 16.0f);
      prev.mEnabled = mLoadPage > 0;
      UiButton next = MakeRect(kListNext, 186, 346, 170, 48, "Next >", 16.0f);
      next.mEnabled = mLoadPage < pages - 1;
      p.mButtons.push_back(prev);
      p.mButtons.push_back(next);
      p.mButtons.push_back(MakeRect(kListClose, 394, 346, 158, 48, "Close", 16.0f));
      mPanels.push_back(p);
   }

   void UiLayer::AddPalmMenu()
   {
      UiPanelModel p;
      p.mId = kPanelPalm;
      p.mCenter = mPalmPos + mPalmBack * kPalmMenuLift;
      FacePoint(p.mCenter, mHeadPos, p.mRight, p.mUp);
      p.mWidth = kPalmMenuWidth;
      p.mHeight = kPalmMenuHeight;
      p.mPixelsPerMeter = 3000.0f;
      p.mHandMask = 2; //the right hand presses; the left one carries it

      bool paused = BespokeXR::IsAudioPaused();
      UiButton audio = MakeRect(kPalmAudio, 8, 8, 344, 52, paused ? "Audio: OFF" : "Audio: ON", 9.0f);
      audio.mOn = !paused;
      audio.mWarn = paused;
      p.mButtons.push_back(audio);

      bool confirm = mNewPatchConfirmUntil > 0;
      UiButton newPatch = MakeRect(kPalmNew, 8, 66, 344, 52, confirm ? "Clear? Press again" : "New patch", 9.0f);
      newPatch.mWarn = confirm;
      p.mButtons.push_back(newPatch);

      p.mButtons.push_back(MakeRect(kPalmScaleDown, 8, 124, 62, 52, "-", 12.0f));
      p.mButtons.push_back(MakeRect(kPalmScaleUp, 290, 124, 62, 52, "+", 12.0f));
      UiText scale;
      scale.mX = 74;
      scale.mY = 124;
      scale.mW = 212;
      scale.mH = 52;
      scale.mText = FormatMm(mGetWallMmPerPixel ? mGetWallMmPerPixel() : 0.0f);
      scale.mTextMm = 9.0f;
      p.mTexts.push_back(scale);

      p.mButtons.push_back(MakeRect(kPalmRecenter, 8, 182, 344, 50, "Recenter", 9.0f));
      mPanels.push_back(p);
   }

   void UiLayer::AddRadialMenu()
   {
      UiPanelModel p;
      p.mId = kPanelRadial;
      p.mCenter = mMenuCenter;
      FacePoint(p.mCenter, mHeadPos, p.mRight, p.mUp);
      p.mWidth = kRadialSize;
      p.mHeight = kRadialSize;
      p.mPixelsPerMeter = 1000.0f;
      p.mCircular = true;

      int count = (int)mCategories.size();
      for (int i = 0; i < count; ++i)
      {
         UiButton b;
         b.mId = kListItem + i;
         b.mShape = UiButton::Shape::Sector;
         b.mSectorIndex = i;
         b.mSectorCount = count;
         b.mInnerRadius = 70;
         b.mOuterRadius = 316;
         b.mLabel = mCategories[i].mName;
         b.mTextMm = 19.0f;
         p.mButtons.push_back(b);
      }
      UiText center;
      center.mX = 320 - 60;
      center.mY = 320 - 30;
      center.mW = 120;
      center.mH = 60;
      center.mText = "ADD";
      center.mTextMm = 18.0f;
      center.mA = 0.85f;
      p.mTexts.push_back(center);
      mPanels.push_back(p);
   }

   void UiLayer::AddModuleList()
   {
      UiPanelModel p;
      p.mId = kPanelModules;
      p.mCenter = mMenuCenter;
      FacePoint(p.mCenter, mHeadPos, p.mRight, p.mUp);
      p.mWidth = 0.56f;
      p.mHeight = 0.40f;
      p.mPixelsPerMeter = 1000.0f;

      int total = (int)mModules.size();
      int pages = PageCount(total, kModulesPerPage);
      mModulePage = ClampPage(mModulePage, total, kModulesPerPage);
      char title[96];
      snprintf(title, sizeof(title), "%s   %d/%d", mModuleCategoryName.c_str(), mModulePage + 1, pages);
      p.mTitle = title;

      for (int i = 0; i < kModulesPerPage; ++i)
      {
         int index = mModulePage * kModulesPerPage + i;
         if (index >= total)
            break;
         int column = i / kModuleRows, row = i % kModuleRows;
         std::string label = mModules[index].mLabel;
         if (!mModules[index].mDecorator.empty())
            label += " (fx)";
         p.mButtons.push_back(MakeRect(kListItem + i, 8.0f + column * 276.0f, 50.0f + row * 48.0f, 268, 44, label, 17.0f));
      }
      UiButton prev = MakeRect(kListPrev, 8, 346, 128, 48, "< Prev", 15.0f);
      prev.mEnabled = mModulePage > 0;
      UiButton next = MakeRect(kListNext, 144, 346, 128, 48, "Next >", 15.0f);
      next.mEnabled = mModulePage < pages - 1;
      p.mButtons.push_back(prev);
      p.mButtons.push_back(next);
      p.mButtons.push_back(MakeRect(kListBack, 280, 346, 128, 48, "Back", 15.0f));
      p.mButtons.push_back(MakeRect(kListClose, 416, 346, 136, 48, "Close", 15.0f));
      mPanels.push_back(p);
   }

   void UiLayer::HandleEvent(const UiEvent& event)
   {
      if (event.mType == UiEvent::Type::DismissMenu)
      {
         CloseMenus();
         return;
      }

      const UiButton* button = FindButton(event.mPanel, event.mButton);
      if (button == nullptr || !button->mEnabled)
         return;

      switch (event.mPanel)
      {
         case kPanelBar:
         case kPanelPalm:
         {
            //a press on the bar or the hand menu puts the menus away (the load list only when it isn't what was pressed)
            bool keepLoadList = event.mPanel == kPanelBar && event.mButton == kBarLoad;
            if (!keepLoadList)
               mLoadOpen = false;
            mMenu = MenuState::Closed;
            mDirty = true;

            if (event.mPanel == kPanelBar)
            {
               switch (event.mButton)
               {
                  case kBarPlay:
                     BespokeXR::SetAudioPaused(!BespokeXR::IsAudioPaused());
                     break;
                  case kBarSave:
                     BespokeXR::SaveCurrent();
                     ShowStatus("saving...", true);
                     break;
                  case kBarLoad:
                     if (mLoadOpen)
                        mLoadOpen = false;
                     else
                        OpenLoadList();
                     break;
                  case kBarRecenter:
                     if (mRecenter)
                        mRecenter();
                     ShowStatus("recentered", true);
                     break;
               }
            }
            else
            {
               switch (event.mButton)
               {
                  case kPalmAudio:
                     BespokeXR::SetAudioPaused(!BespokeXR::IsAudioPaused());
                     break;
                  case kPalmNew:
                     if (mNewPatchConfirmUntil > 0)
                     {
                        mNewPatchConfirmUntil = 0;
                        BespokeXR::NewPatch();
                        ShowStatus("clearing...", true);
                     }
                     else
                        mNewPatchConfirmUntil = mNow + kNewPatchConfirmSeconds;
                     break;
                  case kPalmScaleDown:
                     if (mChangeWallScale)
                        mChangeWallScale(-1);
                     break;
                  case kPalmScaleUp:
                     if (mChangeWallScale)
                        mChangeWallScale(1);
                     break;
                  case kPalmRecenter:
                     if (mRecenter)
                        mRecenter();
                     ShowStatus("recentered", true);
                     break;
               }
            }
            break;
         }

         case kPanelLoad:
         {
            mDirty = true;
            if (event.mButton >= kListItem)
            {
               int index = mLoadPage * kLoadRows + (event.mButton - kListItem);
               if (index >= 0 && index < (int)mSaveFiles.size())
               {
                  BespokeXR::LoadSaveState(mSaveFiles[index].mPath);
                  ShowStatus("loading " + mSaveFiles[index].mName + "...", true);
                  mLoadOpen = false;
               }
            }
            else if (event.mButton == kListPrev)
               --mLoadPage;
            else if (event.mButton == kListNext)
               ++mLoadPage;
            else if (event.mButton == kListClose)
               mLoadOpen = false;
            break;
         }

         case kPanelRadial:
         {
            int index = event.mButton - kListItem;
            if (index < 0 || index >= (int)mCategories.size())
               break;
            mModuleCategory = mCategories[index].mId;
            mModuleCategoryName = mCategories[index].mName;
            mModules.clear();
            BespokeXR::GetCategoryModules(mModuleCategory, mModules);
            mModulePage = 0;
            mMenu = MenuState::Modules;
            mDirty = true;
            break;
         }

         case kPanelModules:
         {
            mDirty = true;
            if (event.mButton >= kListItem)
            {
               int index = mModulePage * kModulesPerPage + (event.mButton - kListItem);
               if (index >= 0 && index < (int)mModules.size())
               {
                  BespokeXR::SpawnModule(mModuleCategory, mModules[index], mMenuCanvasX, mMenuCanvasY);
                  XR_LOGI("spawn %s at canvas (%.0f, %.0f)", mModules[index].mLabel.c_str(), mMenuCanvasX, mMenuCanvasY);
                  ShowStatus("added " + mModules[index].mLabel, true);
                  mMenu = MenuState::Closed;
               }
            }
            else if (event.mButton == kListPrev)
               --mModulePage;
            else if (event.mButton == kListNext)
               ++mModulePage;
            else if (event.mButton == kListBack)
               mMenu = MenuState::Categories;
            else if (event.mButton == kListClose)
               mMenu = MenuState::Closed;
            break;
         }
      }
   }
}
