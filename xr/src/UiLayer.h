// The shell's own UI: the bar that follows the head, the menu on the back of the left hand, the radial menu that a long
// press opens (and the module list after it), the list of saved patches. It decides what is shown and what a press does;
// UiRenderer draws it, UiPointer (pure) tells which panel and button a hand presses. Uses the engine through
// BespokeXR (XRSeams.h): audio pause, save, load, new patch, spawning modules.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Input.h"
#include "MenuLogic.h"
#include "PalmMenu.h"
#include "TagAlong.h"
#include "UiPointer.h"
#include "UiRenderer.h"
#include "UiTypes.h"
#include "Wall.h"
#include "XrApp.h"
#include "XRSeams.h"

namespace xr
{
   //what the layer needs to know of a hand each frame
   struct UiHandSample
   {
      bool mTracked{ false };
      bool mPointerBusy{ false }; //the wall's pointer holds a press with this hand
      Vec3 mOrigin;
      Vec3 mDir;
      float mPinch{ 0 };
      bool mReady{ false };
   };

   //what the layer tells the shell about a hand
   struct UiHandResult
   {
      bool mOwnsPress{ false }; //its pinch belongs to a panel: the wall's pointer must not see the hand
      bool mCoversWall{ false }; //its ray is on a panel: it doesn't point at the wall
      bool mHasCursor{ false };
      bool mPressed{ false };
      Vec3 mPoint; //where the ray is on the panel
      Vec3 mRight;
      Vec3 mUp;
   };

   class UiLayer : public IUiScene
   {
   public:
      //set by the shell
      std::function<void()> mRecenter; //the wall in front of where the head looks
      std::function<void(int)> mChangeWallScale; //-1 smaller, +1 larger (the wall's mm per px)
      std::function<float()> mGetWallMmPerPixel;

      bool Init();
      void Shutdown();

      //before the wall's pointer is updated
      void Update(double now, float dt, const FrameInfo& info, const UiHandSample hands[2], UiHandResult results[2]);
      //after it: the press on empty canvas (a long one opens the radial menu)
      void UpdateLongPress(double now, const EmptyPress& press, const Wall& wall);
      //0..1 while a press on empty canvas builds up to the menu
      float LongPressProgress() const { return mLongPress.Progress(); }
      bool LongPressCancelled() const { return mLongPress.IsCancelled(); }

      //redraws the textures (nanovg), before the eyes
      void RenderTextures() { mRenderer.Update(mPanels); }
      void Draw(const Mat4& viewProjection) { mRenderer.Draw(viewProjection, mPanels); }

      //IUiScene
      bool Raycast(int hand, const Vec3& origin, const Vec3& dir, UiHit& out) override;
      bool IsMenuOpen() const override { return mLoadOpen || mMenu != MenuState::Closed; }
      bool IsMenuPanel(int panel) const override { return panel == kPanelLoad || panel == kPanelRadial || panel == kPanelModules; }

   private:
      enum PanelId
      {
         kPanelBar = 1,
         kPanelLoad,
         kPanelPalm,
         kPanelRadial,
         kPanelModules,
      };
      enum
      {
         kBarPlay = 1,
         kBarSave,
         kBarLoad,
         kBarRecenter,
      };
      enum
      {
         kPalmAudio = 1,
         kPalmNew,
         kPalmScaleDown,
         kPalmScaleUp,
         kPalmRecenter,
      };
      enum
      {
         kListPrev = 1,
         kListNext,
         kListClose,
         kListBack,
         kListItem = 100, //+ index on the page
      };
      enum class MenuState
      {
         Closed,
         Categories, //the radial menu
         Modules, //the module list of one category
      };

      static constexpr int kLoadRows = 6;
      static constexpr int kModuleRows = 6; //x 2 columns
      static constexpr int kModulesPerPage = kModuleRows * 2;

      void BuildPanels();
      void AddBar();
      void AddLoadList();
      void AddPalmMenu();
      void AddRadialMenu();
      void AddModuleList();
      void HandleEvent(const UiEvent& event);
      void CloseMenus();
      void OpenLoadList();
      void ShowStatus(const std::string& text, bool ok);
      const UiButton* FindButton(int panel, int button) const;
      void UpdatePalm(double now, float dt, const FrameInfo& info);

      UiPanelModel* FindPanel(int id);

      UiRenderer mRenderer;
      UiPointer mPointer;
      std::vector<UiPanelModel> mPanels;
      std::vector<UiEvent> mEvents;

      double mNow{ 0 };
      bool mHeadValid{ false };
      Vec3 mHeadPos;
      TagAlong mTag;
      bool mDirty{ false };

      //status line on the bar
      std::string mStatusText;
      bool mStatusOk{ true };
      double mStatusUntil{ 0 };
      int mSeenResultSerial{ -1 };

      //the menu on the back of the left hand
      BackOfHandDetector mBackOfHand;
      OneEuro mPalmFilter[3]{ OneEuro(1.5f, 3.0f), OneEuro(1.5f, 3.0f), OneEuro(1.5f, 3.0f) };
      bool mPalmValid{ false };
      Vec3 mPalmPos;
      Vec3 mPalmBack;
      double mPalmLogTime{ 0 };
      double mNewPatchConfirmUntil{ 0 };

      //saved patches
      bool mLoadOpen{ false };
      int mLoadPage{ 0 };
      std::vector<BespokeXR::SaveFileInfo> mSaveFiles;

      //radial menu and module list
      LongPressDetector mLongPress;
      MenuState mMenu{ MenuState::Closed };
      Vec3 mMenuCenter;
      float mMenuCanvasX{ 0 };
      float mMenuCanvasY{ 0 };
      std::vector<BespokeXR::CategoryInfo> mCategories;
      int mModuleCategory{ 0 };
      std::string mModuleCategoryName;
      std::vector<BespokeXR::SpawnableInfo> mModules;
      int mModulePage{ 0 };

      double mMenuLastActive{ 0 };
   };
}
