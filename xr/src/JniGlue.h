// The bits of JNI the XR shell needs: the JavaVM and Activity for the OpenXR loader, and the hand tracking permission.
// The Activity and JavaVM come from JUCE (its JNI helpers), since JUCE owns the Java side of the app.
#pragma once

#include <jni.h>

namespace xr::jni
{
   //message thread: remembers the JavaVM and the activity (as a global reference). false if there's no activity yet
   bool Initialise();
   JavaVM* GetJavaVM();
   jobject GetActivity(); //global reference, valid until the process ends

   //native threads have to be attached before they call into java (the OpenXR runtime does, for its own bookkeeping)
   void AttachCurrentThread();
   void DetachCurrentThread();

   bool HasHandTrackingPermission();
   //message thread (it's android's UI thread): shows the permission dialog if it isn't granted. returns at once
   void RequestHandTrackingPermission();
   //message thread: Activity.finish(), for when the user closes the app from the system
   void FinishActivity();
}
