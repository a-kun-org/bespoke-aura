#include "PanelRenderer.h"

#include <algorithm>
#include <cmath>

#include "GlUtil.h"
#include "Log.h"

#include "ModularSynth.h"
#include "SynthGlobals.h"
#include "nanovg/nanovg.h"

namespace xr
{
   namespace
   {
      const char* kVertexShader = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aAttr;
uniform mat4 uViewProjection;
out vec2 vUv;
void main()
{
   vUv = aAttr;
   gl_Position = uViewProjection * vec4(aPos, 1.0);
}
)";
      //the texture is premultiplied (nanovg's output), and blended "over" with (ONE, ONE_MINUS_SRC_ALPHA)
      const char* kFragmentShader = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTexture;
out vec4 oColor;
void main()
{
   oColor = texture(uTexture, vUv);
}
)";

      const int kMaxTextureSize = 4096; //texels, either side
      const float kSegmentAngle = 4.0f * kPi / 180.0f; //about how much of the circle one strip segment covers
      const int kMaxSegments = 32;
      const float kModalInset = 0.02f; //m: modals and popups float this much in front of the wall
   }

   bool PanelRenderer::Init()
   {
      mProgram = LinkProgram(kVertexShader, kFragmentShader);
      if (mProgram == 0)
         return false;
      mViewProjectionLocation = glGetUniformLocation(mProgram, "uViewProjection");
      mTextureLocation = glGetUniformLocation(mProgram, "uTexture");
      glGenBuffers(1, &mVbo);
      return true;
   }

   void PanelRenderer::Shutdown()
   {
      for (auto& entry : mPanels)
         DestroyTargets(entry.second);
      mPanels.clear();
      mOrder.clear();
      if (mVbo != 0)
         glDeleteBuffers(1, &mVbo);
      if (mProgram != 0)
         glDeleteProgram(mProgram);
      mVbo = 0;
      mProgram = 0;
   }

   bool PanelRenderer::CreateTargets(Panel& panel, int width, int height)
   {
      DestroyTargets(panel);

      glGenTextures(1, &panel.mTexture);
      glBindTexture(GL_TEXTURE_2D, panel.mTexture);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

      //nanovg strokes with the stencil buffer (NVG_STENCIL_STROKES), so the target needs one
      glGenRenderbuffers(1, &panel.mDepthStencil);
      glBindRenderbuffer(GL_RENDERBUFFER, panel.mDepthStencil);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);

      glGenFramebuffers(1, &panel.mFramebuffer);
      glBindFramebuffer(GL_FRAMEBUFFER, panel.mFramebuffer);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, panel.mTexture, 0);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, panel.mDepthStencil);
      GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
      glBindTexture(GL_TEXTURE_2D, 0);
      if (status != GL_FRAMEBUFFER_COMPLETE)
      {
         XR_LOGE("panel framebuffer %dx%d incomplete: 0x%x", width, height, status);
         DestroyTargets(panel);
         return false;
      }
      panel.mWidth = width;
      panel.mHeight = height;
      return true;
   }

   void PanelRenderer::DestroyTargets(Panel& panel)
   {
      if (panel.mFramebuffer != 0)
         glDeleteFramebuffers(1, &panel.mFramebuffer);
      if (panel.mDepthStencil != 0)
         glDeleteRenderbuffers(1, &panel.mDepthStencil);
      if (panel.mTexture != 0)
         glDeleteTextures(1, &panel.mTexture);
      panel.mFramebuffer = panel.mDepthStencil = panel.mTexture = 0;
      panel.mWidth = panel.mHeight = 0;
   }

   bool PanelRenderer::Update(float pixelScale, Stats& stats)
   {
      if (gNanoVG == nullptr || !TheSynth->XRBeginFrame())
         return false;

      TheSynth->GetXRModules(mModuleInfos);
      stats.mModules = (int)mModuleInfos.size();

      for (auto& entry : mPanels)
         entry.second.mSeen = false;
      mOrder.clear();

      //what nanovg and the panels leave behind in the GL state is set again below, whenever it matters
      glDisable(GL_SCISSOR_TEST);
      glDisable(GL_DEPTH_TEST);
      glDisable(GL_CULL_FACE);
      glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      glStencilMask(0xff);

      for (const BespokeXR::ModuleInfo& info : mModuleInfos)
      {
         Panel& panel = mPanels[info.mModule];
         panel.mSeen = true;
         panel.mIsModal = info.mIsModal;
         mOrder.push_back(info.mModule);
         panel.mX = info.mRect.x;
         panel.mY = info.mRect.y;
         panel.mW = info.mRect.width;
         panel.mH = info.mRect.height;

         //a very large module gets a lower resolution rather than a texture the GPU may not have
         float scale = std::min(pixelScale, kMaxTextureSize / std::max(panel.mW, panel.mH));
         int width = std::max(1, (int)std::ceil(panel.mW * scale));
         int height = std::max(1, (int)std::ceil(panel.mH * scale));
         if (panel.mFramebuffer == 0 || width != panel.mWidth || height != panel.mHeight)
         {
            if (!CreateTargets(panel, width, height))
            {
               panel.mSeen = false; //dropped below
               mOrder.pop_back();
               continue;
            }
         }
         panel.mScale = scale;

         glBindFramebuffer(GL_FRAMEBUFFER, panel.mFramebuffer);
         glViewport(0, 0, panel.mWidth, panel.mHeight);
         glClearColor(0, 0, 0, 0);
         glClearStencil(0);
         glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

         //the window is the texture, in canvas pixels: the module's drawing code never sees the scale
         nvgBeginFrame(gNanoVG, panel.mWidth / scale, panel.mHeight / scale, scale);
         TheSynth->DrawModuleIsolated(info.mModule, scale);
         nvgEndFrame(gNanoVG);
      }
      glBindFramebuffer(GL_FRAMEBUFFER, 0);

      //after the modules were drawn: drawing updates where the cable sources are, and the cable ends follow them
      TheSynth->GetXRCables(mCableInfos);
      stats.mCables = (int)mCableInfos.size();

      TheSynth->XREndFrame(); //PostRender, and the lock

      for (auto it = mPanels.begin(); it != mPanels.end();)
      {
         if (!it->second.mSeen)
         {
            DestroyTargets(it->second);
            it = mPanels.erase(it);
         }
         else
            ++it;
      }
      return true;
   }

   bool PanelRenderer::GetBounds(float& x, float& y, float& width, float& height) const
   {
      if (mOrder.empty())
         return false;
      float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
      for (IDrawableModule* module : mOrder)
      {
         const Panel& panel = mPanels.at(module);
         minX = std::min(minX, panel.mX);
         minY = std::min(minY, panel.mY);
         maxX = std::max(maxX, panel.mX + panel.mW);
         maxY = std::max(maxY, panel.mY + panel.mH);
      }
      x = minX;
      y = minY;
      width = maxX - minX;
      height = maxY - minY;
      return true;
   }

   void PanelRenderer::BuildMesh(const Wall& wall)
   {
      mVertices.clear();
      for (IDrawableModule* module : mOrder)
      {
         Panel& panel = mPanels.at(module);
         float angle = panel.mW * wall.mMetersPerPixel / wall.mRadius;
         int segments = std::clamp((int)std::ceil(angle / kSegmentAngle), 1, kMaxSegments);

         //the part of the texture that holds the panel. nanovg's top is the top row of the framebuffer, which is the
         //highest v
         float uMax = panel.mW * panel.mScale / panel.mWidth;
         float vBottom = 1.0f - panel.mH * panel.mScale / panel.mHeight;

         panel.mFirstVertex = (int)(mVertices.size() / 5);
         for (int i = 0; i <= segments; ++i)
         {
            float f = (float)i / segments;
            float canvasX = panel.mX + panel.mW * f;
            float inset = panel.mIsModal ? kModalInset : 0.0f;
            Vec3 top = wall.CanvasToWorld(canvasX, panel.mY, inset);
            Vec3 bottom = wall.CanvasToWorld(canvasX, panel.mY + panel.mH, inset);
            const float top5[5] = { top.x, top.y, top.z, f * uMax, 1.0f };
            const float bottom5[5] = { bottom.x, bottom.y, bottom.z, f * uMax, vBottom };
            mVertices.insert(mVertices.end(), top5, top5 + 5);
            mVertices.insert(mVertices.end(), bottom5, bottom5 + 5);
         }
         panel.mVertexCount = (segments + 1) * 2;
      }
   }

   void PanelRenderer::Draw(const Mat4& viewProjection)
   {
      if (mVertices.empty() || mProgram == 0)
         return;

      glUseProgram(mProgram);
      glUniformMatrix4fv(mViewProjectionLocation, 1, GL_FALSE, viewProjection.m);
      glUniform1i(mTextureLocation, 0);
      glActiveTexture(GL_TEXTURE0);

      glBindBuffer(GL_ARRAY_BUFFER, mVbo);
      glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mVertices.size() * sizeof(float)), mVertices.data(), GL_STREAM_DRAW);
      glEnableVertexAttribArray(0);
      glEnableVertexAttribArray(1);
      glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (const void*)0);
      glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (const void*)(3 * sizeof(float)));

      //back to front: the engine's list starts with the front-most module
      for (auto it = mOrder.rbegin(); it != mOrder.rend(); ++it)
      {
         const Panel& panel = mPanels.at(*it);
         if (panel.mTexture == 0 || panel.mVertexCount == 0)
            continue;
         glBindTexture(GL_TEXTURE_2D, panel.mTexture);
         glDrawArrays(GL_TRIANGLE_STRIP, panel.mFirstVertex, panel.mVertexCount);
      }

      glDisableVertexAttribArray(0);
      glDisableVertexAttribArray(1);
      glBindBuffer(GL_ARRAY_BUFFER, 0);
      glBindTexture(GL_TEXTURE_2D, 0);
   }
}
