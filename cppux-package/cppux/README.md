# CPPUX 4.1.0 — native C++ UI and vector canvas

This source tree builds the native CPPUX library and its optional native VM
canvas plugin. It is based on the uploaded CPPUX native model and the separate
canvas/widget API sketch.

## Build and test

```sh
cmake -S . -B build \
  -DCPPUX_BUILD_VM_PLUGIN=ON \
  -DCPPUX_BUILD_TESTS=ON \
  -DCPPUX_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix ./install
```

For a dependency-free built-in font/headless build:

```sh
cmake -S . -B build-builtin \
  -DCPPUX_USE_FONTCONFIG=OFF \
  -DCPPUX_USE_HARFBUZZ=OFF \
  -DCPPUX_BUILD_VM_PLUGIN=ON
cmake --build build-builtin --parallel
ctest --test-dir build-builtin --output-on-failure
```

See `BUILD_AND_TEST_REPORT.md` for the validation matrix and known integration
boundaries. See `VM_PLUGIN.md` for the plugin ABI and all 46 native bindings.
