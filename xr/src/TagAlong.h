// A panel that follows the head with a delay (the bar at the bottom of the view), and that angle maths around it.
// Pure logic (no OpenXR, no GL): the host-side tests (xr/tests) use it.
//
//   yaw   direction around the vertical axis, like the wall's: 0 is -Z, positive to the right (forward = (sin yaw, 0, -cos yaw))
//   pitch up positive
//
// the panel sits `mDistance` from the head, `mBelowGazeDeg` below where the head looks. it stays put while the head
// turns within `mYawFollowDeg` of it, and swings after the head (exponentially) once the head is further away than that,
// until it is within `mYawStopDeg` again. the pitch follows the head's pitch the same way, but later and slower, so
// that looking up and down a bit doesn't make the bar bob
#pragma once

#include <cmath>

#include "XrMath.h"

namespace xr
{
   constexpr float kDegToRad = kPi / 180.0f;

   inline float WrapAngle(float a)
   {
      while (a > kPi)
         a -= 2 * kPi;
      while (a <= -kPi)
         a += 2 * kPi;
      return a;
   }

   //yaw and pitch of a direction (unit vector)
   inline float YawOf(const Vec3& forward) { return std::atan2(forward.x, -forward.z); }
   inline float PitchOf(const Vec3& forward) { return std::asin(std::fmax(-1.0f, std::fmin(1.0f, forward.y))); }
   inline Vec3 DirectionFromYawPitch(float yaw, float pitch)
   {
      float c = std::cos(pitch);
      return { std::sin(yaw) * c, std::sin(pitch), -std::cos(yaw) * c };
   }

   struct TagAlongParams
   {
      float mDistance{ 0.8f }; //m
      float mBelowGazeDeg{ 15.0f };
      float mYawFollowDeg{ 15.0f }; //starts to follow when the head is this far away (yaw)
      float mYawStopDeg{ 2.0f }; //stops when it is this close
      float mYawTau{ 0.25f }; //s, the time constant of the follow
      float mPitchFollowDeg{ 10.0f };
      float mPitchStopDeg{ 2.0f };
      float mPitchTau{ 0.6f };
   };

   class TagAlong
   {
   public:
      explicit TagAlong(const TagAlongParams& params = TagAlongParams())
      : mParams(params)
      {}

      //put it where it belongs for this head direction
      void Reset(float headYaw, float headPitch)
      {
         mYaw = headYaw;
         mPitch = headPitch - mParams.mBelowGazeDeg * kDegToRad;
         mFollowingYaw = mFollowingPitch = false;
         mInitialised = true;
      }

      void Update(float headYaw, float headPitch, float dt)
      {
         if (!mInitialised)
         {
            Reset(headYaw, headPitch);
            return;
         }

         float dYaw = WrapAngle(headYaw - mYaw);
         if (!mFollowingYaw && std::fabs(dYaw) > mParams.mYawFollowDeg * kDegToRad)
            mFollowingYaw = true;
         if (mFollowingYaw)
         {
            mYaw = WrapAngle(mYaw + dYaw * Blend(dt, mParams.mYawTau));
            if (std::fabs(WrapAngle(headYaw - mYaw)) < mParams.mYawStopDeg * kDegToRad)
               mFollowingYaw = false;
         }

         float wantedPitch = headPitch - mParams.mBelowGazeDeg * kDegToRad;
         float dPitch = wantedPitch - mPitch;
         if (!mFollowingPitch && std::fabs(dPitch) > mParams.mPitchFollowDeg * kDegToRad)
            mFollowingPitch = true;
         if (mFollowingPitch)
         {
            mPitch += dPitch * Blend(dt, mParams.mPitchTau);
            if (std::fabs(wantedPitch - mPitch) < mParams.mPitchStopDeg * kDegToRad)
               mFollowingPitch = false;
         }
         mPitch = std::fmax(-80.0f * kDegToRad, std::fmin(80.0f * kDegToRad, mPitch));
      }

      float Yaw() const { return mYaw; }
      float Pitch() const { return mPitch; }
      bool IsFollowing() const { return mFollowingYaw || mFollowingPitch; }
      Vec3 Direction() const { return DirectionFromYawPitch(mYaw, mPitch); }
      Vec3 Position(const Vec3& head) const { return head + Direction() * mParams.mDistance; }
      const TagAlongParams& Params() const { return mParams; }

   private:
      static float Blend(float dt, float tau) { return 1.0f - std::exp(-std::fmax(dt, 0.0f) / tau); }

      TagAlongParams mParams;
      float mYaw{ 0 };
      float mPitch{ 0 };
      bool mFollowingYaw{ false };
      bool mFollowingPitch{ false };
      bool mInitialised{ false };
   };
}
