# Experimental Emscripten Dear ImGui over Leaflet overlay (moved from RAPIO/programs/RESTserver).
# Optional and OFF by default; enable via -DRGUI_BUILD_LEAFLET_EXPERIMENT=ON under Emscripten.

if(NOT DEFINED imgui_SOURCE_DIR)
  include(FetchContent)
  FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        ${SDL_IMGUI_GIT_TAG}
    GIT_SHALLOW    TRUE
  )
  rguiFetchContentMakeAvailable(imgui)
endif()

add_library(imgui_leaflet_gl3 STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_compile_features(imgui_leaflet_gl3 PUBLIC cxx_std_17)
target_compile_options(imgui_leaflet_gl3 PRIVATE -w)
target_compile_options(imgui_leaflet_gl3 PUBLIC "SHELL:-sUSE_SDL=2")
target_link_options(imgui_leaflet_gl3 PUBLIC "SHELL:-sUSE_SDL=2")
target_include_directories(imgui_leaflet_gl3 PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
)

add_executable(rgui_leaflet_experiment
  wMain.cc
  wPassthrough.cc
)
target_compile_features(rgui_leaflet_experiment PRIVATE cxx_std_17)
target_compile_options(rgui_leaflet_experiment PRIVATE
  -Wno-unused-parameter
  -Wno-unused-variable
  -Wno-unused-but-set-variable
  -Wno-shadow
)
target_link_libraries(rgui_leaflet_experiment PRIVATE imgui_leaflet_gl3)

set_target_properties(rgui_leaflet_experiment PROPERTIES
  OUTPUT_NAME "index"
  SUFFIX ".html"
  LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/web/template.html"
)
target_link_options(rgui_leaflet_experiment PRIVATE
  "SHELL:-lembind"
  "SHELL:--shell-file ${CMAKE_CURRENT_SOURCE_DIR}/web/template.html"
  "SHELL:-sUSE_SDL=2"
  "SHELL:-sFETCH=1"
)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/index.html"
  "${CMAKE_CURRENT_BINARY_DIR}/index.js"
  "${CMAKE_CURRENT_BINARY_DIR}/index.wasm"
  "${CMAKE_CURRENT_SOURCE_DIR}/web/favicon.ico"
  "${CMAKE_CURRENT_SOURCE_DIR}/web/gz_2010_us_040_00_20m.json"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/rgui/leaflet_experiment"
)

file(GLOB LEAFLET_EXP_JS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/web/js/*.js")
install(FILES ${LEAFLET_EXP_JS_FILES}
  DESTINATION "${CMAKE_INSTALL_DATADIR}/rgui/leaflet_experiment/js"
)

file(GLOB LEAFLET_EXP_CSS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/web/css/*.css")
install(FILES ${LEAFLET_EXP_CSS_FILES}
  DESTINATION "${CMAKE_INSTALL_DATADIR}/rgui/leaflet_experiment/css"
)
