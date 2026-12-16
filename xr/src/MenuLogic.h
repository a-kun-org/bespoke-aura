// The pure parts of the menus: the long press that opens the radial menu, the sectors of the radial menu, pages.
// No OpenXR, no GL, no bespoke: the host-side tests (xr/tests) use it.
#pragma once

#include <algorithm>
#include <cmath>

#include "PointerInput.h"
#include "XrMath.h"

namespace xr
{
   //a press on empty canvas that is held (almost) still opens the menu, without waiting for the pinch to be let go.
   //fires once per press
   struct LongPressParams
   {
      double mSeconds{ 0.6 };
      float mMaxMovePixels{ 15.0f };
   };

   class LongPressDetector
   {
   public:
      explicit LongPressDetector(const LongPressParams& params = LongPressParams())
      : mParams(params)
      {}

      //true once, on the frame that the press has been held long enough
      bool Update(const EmptyPress& press)
      {
         if (!press.mActive)
         {
            mFired = false;
            mCancelled = false;
            mProgress = 0;
            return false;
         }
         if (press.mMovedPixels >= mParams.mMaxMovePixels)
            mCancelled = true;
         mProgress = mCancelled ? 0.0f : (float)std::min(1.0, press.mHeldSeconds / mParams.mSeconds);
         if (!mFired && !mCancelled && press.mHeldSeconds >= mParams.mSeconds)
         {
            mFired = true;
            return true;
         }
         return false;
      }

      //0..1: how far the press is to opening the menu. 0 when it moved too much
      float Progress() const { return mProgress; }
      bool IsCancelled() const { return mCancelled; }
      const LongPressParams& Params() const { return mParams; }

   private:
      LongPressParams mParams;
      bool mFired{ false };
      bool mCancelled{ false };
      float mProgress{ 0 };
   };

   //--- the radial menu: `count` sectors of a ring, the first one centred straight up, going clockwise ---
   inline float SectorStepRad(int count) { return count > 0 ? 2 * kPi / count : 2 * kPi; }
   //the angle (clockwise from up) of the middle of a sector
   inline float SectorCenterRad(int index, int count) { return index * SectorStepRad(count); }

   //which sector is at (dx, dy) from the centre (dy up, same unit as the radii). -1 outside of the ring
   inline int RadialSectorAt(float dx, float dy, int count, float innerRadius, float outerRadius)
   {
      if (count <= 0)
         return -1;
      float r = std::sqrt(dx * dx + dy * dy);
      if (r < innerRadius || r > outerRadius)
         return -1;
      float angle = std::atan2(dx, dy); //clockwise from up
      if (angle < 0)
         angle += 2 * kPi;
      float step = SectorStepRad(count);
      int index = (int)std::floor((angle + step * 0.5f) / step);
      return index % count;
   }

   //--- pages of a list ---
   inline int PageCount(int total, int perPage) { return perPage > 0 ? std::max(1, (total + perPage - 1) / perPage) : 1; }
   inline int ClampPage(int page, int total, int perPage) { return std::clamp(page, 0, PageCount(total, perPage) - 1); }
}
