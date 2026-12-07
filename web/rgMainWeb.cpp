#include "rgApp.h"
#include "rgMockWebBackend.h"
#include "rgMockWebPlatform.h"
#include "rgWebBackend.h"
#include "rgWebPlatform.h"

#include "sokol_log.h"
#include "sokol_gfx.h"
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "util/sokol_imgui.h"

#include <SDL.h>
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

namespace
{

struct WebAppContext
{
  SDL_Window* window = nullptr;
  SDL_GLContext glCtx = nullptr;
  std::unique_ptr<w2sdl::IDataBackend> backend;
  std::unique_ptr<w2sdl::IPlatform> platform;
  std::unique_ptr<w2sdl::wg_App> app;
  Uint64 prevCounter = 0;
  double perfFreq = 1.0;
  int lastW = 1280;
  int lastH = 800;
};

void syncCanvasSize(WebAppContext* ctx)
{
  double cssW = 0.0;
  double cssH = 0.0;
  if (emscripten_get_element_css_size("#canvas", &cssW, &cssH) == EMSCRIPTEN_RESULT_SUCCESS) {
    const int w = std::max(1, static_cast<int>(std::lround(cssW)));
    const int h = std::max(1, static_cast<int>(std::lround(cssH)));
    if (w != ctx->lastW || h != ctx->lastH) {
      ctx->lastW = w;
      ctx->lastH = h;
      SDL_SetWindowSize(ctx->window, w, h);
    }
  }
}

void runFrame(void* arg)
{
  auto* ctx = static_cast<WebAppContext*>(arg);
  if (!ctx || !ctx->app) return;

  syncCanvasSize(ctx);

  SDL_Event ev;
  while (SDL_PollEvent(&ev)) {
    if (!w2sdl::wg_App::shouldSuppressImGuiEvent(ev)) {
      ImGui_ImplSDL2_ProcessEvent(&ev);
    }
    if (ev.type != SDL_QUIT) {
      ctx->app->handleSDLEvent(ev);
    }
  }

  const Uint64 nowCounter = SDL_GetPerformanceCounter();
  const double rawDt = static_cast<double>(nowCounter - ctx->prevCounter) / ctx->perfFreq;
  double dt = rawDt;
  if (dt <= 0.0 || dt > 0.25) dt = 1.0 / 60.0;
  ctx->prevCounter = nowCounter;

  ctx->app->update(dt, rawDt);

  int winW = 0, winH = 0;
  int fbW = 0, fbH = 0;
  SDL_GetWindowSize(ctx->window, &winW, &winH);
  SDL_GL_GetDrawableSize(ctx->window, &fbW, &fbH);
  if (fbW <= 0) fbW = std::max(1, ctx->lastW);
  if (fbH <= 0) fbH = std::max(1, ctx->lastH);
  const float dpiScale = (winW > 0) ? (static_cast<float>(fbW) / static_cast<float>(winW)) : 1.0f;

  ImGui_ImplSDL2_NewFrame();
  simgui_new_frame({ fbW, fbH, dt, dpiScale });

  ctx->app->renderUI();
  ctx->app->renderOffscreenPanes();
  simgui_flush();

  sg_pass swapPass = {};
  swapPass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
  swapPass.action.colors[0].store_action = SG_STOREACTION_STORE;
  swapPass.action.colors[0].clear_value = { 0.08f, 0.08f, 0.10f, 1.0f };
  swapPass.swapchain.width = fbW;
  swapPass.swapchain.height = fbH;
  swapPass.swapchain.sample_count = 1;
  swapPass.swapchain.color_format = SG_PIXELFORMAT_RGBA8;
  swapPass.swapchain.depth_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  swapPass.swapchain.gl.framebuffer = 0;
  swapPass.label = "wg_swapchain_pass";

  sg_begin_pass(&swapPass);
  simgui_draw();
  sg_end_pass();
  sg_commit();

  ctx->app->processPendingSnapshot(fbW, fbH, dpiScale);

  SDL_GL_SwapWindow(ctx->window);
}

} // namespace

int main()
{
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
    return 1;
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

  double cssW = 1280.0;
  double cssH = 800.0;
  emscripten_get_element_css_size("#canvas", &cssW, &cssH);
  const int initW = std::max(320, static_cast<int>(std::lround(cssW)));
  const int initH = std::max(240, static_cast<int>(std::lround(cssH)));

  SDL_Window* window = SDL_CreateWindow(
    "RAPIO Display (rgui)",
    SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
    initW, initH,
    SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE
  );
  if (!window) {
    std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
    SDL_Quit();
    return 1;
  }

  SDL_GLContext glCtx = SDL_GL_CreateContext(window);
  if (!glCtx) {
    std::cerr << "SDL_GL_CreateContext (WebGL2 / ES 3.0) failed: " << SDL_GetError() << "\n";
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  SDL_GL_MakeCurrent(window, glCtx);

  sg_desc sgDesc = {};
  sgDesc.buffer_pool_size = 1024;
  sgDesc.image_pool_size = 512;
  sgDesc.view_pool_size = 1024;
  sgDesc.environment.defaults.color_format = SG_PIXELFORMAT_RGBA8;
  sgDesc.environment.defaults.depth_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  sgDesc.environment.defaults.sample_count = 1;
  sgDesc.logger.func = slog_func;
  sg_setup(&sgDesc);

  simgui_desc_t simguiDesc = {};
  simguiDesc.ini_filename = nullptr;
  simguiDesc.no_default_font = true;
  simguiDesc.logger.func = slog_func;
  simgui_setup(&simguiDesc);

  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::StyleColorsDark();

  std::vector<w2sdl::GuiFontChoice> fonts;
  if (ImFont* fVec = io.Fonts->AddFontDefaultVector()) {
    fonts.push_back({ "ProggyVector (Built-in Scalable)", fVec });
  }
  if (ImFont* fBmp = io.Fonts->AddFontDefaultBitmap()) {
    fonts.push_back({ "ProggyClean (Classic Pixel)", fBmp });
  }
  if (!fonts.empty()) {
    io.FontDefault = fonts.front().font;
  }

  ImGui_ImplSDL2_InitForOpenGL(window, glCtx);

  auto* ctx = new WebAppContext();
  ctx->window = window;
  ctx->glCtx = glCtx;
  ctx->lastW = initW;
  ctx->lastH = initH;

  const bool useMockMode = (EM_ASM_INT({
    try {
      var params = new URLSearchParams(window.location.search || "");
      return params.get("mock") === "1" ? 1 : 0;
    } catch (e) {
      return 0;
    }
  }) != 0);

  if (useMockMode) {
    ctx->backend = std::make_unique<w2sdl::RgMockWebBackend>();
    ctx->platform = std::make_unique<w2sdl::RgMockWebPlatform>();
  } else {
    ctx->backend = std::make_unique<w2sdl::RgWebBackend>();
    ctx->platform = std::make_unique<w2sdl::RgWebPlatform>();
  }

  ctx->app = std::make_unique<w2sdl::wg_App>(window, *ctx->backend, *ctx->platform, "", 5.0);
  ctx->app->setAvailableFonts(std::move(fonts));
  if (!ctx->app->init()) {
    std::cerr << "wg_App initialization failed.\n";
  }
  ctx->prevCounter = SDL_GetPerformanceCounter();
  ctx->perfFreq = static_cast<double>(SDL_GetPerformanceFrequency());

  EM_ASM({
    if (typeof Module !== 'undefined' && typeof Module.onRguiReady === 'function') {
      Module.onRguiReady();
    }
  });

  emscripten_set_main_loop_arg(runFrame, ctx, 0, true);
  return 0;
}
