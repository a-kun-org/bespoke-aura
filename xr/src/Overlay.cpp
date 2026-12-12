#include "Overlay.h"
#include "GlUtil.h"

namespace xr
{
   namespace
   {
      const char* kVertexShader = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aAttr;
uniform mat4 uViewProjection;
out vec4 vColor;
void main()
{
   vColor = aAttr;
   gl_Position = uViewProjection * vec4(aPos, 1.0);
}
)";
      const char* kFragmentShader = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 oColor;
void main()
{
   oColor = vColor;
}
)";
   }

   bool Overlay::Init()
   {
      mProgram = LinkProgram(kVertexShader, kFragmentShader);
      if (mProgram == 0)
         return false;
      mViewProjectionLocation = glGetUniformLocation(mProgram, "uViewProjection");
      glGenBuffers(1, &mVbo);
      return true;
   }

   void Overlay::Shutdown()
   {
      if (mVbo != 0)
         glDeleteBuffers(1, &mVbo);
      if (mProgram != 0)
         glDeleteProgram(mProgram);
      mVbo = 0;
      mProgram = 0;
   }

   void Overlay::AddRibbon(const Vec3& a, const Vec3& b, float width, const Color& colorA, const Color& colorB, const Vec3& eye)
   {
      Vec3 side = Normalize(Cross(b - a, eye - (a + b) * 0.5f)) * (width * 0.5f);
      Push(a - side, colorA);
      Push(a + side, colorA);
      Push(b + side, colorB);
      Push(a - side, colorA);
      Push(b + side, colorB);
      Push(b - side, colorB);
   }

   void Overlay::AddRing(const Vec3& center, const Vec3& right, const Vec3& up, float innerRadius, float outerRadius, const Color& color, int segments)
   {
      for (int i = 0; i < segments; ++i)
      {
         float a0 = 2 * kPi * i / segments, a1 = 2 * kPi * (i + 1) / segments;
         Vec3 d0 = right * std::cos(a0) + up * std::sin(a0);
         Vec3 d1 = right * std::cos(a1) + up * std::sin(a1);
         Push(center + d0 * innerRadius, color);
         Push(center + d0 * outerRadius, color);
         Push(center + d1 * outerRadius, color);
         Push(center + d0 * innerRadius, color);
         Push(center + d1 * outerRadius, color);
         Push(center + d1 * innerRadius, color);
      }
   }

   void Overlay::AddArc(const Vec3& center, const Vec3& right, const Vec3& up, float innerRadius, float outerRadius, float startAngle, float sweep, const Color& color, int segments)
   {
      for (int i = 0; i < segments; ++i)
      {
         float a0 = startAngle + sweep * i / segments, a1 = startAngle + sweep * (i + 1) / segments;
         Vec3 d0 = right * std::cos(a0) + up * std::sin(a0);
         Vec3 d1 = right * std::cos(a1) + up * std::sin(a1);
         Push(center + d0 * innerRadius, color);
         Push(center + d0 * outerRadius, color);
         Push(center + d1 * outerRadius, color);
         Push(center + d0 * innerRadius, color);
         Push(center + d1 * outerRadius, color);
         Push(center + d1 * innerRadius, color);
      }
   }

   void Overlay::AddDisc(const Vec3& center, const Vec3& right, const Vec3& up, float radius, const Color& color, int segments)
   {
      for (int i = 0; i < segments; ++i)
      {
         float a0 = 2 * kPi * i / segments, a1 = 2 * kPi * (i + 1) / segments;
         Push(center, color);
         Push(center + (right * std::cos(a0) + up * std::sin(a0)) * radius, color);
         Push(center + (right * std::cos(a1) + up * std::sin(a1)) * radius, color);
      }
   }

   void Overlay::Draw(const Mat4& viewProjection)
   {
      if (mVertices.empty() || mProgram == 0)
         return;
      glUseProgram(mProgram);
      glUniformMatrix4fv(mViewProjectionLocation, 1, GL_FALSE, viewProjection.m);
      glBindBuffer(GL_ARRAY_BUFFER, mVbo);
      glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mVertices.size() * sizeof(Vertex)), mVertices.data(), GL_STREAM_DRAW);
      glEnableVertexAttribArray(0);
      glEnableVertexAttribArray(1);
      glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)0);
      glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (const void*)(3 * sizeof(float)));
      glDrawArrays(GL_TRIANGLES, 0, (GLsizei)mVertices.size());
      glDisableVertexAttribArray(0);
      glDisableVertexAttribArray(1);
      glBindBuffer(GL_ARRAY_BUFFER, 0);
   }
}
