# SDL2 + Sokol (GL 3.3 Core or WebGL2/GLES3) + Dear ImGui Display Core (rgui_core)
# Must remain strictly free of RAPIO, Boost, libpng, and direct filesystem/env I/O.

include(FetchContent)

# Fetch Dear ImGui (docking branch >= 1.92.0 required by sokol_imgui.h)
FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG        ${SDL_IMGUI_GIT_TAG}
  GIT_SHALLOW    TRUE
)

# Fetch Sokol (pinned commit)
FetchContent_Declare(
  sokol
  GIT_REPOSITORY https://github.com/floooh/sokol.git
  GIT_TAG        ${SOKOL_GIT_TAG}
)

if(EMSCRIPTEN)
  rguiFetchContentMakeAvailable(imgui sokol)
else()
  set(OpenGL_GL_PREFERENCE "GLVND")
  find_package(OpenGL REQUIRED COMPONENTS OpenGL)
  find_package(Threads REQUIRED)

  # Fetch SDL2
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    SDL2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        ${SDL2_GIT_TAG}
    GIT_SHALLOW    TRUE
  )

  rguiFetchContentMakeAvailable(SDL2 imgui sokol)
endif()

add_library(imgui_sokol_sdl STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
  sokol_impl.cpp
)
target_compile_features(imgui_sokol_sdl PUBLIC cxx_std_17)
target_compile_options(imgui_sokol_sdl PRIVATE -w)
target_include_directories(imgui_sokol_sdl PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
  ${sokol_SOURCE_DIR}
  ${sokol_SOURCE_DIR}/util
)

if(EMSCRIPTEN)
  target_compile_definitions(imgui_sokol_sdl PUBLIC
    SOKOL_GLES3
    SOKOL_IMGUI_NO_SOKOL_APP
  )
  target_compile_options(imgui_sokol_sdl PUBLIC
    "SHELL:-sUSE_SDL=2"
  )
  target_link_options(imgui_sokol_sdl PUBLIC
    "SHELL:-sUSE_SDL=2"
  )
else()
  target_compile_definitions(imgui_sokol_sdl PUBLIC
    SOKOL_GLCORE
    SOKOL_IMGUI_NO_SOKOL_APP
  )
  target_link_libraries(imgui_sokol_sdl PUBLIC
    SDL2::SDL2-static
    OpenGL::GL
    ${CMAKE_DL_LIBS}
    Threads::Threads
  )
endif()

add_library(rgui_core STATIC
  rgTypes.cpp
  rgCamera.cpp
  rgDataManager.cpp
  rgIcons.cpp
  rgPrefsDialog.cpp
  rgThemes.cpp
  rgRenderer.cpp
  rgPicking.cpp
  rgSnapshot.cpp
  rgAboutDialog.cpp
  rgApp.cpp
  rgProducts.cpp
  rgMenuToolbar.cpp
  rgDisplayPane.cpp
  rgReadout.cpp
  rgTable2D.cpp
  rgControlPanel.cpp
  rgModals.cpp
  rgVSlice.cpp
  rgVSliceExport.cpp
  rgVSliceView.cpp
  rgIsosurface.cpp
  rgTimeHeight.cpp
  rgDataTable.cpp
)
target_compile_features(rgui_core PUBLIC cxx_std_17)
target_compile_options(rgui_core PRIVATE -Wno-unused-parameter)
target_include_directories(rgui_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
)
if(EMSCRIPTEN)
  target_link_libraries(rgui_core PUBLIC
    imgui_sokol_sdl
  )
else()
  target_link_libraries(rgui_core PUBLIC
    imgui_sokol_sdl
    SDL2::SDL2-static
    OpenGL::GL
  )
endif()
