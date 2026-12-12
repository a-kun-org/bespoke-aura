// Module panels: each top-level module is drawn by bespoke itself (nanovg) into its own framebuffer texture, and the
// textures are shown on curved strips of the wall (Wall.h).
#pragma once

#include <GLES3/gl3.h>
#include <unordered_map>
#include <vector>

#include "Wall.h"
#include "XrMath.h"
#include "XRSeams.h"

class IDrawableModule;

namespace xr
{
   class PanelRenderer
   {
   public:
      struct Stats
      {
         int mModules{ 0 };
         int mCables{ 0 };
      };

      bool Init();
      void Shutdown(); //GL context current

      //asks the engine for the visible modules and redraws every panel (creating, resizing and freeing the
      //framebuffers as modules come, change size and go). false if the engine isn't ready to be drawn this frame, in
      //which case the panels stay as they were
      bool Update(float pixelScale, Stats& stats);

      bool HasModules() const { return !mOrder.empty(); }
      //the engine's cables, from the same frame as the panels (canvas coordinates)
      const std::vector<BespokeXR::CableInfo>& GetCables() const { return mCableInfos; }
      //the canvas rectangle around all panels. false if there are none
      bool GetBounds(float& x, float& y, float& width, float& height) const;

      //the strips on the wall for the current rectangles
      void BuildMesh(const Wall& wall);
      void Draw(const Mat4& viewProjection);

   private:
      struct Panel
      {
         GLuint mFramebuffer{ 0 };
         GLuint mTexture{ 0 };
         GLuint mDepthStencil{ 0 };
         int mWidth{ 0 }; //texels
         int mHeight{ 0 };
         float mScale{ 1 }; //texels per canvas pixel
         float mX{ 0 }, mY{ 0 }, mW{ 0 }, mH{ 0 }; //canvas rect
         bool mSeen{ false };
         bool mIsModal{ false }; //floats in front of the others
         int mFirstVertex{ 0 };
         int mVertexCount{ 0 };
      };

      bool CreateTargets(Panel& panel, int width, int height);
      void DestroyTargets(Panel& panel);

      std::unordered_map<IDrawableModule*, Panel> mPanels;
      std::vector<IDrawableModule*> mOrder; //front-most first, like the engine's list
      std::vector<BespokeXR::ModuleInfo> mModuleInfos;
      std::vector<BespokeXR::CableInfo> mCableInfos;
      std::vector<float> mVertices; //x y z u v
      GLuint mProgram{ 0 };
      GLuint mVbo{ 0 };
      GLint mViewProjectionLocation{ -1 };
      GLint mTextureLocation{ -1 };
   };
}
