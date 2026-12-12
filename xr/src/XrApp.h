// OpenXR: loader, instance, session (EGL / GLES 3), spaces, swapchains, hand actions and the frame loop.
// Knows nothing about bespoke: what to draw comes in through callbacks. All calls from the render thread.
#pragma once

#include <GLES3/gl3.h>
#include <functional>
#include <vector>

#include "Egl.h"
#include "XrMath.h"

//the OpenXR types are only needed by the .cpp
struct XrAppImpl;

namespace xr
{
   struct HandState
   {
      bool mActive{ false }; //the aim pose is tracked
      Vec3 mPos; //aim pose in the base reference space
      Quat mRot;
      float mPinch{ 0 }; //0 open .. 1 fully pinched
      bool mPinchReady{ false };
      //XR_EXT_hand_tracking, if the runtime has it: the joints, in the base reference space. the joint's +Y points out of the
      //back of the hand (the palm faces -Y), -Z along the fingers
      bool mJointsValid{ false };
      Vec3 mPalmPos;
      Quat mPalmRot;
      Vec3 mWristPos;
   };

   struct FrameInfo
   {
      long long mDisplayTime{ 0 };
      bool mHeadValid{ false };
      Vec3 mHeadPos;
      Quat mHeadRot;
      HandState mHands[2]; //left, right
   };

   struct EyeView
   {
      Mat4 mView;
      Mat4 mProjection;
      Vec3 mPos;
      int mWidth{ 0 };
      int mHeight{ 0 };
   };

   class XrApp
   {
   public:
      XrApp();
      ~XrApp();

      //loader, instance, system, view configuration, blend mode. no GL needed yet
      bool CreateInstance();
      //session with the given GLES context (current on this thread), reference space, swapchains, actions
      bool CreateSession(EglContext& egl);
      void Destroy();

      //drains the event queue: session state changes, begins and ends the session, instance loss
      void PumpEvents();
      bool IsSessionRunning() const;
      bool IsExitRequested() const;
      bool IsAdditive() const;
      bool IsLocalFloor() const;

      //one frame: wait, begin, locate (head, hands, eyes), prepare(), renderEye() for each eye into the swapchain's
      //framebuffer, end. prepare() runs once before the eyes, only when the frame is rendered. false if it failed badly
      using PrepareFn = std::function<void(const FrameInfo&)>;
      using RenderEyeFn = std::function<void(int eye, const EyeView&, GLuint framebuffer)>;
      bool RunFrame(const PrepareFn& prepare, const RenderEyeFn& renderEye);

   private:
      XrAppImpl* mImpl;
   };
}
