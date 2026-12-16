// The small pure pieces of the hand input: pinch hysteresis, the value drag conversion, a one euro filter.
// No OpenXR or bespoke in here, so the host-side tests (xr/tests) can use it.
#pragma once

#include <algorithm>
#include <cmath>

#include "XrMath.h"

namespace xr
{
   //pinch value -> pressed, with a gap between pressing and releasing so a value hovering around one threshold doesn't flicker.
   //"ready" is the runtime's pinch-ready pose (hand_interaction_ext's ready_ext): when the hand is already in that pose
   //the pinch counts a bit earlier. a runtime without it never says ready, and the plain threshold applies
   struct PinchHysteresis
   {
      float mDown{ 0.8f };
      float mDownWhenReady{ 0.7f };
      float mUp{ 0.5f };
      bool mPressed{ false };

      //true while pressed
      bool Update(float pinch, bool ready)
      {
         if (!mPressed)
         {
            if (pinch > (ready ? mDownWhenReady : mDown))
               mPressed = true;
         }
         else if (pinch < mUp)
            mPressed = false;
         return mPressed;
      }
      void Reset() { mPressed = false; }
   };

   //the value of a slider that is dragged up and down: normalised (0..1, the slider's own scale), from where it was when
   //the drag started. 0.25 m of hand movement cover the whole range, up is more. the first few mm are ignored (the pinch
   //itself moves the hand), and the rest counts from there, so the value doesn't jump when it passes the dead zone
   struct ValueDragParams
   {
      float mMetersForFullRange{ 0.25f };
      float mDeadZone{ 0.006f }; //m
   };

   inline float ValueDragNormalized(float startValue, float startY, float currentY, const ValueDragParams& params = ValueDragParams())
   {
      float dy = currentY - startY;
      float magnitude = std::max(0.0f, std::fabs(dy) - params.mDeadZone);
      float signedDelta = dy < 0 ? -magnitude : magnitude;
      return std::clamp(startValue + signedDelta / params.mMetersForFullRange, 0.0f, 1.0f);
   }

   //Casiez et al.'s one euro filter: smooth when the signal is slow (jitter), follows closely when it is fast
   class OneEuro
   {
   public:
      OneEuro(float minCutoff = 1.5f, float beta = 4.0f, float derivativeCutoff = 1.0f)
      : mMinCutoff(minCutoff)
      , mBeta(beta)
      , mDerivativeCutoff(derivativeCutoff)
      {}

      void Reset() { mHasValue = false; }

      float Filter(float value, float dt)
      {
         if (!mHasValue || dt <= 1e-6f)
         {
            mHasValue = true;
            mValue = value;
            mDerivative = 0;
            return mValue;
         }
         float rawDerivative = (value - mValue) / dt;
         mDerivative += Alpha(mDerivativeCutoff, dt) * (rawDerivative - mDerivative);
         float cutoff = mMinCutoff + mBeta * std::fabs(mDerivative);
         mValue += Alpha(cutoff, dt) * (value - mValue);
         return mValue;
      }

   private:
      static float Alpha(float cutoff, float dt)
      {
         float tau = 1.0f / (2.0f * kPi * cutoff);
         return 1.0f / (1.0f + tau / dt);
      }

      float mMinCutoff, mBeta, mDerivativeCutoff;
      bool mHasValue{ false };
      float mValue{ 0 };
      float mDerivative{ 0 };
   };

   //a smoothed aim pose: position and pointing direction, each component filtered
   class AimFilter
   {
   public:
      void Reset()
      {
         for (OneEuro& f : mPos)
            f.Reset();
         for (OneEuro& f : mDir)
            f.Reset();
      }
      void Filter(const Vec3& pos, const Vec3& dir, float dt, Vec3& outPos, Vec3& outDir)
      {
         outPos = Vec3(mPos[0].Filter(pos.x, dt), mPos[1].Filter(pos.y, dt), mPos[2].Filter(pos.z, dt));
         Vec3 d(mDir[0].Filter(dir.x, dt), mDir[1].Filter(dir.y, dt), mDir[2].Filter(dir.z, dt));
         outDir = Length(d) > 1e-4f ? Normalize(d) : dir;
      }

   private:
      //pose in m (speeds up to ~1 m/s), direction as unit vector components (a sweep is ~ 1-3 per second)
      OneEuro mPos[3]{ OneEuro(2.0f, 6.0f), OneEuro(2.0f, 6.0f), OneEuro(2.0f, 6.0f) };
      OneEuro mDir[3]{ OneEuro(1.5f, 1.5f), OneEuro(1.5f, 1.5f), OneEuro(1.5f, 1.5f) };
   };
}
