// Flat-colored triangles in world space: the hand rays and the cursors. Colors are premultiplied (rgb * a), which is
// what the additive and the "over" blending both want.
#pragma once

#include <GLES3/gl3.h>
#include <vector>

#include "XrMath.h"

namespace xr
{
   struct Color
   {
      float r{ 0 }, g{ 0 }, b{ 0 }, a{ 0 };
   };

   class Overlay
   {
   public:
      bool Init();
      void Shutdown();

      void Clear() { mVertices.clear(); }
      //a flat ribbon from a to b that faces the eye
      void AddRibbon(const Vec3& a, const Vec3& b, float width, const Color& colorA, const Color& colorB, const Vec3& eye);
      //a ring (inner and outer radius) or a disc in the plane spanned by right and up, around center
      void AddRing(const Vec3& center, const Vec3& right, const Vec3& up, float innerRadius, float outerRadius, const Color& color, int segments = 32);
      //part of a ring: from startAngle (0 along right, towards up) by sweep radians
      void AddArc(const Vec3& center, const Vec3& right, const Vec3& up, float innerRadius, float outerRadius, float startAngle, float sweep, const Color& color, int segments = 32);
      void AddDisc(const Vec3& center, const Vec3& right, const Vec3& up, float radius, const Color& color, int segments = 24);

      void Draw(const Mat4& viewProjection);

   private:
      struct Vertex
      {
         float x, y, z, r, g, b, a;
      };
      void Push(const Vec3& p, const Color& c) { mVertices.push_back({ p.x, p.y, p.z, c.r * c.a, c.g * c.a, c.b * c.a, c.a }); }

      std::vector<Vertex> mVertices;
      GLuint mProgram{ 0 };
      GLuint mVbo{ 0 };
      GLint mViewProjectionLocation{ -1 };
   };
}
