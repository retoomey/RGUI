# Standalone sibling build for RGUI (RAPIO Graphical Display Suite)
#
# Standard contained-folder build (installs into the parent directory, e.g. MRMS_YYYYMMDD):
#   ./autogen.sh
#
# Manual CMake equivalent:
#   cmake -S /path/to/MRMS_YYYYMMDD/RGUI -B /path/to/MRMS_YYYYMMDD/RGUI/BUILD \
#         -DCMAKE_INSTALL_PREFIX=/path/to/MRMS_YYYYMMDD
#   cmake --build /path/to/MRMS_YYYYMMDD/RGUI/BUILD -j$(nproc)
#   cmake --install /path/to/MRMS_YYYYMMDD/RGUI/BUILD

cmake_minimum_required(VERSION 3.16)

project(RGUI
  DESCRIPTION "RAPIO Graphical Display Suite"
  LANGUAGES CXX C
  VERSION 1.0
)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  message(STATUS "No build type selected, defaulting to 'Release'")
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type (default Release)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(RGUI_STRICT_WARNINGS "Enable strict compiler warnings" ON)
if(RGUI_STRICT_WARNINGS)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wshadow)
  endif()
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# RPATH isolation matching sibling MRMS/RAPIO builds (native ELF/Mach-O only)
if(NOT EMSCRIPTEN)
  set(RGUI_RPATH_MODE "ABSOLUTE" CACHE STRING "Default to locked binaries for multiple builds")
  include(RPathConfig)
  configure_custom_rpath(RGUI)
endif()

include(GNUInstallDirs)
include(dependencies)

if(EMSCRIPTEN)
  option(RGUI_BUILD_NATIVE "Build standalone native desktop rgui executable" OFF)
  option(RGUI_BUILD_SERVER "Build rgui_server HTTP/RAPIO backend server" OFF)
  option(RGUI_BUILD_WEB "Build WebAssembly (Emscripten/WebGL2) web client" ON)
else()
  option(RGUI_BUILD_NATIVE "Build standalone native desktop rgui executable" ON)
  option(RGUI_BUILD_SERVER "Build rgui_server HTTP/RAPIO backend server" ON)
  option(RGUI_BUILD_WEB "Build WebAssembly (Emscripten/WebGL2) web client" OFF)
endif()
option(RGUI_BUILD_LEAFLET_EXPERIMENT "Build experimental Emscripten Dear ImGui over Leaflet overlay" OFF)

if((RGUI_BUILD_NATIVE OR RGUI_BUILD_SERVER) AND NOT EMSCRIPTEN)
  # Lock RAPIO discovery strictly to the sibling CMAKE_INSTALL_PREFIX
  find_package(rapio REQUIRED
    PATHS "${CMAKE_INSTALL_PREFIX}"
    NO_DEFAULT_PATH
  )
endif()

# Suppress third-party compiler warnings during FetchContent subprojects
macro(rguiFetchContentMakeAvailable)
  get_directory_property(_rgui_saved_compile_options COMPILE_OPTIONS)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_directory_properties(PROPERTIES COMPILE_OPTIONS "-w")
  elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set_directory_properties(PROPERTIES COMPILE_OPTIONS "/w")
  endif()
  FetchContent_MakeAvailable(${ARGN})
  set_directory_properties(PROPERTIES COMPILE_OPTIONS "${_rgui_saved_compile_options}")
endmacro()

option(RGUI_BUILD_SDL_DISPLAY "Build SDL2/Sokol/Dear ImGui Display core (rgui_core)" ON)
if(RGUI_BUILD_SDL_DISPLAY)
  add_subdirectory(display)
  if(RGUI_BUILD_SERVER OR RGUI_BUILD_WEB)
    add_subdirectory(protocol)
  endif()
  if((RGUI_BUILD_NATIVE OR RGUI_BUILD_SERVER) AND NOT EMSCRIPTEN)
    add_subdirectory(native)
  endif()
  if(RGUI_BUILD_SERVER AND NOT EMSCRIPTEN)
    add_subdirectory(server)
  endif()
  if(RGUI_BUILD_WEB)
    if(NOT EMSCRIPTEN)
      message(FATAL_ERROR "RGUI_BUILD_WEB requires Emscripten (configure via ./autogen_web.sh or emcmake cmake)")
    endif()
    add_subdirectory(web)
  endif()
endif()

if(RGUI_BUILD_LEAFLET_EXPERIMENT)
  if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "RGUI_BUILD_LEAFLET_EXPERIMENT requires Emscripten (configure via ./autogen_web.sh -DRGUI_BUILD_LEAFLET_EXPERIMENT=ON or emcmake cmake)")
  endif()
  add_subdirectory(experiments/leaflet_imgui)
endif()
