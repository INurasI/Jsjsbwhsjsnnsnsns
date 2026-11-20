#pragma once
// Minimal OpenGL ES 2.0 surface for host syntax-checking of the JNI translation unit.
// It is not a renderer: every call is a no-op. Its only job is to let a machine without an NDK
// type-check app/src/main/cpp/tmnt_jni.cpp, which the APK build otherwise only checks on device.
// Names are generated from the calls and constants the source actually uses.

typedef unsigned int GLenum;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef unsigned int GLuint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef float GLfloat;
typedef signed char GLbyte;
typedef short GLshort;
typedef unsigned short GLushort;
typedef unsigned long GLsizeiptr;
typedef char GLchar;

enum : GLenum {
    GL_ARRAY_BUFFER = 1,
    GL_BACK = 2,
    GL_CCW = 3,
    GL_CLAMP_TO_EDGE = 4,
    GL_COLOR_BUFFER_BIT = 5,
    GL_COMPILE_STATUS = 6,
    GL_CULL_FACE = 7,
    GL_CW = 8,
    GL_DEPTH_BUFFER_BIT = 9,
    GL_DEPTH_TEST = 10,
    GL_FALSE = 11,
    GL_FLOAT = 12,
    GL_FRAGMENT_SHADER = 13,
    GL_LEQUAL = 14,
    GL_LINES = 15,
    GL_LINK_STATUS = 16,
    GL_LUMINANCE = 17,
    GL_MAX_TEXTURE_SIZE = 18,
    GL_NEAREST = 19,
    GL_NEAREST_MIPMAP_NEAREST = 20,
    GL_NO_ERROR = 21,
    GL_REPEAT = 22,
    GL_RGBA = 23,
    GL_STATIC_DRAW = 24,
    GL_TEXTURE0 = 25,
    GL_TEXTURE1 = 26,
    GL_TEXTURE_2D = 27,
    GL_TEXTURE_MAG_FILTER = 28,
    GL_TEXTURE_MIN_FILTER = 29,
    GL_TEXTURE_WRAP_S = 30,
    GL_TEXTURE_WRAP_T = 31,
    GL_TRIANGLES = 32,
    GL_TRUE = 33,
    GL_UNPACK_ALIGNMENT = 34,
    GL_UNSIGNED_BYTE = 35,
    GL_VERTEX_SHADER = 36,
};

template <class... A> inline void glStubNoop(A&&...) {}
template <class R, class... A> inline R glStubValue() { return R(); }

template <class... A> inline void glActiveTexture(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glAttachShader(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glBindBuffer(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glBindTexture(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glBufferData(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glClear(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glClearColor(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glCompileShader(A&&... a) { glStubNoop(a...); }
template <class... A> inline GLuint glCreateProgram(A&&...) { return glStubValue<GLuint>(); }
template <class... A> inline GLuint glCreateShader(A&&...) { return glStubValue<GLuint>(); }
template <class... A> inline void glCullFace(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDeleteBuffers(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDeleteProgram(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDeleteShader(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDeleteTextures(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDepthFunc(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDisable(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDisableVertexAttribArray(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glDrawArrays(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glEnable(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glEnableVertexAttribArray(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glFrontFace(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glGenBuffers(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glGenTextures(A&&... a) { glStubNoop(a...); }
template <class... A> inline GLint glGetAttribLocation(A&&...) { return glStubValue<GLint>(); }
template <class... A> inline GLenum glGetError(A&&...) { return glStubValue<GLenum>(); }
template <class... A> inline void glGetIntegerv(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glGetProgramiv(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glGetShaderInfoLog(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glGetShaderiv(A&&... a) { glStubNoop(a...); }
template <class... A> inline GLint glGetUniformLocation(A&&...) { return glStubValue<GLint>(); }
template <class... A> inline void glLinkProgram(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glPixelStorei(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glShaderSource(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glTexImage2D(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glTexParameteri(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glUniform1i(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glUniform4f(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glUniformMatrix3fv(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glUniformMatrix4fv(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glUseProgram(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glVertexAttrib4f(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glVertexAttribPointer(A&&... a) { glStubNoop(a...); }
template <class... A> inline void glViewport(A&&... a) { glStubNoop(a...); }
