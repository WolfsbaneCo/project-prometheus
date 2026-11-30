#include "gl.hpp"

#include <SDL3/SDL_video.h>

#include <cstring>

namespace gl {

#define P64_DEFINE(name) decltype(&::name) name = nullptr;
P64_GL_FUNCTIONS(P64_DEFINE)
#undef P64_DEFINE

bool es = false;

const char* load(bool gles) {
  es = gles;
#define P64_LOAD(fn)                                                                    \
  fn = reinterpret_cast<decltype(fn)>(SDL_GL_GetProcAddress(#fn));                      \
  if (!fn && !(gles && std::strcmp(#fn, "glPolygonMode") == 0)) return #fn;
  P64_GL_FUNCTIONS(P64_LOAD)
#undef P64_LOAD
  return nullptr;
}

std::string shader(const char* source) {
  std::string s = source;
  static const char* kDesktop = "#version 330 core";
  if (es && s.rfind(kDesktop, 0) == 0) {
    s.replace(0, std::strlen(kDesktop), "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;");
  }
  return s;
}

}  // namespace gl
