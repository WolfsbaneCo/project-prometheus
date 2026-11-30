// Minimal OpenGL loader: OpenGL 3.3 core on computers, OpenGL ES 3.0 on Android phones and tablets
// (and on a computer for testing, P64_GLES=1). Every function is fetched through SDL at runtime, so
// the app links against no OpenGL library and shares one context with the emulator core.
#pragma once

#include <string>

#define GL_GLEXT_PROTOTYPES 1  // declarations only, used for decltype; nothing links to them
#include <SDL3/SDL_opengl.h>

#define P64_GL_FUNCTIONS(X)                                                                     \
  X(glActiveTexture) X(glAttachShader) X(glBindBuffer) X(glBindFramebuffer)                     \
  X(glBindRenderbuffer) X(glBindTexture) X(glBindVertexArray) X(glBlendFunc)                    \
  X(glBufferData) X(glCheckFramebufferStatus) X(glClear) X(glClearColor) X(glCompileShader)     \
  X(glCreateProgram) X(glCreateShader) X(glDeleteBuffers) X(glDeleteFramebuffers)               \
  X(glDeleteProgram) X(glDeleteRenderbuffers) X(glDeleteShader) X(glDeleteTextures)             \
  X(glDeleteVertexArrays) X(glDisable) X(glDrawArrays) X(glEnable) X(glEnableVertexAttribArray) \
  X(glFramebufferRenderbuffer) X(glFramebufferTexture2D) X(glGenBuffers) X(glGenFramebuffers)   \
  X(glGenRenderbuffers) X(glGenTextures) X(glGenVertexArrays) X(glGenerateMipmap)               \
  X(glGetError) X(glGetProgramInfoLog) X(glGetProgramiv) X(glGetShaderInfoLog) X(glGetShaderiv) \
  X(glGetString) X(glGetUniformLocation) X(glLinkProgram) X(glPixelStorei) X(glReadPixels)      \
  X(glRenderbufferStorage) X(glScissor) X(glShaderSource) X(glTexImage2D) X(glTexParameteri)    \
  X(glTexSubImage2D) X(glUniform1f) X(glUniform1i) X(glUniform2f) X(glUniform4f)                \
  X(glUseProgram) X(glVertexAttribPointer) X(glViewport) X(glColorMask) X(glDepthMask)          \
  X(glBindSampler) X(glPolygonMode) X(glBlendEquation) X(glFinish)
// glPolygonMode is OpenGL only (not ES): it may be missing on ES.

namespace gl {

#define P64_DECLARE(name) extern decltype(&::name) name;
P64_GL_FUNCTIONS(P64_DECLARE)
#undef P64_DECLARE

// The context is OpenGL ES 3.0 (set by load()).
extern bool es;

// Loads every function above from the current context. Returns the first missing name, or
// nullptr when all were found. `gles`: the context is OpenGL ES.
const char* load(bool gles = false);

// A shader written for "#version 330 core", as the current context needs it (ES: "#version 300 es"
// with default precisions).
std::string shader(const char* source);

}  // namespace gl
