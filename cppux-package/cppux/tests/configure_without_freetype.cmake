# Use a fresh cache: defaults must work without manually disabling tools.
file(REMOVE_RECURSE "${CPPUX_BINARY_DIR}")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${CPPUX_SOURCE_DIR}"
  -B "${CPPUX_BINARY_DIR}" -DCMAKE_DISABLE_FIND_PACKAGE_Freetype=TRUE
  -DCPPUX_BUILD_TESTS=OFF RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Configure without FreeType failed")
endif()
file(STRINGS "${CPPUX_BINARY_DIR}/CMakeCache.txt" tools REGEX "^CPPUX_BUILD_TOOLS:BOOL=")
if(NOT tools STREQUAL "CPPUX_BUILD_TOOLS:BOOL=OFF")
  message(FATAL_ERROR "Tools must default OFF without FreeType, got: ${tools}")
endif()
