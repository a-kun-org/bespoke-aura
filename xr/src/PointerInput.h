// Hand input -> bespoke pointer events: which hand is "the pointer", when a pinch becomes a click, a slider drag or an
// (ignored) press on empty canvas. Pure logic (no OpenXR, no GL, no JUCE): what happens in the engine goes through
// IPointerSink, so the host-side tests (xr/tests) can run it.
//
//   frame: the shell gives Update() both hands: pinch value, the wall hit of the (smoothed) ray in canvas px, the aim pose
//   position. everything about pressing is decided here, in this order
//     1. hysteresis turns the pinch into pressed / not pressed per hand
//     2. the first hand to press becomes the active hand until it lets go; the other one is ignored meanwhile
//     3. HitTest() at the position where the pinch started tells what's there:
//          slider            -> value drag (no mouse events): the hand's height sets the value
//          module/port/cable -> Down / Drag / Up at the cursor, which Bespoke handles as it does for a mouse
//          nothing           -> nothing is sent (it would pan or lasso). the press is only tracked (GetEmptyPress())
//   while nothing is pressed, Move events keep bespoke's hover state on the cursor of the hand that moved last, so the
//   cursor of a hand that starts to pinch is frozen where it was (the pinch itself moves the hand)
#pragma once

#include <functional>
#include <string>

#include "Input.h"
#include "XRPointerTypes.h"

namespace xr
{
   struct HandSample
   {
      bool mActive{ false }; //tracked
      float mPinch{ 0 };
      bool mReady{ false };
      bool mHit{ false }; //the ray hits the wall
      float mCanvasX{ 0 }; //where, if it does
      float mCanvasY{ 0 };
      Vec3 mPos; //aim pose position (smoothed), for the value drag
   };

   class IPointerSink
   {
   public:
      virtual ~IPointerSink() {}
      virtual void Inject(const BespokeXR::PointerEvent& event) = 0;
      //false: not available right now, ask again next frame
      virtual bool HitTest(float canvasX, float canvasY, BespokeXR::HitInfo& out) = 0;
   };

   enum class PointerMode
   {
      Idle, //nothing pressed
      Pending, //pressed, waiting for the hit test / for bespoke's hover to settle on the cursor
      Mouse, //Down was sent: Drag until the pinch is released
      ValueDrag, //a slider's value follows the hand's height
      EmptyHold, //pressed on empty canvas: nothing is sent
   };

   //a press that started on empty canvas (the long-press menu of phase 5 builds on this)
   struct EmptyPress
   {
      bool mActive{ false }; //currently held
      int mHand{ -1 };
      float mStartX{ 0 }; //canvas
      float mStartY{ 0 };
      double mHeldSeconds{ 0 };
      float mMovedPixels{ 0 }; //the furthest the ray got from where it started
   };

   struct CursorView
   {
      enum class Style
      {
         Hover,
         Pressed, //mouse down
         ValueDrag,
         EmptyHold,
      };
      bool mVisible{ false };
      float mX{ 0 }; //canvas
      float mY{ 0 };
      Style mStyle{ Style::Hover };
      float mValue{ 0 }; //ValueDrag: the normalised value being set
   };

   class PointerInput
   {
   public:
      explicit PointerInput(IPointerSink& sink)
      : mSink(sink)
      {}

      void Update(double now, const HandSample hands[2]);

      PointerMode Mode() const { return mMode; }
      int ActiveHand() const { return mActive; }
      //where the cursor of the hand should be drawn: for the hand that holds the press, where its press acts (the control
      //for a value drag), otherwise (hovering) the ray's hit
      CursorView GetCursor(int hand, const HandSample& sample) const;
      const EmptyPress& GetEmptyPress() const { return mEmptyPress; }

      //a press on empty canvas ended (released, or the hand was lost). the EmptyPress is as it was at the end, with mActive false
      std::function<void(const EmptyPress&)> mOnEmptyPressEnd;
      std::function<void(const std::string&)> mLog;

   private:
      struct Hand
      {
         PinchHysteresis mHysteresis;
         bool mTracked{ false };
         bool mWasPressed{ false };
         bool mLiveValid{ false };
         float mLiveX{ 0 }, mLiveY{ 0 };
         bool mAnchorValid{ false }; //where the ray was before the pinch started
         float mAnchorX{ 0 }, mAnchorY{ 0 };
         double mLastMoveTime{ -1 };
         float mPinch{ 0 };
         Vec3 mPos;
      };

      void BeginPress(int hand, double now);
      void ResolvePending(const Hand& hand);
      void EndPress(double now, bool handLost);
      void SendMove(float x, float y);
      void Log(const std::string& text) const
      {
         if (mLog)
            mLog(text);
      }

      IPointerSink& mSink;
      Hand mHands[2];
      long mFrame{ 0 };

      PointerMode mMode{ PointerMode::Idle };
      int mActive{ -1 };
      float mPressX{ 0 }, mPressY{ 0 }; //where the press acts (the ray's hit before the pinch)
      float mPressLiveX{ 0 }, mPressLiveY{ 0 }; //the live hit at that moment: movement is measured from here
      float mCursorX{ 0 }, mCursorY{ 0 };
      float mSentX{ 0 }, mSentY{ 0 }; //the last Drag
      double mPressTime{ 0 };
      long mPressFrame{ 0 };
      bool mResolved{ false };
      bool mReleasedWhilePending{ false };
      BespokeXR::HitInfo mHit;
      float mValueStartY{ 0 };
      float mValueSent{ -1 };
      float mValueNow{ 0 };

      bool mMoveSentValid{ false };
      float mMoveX{ 0 }, mMoveY{ 0 }; //the last Move
      long mMoveFrame{ -100 };

      EmptyPress mEmptyPress;
   };
}
