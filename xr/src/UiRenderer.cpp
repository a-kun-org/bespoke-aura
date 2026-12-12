#include "UiRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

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

      NVGcolor Rgba(int r, int g, int b, int a) { return nvgRGBA((unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a); }

      //text centred (or left aligned) at (x, y), made smaller (and in two lines, where there's a space) to fit into maxWidth
      void DrawFitText(const std::string& text, float x, float y, float maxWidth, float sizePx, float minSizePx, NVGcolor color, bool left, bool allowTwoLines)
      {
         if (text.empty())
            return;
         nvgFillColor(gNanoVG, color);
         nvgTextAlign(gNanoVG, (left ? NVG_ALIGN_LEFT : NVG_ALIGN_CENTER) | NVG_ALIGN_MIDDLE);

         float width = gFontBold.GetStringWidth(text, sizePx);
         if (width <= maxWidth)
         {
            gFontBold.DrawString(text, sizePx, x, y);
            return;
         }

         if (allowTwoLines)
         {
            //break at the space nearest to the middle
            size_t best = std::string::npos;
            for (size_t i = 0; i < text.size(); ++i)
            {
               if (text[i] == ' ' && (best == std::string::npos || std::abs((int)i - (int)text.size() / 2) < std::abs((int)best - (int)text.size() / 2)))
                  best = i;
            }
            if (best != std::string::npos)
            {
               std::string a = text.substr(0, best), b = text.substr(best + 1);
               float size = sizePx;
               float widest = std::max(gFontBold.GetStringWidth(a, size), gFontBold.GetStringWidth(b, size));
               if (widest > maxWidth)
                  size = std::max(minSizePx, size * maxWidth / widest);
               gFontBold.DrawString(a, size, x, y - size * 0.55f);
               gFontBold.DrawString(b, size, x, y + size * 0.55f);
               return;
            }
         }

         float size = std::max(minSizePx, sizePx * maxWidth / width);
         std::string shown = text;
         while (shown.size() > 2 && gFontBold.GetStringWidth(shown, size) > maxWidth)
            shown = shown.substr(0, shown.size() - 1);
         if (shown.size() < text.size() && shown.size() > 2)
            shown = shown.substr(0, shown.size() - 1) + "..";
         gFontBold.DrawString(shown, size, x, y);
      }
   }

   bool UiRenderer::Init()
   {
      mProgram = LinkProgram(kVertexShader, kFragmentShader);
      if (mProgram == 0)
         return false;
      mViewProjectionLocation = glGetUniformLocation(mProgram, "uViewProjection");
      mTextureLocation = glGetUniformLocation(mProgram, "uTexture");
      glGenBuffers(1, &mVbo);
      return true;
   }

   void UiRenderer::Shutdown()
   {
      for (auto& entry : mTargets)
         DestroyTarget(entry.second);
      mTargets.clear();
      if (mVbo != 0)
         glDeleteBuffers(1, &mVbo);
      if (mProgram != 0)
         glDeleteProgram(mProgram);
      mVbo = 0;
      mProgram = 0;
   }

   bool UiRenderer::CreateTarget(Target& target, int width, int height)
   {
      DestroyTarget(target);

      glGenTextures(1, &target.mTexture);
      glBindTexture(GL_TEXTURE_2D, target.mTexture);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

      //nanovg strokes with the stencil buffer, so the target needs one
      glGenRenderbuffers(1, &target.mDepthStencil);
      glBindRenderbuffer(GL_RENDERBUFFER, target.mDepthStencil);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);

      glGenFramebuffers(1, &target.mFramebuffer);
      glBindFramebuffer(GL_FRAMEBUFFER, target.mFramebuffer);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.mTexture, 0);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, target.mDepthStencil);
      GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
      glBindTexture(GL_TEXTURE_2D, 0);
      if (status != GL_FRAMEBUFFER_COMPLETE)
      {
         XR_LOGE("ui panel framebuffer %dx%d incomplete: 0x%x", width, height, status);
         DestroyTarget(target);
         return false;
      }
      target.mWidth = width;
      target.mHeight = height;
      target.mDrawn = false;
      return true;
   }

   void UiRenderer::DestroyTarget(Target& target)
   {
      if (target.mFramebuffer != 0)
         glDeleteFramebuffers(1, &target.mFramebuffer);
      if (target.mDepthStencil != 0)
         glDeleteRenderbuffers(1, &target.mDepthStencil);
      if (target.mTexture != 0)
         glDeleteTextures(1, &target.mTexture);
      target.mFramebuffer = target.mDepthStencil = target.mTexture = 0;
      target.mWidth = target.mHeight = 0;
      target.mDrawn = false;
   }

   void UiRenderer::Update(const std::vector<UiPanelModel>& panels)
   {
      for (auto& entry : mTargets)
         entry.second.mSeen = false;

      if (gNanoVG != nullptr)
      {
         glDisable(GL_SCISSOR_TEST);
         glDisable(GL_DEPTH_TEST);
         glDisable(GL_CULL_FACE);
         glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
         glStencilMask(0xff);

         for (const UiPanelModel& panel : panels)
         {
            Target& target = mTargets[panel.mId];
            target.mSeen = true;
            int width = panel.WidthPx(), height = panel.HeightPx();
            if (target.mFramebuffer == 0 || target.mWidth != width || target.mHeight != height)
            {
               if (!CreateTarget(target, width, height))
                  continue;
            }
            uint64_t signature = panel.Signature();
            if (target.mDrawn && target.mSignature == signature)
               continue;
            target.mSignature = signature;
            target.mDrawn = true;

            glBindFramebuffer(GL_FRAMEBUFFER, target.mFramebuffer);
            glViewport(0, 0, width, height);
            glClearColor(0, 0, 0, 0);
            glClearStencil(0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            nvgBeginFrame(gNanoVG, (float)width, (float)height, 1.0f);
            nvgLineCap(gNanoVG, NVG_ROUND);
            nvgLineJoin(gNanoVG, NVG_ROUND);
            DrawPanel(panel);
            nvgEndFrame(gNanoVG);
         }
         glBindFramebuffer(GL_FRAMEBUFFER, 0);
      }

      for (auto it = mTargets.begin(); it != mTargets.end();)
      {
         if (!it->second.mSeen)
         {
            DestroyTarget(it->second);
            it = mTargets.erase(it);
         }
         else
            ++it;
      }
   }

   void UiRenderer::DrawPanel(const UiPanelModel& panel)
   {
      NVGcontext* vg = gNanoVG;
      float w = (float)panel.WidthPx(), h = (float)panel.HeightPx();
      float corner = panel.MmToPx(4.0f);
      float line = std::max(1.5f, panel.MmToPx(1.0f));

      //the panel: dark and a bit see-through (on an additive display black is invisible, so a faint blue lifts the panel off the room)
      nvgBeginPath(vg);
      if (panel.mCircular)
      {
         //the ring of the radial menu sits on a faint disc
         float outer = 0;
         for (const UiButton& b : panel.mButtons)
            outer = std::max(outer, b.mOuterRadius);
         nvgCircle(vg, w * 0.5f, h * 0.5f, std::max(outer + panel.MmToPx(3.0f), 1.0f));
         nvgFillColor(vg, Rgba(8, 12, 24, 150));
         nvgFill(vg);
      }
      else
      {
         nvgRoundedRect(vg, line * 0.5f, line * 0.5f, w - line, h - line, corner);
         nvgFillColor(vg, Rgba(10, 14, 26, 225));
         nvgFill(vg);
         nvgStrokeColor(vg, Rgba(110, 150, 215, 235));
         nvgStrokeWidth(vg, line);
         nvgStroke(vg);
      }

      for (const UiButton& button : panel.mButtons)
      {
         bool hover = button.mId == panel.mHoverButton && button.mEnabled;
         bool pressed = button.mId == panel.mPressedButton && button.mEnabled;
         NVGcolor fill = Rgba(32, 46, 78, 238);
         if (button.mOn)
            fill = hover ? Rgba(35, 150, 105, 245) : Rgba(20, 108, 76, 240);
         else if (button.mWarn)
            fill = hover ? Rgba(205, 135, 30, 245) : Rgba(150, 95, 15, 240);
         else if (hover)
            fill = Rgba(60, 112, 190, 245);
         if (pressed)
            fill = Rgba(235, 240, 255, 255);
         if (!button.mEnabled)
            fill = Rgba(22, 26, 38, 150);
         NVGcolor textColor = pressed ? Rgba(15, 20, 40, 255) : (button.mEnabled ? Rgba(255, 255, 255, 255) : Rgba(150, 160, 180, 190));
         NVGcolor border = hover || pressed ? Rgba(235, 245, 255, 255) : Rgba(135, 170, 225, 210);
         float textPx = panel.MmToPx(button.mTextMm);

         if (button.mShape == UiButton::Shape::Rect)
         {
            nvgBeginPath(vg);
            nvgRoundedRect(vg, button.mX, button.mY, button.mW, button.mH, corner * 0.75f);
            nvgFillColor(vg, fill);
            nvgFill(vg);
            nvgStrokeColor(vg, border);
            nvgStrokeWidth(vg, hover || pressed ? line : line * 0.7f);
            nvgStroke(vg);

            float cx = button.mX + button.mW * 0.5f, cy = button.mY + button.mH * 0.5f;
            float pad = panel.MmToPx(2.5f);
            if (button.mSubLabel.empty())
               DrawFitText(button.mLabel, cx, cy, button.mW - pad * 2, textPx, panel.MmToPx(8.4f), textColor, false, false);
            else
            {
               DrawFitText(button.mLabel, cx, cy - textPx * 0.3f, button.mW - pad * 2, textPx, panel.MmToPx(8.4f), textColor, false, false);
               DrawFitText(button.mSubLabel, cx, cy + textPx * 0.7f, button.mW - pad * 2, textPx * 0.7f, panel.MmToPx(8.4f), textColor, false, false);
            }
         }
         else
         {
            float cx = w * 0.5f, cy = h * 0.5f;
            float step = SectorStepRad(button.mSectorCount);
            float gap = 0.025f;
            float a0 = -kPi * 0.5f + SectorCenterRad(button.mSectorIndex, button.mSectorCount) - step * 0.5f + gap;
            float a1 = a0 + step - gap * 2;
            nvgBeginPath(vg);
            nvgArc(vg, cx, cy, button.mOuterRadius, a0, a1, NVG_CW);
            nvgArc(vg, cx, cy, button.mInnerRadius, a1, a0, NVG_CCW);
            nvgClosePath(vg);
            nvgFillColor(vg, fill);
            nvgFill(vg);
            nvgStrokeColor(vg, border);
            nvgStrokeWidth(vg, hover || pressed ? line : line * 0.7f);
            nvgStroke(vg);

            float mid = -kPi * 0.5f + SectorCenterRad(button.mSectorIndex, button.mSectorCount);
            float r = (button.mInnerRadius + button.mOuterRadius) * 0.5f;
            float arcWidth = 2 * r * std::sin(std::min(step * 0.5f, kPi * 0.5f)) * 0.85f;
            float radialWidth = (button.mOuterRadius - button.mInnerRadius) * 0.95f;
            DrawFitText(button.mLabel, cx + std::cos(mid) * r, cy + std::sin(mid) * r, std::max(arcWidth, radialWidth * 0.6f), textPx, panel.MmToPx(10.0f), textColor, false, true);
         }
      }

      for (const UiText& text : panel.mTexts)
      {
         float pad = panel.MmToPx(1.5f);
         float x = text.mLeft ? text.mX + pad : text.mX + text.mW * 0.5f;
         DrawFitText(text.mText, x, text.mY + text.mH * 0.5f, text.mW - pad * 2, panel.MmToPx(text.mTextMm), panel.MmToPx(8.4f),
                     nvgRGBAf(text.mR, text.mG, text.mB, text.mA), text.mLeft, false);
      }

      if (!panel.mTitle.empty())
         DrawFitText(panel.mTitle, w * 0.5f, panel.MmToPx(9.0f), w - panel.MmToPx(10.0f), panel.MmToPx(14.0f), panel.MmToPx(9.0f), Rgba(190, 215, 255, 255), false, false);

      if (panel.mProgress >= 0)
      {
         float barH = std::max(2.0f, panel.MmToPx(1.5f));
         nvgBeginPath(vg);
         nvgRect(vg, line * 2, h - line * 2 - barH, (w - line * 4) * std::min(1.0f, panel.mProgress), barH);
         nvgFillColor(vg, Rgba(255, 205, 80, 255));
         nvgFill(vg);
      }

      //what modules expect: nvgBeginFrame resets it, but the next user of this context may not start a frame first
      nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
   }

   void UiRenderer::Draw(const Mat4& viewProjection, const std::vector<UiPanelModel>& panels)
   {
      if (panels.empty() || mProgram == 0)
         return;

      glUseProgram(mProgram);
      glUniformMatrix4fv(mViewProjectionLocation, 1, GL_FALSE, viewProjection.m);
      glUniform1i(mTextureLocation, 0);
      glActiveTexture(GL_TEXTURE0);
      glBindBuffer(GL_ARRAY_BUFFER, mVbo);
      glEnableVertexAttribArray(0);
      glEnableVertexAttribArray(1);
      glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (const void*)0);
      glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (const void*)(3 * sizeof(float)));

      for (const UiPanelModel& panel : panels)
      {
         auto found = mTargets.find(panel.mId);
         if (found == mTargets.end() || found->second.mTexture == 0 || !found->second.mDrawn)
            continue;

         Vec3 right = panel.mRight * (panel.mWidth * 0.5f);
         Vec3 up = panel.mUp * (panel.mHeight * 0.5f);
         Vec3 tl = panel.mCenter - right + up, bl = panel.mCenter - right - up;
         Vec3 tr = panel.mCenter + right + up, br = panel.mCenter + right - up;
         //nanovg's top row is the highest v
         const float vertices[20] = {
            tl.x, tl.y, tl.z, 0.0f, 1.0f,
            bl.x, bl.y, bl.z, 0.0f, 0.0f,
            tr.x, tr.y, tr.z, 1.0f, 1.0f,
            br.x, br.y, br.z, 1.0f, 0.0f
         };
         glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STREAM_DRAW);
         glBindTexture(GL_TEXTURE_2D, found->second.mTexture);
         glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
      }

      glDisableVertexAttribArray(0);
      glDisableVertexAttribArray(1);
      glBindBuffer(GL_ARRAY_BUFFER, 0);
      glBindTexture(GL_TEXTURE_2D, 0);
   }
}
