// Draws the shell's own panels (UiTypes.h): each one is drawn with bespoke's nanovg and its font into a texture, and
// shown as a flat quad in the world. A texture is only redrawn when what the panel shows changes.
#pragma once

#include <GLES3/gl3.h>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "UiTypes.h"

namespace xr
{
   class UiRenderer
   {
   public:
      bool Init();
      void Shutdown(); //GL context current

      //redraws the textures that are out of date, frees those of panels that are gone. before the eyes are drawn
      //(binds framebuffers, uses nanovg)
      void Update(const std::vector<UiPanelModel>& panels);
      //the quads, in the order of the list (back to front). the caller has set the blend function
      void Draw(const Mat4& viewProjection, const std::vector<UiPanelModel>& panels);

   private:
      struct Target
      {
         GLuint mFramebuffer{ 0 };
         GLuint mTexture{ 0 };
         GLuint mDepthStencil{ 0 };
         int mWidth{ 0 };
         int mHeight{ 0 };
         uint64_t mSignature{ 0 };
         bool mSeen{ false };
         bool mDrawn{ false };
      };

      bool CreateTarget(Target& target, int width, int height);
      void DestroyTarget(Target& target);
      void DrawPanel(const UiPanelModel& panel);

      std::unordered_map<int, Target> mTargets;
      GLuint mProgram{ 0 };
      GLuint mVbo{ 0 };
      GLint mViewProjectionLocation{ -1 };
      GLint mTextureLocation{ -1 };
   };
}
