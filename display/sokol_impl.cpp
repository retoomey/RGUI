#define SOKOL_IMPL
#ifdef __EMSCRIPTEN__
  #ifndef SOKOL_GLES3
    #define SOKOL_GLES3
  #endif
#else
  #ifndef SOKOL_GLCORE
    #define SOKOL_GLCORE
  #endif
#endif
#ifndef SOKOL_IMGUI_NO_SOKOL_APP
  #define SOKOL_IMGUI_NO_SOKOL_APP
#endif

#include "sokol_log.h"
#include "sokol_gfx.h"
#include "imgui.h"
#include "util/sokol_imgui.h"
