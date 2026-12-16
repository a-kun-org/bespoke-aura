#include <juce_core/juce_core.h>
//juce::getEnv(), juce::getCurrentActivity() etc. juce_core.h only includes these when JUCE_CORE_INCLUDE_JNI_HELPERS is
//defined before its first include, which the precompiled header (BespokePCH.h) takes away from us, so include them here
#include <jni.h>
#include <juce_core/native/juce_JNIHelpers_android.h>

#include "JniGlue.h"
#include "Log.h"

namespace xr::jni
{
   namespace
   {
      JavaVM* sVm = nullptr;
      jobject sActivity = nullptr;
      const char* kHandTrackingPermission = "android.permission.HAND_TRACKING";
      const int kPermissionRequestCode = 0x4858; //"HX"
   }

   bool Initialise()
   {
      JNIEnv* env = juce::getEnv();
      if (env == nullptr)
         return false;
      if (sVm == nullptr && env->GetJavaVM(&sVm) != JNI_OK)
         return false;
      if (sActivity == nullptr)
      {
         juce::LocalRef<jobject> activity(juce::getCurrentActivity());
         if (activity.get() == nullptr)
            activity = juce::getMainActivity();
         if (activity.get() == nullptr)
         {
            XR_LOGE("no activity from JUCE");
            return false;
         }
         sActivity = env->NewGlobalRef(activity.get());
      }
      return true;
   }

   JavaVM* GetJavaVM() { return sVm; }
   jobject GetActivity() { return sActivity; }

   void AttachCurrentThread()
   {
      if (sVm == nullptr)
         return;
      JNIEnv* env = nullptr;
      if (sVm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_EDETACHED)
         sVm->AttachCurrentThread(&env, nullptr);
   }

   void DetachCurrentThread()
   {
      if (sVm != nullptr)
         sVm->DetachCurrentThread();
   }

   bool HasHandTrackingPermission()
   {
      JNIEnv* env = nullptr;
      if (sVm == nullptr || sActivity == nullptr || sVm->GetEnv((void**)&env, JNI_VERSION_1_6) != JNI_OK)
      {
         //called from a thread that isn't attached (or before Initialise()): attach it, JUCE's getEnv() does
         env = juce::getEnv();
         if (env == nullptr || sActivity == nullptr)
            return false;
      }

      jclass cls = env->GetObjectClass(sActivity);
      jmethodID check = env->GetMethodID(cls, "checkSelfPermission", "(Ljava/lang/String;)I"); //android 6+
      bool granted = false;
      if (check != nullptr)
      {
         jstring perm = env->NewStringUTF(kHandTrackingPermission);
         granted = env->CallIntMethod(sActivity, check, perm) == 0; //PERMISSION_GRANTED
         env->DeleteLocalRef(perm);
      }
      if (env->ExceptionCheck())
         env->ExceptionClear();
      env->DeleteLocalRef(cls);
      return granted;
   }

   void RequestHandTrackingPermission()
   {
      JNIEnv* env = juce::getEnv();
      if (env == nullptr || sActivity == nullptr)
         return;
      if (HasHandTrackingPermission())
      {
         XR_LOGI("hand tracking permission: already granted");
         return;
      }

      jclass cls = env->GetObjectClass(sActivity);
      jmethodID request = env->GetMethodID(cls, "requestPermissions", "([Ljava/lang/String;I)V");
      if (request != nullptr)
      {
         jclass stringClass = env->FindClass("java/lang/String");
         jobjectArray perms = env->NewObjectArray(1, stringClass, nullptr);
         jstring perm = env->NewStringUTF(kHandTrackingPermission);
         env->SetObjectArrayElement(perms, 0, perm);
         env->CallVoidMethod(sActivity, request, perms, (jint)kPermissionRequestCode);
         env->DeleteLocalRef(perm);
         env->DeleteLocalRef(perms);
         env->DeleteLocalRef(stringClass);
         XR_LOGI("hand tracking permission: requested");
      }
      if (env->ExceptionCheck())
      {
         env->ExceptionDescribe();
         env->ExceptionClear();
      }
      env->DeleteLocalRef(cls);
   }

   void FinishActivity()
   {
      JNIEnv* env = juce::getEnv();
      if (env == nullptr || sActivity == nullptr)
         return;
      jclass cls = env->GetObjectClass(sActivity);
      jmethodID finish = env->GetMethodID(cls, "finish", "()V");
      if (finish != nullptr)
         env->CallVoidMethod(sActivity, finish);
      if (env->ExceptionCheck())
         env->ExceptionClear();
      env->DeleteLocalRef(cls);
   }
}
