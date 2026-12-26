cmake_minimum_required(VERSION 3.16)
project(CPPUX VERSION 4.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Freetype QUIET)
option(CPPUX_BUILD_TOOLS "Build gen_font (requires FreeType)" ${Freetype_FOUND})
option(CPPUX_USE_FREETYPE "Enable FreeType runtime backend" ON)

option(CPPUX_BUILD_EXAMPLES "Build examples" ON)
option(CPPUX_BUILD_TESTS    "Build tests"    ON)
option(CPPUX_USE_HARFBUZZ   "Complex shaping via HarfBuzz" ON)
option(CPPUX_USE_FONTCONFIG "Font discovery via fontconfig" ON)
option(CPPUX_BUILD_VM_PLUGIN "Build the CPPUX native VM canvas plugin" ON)

set(CPPUX_SOURCES
  src/text/font_manager.cpp
  src/text/layout.cpp
  src/render/painter.cpp
  src/canvas.cpp
  src/element.cpp
  src/client.cpp
  src/desktop.cpp
  src/backends/backends.cpp
  src/backends/font_builtin.cpp
  src/backends/font_native.cpp
  src/backends/device_headless.cpp
  src/backends/device_remote.cpp
  src/backends/device_wayland.cpp
)

if(WIN32)
  list(APPEND CPPUX_SOURCES src/backends/font_dwrite.cpp src/backends/font_gdi.cpp
                            src/backends/device_win32.cpp)
elseif(APPLE)
  enable_language(OBJCXX)
  list(APPEND CPPUX_SOURCES src/backends/font_coretext.mm src/backends/device_cocoa.mm
                            src/backends/font_freetype.cpp)
else()
  list(APPEND CPPUX_SOURCES src/backends/font_freetype.cpp src/backends/device_x11.cpp)
endif()

