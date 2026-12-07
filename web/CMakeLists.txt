# Emscripten WebAssembly + WebGL2 client target (rgui.wasm / rgui.js / index.html)

add_executable(rgui_web
  rgMainWeb.cpp
  rgMockWebBackend.cpp
  rgMockWebPlatform.cpp
  rgWebBackend.cpp
  rgWebPlatform.cpp
)
target_compile_features(rgui_web PRIVATE cxx_std_17)
target_compile_options(rgui_web PRIVATE -Wno-unused-parameter)
target_link_libraries(rgui_web PRIVATE
  rgui_core
  rgui_protocol
)

set_target_properties(rgui_web PROPERTIES
  OUTPUT_NAME "rgui"
  SUFFIX ".html"
  LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shell.html"
)

target_link_options(rgui_web PRIVATE
  "SHELL:-sUSE_SDL=2"
  "SHELL:-sUSE_WEBGL2=1"
  "SHELL:-sMIN_WEBGL_VERSION=2"
  "SHELL:-sMAX_WEBGL_VERSION=2"
  "SHELL:-sFULL_ES3=1"
  "SHELL:-sFETCH=1"
  "SHELL:-sALLOW_MEMORY_GROWTH=1"
  "SHELL:-sINITIAL_MEMORY=67108864"
  "SHELL:-sMAXIMUM_MEMORY=1073741824"
  "SHELL:-sSTACK_SIZE=2097152"
  "SHELL:--shell-file ${CMAKE_CURRENT_SOURCE_DIR}/shell.html"
)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/rgui.html"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/rgui/web"
  RENAME "index.html"
)
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/rgui.js"
  "${CMAKE_CURRENT_BINARY_DIR}/rgui.wasm"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/rgui/web"
)
