#include "rgApp.h"
#include "rgNativeBackend.h"
#include "rgNativePlatform.h"

#include "sokol_log.h"
#include "sokol_gfx.h"
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "util/sokol_imgui.h"

#include <rError.h>
#include <rRAPIOProgram.h>

#include <SDL.h>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{

bool fileIsReadable(const char* path)
{
  if (!path || !*path) return false;
  std::ifstream ifs(path, std::ios::binary);
  return ifs.good();
}

void tryRegisterSystemFont(ImFontAtlas* atlas,
                           std::vector<w2sdl::GuiFontChoice>& out,
                           const char* label,
                           std::initializer_list<const char*> candidates)
{
  for (const char* path : candidates) {
    if (fileIsReadable(path)) {
      ImFont* f = atlas->AddFontFromFileTTF(path, 0.0f);
      if (f) {
        out.push_back({ label, f });
        return;
      }
    }
  }
}

class RguiProgram final : public rapio::RAPIOProgram
{
public:
  RguiProgram() : rapio::RAPIOProgram("rgui") {}

  void declareOptions(rapio::RAPIOOptions& o) override
  {
    o.setDescription("RAPIO Graphical Display (SDL2 / Sokol / Dear ImGui)");
    o.setAuthors("RGUI / RAPIO");
    o.optional("c", "", "WG/RGUI preference file (default ~/.wgpref)");
    o.optional("p", "5", "Source polling interval in seconds");
  }

  void processOptions(rapio::RAPIOOptions& o) override
  {
    myCustomPref = o.getString("c");
    const std::string pStr = o.getString("p");
    if (!pStr.empty()) {
      char* endPtr = nullptr;
      const double v = std::strtod(pStr.c_str(), &endPtr);
      if (endPtr != pStr.c_str() && *endPtr == '\0' && v > 0.1) {
        myPollSec = v;
      }
    }
  }

