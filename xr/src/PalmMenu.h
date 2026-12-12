// When to show the menu on the back of the left hand. Pure logic: the host-side tests (xr/tests) use it.
//
// the back of the hand has to face the head: the angle between the back-of-hand direction and the direction from the
// hand to the head is under `mShowDeg` (and it stays like that for `mStableSeconds`), until it is over `mHideDeg` (or
// the hand is lost). the palm facing the user is the system gesture for the home screen, so this is the other way around
#pragma once

#include <cmath>

#include "XrMath.h"

namespace xr
{
   //the angle (degrees) between where the back of the hand points and the direction from the hand to the head
   inline float BackOfHandAngleDeg(const Vec3& backDirection, const Vec3& handToHead)
   {
      Vec3 a = Normalize(backDirection), b = Normalize(handToHead);
      float d = std::fmax(-1.0f, std::fmin(1.0f, Dot(a, b)));
      return std::acos(d) * 180.0f / kPi;
   }

   struct BackOfHandParams
   {
      float mShowDeg{ 40.0f };
      float mHideDeg{ 60.0f };
      float mStableSeconds{ 0.2f };
   };

   class BackOfHandDetector
   {
   public:
      explicit BackOfHandDetector(const BackOfHandParams& params = BackOfHandParams())
      : mParams(params)
      {}

      //tracked: the hand's joints are valid right now. returns whether the menu is shown
      bool Update(double now, bool tracked, float angleDeg)
      {
         if (!tracked)
         {
            mVisible = false;
            mCandidateSince = -1;
            return false;
         }
         if (mVisible)
         {
            if (angleDeg > mParams.mHideDeg)
            {
               mVisible = false;
               mCandidateSince = -1;
            }
         }
         else if (angleDeg < mParams.mShowDeg)
         {
            if (mCandidateSince < 0)
               mCandidateSince = now;
            if (now - mCandidateSince >= mParams.mStableSeconds)
               mVisible = true;
         }
         else
            mCandidateSince = -1;
         return mVisible;
      }

      bool IsVisible() const { return mVisible; }
      void Reset()
      {
         mVisible = false;
         mCandidateSince = -1;
      }

   private:
      BackOfHandParams mParams;
      bool mVisible{ false };
      double mCandidateSince{ -1 };
   };
}
