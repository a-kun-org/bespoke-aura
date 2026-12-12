// The EGL context the XR shell renders with (GLES 3, no window: a 1x1 pbuffer keeps it current-able everywhere)
#pragma once

#include <EGL/egl.h>

namespace xr
{
   class EglContext
   {
   public:
      ~EglContext() { Destroy(); }
      bool Create();
      bool MakeCurrent();
      void Destroy();

      EGLDisplay GetDisplay() const { return mDisplay; }
      EGLConfig GetConfig() const { return mConfig; }
      EGLContext GetContext() const { return mContext; }

   private:
      EGLDisplay mDisplay{ EGL_NO_DISPLAY };
      EGLConfig mConfig{ nullptr };
      EGLContext mContext{ EGL_NO_CONTEXT };
      EGLSurface mSurface{ EGL_NO_SURFACE };
   };
}
