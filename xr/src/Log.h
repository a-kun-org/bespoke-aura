// logcat output, tag "bespoke-xr"
#pragma once

#include <android/log.h>

#define XR_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "bespoke-xr", __VA_ARGS__)
#define XR_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "bespoke-xr", __VA_ARGS__)
#define XR_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "bespoke-xr", __VA_ARGS__)
