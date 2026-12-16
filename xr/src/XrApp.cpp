#define XR_USE_PLATFORM_ANDROID 1
#define XR_USE_GRAPHICS_API_OPENGL_ES 1

#include <jni.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <vector>

#include "JniGlue.h"
#include "Log.h"
#include "XrApp.h"

namespace
{
   const char* ResultName(XrResult r)
   {
      switch (r)
      {
         case XR_SUCCESS: return "XR_SUCCESS";
         case XR_TIMEOUT_EXPIRED: return "XR_TIMEOUT_EXPIRED";
         case XR_SESSION_LOSS_PENDING: return "XR_SESSION_LOSS_PENDING";
         case XR_EVENT_UNAVAILABLE: return "XR_EVENT_UNAVAILABLE";
         case XR_ERROR_VALIDATION_FAILURE: return "XR_ERROR_VALIDATION_FAILURE";
         case XR_ERROR_RUNTIME_FAILURE: return "XR_ERROR_RUNTIME_FAILURE";
         case XR_ERROR_OUT_OF_MEMORY: return "XR_ERROR_OUT_OF_MEMORY";
         case XR_ERROR_API_VERSION_UNSUPPORTED: return "XR_ERROR_API_VERSION_UNSUPPORTED";
         case XR_ERROR_INITIALIZATION_FAILED: return "XR_ERROR_INITIALIZATION_FAILED";
         case XR_ERROR_FUNCTION_UNSUPPORTED: return "XR_ERROR_FUNCTION_UNSUPPORTED";
         case XR_ERROR_FEATURE_UNSUPPORTED: return "XR_ERROR_FEATURE_UNSUPPORTED";
         case XR_ERROR_EXTENSION_NOT_PRESENT: return "XR_ERROR_EXTENSION_NOT_PRESENT";
         case XR_ERROR_LIMIT_REACHED: return "XR_ERROR_LIMIT_REACHED";
         case XR_ERROR_SIZE_INSUFFICIENT: return "XR_ERROR_SIZE_INSUFFICIENT";
         case XR_ERROR_HANDLE_INVALID: return "XR_ERROR_HANDLE_INVALID";
         case XR_ERROR_INSTANCE_LOST: return "XR_ERROR_INSTANCE_LOST";
         case XR_ERROR_SESSION_RUNNING: return "XR_ERROR_SESSION_RUNNING";
         case XR_ERROR_SESSION_NOT_RUNNING: return "XR_ERROR_SESSION_NOT_RUNNING";
         case XR_ERROR_SESSION_LOST: return "XR_ERROR_SESSION_LOST";
         case XR_ERROR_SYSTEM_INVALID: return "XR_ERROR_SYSTEM_INVALID";
         case XR_ERROR_PATH_INVALID: return "XR_ERROR_PATH_INVALID";
         case XR_ERROR_PATH_UNSUPPORTED: return "XR_ERROR_PATH_UNSUPPORTED";
         case XR_ERROR_ACTIONSETS_ALREADY_ATTACHED: return "XR_ERROR_ACTIONSETS_ALREADY_ATTACHED";
         case XR_ERROR_FORM_FACTOR_UNAVAILABLE: return "XR_ERROR_FORM_FACTOR_UNAVAILABLE";
         case XR_ERROR_GRAPHICS_DEVICE_INVALID: return "XR_ERROR_GRAPHICS_DEVICE_INVALID";
         case XR_ERROR_GRAPHICS_REQUIREMENTS_CALL_MISSING: return "XR_ERROR_GRAPHICS_REQUIREMENTS_CALL_MISSING";
         case XR_ERROR_PERMISSION_INSUFFICIENT: return "XR_ERROR_PERMISSION_INSUFFICIENT";
         default: return "(other XrResult)";
      }
   }

   const char* StateName(XrSessionState s)
   {
      switch (s)
      {
         case XR_SESSION_STATE_IDLE: return "IDLE";
         case XR_SESSION_STATE_READY: return "READY";
         case XR_SESSION_STATE_SYNCHRONIZED: return "SYNCHRONIZED";
         case XR_SESSION_STATE_VISIBLE: return "VISIBLE";
         case XR_SESSION_STATE_FOCUSED: return "FOCUSED";
         case XR_SESSION_STATE_STOPPING: return "STOPPING";
         case XR_SESSION_STATE_LOSS_PENDING: return "LOSS_PENDING";
         case XR_SESSION_STATE_EXITING: return "EXITING";
         default: return "UNKNOWN";
      }
   }

   const XrViewConfigurationType kViewConfigType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;

   xr::Vec3 ToVec(const XrVector3f& v) { return { v.x, v.y, v.z }; }
   xr::Quat ToQuat(const XrQuaternionf& q) { return { q.x, q.y, q.z, q.w }; }
}

