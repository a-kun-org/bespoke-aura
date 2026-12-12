#include "PointerInput.h"

#include <cmath>
#include <cstdio>

namespace xr
{
   namespace
   {
      const float kFreezePinch = 0.3f; //from here on a hand is about to pinch: its cursor stays where it was
      const float kMinMove = 0.75f; //canvas px: smaller moves aren't sent
      const float kHandMovedPixels = 1.5f; //what counts as "this hand moved" when choosing the hover hand
      const int kSettleFrames = 2; //frames between the last Move and a Down: bespoke finds the hovered control while drawing
      const int kMaxPendingFrames = 45; //a hit test that never gets through
      const float kMinValueStep = 0.0005f;

      float Distance(float ax, float ay, float bx, float by) { return std::sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by)); }
   }

   void PointerInput::SendMove(float x, float y)
   {
      BespokeXR::PointerEvent event;
      event.mType = BespokeXR::PointerEvent::Type::Move;
      event.mX = x;
      event.mY = y;
      mSink.Inject(event);
      mMoveSentValid = true;
      mMoveX = x;
      mMoveY = y;
      mMoveFrame = mFrame;
   }

   void PointerInput::Update(double now, const HandSample samples[2])
   {
      ++mFrame;

      //1. per hand: pinch -> pressed, where the ray is, where it was before the pinch
      bool pressedEdge[2] = { false, false };
      for (int i = 0; i < 2; ++i)
      {
         Hand& hand = mHands[i];
         const HandSample& s = samples[i];
         hand.mTracked = s.mActive;
         if (!s.mActive)
         {
            hand.mHysteresis.Reset();
            hand.mWasPressed = false;
            hand.mLiveValid = false;
            hand.mAnchorValid = false;
            hand.mPinch = 0;
            continue;
         }
         hand.mPinch = s.mPinch;
         hand.mPos = s.mPos;
         bool pressed = hand.mHysteresis.Update(s.mPinch, s.mReady);
         pressedEdge[i] = pressed && !hand.mWasPressed;
         hand.mWasPressed = pressed;

         if (s.mHit)
         {
            if (hand.mLiveValid && Distance(hand.mLiveX, hand.mLiveY, s.mCanvasX, s.mCanvasY) > kHandMovedPixels)
               hand.mLastMoveTime = now;
            else if (!hand.mLiveValid)
               hand.mLastMoveTime = now;
            hand.mLiveValid = true;
            hand.mLiveX = s.mCanvasX;
            hand.mLiveY = s.mCanvasY;
            if (s.mPinch < kFreezePinch)
            {
               hand.mAnchorValid = true;
               hand.mAnchorX = s.mCanvasX;
               hand.mAnchorY = s.mCanvasY;
            }
         }
         else
            hand.mLiveValid = false;
      }

      //2. the active hand lets go (or is lost)
      if (mActive >= 0)
      {
         const Hand& hand = mHands[mActive];
         if (!hand.mTracked)
            EndPress(now, true);
         else if (!hand.mHysteresis.mPressed)
            EndPress(now, false);
      }

      //3. a hand starts to press
      if (mActive < 0)
      {
         int first = -1;
         for (int i = 0; i < 2; ++i)
         {
            if (pressedEdge[i] && (first < 0 || mHands[i].mPinch > mHands[first].mPinch))
               first = i;
         }
         if (first >= 0)
            BeginPress(first, now);
      }

      //4. the press goes on
      if (mActive >= 0)
      {
         const Hand& hand = mHands[mActive];
         if (mMode == PointerMode::Pending)
            ResolvePending(hand);

         if (mMode == PointerMode::Mouse)
         {
            if (hand.mLiveValid)
            {
               //relative to where the press started: the pinch's own motion doesn't pull the cursor
               mCursorX = mPressX + (hand.mLiveX - mPressLiveX);
               mCursorY = mPressY + (hand.mLiveY - mPressLiveY);
            }
            if (Distance(mCursorX, mCursorY, mSentX, mSentY) >= kMinMove)
            {
               BespokeXR::PointerEvent event;
               event.mType = BespokeXR::PointerEvent::Type::Drag;
               event.mX = mCursorX;
               event.mY = mCursorY;
               mSink.Inject(event);
               mSentX = mCursorX;
               mSentY = mCursorY;
            }
         }
         else if (mMode == PointerMode::ValueDrag)
         {
            mValueNow = ValueDragNormalized(mHit.mNormalizedValue, mValueStartY, hand.mPos.y);
            if (mValueSent < 0 || std::fabs(mValueNow - mValueSent) >= kMinValueStep)
            {
               BespokeXR::PointerEvent event;
               event.mType = BespokeXR::PointerEvent::Type::ValueSet;
               event.mControl = mHit.mControl;
               event.mValue = mValueNow;
               mSink.Inject(event);
               mValueSent = mValueNow;
            }
         }
         else if (mMode == PointerMode::EmptyHold)
         {
            mEmptyPress.mHeldSeconds = now - mPressTime;
            if (hand.mLiveValid)
               mEmptyPress.mMovedPixels = std::max(mEmptyPress.mMovedPixels, Distance(hand.mLiveX, hand.mLiveY, mPressLiveX, mPressLiveY));
         }
      }

      //5. hovering: bespoke's hover state follows the cursor
      if (mMode == PointerMode::Idle)
      {
         int hover = -1;
         bool frozen = false;
         //a hand that is about to pinch keeps its cursor where it was before
         for (int i = 0; i < 2; ++i)
         {
            const Hand& hand = mHands[i];
            if (hand.mTracked && hand.mPinch >= kFreezePinch && hand.mAnchorValid && (hover < 0 || hand.mPinch > mHands[hover].mPinch))
            {
               hover = i;
               frozen = true;
            }
         }
         if (hover < 0)
         {
            for (int i = 0; i < 2; ++i)
            {
               const Hand& hand = mHands[i];
               if (hand.mTracked && hand.mLiveValid && (hover < 0 || hand.mLastMoveTime > mHands[hover].mLastMoveTime))
                  hover = i;
            }
         }
         if (hover >= 0)
         {
            float x = frozen ? mHands[hover].mAnchorX : mHands[hover].mLiveX;
            float y = frozen ? mHands[hover].mAnchorY : mHands[hover].mLiveY;
            if (!mMoveSentValid || Distance(x, y, mMoveX, mMoveY) >= kMinMove)
               SendMove(x, y);
         }
      }
   }

   void PointerInput::BeginPress(int index, double now)
   {
      const Hand& hand = mHands[index];
      float x, y;
      if (hand.mAnchorValid)
      {
         x = hand.mAnchorX;
         y = hand.mAnchorY;
      }
      else if (hand.mLiveValid)
      {
         x = hand.mLiveX;
         y = hand.mLiveY;
      }
      else
      {
         Log("press: the ray doesn't hit the wall, ignored");
         return; //nothing to press: and no edge again until the pinch is released
      }

      mActive = index;
      mMode = PointerMode::Pending;
      mPressX = mCursorX = mSentX = x;
      mPressY = mCursorY = mSentY = y;
      mPressLiveX = hand.mLiveValid ? hand.mLiveX : x;
      mPressLiveY = hand.mLiveValid ? hand.mLiveY : y;
      mPressTime = now;
      mPressFrame = mFrame;
      mResolved = false;
      mReleasedWhilePending = false;
      mHit = BespokeXR::HitInfo();
      mValueStartY = hand.mPos.y;
      mValueSent = -1;
      mValueNow = 0;

      //bespoke finds the hovered control while it draws, so the cursor must have been there for a frame or two
      if (!mMoveSentValid || Distance(x, y, mMoveX, mMoveY) >= 0.5f)
         SendMove(x, y);
   }

   void PointerInput::ResolvePending(const Hand& hand)
   {
      if (!mResolved)
      {
         if (mSink.HitTest(mPressX, mPressY, mHit))
            mResolved = true;
         else if (mFrame - mPressFrame > kMaxPendingFrames)
         {
            Log("press: the hit test never got through, ignored");
            mMode = PointerMode::Idle;
            mActive = -1;
            return;
         }
         else
            return;
      }

      if (mHit.mKind == BespokeXR::HitInfo::Kind::Slider)
      {
         BespokeXR::PointerEvent event;
         event.mType = BespokeXR::PointerEvent::Type::ValueBegin;
         event.mControl = mHit.mControl;
         mSink.Inject(event);
         mMode = PointerMode::ValueDrag;
         mCursorX = mHit.mControlX;
         mCursorY = mHit.mControlY;
         mValueStartY = hand.mPos.y; //from where the hand is now (the pinch has closed)
         char text[96];
         snprintf(text, sizeof(text), "press: slider at %.0f, %.0f, value %.3f -> value drag", mPressX, mPressY, mHit.mNormalizedValue);
         Log(text);
      }
      else if (mHit.IsClickable())
      {
         if (mFrame - mMoveFrame < kSettleFrames)
            return; //next frame
         BespokeXR::PointerEvent event;
         event.mType = BespokeXR::PointerEvent::Type::Down;
         event.mX = mPressX;
         event.mY = mPressY;
         mSink.Inject(event);
         mMode = PointerMode::Mouse;
         char text[96];
         snprintf(text, sizeof(text), "press: kind %d at %.0f, %.0f -> mouse down", (int)mHit.mKind, mPressX, mPressY);
         Log(text);
      }
      else
      {
         mMode = PointerMode::EmptyHold;
         mEmptyPress = EmptyPress();
         mEmptyPress.mActive = true;
         mEmptyPress.mHand = mActive;
         mEmptyPress.mStartX = mPressX;
         mEmptyPress.mStartY = mPressY;
         char text[96];
         snprintf(text, sizeof(text), "press: empty canvas at %.0f, %.0f -> nothing is sent", mPressX, mPressY);
         Log(text);
      }
   }

   void PointerInput::EndPress(double now, bool handLost)
   {
      Hand& hand = mHands[mActive];
      switch (mMode)
      {
         case PointerMode::Pending:
            //let go before it was decided: a quick tap on something clickable still clicks
            if (!mResolved)
               mResolved = mSink.HitTest(mPressX, mPressY, mHit);
            if (mResolved && mHit.IsClickable() && mHit.mKind != BespokeXR::HitInfo::Kind::Slider)
            {
               BespokeXR::PointerEvent event;
               event.mType = BespokeXR::PointerEvent::Type::Down;
               event.mX = mPressX;
               event.mY = mPressY;
               mSink.Inject(event);
               event.mType = BespokeXR::PointerEvent::Type::Up;
               mSink.Inject(event);
            }
            break;
         case PointerMode::Mouse:
         {
            BespokeXR::PointerEvent event;
            event.mType = BespokeXR::PointerEvent::Type::Up;
            event.mX = mCursorX;
            event.mY = mCursorY;
            mSink.Inject(event);
            break;
         }
         case PointerMode::ValueDrag:
         {
            BespokeXR::PointerEvent event;
            event.mType = BespokeXR::PointerEvent::Type::ValueEnd;
            event.mControl = mHit.mControl;
            mSink.Inject(event);
            break;
         }
         case PointerMode::EmptyHold:
            mEmptyPress.mActive = false;
            mEmptyPress.mHeldSeconds = now - mPressTime;
            if (mOnEmptyPressEnd)
               mOnEmptyPressEnd(mEmptyPress);
            break;
         case PointerMode::Idle:
            break;
      }

      //the hand's cursor stays where it was until the pinch is open again (< kFreezePinch), then it follows the ray
      if (!handLost)
      {
         hand.mAnchorValid = true;
         hand.mAnchorX = hand.mLiveValid ? hand.mLiveX : (mMode == PointerMode::Mouse ? mCursorX : mPressX);
         hand.mAnchorY = hand.mLiveValid ? hand.mLiveY : (mMode == PointerMode::Mouse ? mCursorY : mPressY);
      }
      if (mMode == PointerMode::Mouse || mMode == PointerMode::Pending)
      {
         //the engine's pointer is at the cursor now: hover from there
         mMoveSentValid = true;
         mMoveX = mCursorX;
         mMoveY = mCursorY;
         mMoveFrame = mFrame;
      }
      mMode = PointerMode::Idle;
      mActive = -1;
   }

   CursorView PointerInput::GetCursor(int hand, const HandSample& sample) const
   {
      CursorView view;
      if (hand == mActive && mMode != PointerMode::Idle)
      {
         view.mVisible = true;
         view.mX = mCursorX;
         view.mY = mCursorY;
         switch (mMode)
         {
            case PointerMode::Mouse:
            case PointerMode::Pending:
               view.mStyle = CursorView::Style::Pressed;
               view.mX = mMode == PointerMode::Pending ? mPressX : mCursorX;
               view.mY = mMode == PointerMode::Pending ? mPressY : mCursorY;
               break;
            case PointerMode::ValueDrag:
               view.mStyle = CursorView::Style::ValueDrag;
               view.mValue = mValueNow;
               break;
            case PointerMode::EmptyHold:
               view.mStyle = CursorView::Style::EmptyHold;
               view.mX = mPressX;
               view.mY = mPressY;
               break;
            case PointerMode::Idle:
               break;
         }
         return view;
      }
      if (sample.mActive && sample.mHit)
      {
         view.mVisible = true;
         view.mX = sample.mCanvasX;
         view.mY = sample.mCanvasY;
         view.mStyle = CursorView::Style::Hover;
      }
      return view;
   }
}
