# Shared JSON and binary wire-format codec for rgui_server and rgui_web

add_library(rgui_protocol STATIC
  rgJson.cpp
  rgWireCodec.cpp
)
target_compile_features(rgui_protocol PUBLIC cxx_std_17)
target_compile_options(rgui_protocol PRIVATE -Wno-unused-parameter)
target_include_directories(rgui_protocol PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(rgui_protocol PUBLIC
  rgui_core
)

if(EMSCRIPTEN)
  target_compile_options(rgui_protocol PUBLIC "SHELL:-sUSE_ZLIB=1")
  target_link_options(rgui_protocol PUBLIC "SHELL:-sUSE_ZLIB=1")
else()
  find_package(ZLIB REQUIRED)
  target_link_libraries(rgui_protocol PRIVATE ZLIB::ZLIB)
endif()
