// Hand rays and pinches on the shell's own panels. Pure logic (no OpenXR, no GL, no bespoke): the panels come in through
// IUiScene, so the host-side tests (xr/tests) can run it.
//
// this runs before the pointer input of the wall each frame, because the panels are in front of the wall: a hand whose
// ray is on a panel doesn't point at the wall, and a pinch that starts on a panel (looking at where the ray was
// before the pinch, like PointerInput does: the pinch moves the hand) belongs to the panel until it is let go.
// a button reacts when the pinch closes, not when it opens: opening is what moves the hand
#pragma once

#include <vector>

#include "Input.h"
#include "XrMath.h"

namespace xr
{
   struct UiHit
   {
      int mPanel{ -1 }; //-1: no panel
      int mButton{ -1 };
      float mT{ 0 };
      Vec3 mPoint;
      Vec3 mRight; //of the panel, for drawing the cursor
      Vec3 mUp;
   };

   class IUiScene
   {
   public:
      virtual ~IUiScene() {}
      //the nearest panel the ray hits (that the hand may press)
      virtual bool Raycast(int hand, const Vec3& origin, const Vec3& dir, UiHit& out) = 0;
      //a menu is open: a press outside of all of its panels closes it
      virtual bool IsMenuOpen() const = 0;
      //whether this panel belongs to the menu (and so doesn't count as "outside")
      virtual bool IsMenuPanel(int panel) const = 0;
   };

   struct UiHandInput
   {
      bool mActive{ false }; //tracked, and not busy with a press on the wall
      bool mRayValid{ false };
      Vec3 mOrigin;
      Vec3 mDir;
      float mPinch{ 0 };
      bool mReady{ false };
   };

   struct UiEvent
   {
      enum class Type
      {
         Activate, //a button was pressed
         DismissMenu, //a press that wasn't on the open menu: it is consumed, the menu closes
      };
      Type mType{ Type::Activate };
      int mHand{ 0 };
      int mPanel{ -1 };
      int mButton{ -1 };
   };

   class UiPointer
   {
   public:
      void Update(const UiHandInput hands[2], IUiScene& scene, std::vector<UiEvent>& events)
      {
         for (int i = 0; i < 2; ++i)
         {
            Hand& hand = mHands[i];
            const UiHandInput& in = hands[i];
            if (!in.mActive)
            {
               hand = Hand();
               continue;
            }

            bool pressed = hand.mHysteresis.Update(in.mPinch, in.mReady);
            bool edge = pressed && !hand.mWasPressed;
            hand.mWasPressed = pressed;

            hand.mLive = UiHit();
            if (in.mRayValid)
               scene.Raycast(i, in.mOrigin, in.mDir, hand.mLive);

            //where the ray was before the pinch started
            if (in.mPinch < kFreezePinch)
               hand.mAnchor = hand.mLive;

            if (edge)
            {
               UiHit target = hand.mAnchor.mPanel >= 0 ? hand.mAnchor : hand.mLive;
               if (target.mPanel >= 0)
               {
                  hand.mOwned = true;
                  hand.mPress = target;
                  if (target.mButton >= 0)
                     events.push_back({ UiEvent::Type::Activate, i, target.mPanel, target.mButton });
                  else if (scene.IsMenuOpen() && !scene.IsMenuPanel(target.mPanel))
                     events.push_back({ UiEvent::Type::DismissMenu, i, target.mPanel, -1 });
               }
               else if (scene.IsMenuOpen())
               {
                  hand.mOwned = true;
                  hand.mPress = UiHit();
                  events.push_back({ UiEvent::Type::DismissMenu, i, -1, -1 });
               }
               else
                  hand.mOwned = false;
            }
            else if (!pressed)
               hand.mOwned = false;
         }
      }

      //this hand's pinch belongs to a panel: the wall's pointer must not see the hand
      bool Owns(int hand) const { return mHands[hand].mOwned; }
      //the ray is on a panel: the wall's pointer must not see the ray
      bool Covers(int hand) const { return mHands[hand].mLive.mPanel >= 0; }
      const UiHit& Live(int hand) const { return mHands[hand].mLive; }
      //the panel and button this hand points at, or holds while it presses
      UiHit Target(int hand) const
      {
         const Hand& h = mHands[hand];
         return h.mOwned && h.mPress.mPanel >= 0 ? h.mPress : h.mLive;
      }
      bool IsPressing(int hand) const { return mHands[hand].mOwned && mHands[hand].mWasPressed; }

   private:
      static constexpr float kFreezePinch = 0.3f; //like PointerInput: from here on a hand is about to pinch

      struct Hand
      {
         PinchHysteresis mHysteresis;
         bool mWasPressed{ false };
         bool mOwned{ false };
         UiHit mLive;
         UiHit mAnchor;
         UiHit mPress;
      };
      Hand mHands[2];
   };
}
