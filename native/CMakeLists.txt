# Native desktop backend, RAPIO adapter, and rgui executable

add_library(rgui_rapio_service STATIC
  rgRapioService.cpp
  rgPrefsNative.cpp
)
target_compile_features(rgui_rapio_service PUBLIC cxx_std_17)
target_compile_options(rgui_rapio_service PRIVATE -Wno-unused-parameter)
target_include_directories(rgui_rapio_service PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(rgui_rapio_service PUBLIC
  rgui_core
  rapio::rapio
)

if(RGUI_BUILD_NATIVE)
  find_package(PNG REQUIRED)

  add_executable(rgui
    rgMain.cpp
    rgNativeBackend.cpp
    rgNativePlatform.cpp
  )
  target_compile_features(rgui PRIVATE cxx_std_17)
  target_compile_options(rgui PRIVATE -Wno-unused-parameter)
  target_link_libraries(rgui PRIVATE
    rgui_core
    rgui_rapio_service
    rapio::rapio
    PNG::PNG
  )

  install(TARGETS rgui DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
