cmake_minimum_required(VERSION 3.16)
project(CPPUX VERSION 4.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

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
  src/backends/backends.cpp
  src/backends/font_builtin.cpp
  src/backends/device_headless.cpp
  src/backends/device_remote.cpp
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
  if(PkgConfig_FOUND)
    pkg_check_modules(FREETYPE QUIET freetype2)
  endif()
  if(FREETYPE_FOUND)
    target_compile_definitions(cppux PRIVATE CPPUX_HAS_FREETYPE=1)
    target_include_directories(cppux PRIVATE ${FREETYPE_INCLUDE_DIRS})
    target_link_libraries(cppux PUBLIC ${FREETYPE_LIBRARIES})
  else()
    message(STATUS "FreeType not found: using the dependency-free builtin font backend")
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
    message(STATUS "X11 not found: building headless native backend only")
  endif()
  target_link_libraries(cppux PUBLIC rt)
endif()

if(CPPUX_USE_HARFBUZZ AND NOT WIN32)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(HB harfbuzz)
    if(HB_FOUND)
      target_compile_definitions(cppux PRIVATE CPPUX_HAS_HARFBUZZ)
      target_include_directories(cppux PRIVATE ${HB_INCLUDE_DIRS})
      target_link_libraries(cppux PUBLIC ${HB_LIBRARIES})
    endif()
  endif()
endif()

if(CPPUX_BUILD_EXAMPLES)
  foreach(ex hello font_lab custom_device)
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
