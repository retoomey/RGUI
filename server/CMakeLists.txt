# rgui_server: HTTP/RAPIO backend server serving rgui_web and /api/*

add_executable(rgui_server
  rgServerMain.cpp
  rgServer.cpp
)
target_compile_features(rgui_server PRIVATE cxx_std_17)
target_compile_options(rgui_server PRIVATE -Wno-unused-parameter)
target_compile_definitions(rgui_server PRIVATE
  RGUI_DEFAULT_WEBROOT="${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/rgui/web"
)
target_link_libraries(rgui_server PRIVATE
  rgui_protocol
  rgui_rapio_service
  rgui_core
  rapio::rapio
)

install(TARGETS rgui_server DESTINATION ${CMAKE_INSTALL_BINDIR})
