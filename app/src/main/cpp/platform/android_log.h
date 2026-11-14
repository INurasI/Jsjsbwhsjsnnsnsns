#pragma once
// Wrapper — will expand to per-module tags later
#include <android/log.h>
#define TMNT_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "TMNT2007", __VA_ARGS__)
