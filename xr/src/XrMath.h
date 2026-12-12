// Small vector / quaternion / matrix types for the XR shell. Matrices are column-major (OpenGL), m[col * 4 + row].
#pragma once

#include <cmath>

namespace xr
{
   constexpr float kPi = 3.14159265358979f;

   struct Vec3
   {
      float x{ 0 }, y{ 0 }, z{ 0 };
      Vec3() = default;
      Vec3(float x_, float y_, float z_)
      : x(x_)
      , y(y_)
      , z(z_)
      {}
      Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
      Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
      Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
   };

   inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
   inline Vec3 Cross(const Vec3& a, const Vec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
   inline float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
   inline Vec3 Normalize(const Vec3& a)
   {
      float len = Length(a);
      return len > 1e-8f ? a * (1.0f / len) : Vec3(0, 0, 0);
   }

   struct Quat
   {
      float x{ 0 }, y{ 0 }, z{ 0 }, w{ 1 };
   };

   inline Vec3 Rotate(const Quat& q, const Vec3& v)
   {
      Vec3 u(q.x, q.y, q.z);
      Vec3 t = Cross(u, v) * 2.0f;
      return v + t * q.w + Cross(u, t);
   }

   struct Mat4
   {
      float m[16];
      static Mat4 Identity()
      {
         Mat4 r;
         for (int i = 0; i < 16; ++i)
            r.m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
         return r;
      }
   };

   inline Mat4 operator*(const Mat4& a, const Mat4& b)
   {
      Mat4 r;
      for (int col = 0; col < 4; ++col)
         for (int row = 0; row < 4; ++row)
         {
            float sum = 0;
            for (int k = 0; k < 4; ++k)
               sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
         }
      return r;
   }

   //the inverse of the rigid transform (position, rotation): this is the view matrix for an eye's pose
   inline Mat4 InverseRigid(const Vec3& pos, const Quat& q)
   {
      //rotation matrix of q, transposed
      float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
      float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
      float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
      float r00 = 1 - 2 * (yy + zz), r01 = 2 * (xy - wz), r02 = 2 * (xz + wy);
      float r10 = 2 * (xy + wz), r11 = 1 - 2 * (xx + zz), r12 = 2 * (yz - wx);
      float r20 = 2 * (xz - wy), r21 = 2 * (yz + wx), r22 = 1 - 2 * (xx + yy);
      Mat4 r = Mat4::Identity();
      //transposed: column c holds row c of the original
      r.m[0] = r00;
      r.m[1] = r01;
      r.m[2] = r02;
      r.m[4] = r10;
      r.m[5] = r11;
      r.m[6] = r12;
      r.m[8] = r20;
      r.m[9] = r21;
      r.m[10] = r22;
      //translation = -R^T * pos
      r.m[12] = -(r.m[0] * pos.x + r.m[4] * pos.y + r.m[8] * pos.z);
      r.m[13] = -(r.m[1] * pos.x + r.m[5] * pos.y + r.m[9] * pos.z);
      r.m[14] = -(r.m[2] * pos.x + r.m[6] * pos.y + r.m[10] * pos.z);
      return r;
   }

   //OpenGL projection from OpenXR's asymmetric field of view (angles in radians, left and down are negative)
   inline Mat4 Projection(float angleLeft, float angleRight, float angleUp, float angleDown, float nearZ, float farZ)
   {
      float l = std::tan(angleLeft), r = std::tan(angleRight), u = std::tan(angleUp), d = std::tan(angleDown);
      float w = r - l, h = u - d;
      Mat4 m;
      for (float& v : m.m)
         v = 0;
      m.m[0] = 2.0f / w;
      m.m[5] = 2.0f / h;
      m.m[8] = (r + l) / w;
      m.m[9] = (u + d) / h;
      m.m[10] = -(farZ + nearZ) / (farZ - nearZ);
      m.m[11] = -1.0f;
      m.m[14] = -2.0f * farZ * nearZ / (farZ - nearZ);
      return m;
   }
}
