#pragma once
// Stub of <jni.h> for host syntax checks of app/src/main/cpp/tmnt_jni.cpp. It models the handful of JNI
// entry points the file actually calls, with the same argument and return *types*, which is all a
// type-check needs; it does not model JNI semantics, so it can only ever be used with -fsyntax-only.

#include <cstddef>
#include <cstdint>

#define JNIEXPORT
#define JNICALL

typedef int32_t jint;
typedef int64_t jlong;
typedef int16_t jshort;
typedef uint16_t jchar;
typedef uint8_t jbyte;
typedef float jfloat;
typedef double jdouble;
typedef uint8_t jboolean;
typedef jint jsize;

// The real header derives every array type from _jarray, and the code relies on passing a jbyteArray
// where a jarray is accepted, so the aliases have to stay aliases here too.
struct _jobject {};
struct _jstring : _jobject {};
struct _jclass : _jobject {};
struct _jarray : _jobject {};
struct _jobjectArray : _jarray {};
struct JavaVM_ {};

typedef _jobject* jobject;
typedef _jclass* jclass;
typedef _jstring* jstring;
typedef _jarray* jarray;
typedef jarray jbyteArray;
typedef jarray jbooleanArray;
typedef jarray jintArray;
typedef jarray jfloatArray;
typedef _jobjectArray* jobjectArray;
typedef JavaVM_* JavaVM;

enum : jboolean { JNI_FALSE = 0, JNI_TRUE = 1 };
enum : jint { JNI_ABORT = -1, JNI_COMMIT = 1, JNI_MODE_UPDATE = 0 };
#define JNI_VERSION_1_6 0x00010006

struct JNIEnvStub {
    jstring NewStringUTF(const char*) { return nullptr; }
    const char* GetStringUTFChars(jstring, jboolean*) { return ""; }
    void ReleaseStringUTFChars(jstring, const char*) {}
    jsize GetStringUTFLength(jstring) { return 0; }
    jbyte* GetByteArrayElements(jbyteArray, jboolean*) { return nullptr; }
    void ReleaseByteArrayElements(jbyteArray, jbyte*, jint) {}
    jsize GetArrayLength(jarray) { return 0; }
    jboolean ExceptionCheck() { return JNI_FALSE; }
};
typedef JNIEnvStub JNIEnv;
