// Cable shapes: a cubic bezier between two points on the wall that bulges towards the user and hangs down.
#pragma once

#include <algorithm>

#include "XrMath.h"

namespace xr
{
   struct Bezier3
   {
      Vec3 p0, p1, p2, p3;
   };

   inline Vec3 EvalBezier(const Bezier3& b, float t)
   {
      float u = 1.0f - t;
      float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
      return b.p0 * w0 + b.p1 * w1 + b.p2 * w2 + b.p3 * w3;
   }

   //where the cable ends up in the middle, relative to the straight line between its ends
   struct CableShape
   {
      float mMinBulge{ 0.10f }; //m towards the user, short cables
      float mMaxBulge{ 0.20f }; //m, long ones (from mFullBulgeLength on)
      float mFullBulgeLength{ 1.0f }; //m
      float mSagPerLength{ 0.25f }; //m of droop per m of length
      float mMaxSag{ 0.35f }; //m
   };

   //the horizontal direction from a point on the wall towards the axis of the cylinder (towards the user)
   inline Vec3 InwardAt(const Vec3& p)
   {
      Vec3 d(-p.x, 0, -p.z);
      Vec3 n = Normalize(d);
      return Length(n) > 0.5f ? n : Vec3(0, 0, 1);
   }

   //the curve from a to b. B(0.5) is exactly the midpoint of the line plus (inward * bulge) plus (down * sag), the ends
   //leave the wall towards the user
   inline Bezier3 MakeCableCurve(const Vec3& a, const Vec3& b, const CableShape& shape = CableShape())
   {
      Vec3 delta = b - a;
      float length = Length(delta);
      Vec3 mid = (a + b) * 0.5f;
      //the wall's normal in the middle of the cable: the average of both ends' (so a cable across the back of the user bulges the right way)
      Vec3 inward = InwardAt(a) + InwardAt(b);
      inward = Length(inward) > 1e-4f ? Normalize(inward) : InwardAt(mid);

      float t = std::clamp(length / shape.mFullBulgeLength, 0.0f, 1.0f);
      float bulge = shape.mMinBulge + (shape.mMaxBulge - shape.mMinBulge) * t;
      float sag = std::min(length * shape.mSagPerLength, shape.mMaxSag);

      Vec3 offset = inward * bulge + Vec3(0, -sag, 0);
      Bezier3 curve;
      curve.p0 = a;
      curve.p3 = b;
      //B(0.5) = (p0 + 3 p1 + 3 p2 + p3) / 8 = mid + offset with these
      curve.p1 = a + delta * (1.0f / 3.0f) + offset * (4.0f / 3.0f);
      curve.p2 = a + delta * (2.0f / 3.0f) + offset * (4.0f / 3.0f);
      return curve;
   }
}
