CPPUX native integration package

Contents:
- cppux/: CPPUX native C++ library, canvas/vector renderer, 46-native VM plugin,
  examples, headers, and tests.
- gen-desktop/: generator with --cppux-source and --build-cppux-plugin build
  integration, including multi-config library path resolution.
- patches/: incremental unified diff for the gen-desktop integration changes.

Build CPPUX:
  cd cppux
  cmake -S . -B build -DCPPUX_BUILD_VM_PLUGIN=ON -DCPPUX_BUILD_TESTS=ON
  cmake --build build --parallel
  ctest --test-dir build --output-on-failure

Build CPPUX through gen-desktop:
  gen-desktop build app.yaml --script-mode vm \
    --cppux-source /path/to/cppux --build-cppux-plugin --out build/app

Important boundary:
The model upload does not include the concrete cppux/vm/vm.hpp runtime. The
plugin ABI and C++20 adapter are validated against a mock VM, but a final
end-to-end application must still be compiled against the actual VM runtime.
The native widget_host desktop layer/anchor/persistence service and VM
static-layer/accessibility callback bindings remain unimplemented.
