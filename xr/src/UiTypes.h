// The model of the shell's own panels (the bar, the menus): what is on them and where they are in the world. Pure data
// and geometry (no OpenXR, no GL, no bespoke): UiRenderer draws it, UiPointer hits it, and the host-side tests (xr/tests)
// use it.
//
// panel coordinates: pixels, origin at the top left, x right, y down. the panel is mWidth x mHeight metres,
// mPixelsPerMeter pixels to the metre (its texture is that big). world: mCenter, mRight and mUp (unit vectors); the
// panel faces the viewer if Cross(mRight, mUp) points at them
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "MenuLogic.h"
#include "XrMath.h"

namespace xr
{
   struct UiButton
   {
      enum class Shape
      {
         Rect,
         Sector, //a piece of the radial menu's ring, around the panel's centre
      };
      int mId{ 0 };
      Shape mShape{ Shape::Rect };
      float mX{ 0 }, mY{ 0 }, mW{ 0 }, mH{ 0 }; //Rect, px
      int mSectorIndex{ 0 }; //Sector
      int mSectorCount{ 1 };
      float mInnerRadius{ 0 }; //px
      float mOuterRadius{ 0 };
      std::string mLabel;
      std::string mSubLabel; //smaller, below
      bool mEnabled{ true };
      bool mOn{ false }; //highlighted: a toggle that is on, the current page...
      bool mWarn{ false }; //amber: waits for a second press, or audio is stopped
      float mTextMm{ 12.0f }; //text height (em), mm
   };

   struct UiText
   {
      float mX{ 0 }, mY{ 0 }, mW{ 0 }, mH{ 0 }; //px: the text is centred in this
      std::string mText;
      float mTextMm{ 11.0f };
      float mR{ 1 }, mG{ 1 }, mB{ 1 }, mA{ 1 };
      bool mLeft{ false }; //left-aligned instead of centred
   };

   struct UiPanelModel
   {
      int mId{ 0 };
      Vec3 mCenter;
      Vec3 mRight{ 1, 0, 0 };
      Vec3 mUp{ 0, 1, 0 };
      float mWidth{ 0.1f }, mHeight{ 0.1f }; //m
      float mPixelsPerMeter{ 2000.0f };
      bool mCircular{ false }; //the panel is the disc inscribed in the square (the radial menu): the corners aren't part of it
      unsigned mHandMask{ 3 }; //bit 0 left, bit 1 right: the hands that may press here
      std::string mTitle;
      std::vector<UiButton> mButtons;
      std::vector<UiText> mTexts;
      float mProgress{ -1 }; //0..1 draws a progress bar on the edge (-1: none)
      //filled in every frame from the pointer
      int mHoverButton{ -1 };
      int mPressedButton{ -1 };

      int WidthPx() const { return std::max(1, (int)std::ceil(mWidth * mPixelsPerMeter)); }
      int HeightPx() const { return std::max(1, (int)std::ceil(mHeight * mPixelsPerMeter)); }
      Vec3 Normal() const { return Cross(mRight, mUp); }
      float MmToPx(float mm) const { return mm * 0.001f * mPixelsPerMeter; }

      //a world point on the plane -> panel pixels
      void ToPixels(const Vec3& worldPoint, float& px, float& py) const
      {
         Vec3 d = worldPoint - mCenter;
         px = (Dot(d, mRight) + mWidth * 0.5f) * mPixelsPerMeter;
         py = (mHeight * 0.5f - Dot(d, mUp)) * mPixelsPerMeter;
      }

      bool ContainsPixel(float px, float py) const
      {
         float w = mWidth * mPixelsPerMeter, h = mHeight * mPixelsPerMeter;
         if (px < 0 || py < 0 || px > w || py > h)
            return false;
         if (mCircular)
         {
            float dx = px - w * 0.5f, dy = py - h * 0.5f;
            float r = std::min(w, h) * 0.5f;
            return dx * dx + dy * dy <= r * r;
         }
         return true;
      }

