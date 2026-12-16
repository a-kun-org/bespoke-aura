// The wall: the 2D canvas wrapped around the user as a cylinder (docs/DESIGN.md, "壁 = 2D キャンバスの写像").
//
//   theta = (x - x0) * s / R + yaw    yaw 0 is straight ahead, which is -Z in OpenXR's reference spaces, positive to the right
//   h     = h0 - (y - y0) * s         height in the reference space
//   world = (R sin(theta), h, -R cos(theta))
//
// x, y are canvas pixels (what bespoke draws and clicks in), s is metres per pixel, R is the radius. yaw is the
// direction (around the vertical axis) that the canvas point (x0, y0) is in: "recentre" sets it to where the head looks.
#pragma once

#include "XrMath.h"

namespace xr
{
   struct Wall
   {
      float mRadius{ 1.2f }; //m
      float mMetersPerPixel{ 0.00125f }; //s: 1.25 mm per canvas pixel
      float mCenterX{ 0 }; //x0, y0: the canvas point straight ahead, at the height h0 below
      float mCenterY{ 0 };
      float mHeight0{ 0 }; //h0, m
      float mYaw{ 0 }; //rad, where (x0, y0) is: 0 straight ahead (-Z), positive to the right

      //inset: m towards the user (modals float a bit in front of the panels, cursors and cable ends in front of those).
      //the angle is still the wall's, so the point is on the same ray from the axis
      Vec3 CanvasToWorld(float x, float y, float inset = 0) const
      {
         float theta = (x - mCenterX) * mMetersPerPixel / mRadius + mYaw;
         float h = mHeight0 - (y - mCenterY) * mMetersPerPixel;
         float r = mRadius - inset;
         return { r * std::sin(theta), h, -r * std::cos(theta) };
      }

      //inverse: a point on (or near) the wall to canvas coordinates. the angle wraps once around, so the canvas covers
      //2 pi R / s pixels (about 6000 at the defaults) before it overlaps itself behind the user
      void WorldToCanvas(const Vec3& p, float& x, float& y) const
      {
         float theta = std::atan2(p.x, -p.z) - mYaw;
         //wrapped to (-pi, pi]: the canvas ends where the circle closes, behind the front direction
         while (theta > kPi)
            theta -= 2 * kPi;
         while (theta <= -kPi)
            theta += 2 * kPi;
         x = mCenterX + theta * mRadius / mMetersPerPixel;
         y = mCenterY + (mHeight0 - p.y) / mMetersPerPixel;
      }

      //the ray from inside the cylinder to the wall. t is the distance along dir (which needs to be normalised)
      bool Raycast(const Vec3& origin, const Vec3& dir, float& t, Vec3& hit, float& x, float& y) const
      {
         float a = dir.x * dir.x + dir.z * dir.z;
         if (a < 1e-8f) //straight up or down
            return false;
         float b = 2.0f * (origin.x * dir.x + origin.z * dir.z);
         float c = origin.x * origin.x + origin.z * origin.z - mRadius * mRadius;
         if (c >= 0) //outside the wall (or on it): no hit from the inside
            return false;
         float disc = b * b - 4.0f * a * c; //> 0 since c < 0
         t = (-b + std::sqrt(disc)) / (2.0f * a);
         if (t <= 0)
            return false;
         hit = origin + dir * t;
         WorldToCanvas(hit, x, y);
         return true;
      }
   };
}