  void execute() override
  {
    // Prevent WM close button from synthesizing SDL_QUIT so we can show "Save current settings?"
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
      fLogSevere("SDL_Init failed: {}", SDL_GetError());
      return;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    SDL_Window* window = SDL_CreateWindow(
      "RAPIO Display (rgui)",
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      1400, 950,
      SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI
    );
    if (!window) {
      fLogSevere("SDL_CreateWindow failed: {}", SDL_GetError());
      SDL_Quit();
      return;
    }

    SDL_GLContext glCtx = SDL_GL_CreateContext(window);
    if (!glCtx) {
      fLogSevere("SDL_GL_CreateContext (3.3 Core) failed: {}", SDL_GetError());
      SDL_DestroyWindow(window);
      SDL_Quit();
      return;
    }
    SDL_GL_MakeCurrent(window, glCtx);
    SDL_GL_SetSwapInterval(1);

    // Initialize Sokol GFX
    sg_desc sgDesc = {};
    sgDesc.buffer_pool_size = 1024;
    sgDesc.image_pool_size = 512;
    sgDesc.view_pool_size = 1024;
    sgDesc.environment.defaults.color_format = SG_PIXELFORMAT_RGBA8;
    sgDesc.environment.defaults.depth_format = SG_PIXELFORMAT_DEPTH_STENCIL;
    sgDesc.environment.defaults.sample_count = 1;
    sgDesc.logger.func = slog_func;
    sg_setup(&sgDesc);

    // Initialize Sokol ImGui (creates ImGui context)
    simgui_desc_t simguiDesc = {};
    simguiDesc.ini_filename = nullptr;
    simguiDesc.no_default_font = true;
    simguiDesc.logger.func = slog_func;
    simgui_setup(&simguiDesc);

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();

    // Register selectable Dear ImGui fonts (1.92 dynamic scaling atlas)
    std::vector<w2sdl::GuiFontChoice> fonts;
    if (ImFont* fVec = io.Fonts->AddFontDefaultVector()) {
      fonts.push_back({ "ProggyVector (Built-in Scalable)", fVec });
    }
    if (ImFont* fBmp = io.Fonts->AddFontDefaultBitmap()) {
      fonts.push_back({ "ProggyClean (Classic Pixel)", fBmp });
    }
    tryRegisterSystemFont(io.Fonts, fonts, "DejaVu Sans", {
      "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
    });
    tryRegisterSystemFont(io.Fonts, fonts, "Liberation Sans", {
      "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"
    });
    tryRegisterSystemFont(io.Fonts, fonts, "Droid Sans", {
      "/usr/share/fonts/google-droid-sans-fonts/DroidSans.ttf",
      "/usr/share/fonts/truetype/droid/DroidSans.ttf"
    });
    if (!fonts.empty()) {
      io.FontDefault = fonts.front().font;
    }

    ImGui_ImplSDL2_InitForOpenGL(window, glCtx);

    w2sdl::RgNativeBackend backend;
    w2sdl::RgNativePlatform platform;
    w2sdl::wg_App app(window, backend, platform, myCustomPref, myPollSec);
    app.setAvailableFonts(std::move(fonts));
    if (!app.init()) {
      fLogSevere("wg_App initialization failed.");
    }

    Uint64 prevCounter = SDL_GetPerformanceCounter();
    const double perfFreq = static_cast<double>(SDL_GetPerformanceFrequency());

    bool running = true;
    while (running && !app.shouldQuit()) {
      SDL_Event ev;
      while (SDL_PollEvent(&ev)) {
        if (!w2sdl::wg_App::shouldSuppressImGuiEvent(ev)) {
          ImGui_ImplSDL2_ProcessEvent(&ev);
        }
        if (ev.type == SDL_QUIT) {
          running = false;
        } else if (ev.type == SDL_WINDOWEVENT &&
                   ev.window.event == SDL_WINDOWEVENT_CLOSE &&
                   ev.window.windowID == SDL_GetWindowID(window)) {
          app.requestClosePrompt();
        } else {
          app.handleSDLEvent(ev);
        }
      }

      Uint64 nowCounter = SDL_GetPerformanceCounter();
      const double rawDt = static_cast<double>(nowCounter - prevCounter) / perfFreq;
      double dt = rawDt;
      if (dt <= 0.0 || dt > 0.25) dt = 1.0 / 60.0;
      prevCounter = nowCounter;

      app.update(dt, rawDt);

      int winW = 0, winH = 0;
      int fbW = 0, fbH = 0;
      SDL_GetWindowSize(window, &winW, &winH);
      SDL_GL_GetDrawableSize(window, &fbW, &fbH);
      if (fbW <= 0) fbW = 1;
      if (fbH <= 0) fbH = 1;
      float dpiScale = (winW > 0) ? (static_cast<float>(fbW) / static_cast<float>(winW)) : 1.0f;

      ImGui_ImplSDL2_NewFrame();
      simgui_new_frame({ fbW, fbH, dt, dpiScale });

      app.renderUI();
      app.renderOffscreenPanes();

      // simgui_flush() calls ImGui::Render() and uploads GPU buffers BEFORE swapchain pass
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

      app.processPendingSnapshot(fbW, fbH, dpiScale);

      SDL_GL_SwapWindow(window);
    }

    app.shutdown();
    ImGui_ImplSDL2_Shutdown();
    simgui_shutdown();
    sg_shutdown();

    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(window);
    SDL_Quit();
  }

private:
  std::string myCustomPref;
  double myPollSec = 5.0;
};

} // namespace

int main(int argc, char* argv[])
{
  std::vector<std::string> argStrings;
  argStrings.reserve(static_cast<size_t>(argc));
  for (int i = 0; i < argc; ++i) {
    std::string s = argv[i] ? argv[i] : "";
    if (i > 0 && s == "-h") {
      s = "--help";
    }
    argStrings.push_back(std::move(s));
  }

  std::vector<char*> argPtrs;
  argPtrs.reserve(argStrings.size());
  for (auto& s : argStrings) {
    argPtrs.push_back(s.data());
  }

  RguiProgram prog;
  prog.executeFromArgs(static_cast<int>(argPtrs.size()), argPtrs.data());
  return 0;
}