#define XR_CHECK(call)                                                                        \
   do                                                                                         \
   {                                                                                          \
      XrResult xrCheckResult_ = (call);                                                       \
      if (XR_FAILED(xrCheckResult_))                                                          \
      {                                                                                       \
         XR_LOGE("%s failed: %s (%d)", #call, ResultName(xrCheckResult_), (int)xrCheckResult_); \
         return false;                                                                        \
      }                                                                                       \
   } while (0)

struct XrAppImpl
{
   XrInstance mInstance{ XR_NULL_HANDLE };
   XrSystemId mSystem{ XR_NULL_SYSTEM_ID };
   XrSession mSession{ XR_NULL_HANDLE };
   XrSpace mBaseSpace{ XR_NULL_HANDLE };
   XrSpace mViewSpace{ XR_NULL_HANDLE };
   bool mLocalFloor{ false };
   XrEnvironmentBlendMode mBlendMode{ XR_ENVIRONMENT_BLEND_MODE_OPAQUE };
   XrSessionState mState{ XR_SESSION_STATE_UNKNOWN };
   bool mSessionRunning{ false };
   bool mExitRequested{ false };

   //focus diagnostics. the app should get FOCUSED soon after VISIBLE; if not, something else (the system home, a 2D
   //window) has the focus, and xrSyncActions gives nothing
   using Clock = std::chrono::steady_clock;
   Clock::time_point mVisibleSince{};
   bool mWaitingForFocus{ false };
   bool mWarnedNoFocus{ false };
   Clock::time_point mFocusedSince{};
   Clock::time_point mLastInactiveLog{};

   bool mHasHandInteraction{ false };
   bool mHasHandTracking{ false };

   struct Swapchain
   {
      XrSwapchain mHandle{ XR_NULL_HANDLE };
      int mWidth{ 0 };
      int mHeight{ 0 };
      std::vector<GLuint> mFramebuffers;
   };
   Swapchain mSwapchains[2];
   std::vector<XrViewConfigurationView> mViewConfigs;

   XrActionSet mActionSet{ XR_NULL_HANDLE };
   XrAction mAimPose{ XR_NULL_HANDLE };
   XrAction mPinchValue{ XR_NULL_HANDLE };
   XrAction mPinchReady{ XR_NULL_HANDLE };
   XrPath mHandPaths[2]{ XR_NULL_PATH, XR_NULL_PATH };
   XrSpace mAimSpaces[2]{ XR_NULL_HANDLE, XR_NULL_HANDLE };

   //XR_EXT_hand_tracking: the joints (palm, wrist) for the menu on the back of the hand
   XrHandTrackerEXT mHandTrackers[2]{ XR_NULL_HANDLE, XR_NULL_HANDLE };
   PFN_xrCreateHandTrackerEXT mCreateHandTracker{ nullptr };
   PFN_xrDestroyHandTrackerEXT mDestroyHandTracker{ nullptr };
   PFN_xrLocateHandJointsEXT mLocateHandJoints{ nullptr };

   PFN_xrGetOpenGLESGraphicsRequirementsKHR mGetGraphicsRequirements{ nullptr };

   bool CreateActions();
   bool CreateSwapchains();
   void CreateHandTrackers();
   void UpdateInput(xr::FrameInfo& info);
   void UpdateJoints(xr::FrameInfo& info);
   void LogInteractionProfiles(const char* why);
   void CheckFocus();
};

namespace xr
{
   XrApp::XrApp()
   : mImpl(new XrAppImpl())
   {}

   XrApp::~XrApp()
   {
      Destroy();
      delete mImpl;
   }

   bool XrApp::IsSessionRunning() const { return mImpl->mSessionRunning; }
   bool XrApp::IsExitRequested() const { return mImpl->mExitRequested; }
   bool XrApp::IsAdditive() const { return mImpl->mBlendMode == XR_ENVIRONMENT_BLEND_MODE_ADDITIVE; }
   bool XrApp::IsLocalFloor() const { return mImpl->mLocalFloor; }

   bool XrApp::CreateInstance()
   {
      XrAppImpl& s = *mImpl;

      //the loader has to know the JavaVM and the activity before anything else
      PFN_xrInitializeLoaderKHR initializeLoader = nullptr;
      XR_CHECK(xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", (PFN_xrVoidFunction*)&initializeLoader));
      XrLoaderInitInfoAndroidKHR loaderInfo{ XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR };
      loaderInfo.applicationVM = jni::GetJavaVM();
      loaderInfo.applicationContext = jni::GetActivity();
      XR_CHECK(initializeLoader((const XrLoaderInitInfoBaseHeaderKHR*)&loaderInfo));

      uint32_t extCount = 0;
      XR_CHECK(xrEnumerateInstanceExtensionProperties(nullptr, 0, &extCount, nullptr));
      std::vector<XrExtensionProperties> exts(extCount, XrExtensionProperties{ XR_TYPE_EXTENSION_PROPERTIES });
      XR_CHECK(xrEnumerateInstanceExtensionProperties(nullptr, extCount, &extCount, exts.data()));
      auto hasExt = [&](const char* name)
      {
         return std::any_of(exts.begin(), exts.end(), [&](const XrExtensionProperties& e)
                            { return strcmp(e.extensionName, name) == 0; });
      };
      std::string extList;
      for (auto& e : exts)
         extList += std::string(e.extensionName) + " ";
      XR_LOGI("runtime extensions (%u): %s", extCount, extList.c_str());

      std::vector<const char*> enabled;
      for (const char* required : { XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME, XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME })
      {
         if (!hasExt(required))
         {
            XR_LOGE("the runtime doesn't have the required extension %s", required);
            return false;
         }
         enabled.push_back(required);
      }
      //hand_interaction depends on hand_tracking, so they go together
      s.mHasHandTracking = hasExt(XR_EXT_HAND_TRACKING_EXTENSION_NAME);
      s.mHasHandInteraction = hasExt(XR_EXT_HAND_INTERACTION_EXTENSION_NAME);
      if (s.mHasHandTracking)
         enabled.push_back(XR_EXT_HAND_TRACKING_EXTENSION_NAME);
      if (s.mHasHandInteraction)
         enabled.push_back(XR_EXT_HAND_INTERACTION_EXTENSION_NAME);
      else
         XR_LOGW("XR_EXT_hand_interaction is not available: there will be no hand rays");

      XrInstanceCreateInfoAndroidKHR androidInfo{ XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR };
      androidInfo.applicationVM = jni::GetJavaVM();
      androidInfo.applicationActivity = jni::GetActivity();

      XrInstanceCreateInfo createInfo{ XR_TYPE_INSTANCE_CREATE_INFO };
      createInfo.next = &androidInfo;
      strncpy(createInfo.applicationInfo.applicationName, "Bespoke AURA", XR_MAX_APPLICATION_NAME_SIZE - 1);
      createInfo.applicationInfo.applicationVersion = 1;
      strncpy(createInfo.applicationInfo.engineName, "bespoke-xr", XR_MAX_ENGINE_NAME_SIZE - 1);
      createInfo.applicationInfo.engineVersion = 1;
      createInfo.applicationInfo.apiVersion = XR_API_VERSION_1_0; //1.0 is what every runtime accepts; no 1.1 features are used
      createInfo.enabledExtensionCount = (uint32_t)enabled.size();
      createInfo.enabledExtensionNames = enabled.data();
      XR_CHECK(xrCreateInstance(&createInfo, &s.mInstance));

      XrInstanceProperties props{ XR_TYPE_INSTANCE_PROPERTIES };
      if (XR_SUCCEEDED(xrGetInstanceProperties(s.mInstance, &props)))
         XR_LOGI("runtime: %s %u.%u.%u", props.runtimeName, XR_VERSION_MAJOR(props.runtimeVersion), XR_VERSION_MINOR(props.runtimeVersion), XR_VERSION_PATCH(props.runtimeVersion));

      XrSystemGetInfo systemInfo{ XR_TYPE_SYSTEM_GET_INFO };
      systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
      XR_CHECK(xrGetSystem(s.mInstance, &systemInfo, &s.mSystem));
      XrSystemProperties sysProps{ XR_TYPE_SYSTEM_PROPERTIES };
      XrSystemHandTrackingPropertiesEXT handProps{ XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT };
      if (s.mHasHandTracking)
         sysProps.next = &handProps;
      if (XR_SUCCEEDED(xrGetSystemProperties(s.mInstance, s.mSystem, &sysProps)))
         XR_LOGI("system: %s, max swapchain %ux%u, hand tracking: %d", sysProps.systemName, sysProps.graphicsProperties.maxSwapchainImageWidth, sysProps.graphicsProperties.maxSwapchainImageHeight, s.mHasHandTracking ? (int)handProps.supportsHandTracking : -1);

      uint32_t viewCount = 0;
      XR_CHECK(xrEnumerateViewConfigurationViews(s.mInstance, s.mSystem, kViewConfigType, 0, &viewCount, nullptr));
      s.mViewConfigs.assign(viewCount, XrViewConfigurationView{ XR_TYPE_VIEW_CONFIGURATION_VIEW });
      XR_CHECK(xrEnumerateViewConfigurationViews(s.mInstance, s.mSystem, kViewConfigType, viewCount, &viewCount, s.mViewConfigs.data()));
      if (viewCount != 2)
      {
         XR_LOGE("expected 2 views, the runtime has %u", viewCount);
         return false;
      }
      for (uint32_t i = 0; i < viewCount; ++i)
         XR_LOGI("view %u: recommended %ux%u, max %ux%u, samples %u", i, s.mViewConfigs[i].recommendedImageRectWidth, s.mViewConfigs[i].recommendedImageRectHeight, s.mViewConfigs[i].maxImageRectWidth, s.mViewConfigs[i].maxImageRectHeight, s.mViewConfigs[i].recommendedSwapchainSampleCount);

      //additive if the display has it (AURA's optical see-through: black is transparent), otherwise opaque
      uint32_t blendCount = 0;
      XR_CHECK(xrEnumerateEnvironmentBlendModes(s.mInstance, s.mSystem, kViewConfigType, 0, &blendCount, nullptr));
      std::vector<XrEnvironmentBlendMode> blendModes(blendCount);
      XR_CHECK(xrEnumerateEnvironmentBlendModes(s.mInstance, s.mSystem, kViewConfigType, blendCount, &blendCount, blendModes.data()));
      bool hasAdditive = false, hasOpaque = false;
      for (auto mode : blendModes)
      {
         XR_LOGI("environment blend mode available: %d", (int)mode);
         hasAdditive |= mode == XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
         hasOpaque |= mode == XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
      }
      if (hasAdditive)
         s.mBlendMode = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
      else if (hasOpaque || blendModes.empty())
         s.mBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
      else
         s.mBlendMode = blendModes[0];
      XR_LOGI("using environment blend mode %d (1 opaque, 2 additive, 3 alpha blend)", (int)s.mBlendMode);

      XR_CHECK(xrGetInstanceProcAddr(s.mInstance, "xrGetOpenGLESGraphicsRequirementsKHR", (PFN_xrVoidFunction*)&s.mGetGraphicsRequirements));
      return true;
   }

   bool XrApp::CreateSession(EglContext& egl)
   {
      XrAppImpl& s = *mImpl;

      //the runtime wants this call before the session is created, to know which GLES versions are fine
      XrGraphicsRequirementsOpenGLESKHR requirements{ XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR };
      XR_CHECK(s.mGetGraphicsRequirements(s.mInstance, s.mSystem, &requirements));
      XR_LOGI("GLES requirements: min %u.%u, max %u.%u (the context is 3.x)", XR_VERSION_MAJOR(requirements.minApiVersionSupported), XR_VERSION_MINOR(requirements.minApiVersionSupported), XR_VERSION_MAJOR(requirements.maxApiVersionSupported), XR_VERSION_MINOR(requirements.maxApiVersionSupported));
      const char* glVersion = (const char*)glGetString(GL_VERSION);
      XR_LOGI("GL: %s / %s / %s", (const char*)glGetString(GL_VENDOR), (const char*)glGetString(GL_RENDERER), glVersion != nullptr ? glVersion : "?");

      XrGraphicsBindingOpenGLESAndroidKHR binding{ XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR };
      binding.display = egl.GetDisplay();
      binding.config = egl.GetConfig();
      binding.context = egl.GetContext();
      XrSessionCreateInfo sessionInfo{ XR_TYPE_SESSION_CREATE_INFO };
      sessionInfo.next = &binding;
      sessionInfo.systemId = s.mSystem;
      XR_CHECK(xrCreateSession(s.mInstance, &sessionInfo, &s.mSession));
      XR_LOGI("session created");

      //local floor if the runtime has it (y = 0 is the floor), otherwise local (y = 0 is the head's height at the start)
      uint32_t spaceCount = 0;
      XR_CHECK(xrEnumerateReferenceSpaces(s.mSession, 0, &spaceCount, nullptr));
      std::vector<XrReferenceSpaceType> spaceTypes(spaceCount);
      XR_CHECK(xrEnumerateReferenceSpaces(s.mSession, spaceCount, &spaceCount, spaceTypes.data()));
      for (auto type : spaceTypes)
         s.mLocalFloor |= type == XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR;
      XrReferenceSpaceCreateInfo spaceInfo{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
      spaceInfo.poseInReferenceSpace.orientation.w = 1;
      spaceInfo.referenceSpaceType = s.mLocalFloor ? XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR : XR_REFERENCE_SPACE_TYPE_LOCAL;
      XR_CHECK(xrCreateReferenceSpace(s.mSession, &spaceInfo, &s.mBaseSpace));
      spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
      XR_CHECK(xrCreateReferenceSpace(s.mSession, &spaceInfo, &s.mViewSpace));
      XR_LOGI("base reference space: %s", s.mLocalFloor ? "LOCAL_FLOOR" : "LOCAL");

      if (!s.CreateSwapchains())
         return false;
      if (!s.CreateActions())
         XR_LOGW("hand actions weren't set up: no hand rays"); //not fatal
      s.CreateHandTrackers();
      return true;
   }

   void XrApp::Destroy()
   {
      XrAppImpl& s = *mImpl;
      for (auto& sc : s.mSwapchains)
      {
         if (!sc.mFramebuffers.empty())
            glDeleteFramebuffers((GLsizei)sc.mFramebuffers.size(), sc.mFramebuffers.data());
         sc.mFramebuffers.clear();
         if (sc.mHandle != XR_NULL_HANDLE)
            xrDestroySwapchain(sc.mHandle);
         sc.mHandle = XR_NULL_HANDLE;
      }
      for (auto& tracker : s.mHandTrackers)
      {
         if (tracker != XR_NULL_HANDLE && s.mDestroyHandTracker != nullptr)
            s.mDestroyHandTracker(tracker);
         tracker = XR_NULL_HANDLE;
      }
      for (auto& space : s.mAimSpaces)
      {
         if (space != XR_NULL_HANDLE)
            xrDestroySpace(space);
         space = XR_NULL_HANDLE;
      }
      if (s.mAimPose != XR_NULL_HANDLE)
         xrDestroyAction(s.mAimPose);
      if (s.mPinchValue != XR_NULL_HANDLE)
         xrDestroyAction(s.mPinchValue);
      if (s.mPinchReady != XR_NULL_HANDLE)
         xrDestroyAction(s.mPinchReady);
      s.mAimPose = s.mPinchValue = s.mPinchReady = XR_NULL_HANDLE;
      if (s.mActionSet != XR_NULL_HANDLE)
         xrDestroyActionSet(s.mActionSet);
      s.mActionSet = XR_NULL_HANDLE;
      if (s.mViewSpace != XR_NULL_HANDLE)
         xrDestroySpace(s.mViewSpace);
      if (s.mBaseSpace != XR_NULL_HANDLE)
         xrDestroySpace(s.mBaseSpace);
      s.mViewSpace = s.mBaseSpace = XR_NULL_HANDLE;
      if (s.mSession != XR_NULL_HANDLE)
         xrDestroySession(s.mSession);
      s.mSession = XR_NULL_HANDLE;
      if (s.mInstance != XR_NULL_HANDLE)
         xrDestroyInstance(s.mInstance);
      s.mInstance = XR_NULL_HANDLE;
      s.mSessionRunning = false;
   }

   void XrApp::PumpEvents()
   {
      XrAppImpl& s = *mImpl;
      if (s.mInstance == XR_NULL_HANDLE)
         return;
      for (;;)
      {
         XrEventDataBuffer event{ XR_TYPE_EVENT_DATA_BUFFER };
         XrResult result = xrPollEvent(s.mInstance, &event);
         if (result != XR_SUCCESS)
            break; //XR_EVENT_UNAVAILABLE: the queue is empty

         switch (event.type)
         {
            case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED:
            {
               auto* changed = (XrEventDataSessionStateChanged*)&event;
               s.mState = changed->state;
               XR_LOGI("session state: %s", StateName(changed->state));
               s.mWaitingForFocus = changed->state == XR_SESSION_STATE_VISIBLE;
               if (s.mWaitingForFocus)
               {
                  s.mVisibleSince = XrAppImpl::Clock::now();
                  s.mWarnedNoFocus = false;
               }
               if (changed->state == XR_SESSION_STATE_FOCUSED)
               {
                  s.mFocusedSince = XrAppImpl::Clock::now();
                  s.mLastInactiveLog = s.mFocusedSince;
                  s.LogInteractionProfiles("focused");
               }
               switch (changed->state)
               {
                  case XR_SESSION_STATE_READY:
                  {
                     XrSessionBeginInfo beginInfo{ XR_TYPE_SESSION_BEGIN_INFO };
                     beginInfo.primaryViewConfigurationType = kViewConfigType;
                     XrResult r = xrBeginSession(s.mSession, &beginInfo);
                     if (XR_SUCCEEDED(r))
                        s.mSessionRunning = true;
                     else
                        XR_LOGE("xrBeginSession failed: %s", ResultName(r));
                     break;
                  }
                  case XR_SESSION_STATE_STOPPING:
                     //the app is in the background (or going away). frames stop until READY comes again
                     xrEndSession(s.mSession);
                     s.mSessionRunning = false;
                     break;
                  case XR_SESSION_STATE_EXITING:
                  case XR_SESSION_STATE_LOSS_PENDING:
                     s.mSessionRunning = false;
                     s.mExitRequested = true;
                     break;
                  default:
                     break;
               }
               break;
            }
            case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
               XR_LOGE("instance loss pending");
               s.mSessionRunning = false;
               s.mExitRequested = true;
               break;
            case XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED:
            {
               s.LogInteractionProfiles("interaction profile changed");
               break;
            }
            default:
               break;
         }
      }
      s.CheckFocus();
   }

   bool XrApp::RunFrame(const PrepareFn& prepare, const RenderEyeFn& renderEye)
   {
      XrAppImpl& s = *mImpl;

      XrFrameState frameState{ XR_TYPE_FRAME_STATE };
      XrFrameWaitInfo waitInfo{ XR_TYPE_FRAME_WAIT_INFO };
      XrResult result = xrWaitFrame(s.mSession, &waitInfo, &frameState);
      if (XR_FAILED(result))
      {
         XR_LOGE("xrWaitFrame failed: %s", ResultName(result));
         return false;
      }
      XrFrameBeginInfo beginInfo{ XR_TYPE_FRAME_BEGIN_INFO };
      result = xrBeginFrame(s.mSession, &beginInfo);
      if (XR_FAILED(result))
      {
         XR_LOGE("xrBeginFrame failed: %s", ResultName(result));
         return false;
      }

      FrameInfo info;
      info.mDisplayTime = frameState.predictedDisplayTime;

      XrCompositionLayerProjection layer{ XR_TYPE_COMPOSITION_LAYER_PROJECTION };
      XrCompositionLayerProjectionView layerViews[2]{};
      bool submitLayer = false;

      if (frameState.shouldRender)
      {
         XrView views[2]{ { XR_TYPE_VIEW }, { XR_TYPE_VIEW } };
         XrViewState viewState{ XR_TYPE_VIEW_STATE };
         XrViewLocateInfo locateInfo{ XR_TYPE_VIEW_LOCATE_INFO };
         locateInfo.viewConfigurationType = kViewConfigType;
         locateInfo.displayTime = frameState.predictedDisplayTime;
         locateInfo.space = s.mBaseSpace;
         uint32_t viewCount = 0;
         result = xrLocateViews(s.mSession, &locateInfo, &viewState, 2, &viewCount, views);
         bool viewsValid = XR_SUCCEEDED(result) && viewCount == 2 &&
                           (viewState.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) &&
                           (viewState.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT);

         if (viewsValid)
         {
            XrSpaceLocation headLocation{ XR_TYPE_SPACE_LOCATION };
            if (XR_SUCCEEDED(xrLocateSpace(s.mViewSpace, s.mBaseSpace, frameState.predictedDisplayTime, &headLocation)) &&
                (headLocation.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
                (headLocation.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
            {
               info.mHeadValid = true;
               info.mHeadPos = ToVec(headLocation.pose.position);
               info.mHeadRot = ToQuat(headLocation.pose.orientation);
            }
            s.UpdateInput(info);
            s.UpdateJoints(info);

            prepare(info);

            for (int eye = 0; eye < 2; ++eye)
            {
               XrAppImpl::Swapchain& sc = s.mSwapchains[eye];
               uint32_t imageIndex = 0;
               XrSwapchainImageAcquireInfo acquireInfo{ XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
               if (XR_FAILED(xrAcquireSwapchainImage(sc.mHandle, &acquireInfo, &imageIndex)))
                  continue;
               XrSwapchainImageWaitInfo imageWaitInfo{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
               imageWaitInfo.timeout = XR_INFINITE_DURATION;
               if (XR_FAILED(xrWaitSwapchainImage(sc.mHandle, &imageWaitInfo)))
                  continue;

               EyeView eyeView;
               const XrPosef& pose = views[eye].pose;
               const XrFovf& fov = views[eye].fov;
               eyeView.mPos = ToVec(pose.position);
               eyeView.mView = InverseRigid(eyeView.mPos, ToQuat(pose.orientation));
               eyeView.mProjection = Projection(fov.angleLeft, fov.angleRight, fov.angleUp, fov.angleDown, 0.05f, 30.0f);
               eyeView.mWidth = sc.mWidth;
               eyeView.mHeight = sc.mHeight;
               renderEye(eye, eyeView, sc.mFramebuffers[imageIndex]);

               XrSwapchainImageReleaseInfo releaseInfo{ XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
               xrReleaseSwapchainImage(sc.mHandle, &releaseInfo);

               layerViews[eye].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
               layerViews[eye].pose = pose;
               layerViews[eye].fov = fov;
               layerViews[eye].subImage.swapchain = sc.mHandle;
               layerViews[eye].subImage.imageRect.offset = { 0, 0 };
               layerViews[eye].subImage.imageRect.extent = { sc.mWidth, sc.mHeight };
               layerViews[eye].subImage.imageArrayIndex = 0;
            }

            layer.layerFlags = 0;
            layer.space = s.mBaseSpace;
            layer.viewCount = 2;
            layer.views = layerViews;
            submitLayer = true;
         }
      }

      const XrCompositionLayerBaseHeader* layers[1] = { (const XrCompositionLayerBaseHeader*)&layer };
      XrFrameEndInfo endInfo{ XR_TYPE_FRAME_END_INFO };
      endInfo.displayTime = frameState.predictedDisplayTime;
      endInfo.environmentBlendMode = s.mBlendMode;
      endInfo.layerCount = submitLayer ? 1 : 0;
      endInfo.layers = submitLayer ? layers : nullptr;
      result = xrEndFrame(s.mSession, &endInfo);
      if (XR_FAILED(result))
      {
         XR_LOGE("xrEndFrame failed: %s", ResultName(result));
         return false;
      }
      return true;
   }
}

bool XrAppImpl::CreateSwapchains()
{
   uint32_t formatCount = 0;
   XR_CHECK(xrEnumerateSwapchainFormats(mSession, 0, &formatCount, nullptr));
   std::vector<int64_t> formats(formatCount);
   XR_CHECK(xrEnumerateSwapchainFormats(mSession, formatCount, &formatCount, formats.data()));
   //plain RGBA8: the panels' colors are already in display space, an sRGB buffer would brighten them
   int64_t format = 0;
   for (int64_t f : formats)
      if (f == GL_RGBA8)
         format = f;
   if (format == 0 && !formats.empty())
   {
      format = formats[0];
      XR_LOGW("GL_RGBA8 isn't a swapchain format, using 0x%llx", (long long)format);
   }
   if (format == 0)
   {
      XR_LOGE("no swapchain formats");
      return false;
   }

   for (int eye = 0; eye < 2; ++eye)
   {
      Swapchain& sc = mSwapchains[eye];
      sc.mWidth = (int)mViewConfigs[eye].recommendedImageRectWidth;
      sc.mHeight = (int)mViewConfigs[eye].recommendedImageRectHeight;

      XrSwapchainCreateInfo info{ XR_TYPE_SWAPCHAIN_CREATE_INFO };
      info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
      info.format = format;
      info.sampleCount = 1;
      info.width = (uint32_t)sc.mWidth;
      info.height = (uint32_t)sc.mHeight;
      info.faceCount = 1;
      info.arraySize = 1;
      info.mipCount = 1;
      XR_CHECK(xrCreateSwapchain(mSession, &info, &sc.mHandle));

      uint32_t imageCount = 0;
      XR_CHECK(xrEnumerateSwapchainImages(sc.mHandle, 0, &imageCount, nullptr));
      std::vector<XrSwapchainImageOpenGLESKHR> images(imageCount, XrSwapchainImageOpenGLESKHR{ XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR });
      XR_CHECK(xrEnumerateSwapchainImages(sc.mHandle, imageCount, &imageCount, (XrSwapchainImageBaseHeader*)images.data()));
      sc.mFramebuffers.resize(imageCount);
      glGenFramebuffers((GLsizei)imageCount, sc.mFramebuffers.data());
      for (uint32_t i = 0; i < imageCount; ++i)
      {
         glBindFramebuffer(GL_FRAMEBUFFER, sc.mFramebuffers[i]);
         glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, images[i].image, 0);
         GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
         if (status != GL_FRAMEBUFFER_COMPLETE)
            XR_LOGE("swapchain %d image %u: framebuffer incomplete 0x%x", eye, i, status);
      }
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      XR_LOGI("swapchain %d: %dx%d, %u images, format 0x%llx", eye, sc.mWidth, sc.mHeight, imageCount, (long long)format);
   }
   return true;
}

bool XrAppImpl::CreateActions()
{
   XR_CHECK(xrStringToPath(mInstance, "/user/hand/left", &mHandPaths[0]));
   XR_CHECK(xrStringToPath(mInstance, "/user/hand/right", &mHandPaths[1]));

   XrActionSetCreateInfo setInfo{ XR_TYPE_ACTION_SET_CREATE_INFO };
   strncpy(setInfo.actionSetName, "main", XR_MAX_ACTION_SET_NAME_SIZE - 1);
   strncpy(setInfo.localizedActionSetName, "Main", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
   XR_CHECK(xrCreateActionSet(mInstance, &setInfo, &mActionSet));

   auto createAction = [this](XrActionType type, const char* name, const char* localized, XrAction& out)
   {
      XrActionCreateInfo info{ XR_TYPE_ACTION_CREATE_INFO };
      info.actionType = type;
      strncpy(info.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
      strncpy(info.localizedActionName, localized, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
      info.countSubactionPaths = 2;
      info.subactionPaths = mHandPaths;
      XrResult r = xrCreateAction(mActionSet, &info, &out);
      if (XR_FAILED(r))
         XR_LOGE("xrCreateAction(%s) failed: %s", name, ResultName(r));
      return XR_SUCCEEDED(r);
   };
   if (!createAction(XR_ACTION_TYPE_POSE_INPUT, "aim_pose", "Aim pose", mAimPose) ||
       !createAction(XR_ACTION_TYPE_FLOAT_INPUT, "pinch_value", "Pinch", mPinchValue) ||
       !createAction(XR_ACTION_TYPE_BOOLEAN_INPUT, "pinch_ready", "Pinch ready", mPinchReady))
      return false;

   if (mHasHandInteraction)
   {
      XrPath profile = XR_NULL_PATH;
      XR_CHECK(xrStringToPath(mInstance, "/interaction_profiles/ext/hand_interaction_ext", &profile));
      const char* sides[2] = { "/user/hand/left", "/user/hand/right" };
      std::vector<XrActionSuggestedBinding> bindings;
      for (int hand = 0; hand < 2; ++hand)
      {
         XrPath path = XR_NULL_PATH;
         std::string base = sides[hand];
         if (XR_SUCCEEDED(xrStringToPath(mInstance, (base + "/input/aim/pose").c_str(), &path)))
            bindings.push_back({ mAimPose, path });
         if (XR_SUCCEEDED(xrStringToPath(mInstance, (base + "/input/pinch_ext/value").c_str(), &path)))
            bindings.push_back({ mPinchValue, path });
         if (XR_SUCCEEDED(xrStringToPath(mInstance, (base + "/input/pinch_ext/ready_ext").c_str(), &path)))
            bindings.push_back({ mPinchReady, path });
      }
      XrInteractionProfileSuggestedBinding suggested{ XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING };
      suggested.interactionProfile = profile;
      suggested.countSuggestedBindings = (uint32_t)bindings.size();
      suggested.suggestedBindings = bindings.data();
      XrResult r = xrSuggestInteractionProfileBindings(mInstance, &suggested);
      if (XR_FAILED(r))
         XR_LOGE("xrSuggestInteractionProfileBindings(hand_interaction_ext) failed: %s", ResultName(r)); //not fatal, but there's no input
      else
         XR_LOGI("suggested %u hand_interaction_ext bindings", (unsigned)bindings.size());
   }

   XrSessionActionSetsAttachInfo attachInfo{ XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO };
   attachInfo.countActionSets = 1;
   attachInfo.actionSets = &mActionSet;
   XR_CHECK(xrAttachSessionActionSets(mSession, &attachInfo));

   for (int hand = 0; hand < 2; ++hand)
   {
      XrActionSpaceCreateInfo spaceInfo{ XR_TYPE_ACTION_SPACE_CREATE_INFO };
      spaceInfo.action = mAimPose;
      spaceInfo.subactionPath = mHandPaths[hand];
      spaceInfo.poseInActionSpace.orientation.w = 1;
      XR_CHECK(xrCreateActionSpace(mSession, &spaceInfo, &mAimSpaces[hand]));
   }
   return true;
}

void XrAppImpl::LogInteractionProfiles(const char* why)
{
   if (mSession == XR_NULL_HANDLE)
      return;
   XR_LOGI("%s: current interaction profiles", why);
   for (int hand = 0; hand < 2; ++hand)
   {
      XrInteractionProfileState profile{ XR_TYPE_INTERACTION_PROFILE_STATE };
      if (XR_SUCCEEDED(xrGetCurrentInteractionProfile(mSession, mHandPaths[hand], &profile)) && profile.interactionProfile != XR_NULL_PATH)
      {
         char name[XR_MAX_PATH_LENGTH];
         uint32_t len = 0;
         if (XR_SUCCEEDED(xrPathToString(mInstance, profile.interactionProfile, XR_MAX_PATH_LENGTH, &len, name)))
            XR_LOGI("  %s hand: %s", hand == 0 ? "left" : "right", name);
      }
      else
         XR_LOGI("  %s hand: no interaction profile", hand == 0 ? "left" : "right");
   }
}

void XrAppImpl::CheckFocus()
{
   if (!mWaitingForFocus || mWarnedNoFocus)
      return;
   if (mState != XR_SESSION_STATE_VISIBLE)
   {
      mWaitingForFocus = false;
      return;
   }
   if (Clock::now() - mVisibleSince >= std::chrono::seconds(3))
   {
      mWarnedNoFocus = true;
      XR_LOGW("session has been VISIBLE for 3s without becoming FOCUSED: something else has the focus (the system home or a 2D window of this app?). no input will arrive");
   }
}

void XrAppImpl::UpdateInput(xr::FrameInfo& info)
{
   if (mActionSet == XR_NULL_HANDLE || mAimSpaces[0] == XR_NULL_HANDLE || mState != XR_SESSION_STATE_FOCUSED)
      return; //xrSyncActions only works while the app has focus

   XrActiveActionSet active{ mActionSet, XR_NULL_PATH };
   XrActionsSyncInfo syncInfo{ XR_TYPE_ACTIONS_SYNC_INFO };
   syncInfo.countActiveActionSets = 1;
   syncInfo.activeActionSets = &active;
   if (XR_FAILED(xrSyncActions(mSession, &syncInfo)))
      return;

   bool anyPoseActive = false;
   for (int hand = 0; hand < 2; ++hand)
   {
      xr::HandState& out = info.mHands[hand];

      XrActionStateGetInfo getInfo{ XR_TYPE_ACTION_STATE_GET_INFO };
      getInfo.subactionPath = mHandPaths[hand];

      getInfo.action = mAimPose;
      XrActionStatePose poseState{ XR_TYPE_ACTION_STATE_POSE };
      if (XR_FAILED(xrGetActionStatePose(mSession, &getInfo, &poseState)) || !poseState.isActive)
         continue;
      anyPoseActive = true;

      XrSpaceLocation location{ XR_TYPE_SPACE_LOCATION };
      if (XR_FAILED(xrLocateSpace(mAimSpaces[hand], mBaseSpace, info.mDisplayTime, &location)) ||
          !(location.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) ||
          !(location.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
         continue;
      out.mActive = true;
      out.mPos = ToVec(location.pose.position);
      out.mRot = ToQuat(location.pose.orientation);

      getInfo.action = mPinchValue;
      XrActionStateFloat pinchState{ XR_TYPE_ACTION_STATE_FLOAT };
      if (XR_SUCCEEDED(xrGetActionStateFloat(mSession, &getInfo, &pinchState)) && pinchState.isActive)
         out.mPinch = pinchState.currentState;

      getInfo.action = mPinchReady;
      XrActionStateBoolean readyState{ XR_TYPE_ACTION_STATE_BOOLEAN };
      if (XR_SUCCEEDED(xrGetActionStateBoolean(mSession, &getInfo, &readyState)) && readyState.isActive)
         out.mPinchReady = readyState.currentState != XR_FALSE;
   }

   //FOCUSED but nothing comes in: report it every 5s (hands out of view also look like this)
   auto now = Clock::now();
   if (anyPoseActive)
      mLastInactiveLog = now;
   else if (now - mLastInactiveLog >= std::chrono::seconds(5))
   {
      mLastInactiveLog = now;
      XR_LOGW("FOCUSED, but the aim pose actions are inactive on both hands (no hand_interaction input)");
      LogInteractionProfiles("inactive actions");
   }
}

void XrAppImpl::CreateHandTrackers()
{
   if (!mHasHandTracking)
   {
      XR_LOGW("XR_EXT_hand_tracking is not available: no menu on the back of the hand (the bar still works)");
      return;
   }
   if (XR_FAILED(xrGetInstanceProcAddr(mInstance, "xrCreateHandTrackerEXT", (PFN_xrVoidFunction*)&mCreateHandTracker)) ||
       XR_FAILED(xrGetInstanceProcAddr(mInstance, "xrDestroyHandTrackerEXT", (PFN_xrVoidFunction*)&mDestroyHandTracker)) ||
       XR_FAILED(xrGetInstanceProcAddr(mInstance, "xrLocateHandJointsEXT", (PFN_xrVoidFunction*)&mLocateHandJoints)))
   {
      XR_LOGW("the hand tracking functions couldn't be loaded: no menu on the back of the hand");
      mCreateHandTracker = nullptr;
      return;
   }
   for (int hand = 0; hand < 2; ++hand)
   {
      XrHandTrackerCreateInfoEXT info{ XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT };
      info.hand = hand == 0 ? XR_HAND_LEFT_EXT : XR_HAND_RIGHT_EXT;
      info.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT;
      XrResult r = mCreateHandTracker(mSession, &info, &mHandTrackers[hand]);
      if (XR_FAILED(r))
      {
         XR_LOGW("xrCreateHandTrackerEXT(%s) failed: %s (the hand tracking permission?)", hand == 0 ? "left" : "right", ResultName(r));
         mHandTrackers[hand] = XR_NULL_HANDLE;
      }
   }
   XR_LOGI("hand trackers: left %s, right %s", mHandTrackers[0] != XR_NULL_HANDLE ? "ok" : "none", mHandTrackers[1] != XR_NULL_HANDLE ? "ok" : "none");
}

void XrAppImpl::UpdateJoints(xr::FrameInfo& info)
{
   if (mLocateHandJoints == nullptr)
      return;
   for (int hand = 0; hand < 2; ++hand)
   {
      if (mHandTrackers[hand] == XR_NULL_HANDLE)
         continue;
      XrHandJointsLocateInfoEXT locateInfo{ XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT };
      locateInfo.baseSpace = mBaseSpace;
      locateInfo.time = info.mDisplayTime;
      XrHandJointLocationEXT joints[XR_HAND_JOINT_COUNT_EXT];
      XrHandJointLocationsEXT locations{ XR_TYPE_HAND_JOINT_LOCATIONS_EXT };
      locations.jointCount = XR_HAND_JOINT_COUNT_EXT;
      locations.jointLocations = joints;
      if (XR_FAILED(mLocateHandJoints(mHandTrackers[hand], &locateInfo, &locations)) || !locations.isActive)
         continue;

      const XrHandJointLocationEXT& palm = joints[XR_HAND_JOINT_PALM_EXT];
      const XrHandJointLocationEXT& wrist = joints[XR_HAND_JOINT_WRIST_EXT];
      const XrSpaceLocationFlags needed = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
      xr::HandState& out = info.mHands[hand];
      if ((palm.locationFlags & needed) == needed)
      {
         out.mJointsValid = true;
         out.mPalmPos = ToVec(palm.pose.position);
         out.mPalmRot = ToQuat(palm.pose.orientation);
      }
      if ((wrist.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) != 0)
         out.mWristPos = ToVec(wrist.pose.position);
   }
}
