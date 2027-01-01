cmake_minimum_required(VERSION 3.20)
project(cppux_syslib_tests LANGUAGES CXX)

include(CTest)
find_package(Threads REQUIRED)

add_executable(fs-watch-test test_fs_watch.cpp)
target_include_directories(fs-watch-test PRIVATE ../include)
target_compile_features(fs-watch-test PRIVATE cxx_std_20)
target_link_libraries(fs-watch-test PRIVATE Threads::Threads)

add_executable(system-info-test test_system_backend.cpp)
target_include_directories(system-info-test PRIVATE ../include)
target_compile_features(system-info-test PRIVATE cxx_std_20)
target_link_libraries(system-info-test PRIVATE Threads::Threads)

if(WIN32)
  target_compile_definitions(fs-watch-test PRIVATE NOMINMAX)
  target_compile_definitions(system-info-test PRIVATE NOMINMAX)
elseif(APPLE)
  target_link_libraries(fs-watch-test PRIVATE "-framework CoreServices")
endif()

add_test(NAME fs-watch-test COMMAND fs-watch-test)
set_tests_properties(fs-watch-test PROPERTIES TIMEOUT 20)
add_test(NAME system-info-test COMMAND system-info-test)
set_tests_properties(system-info-test PROPERTIES TIMEOUT 20)
