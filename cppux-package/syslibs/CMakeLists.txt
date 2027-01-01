# Convenience wrapper: build the whole CPPUX system-library tree with
#   cmake -S . -B build && cmake --build build
cmake_minimum_required(VERSION 3.16)
project(cppux_syslibs_wrapper LANGUAGES CXX)
add_subdirectory(plugins)
