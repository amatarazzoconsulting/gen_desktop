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

Desktop host: cppux/include/cppux/desktop.h provides managed windows, title bars, taskbar, focus, dragging, resizing, minimize/maximize/close, Wayland and X-server selection, and headless tests. Linux builds can use the optional Wayland xdg-shell client or the X11 Xlib client. See cppux/docs/desktop-host.md. This is an in-process workspace, not an OS compositor.

`lib::ui` now links to the native desktop host and implements the controls and window lifecycle operations listed in syslibs/plugins/ui/README.md. Other catalog entries still return typed unsupported failures where no backend is implemented.

Important boundary:
The model upload does not include the concrete cppux/vm/vm.hpp runtime. The
plugin ABI and C++20 adapter are validated against a mock VM, but a final
end-to-end application must still be compiled against the actual VM runtime.
VM static-layer/accessibility callback bindings and full VM-managed asset
lifetime remain outstanding. Wayland is optional at build time and must be
verified by the CI headless-Weston job; it was not compiled in the local
container because the Wayland development dependencies were absent.