      //the id of the button at a panel pixel, -1 for none (disabled buttons count: they take the press)
      int ButtonAt(float px, float py) const
      {
         for (const UiButton& button : mButtons)
         {
            if (button.mShape == UiButton::Shape::Rect)
            {
               if (px >= button.mX && px <= button.mX + button.mW && py >= button.mY && py <= button.mY + button.mH)
                  return button.mId;
            }
            else
            {
               float w = mWidth * mPixelsPerMeter, h = mHeight * mPixelsPerMeter;
               int index = RadialSectorAt(px - w * 0.5f, h * 0.5f - py, button.mSectorCount, button.mInnerRadius, button.mOuterRadius);
               if (index == button.mSectorIndex)
                  return button.mId;
            }
         }
         return -1;
      }

      //a hash of everything that changes how the panel looks (not where it is): the texture is redrawn when it changes
      uint64_t Signature() const
      {
         uint64_t h = 1469598103934665603ull;
         auto mix = [&h](const void* data, size_t size)
         {
            const unsigned char* bytes = (const unsigned char*)data;
            for (size_t i = 0; i < size; ++i)
            {
               h ^= bytes[i];
               h *= 1099511628211ull;
            }
         };
         auto mixString = [&](const std::string& s)
         {
            mix(s.data(), s.size());
            unsigned char sep = 0;
            mix(&sep, 1);
         };
         mix(&mId, sizeof(mId));
         mix(&mWidth, sizeof(mWidth));
         mix(&mHeight, sizeof(mHeight));
         mix(&mPixelsPerMeter, sizeof(mPixelsPerMeter));
         mixString(mTitle);
         for (const UiButton& b : mButtons)
         {
            mix(&b.mId, sizeof(b.mId));
            mix(&b.mX, sizeof(float) * 4);
            mix(&b.mSectorIndex, sizeof(int) * 2);
            mixString(b.mLabel);
            mixString(b.mSubLabel);
            unsigned char flags = (b.mEnabled ? 1 : 0) | (b.mOn ? 2 : 0) | (b.mWarn ? 4 : 0);
            mix(&flags, 1);
         }
         for (const UiText& t : mTexts)
         {
            mix(&t.mX, sizeof(float) * 4);
            mixString(t.mText);
            mix(&t.mR, sizeof(float) * 4);
         }
         //progress in 1/64 steps, so a smooth bar doesn't redraw every frame for nothing
         int progress = mProgress < 0 ? -1 : (int)(mProgress * 64.0f);
         mix(&progress, sizeof(progress));
         mix(&mHoverButton, sizeof(mHoverButton));
         mix(&mPressedButton, sizeof(mPressedButton));
         return h;
      }
   };

   //the ray against a panel's plane. t is the distance along dir (unit). px, py: where, in panel pixels. false if it
   //misses the plane (or hits it from behind the ray's origin), or the point isn't on the panel
   inline bool RayHitsPanel(const UiPanelModel& panel, const Vec3& origin, const Vec3& dir, float& t, float& px, float& py)
   {
      Vec3 n = panel.Normal();
      float denom = Dot(dir, n);
      if (std::fabs(denom) < 1e-5f)
         return false;
      t = Dot(panel.mCenter - origin, n) / denom;
      if (t <= 0)
         return false;
      panel.ToPixels(origin + dir * t, px, py);
      return panel.ContainsPixel(px, py);
   }

   //a panel that faces `viewer`, upright, centred on `center`: right and up for the model (no roll)
   inline void FacePoint(const Vec3& center, const Vec3& viewer, Vec3& right, Vec3& up)
   {
      Vec3 n = Normalize(viewer - center);
      Vec3 r = Cross(Vec3(0, 1, 0), n);
      if (Length(r) < 1e-4f)
         r = Vec3(1, 0, 0);
      right = Normalize(r);
      up = Normalize(Cross(n, right));
   }
}