add_library(cppux ${CPPUX_SOURCES})
add_library(cppux::cppux ALIAS cppux)
target_include_directories(cppux PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_compile_definitions(cppux PRIVATE cppux_EXPORTS)
if(BUILD_SHARED_LIBS)
  target_compile_definitions(cppux PUBLIC CPPUX_SHARED)
endif()

find_package(Threads REQUIRED)
target_link_libraries(cppux PUBLIC Threads::Threads)

if(WIN32)
  target_link_libraries(cppux PUBLIC dwrite gdi32 user32 gdiplus shcore)
elseif(APPLE)
  target_link_libraries(cppux PUBLIC "-framework CoreText" "-framework CoreGraphics"
                                     "-framework Foundation" "-framework AppKit")
else()
  find_package(PkgConfig QUIET)
  if(CPPUX_USE_FREETYPE AND Freetype_FOUND)
    target_compile_definitions(cppux PRIVATE CPPUX_HAS_FREETYPE=1)
    target_link_libraries(cppux PUBLIC Freetype::Freetype)
  else()
    message(STATUS "FreeType runtime disabled/unavailable: native + builtin fonts only")
  endif()
  if(CPPUX_USE_FONTCONFIG AND PkgConfig_FOUND)
    pkg_check_modules(FC fontconfig)
    if(FC_FOUND)
      target_compile_definitions(cppux PRIVATE CPPUX_HAS_FONTCONFIG)
      target_include_directories(cppux PRIVATE ${FC_INCLUDE_DIRS})
      target_link_libraries(cppux PUBLIC ${FC_LIBRARIES})
    endif()
  endif()
  if(PkgConfig_FOUND)
    pkg_check_modules(X11 QUIET x11)
  endif()
  if(X11_FOUND)
    target_compile_definitions(cppux PRIVATE CPPUX_HAS_X11=1)
    target_include_directories(cppux PRIVATE ${X11_INCLUDE_DIRS})
    target_link_libraries(cppux PUBLIC ${X11_LIBRARIES})
  else()
    message(STATUS "X11 not found: X-server backend will be unavailable")
  endif()

  # Wayland is an optional native client backend. xdg-shell protocol glue is
  # generated from the system wayland-protocols package at configure time.
  if(PkgConfig_FOUND)
    pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
    pkg_check_modules(XKBCOMMON QUIET IMPORTED_TARGET xkbcommon)
    pkg_check_modules(WAYLAND_PROTOCOLS QUIET wayland-protocols)
  endif()
  find_program(WAYLAND_SCANNER_EXECUTABLE wayland-scanner)
  if(WAYLAND_CLIENT_FOUND AND XKBCOMMON_FOUND AND WAYLAND_PROTOCOLS_FOUND AND WAYLAND_SCANNER_EXECUTABLE)
    pkg_get_variable(WAYLAND_PROTOCOLS_PKGDATADIR wayland-protocols pkgdatadir)
    set(XDG_SHELL_XML "${WAYLAND_PROTOCOLS_PKGDATADIR}/stable/xdg-shell/xdg-shell.xml")
    if(EXISTS "${XDG_SHELL_XML}")
      set(WAYLAND_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/wayland-protocols")
      file(MAKE_DIRECTORY "${WAYLAND_GENERATED_DIR}")
      add_custom_command(
        OUTPUT "${WAYLAND_GENERATED_DIR}/xdg-shell-client-protocol.h"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header "${XDG_SHELL_XML}" "${WAYLAND_GENERATED_DIR}/xdg-shell-client-protocol.h"
        DEPENDS "${XDG_SHELL_XML}" VERBATIM)
      add_custom_command(
        OUTPUT "${WAYLAND_GENERATED_DIR}/xdg-shell-protocol.c"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code "${XDG_SHELL_XML}" "${WAYLAND_GENERATED_DIR}/xdg-shell-protocol.c"
        DEPENDS "${XDG_SHELL_XML}" VERBATIM)
      target_sources(cppux PRIVATE "${WAYLAND_GENERATED_DIR}/xdg-shell-protocol.c"
                                   "${WAYLAND_GENERATED_DIR}/xdg-shell-client-protocol.h")
      target_include_directories(cppux PRIVATE "${WAYLAND_GENERATED_DIR}")
      target_compile_definitions(cppux PRIVATE CPPUX_HAS_WAYLAND=1)
      target_link_libraries(cppux PUBLIC PkgConfig::WAYLAND_CLIENT PkgConfig::XKBCOMMON)
      message(STATUS "Wayland client backend enabled (xdg-shell + xkbcommon)")
    else()
      message(STATUS "Wayland disabled: xdg-shell.xml not found at ${XDG_SHELL_XML}")
    endif()
  else()
    message(STATUS "Wayland disabled: requires wayland-client, wayland-protocols, wayland-scanner, and xkbcommon")
  endif()
  target_link_libraries(cppux PUBLIC rt)
endif()

if(CPPUX_USE_HARFBUZZ AND CPPUX_USE_FREETYPE AND Freetype_FOUND AND NOT WIN32)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(HB IMPORTED_TARGET harfbuzz)
    if(HB_FOUND)
      target_compile_definitions(cppux PRIVATE CPPUX_HAS_HARFBUZZ)
      target_link_libraries(cppux PUBLIC PkgConfig::HB)
    endif()
  endif()
endif()

if(CPPUX_BUILD_TOOLS)
  if(NOT Freetype_FOUND)
    message(FATAL_ERROR "gen_font requires FreeType development files; install them or set CPPUX_BUILD_TOOLS=OFF")
  endif()
  add_executable(gen_font tools/gen_font.cpp)
  target_include_directories(gen_font PRIVATE include)
  target_link_libraries(gen_font PRIVATE Freetype::Freetype)
  install(TARGETS gen_font RUNTIME DESTINATION bin)
endif()

if(CPPUX_BUILD_EXAMPLES)
  foreach(ex hello font_lab custom_device desktop_shell)
    add_executable(cppux-${ex} examples/${ex}.cpp)
    target_link_libraries(cppux-${ex} PRIVATE cppux)
  endforeach()
endif()

if(CPPUX_BUILD_VM_PLUGIN)
  add_library(cppux_vm_plugin SHARED src/vm_plugin.cpp)
  target_link_libraries(cppux_vm_plugin PRIVATE cppux)
  target_include_directories(cppux_vm_plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  set_target_properties(cppux_vm_plugin PROPERTIES PREFIX "" OUTPUT_NAME "cppux_vm_plugin")
endif()

if(CPPUX_BUILD_TESTS)
  enable_testing()
  add_test(NAME configure-without-freetype
    COMMAND ${CMAKE_COMMAND}
      -DCPPUX_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
      -DCPPUX_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/no-freetype
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/configure_without_freetype.cmake)
  add_executable(gen-font-atlas-tests tests/test_font_atlas.cpp)
  add_test(NAME gen-font-atlas-tests COMMAND gen-font-atlas-tests)
  if(CPPUX_BUILD_TOOLS)
    set(CPPUX_TEST_FONT "" CACHE FILEPATH "TTF/OTF used for gen_font round-trip tests")
    if(NOT CPPUX_TEST_FONT)
      find_file(CPPUX_DEJAVU_FONT DejaVuSans.ttf PATHS /usr/share/fonts/truetype/dejavu /usr/share/fonts/dejavu)
      if(CPPUX_DEJAVU_FONT)
        set(CPPUX_TEST_FONT "${CPPUX_DEJAVU_FONT}")
      endif()
    endif()
    if(CPPUX_TEST_FONT)
      add_executable(cppux-native-font-tests tests/test_native_font.cpp)
      target_link_libraries(cppux-native-font-tests PRIVATE cppux)
      if(CPPUX_USE_FREETYPE AND Freetype_FOUND AND UNIX AND NOT APPLE)
        add_executable(cppux-freetype-metrics-tests tests/test_freetype_metrics.cpp)
        target_link_libraries(cppux-freetype-metrics-tests PRIVATE cppux Freetype::Freetype)
        add_test(NAME cppux-freetype-metrics-tests COMMAND cppux-freetype-metrics-tests "${CPPUX_TEST_FONT}")
      endif()
      add_test(NAME gen-font-convert COMMAND gen_font "${CPPUX_TEST_FONT}" --sizes 12,16,32 --ranges U+0020-007E --charset "éΩ" --output "${CMAKE_CURRENT_BINARY_DIR}/test.cxf")
      set_tests_properties(gen-font-convert PROPERTIES FIXTURES_SETUP native_font)
      add_test(NAME gen-font-info COMMAND gen_font --info "${CMAKE_CURRENT_BINARY_DIR}/test.cxf")
      add_test(NAME cppux-native-font-tests COMMAND cppux-native-font-tests "${CMAKE_CURRENT_BINARY_DIR}/test.cxf" "${CPPUX_TEST_FONT}" "${CMAKE_CURRENT_BINARY_DIR}/native-font.ppm")
      set_tests_properties(gen-font-info cppux-native-font-tests PROPERTIES FIXTURES_REQUIRED native_font)
      add_test(NAME gen-font-invalid-size COMMAND gen_font "${CPPUX_TEST_FONT}" --sizes 0 --output invalid.cxf)
      add_test(NAME gen-font-invalid-range COMMAND gen_font "${CPPUX_TEST_FONT}" --ranges U+D800-DFFF --output invalid.cxf)
      set_tests_properties(gen-font-invalid-size gen-font-invalid-range PROPERTIES WILL_FAIL TRUE)
    else()
      message(WARNING "Native font tests skipped: install DejaVu Sans or set CPPUX_TEST_FONT")
    endif()
  endif()
  add_executable(cppux-tests tests/test_all.cpp)
  target_link_libraries(cppux-tests PRIVATE cppux)
  add_test(NAME cppux-tests COMMAND cppux-tests)
  if(CPPUX_BUILD_VM_PLUGIN)
    add_executable(cppux-vm-plugin-tests tests/test_vm_plugin.cpp)
    target_include_directories(cppux-vm-plugin-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    if(UNIX AND NOT APPLE)
      target_link_libraries(cppux-vm-plugin-tests PRIVATE ${CMAKE_DL_LIBS})
    endif()
    add_test(NAME cppux-vm-plugin-tests COMMAND cppux-vm-plugin-tests $<TARGET_FILE:cppux_vm_plugin>)
    add_executable(cppux-vm-adapter-tests tests/test_vm_adapter.cpp)
    target_include_directories(cppux-vm-adapter-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_features(cppux-vm-adapter-tests PRIVATE cxx_std_20)
    target_link_libraries(cppux-vm-adapter-tests PRIVATE cppux_vm_plugin)
    add_test(NAME cppux-vm-adapter-tests COMMAND cppux-vm-adapter-tests)
  endif()
endif()

install(TARGETS cppux ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
if(CPPUX_BUILD_VM_PLUGIN)
  install(TARGETS cppux_vm_plugin LIBRARY DESTINATION lib RUNTIME DESTINATION bin ARCHIVE DESTINATION lib)
endif()
install(DIRECTORY include/ DESTINATION include)

message(STATUS "")
message(STATUS "CPPUX ${PROJECT_VERSION} — ${CMAKE_SYSTEM_NAME}")
message(STATUS "  font backends : builtin$<$<BOOL:${WIN32}>: directwrite gdi>")
message(STATUS "  tests         : ${CPPUX_BUILD_TESTS}")
message(STATUS "")
