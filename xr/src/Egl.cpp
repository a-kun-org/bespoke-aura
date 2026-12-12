#include "Egl.h"
#include "Log.h"

#include <GLES3/gl3.h>

namespace xr
{
   bool EglContext::Create()
   {
      mDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
      if (mDisplay == EGL_NO_DISPLAY)
      {
         XR_LOGE("eglGetDisplay failed");
         return false;
      }
      EGLint major = 0, minor = 0;
      if (!eglInitialize(mDisplay, &major, &minor))
      {
         XR_LOGE("eglInitialize failed: 0x%x", eglGetError());
         return false;
      }

      const EGLint configAttribs[] = {
         EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
         EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
         EGL_RED_SIZE, 8,
         EGL_GREEN_SIZE, 8,
         EGL_BLUE_SIZE, 8,
         EGL_ALPHA_SIZE, 8,
         EGL_DEPTH_SIZE, 0,
         EGL_STENCIL_SIZE, 0,
         EGL_NONE
      };
      EGLint numConfigs = 0;
      if (!eglChooseConfig(mDisplay, configAttribs, &mConfig, 1, &numConfigs) || numConfigs < 1)
      {
         XR_LOGE("no EGL config for GLES3 + pbuffer: 0x%x", eglGetError());
         return false;
      }

      const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
      mContext = eglCreateContext(mDisplay, mConfig, EGL_NO_CONTEXT, contextAttribs);
      if (mContext == EGL_NO_CONTEXT)
      {
         XR_LOGE("eglCreateContext failed: 0x%x", eglGetError());
         return false;
      }

      const EGLint pbufferAttribs[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
      mSurface = eglCreatePbufferSurface(mDisplay, mConfig, pbufferAttribs);
      if (mSurface == EGL_NO_SURFACE)
      {
         XR_LOGE("eglCreatePbufferSurface failed: 0x%x", eglGetError());
         return false;
      }

      XR_LOGI("EGL %d.%d, GLES context created", major, minor);
      return true;
   }

   bool EglContext::MakeCurrent()
   {
      if (!eglMakeCurrent(mDisplay, mSurface, mSurface, mContext))
      {
         XR_LOGE("eglMakeCurrent failed: 0x%x", eglGetError());
         return false;
      }
      return true;
   }

   void EglContext::Destroy()
   {
      if (mDisplay == EGL_NO_DISPLAY)
         return;
      eglMakeCurrent(mDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      if (mSurface != EGL_NO_SURFACE)
         eglDestroySurface(mDisplay, mSurface);
      if (mContext != EGL_NO_CONTEXT)
         eglDestroyContext(mDisplay, mContext);
      mSurface = EGL_NO_SURFACE;
      mContext = EGL_NO_CONTEXT;
      mDisplay = EGL_NO_DISPLAY; //the display connection is shared with the rest of the process (JUCE), so it isn't terminated
   }
}
