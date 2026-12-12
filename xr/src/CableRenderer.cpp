#include "CableRenderer.h"

#include <algorithm>

#include "Bezier.h"

namespace xr
{
   namespace
   {
      const int kSegments = 28;
      const float kCableWidth = 0.004f; //m
      const float kPlugRadius = 0.0065f;
      const float kEndInset = 0.004f; //m in front of the wall: the plugs sit on the panels

      //bespoke's cable color (0..255), lifted for an additive display: black is transparent, dark colors vanish
      Color CableColor(const ofColor& c, bool dragging)
      {
         float r = c.r / 255.0f, g = c.g / 255.0f, b = c.b / 255.0f;
         float lift = dragging ? 0.6f : 0.35f;
         r = r + (1.0f - r) * lift;
         g = g + (1.0f - g) * lift;
         b = b + (1.0f - b) * lift;
         return { r, g, b, dragging ? 1.0f : 0.9f };
      }
   }

   void CableRenderer::Build(Overlay& overlay, const std::vector<BespokeXR::CableInfo>& cables, const Wall& wall, const Vec3& eye) const
   {
      for (const BespokeXR::CableInfo& cable : cables)
      {
         Vec3 a = wall.CanvasToWorld(cable.mStart.x, cable.mStart.y, kEndInset);
         Vec3 b = wall.CanvasToWorld(cable.mEnd.x, cable.mEnd.y, kEndInset);
         Bezier3 curve = MakeCableCurve(a, b);
         Color color = CableColor(cable.mColor, cable.mDragging);
         float width = cable.mDragging ? kCableWidth * 1.4f : kCableWidth;

         Vec3 previous = a;
         for (int i = 1; i <= kSegments; ++i)
         {
            Vec3 point = EvalBezier(curve, (float)i / kSegments);
            //a little brighter in the middle of the run, so a long cable doesn't read as a flat line
            Color c0 = color, c1 = color;
            float m0 = 1.0f - 0.25f * std::fabs((float)(i - 1) / kSegments * 2.0f - 1.0f);
            float m1 = 1.0f - 0.25f * std::fabs((float)i / kSegments * 2.0f - 1.0f);
            c0.a *= 0.75f + 0.25f * m0;
            c1.a *= 0.75f + 0.25f * m1;
            overlay.AddRibbon(previous, point, width, c0, c1, eye);
            previous = point;
         }

         //plugs: discs lying on the wall at the ends. the end at the target is a ring around a dot
         auto addPlug = [&](const Vec3& at, bool ring)
         {
            Vec3 outward = Normalize(Vec3(at.x, 0, at.z));
            Vec3 up(0, 1, 0);
            Vec3 right = Normalize(Cross(up, outward));
            Color plug = color;
            plug.a = 1.0f;
            if (ring)
            {
               overlay.AddRing(at, right, up, kPlugRadius * 0.55f, kPlugRadius, plug, 20);
               overlay.AddDisc(at, right, up, kPlugRadius * 0.3f, plug, 12);
            }
            else
               overlay.AddDisc(at, right, up, kPlugRadius, plug, 16);
         };
         addPlug(a, false);
         if (!cable.mDragging)
            addPlug(b, true);
      }
   }
}
