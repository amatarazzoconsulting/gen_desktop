# Building the native CPPUX component from gen-desktop

The `build` command can build CPPUX directly from a source checkout and link it
into the generated component. To include the canvas VM plugin, select VM or
hybrid script mode and request the plugin:

```sh
gen-desktop build app.yaml \
  --script-mode vm \
  --cppux-source /path/to/cppux-native \
  --build-cppux-plugin \
  --out build/app
```

`--cppux-source` builds the `cppux` CMake target, adds its public headers and
library search directory, and links the generated application against it.
`--build-cppux-plugin` additionally builds `cppux_vm_plugin`, resolves the
platform shared/import library (including multi-configuration `Release/`
outputs), and adds it to the generated VM application link.

For an already-built plugin, use `--cppux-vm-plugin /path/to/plugin` with
`--script-mode vm` or `hybrid`.

The source tree must contain `CMakeLists.txt` and `include/cppux.h`. CMake and
the selected C++ compiler are required. The native component's own test suite
should be run separately with `ctest` before deployment.

## Host integration contract

The generated VM bootstrap uses `cppux::vm_plugin::attach(vm)`. The concrete VM
must implement `register_native`, `unregister_native`, and `publish_surface`
with the signatures documented in the CPPUX `VM_PLUGIN.md`. The VM runtime
header `cppux/vm/vm.hpp` is not part of the uploaded model source, so the
mock-adapter test proves the ABI contract but cannot substitute for compiling
and running against that concrete runtime.

## Native desktop workspace host

The native library now also provides `cppux::desktop::manager` in
`<cppux/desktop.h>`. It composes app panes, draws title bars and a taskbar,
and implements focus/z-order, drag/resize, minimize, maximize, restore, show,
hide, and close. See `cppux/docs/desktop-host.md` for the API and limitations.
On Linux, the host can explicitly select the native Wayland `xdg-shell` client
or the X11/X-server client (`backend_kind::wayland` / `backend_kind::xserver`),
with headless available for deterministic tests. Win32 and Cocoa backends are
available on their native platforms. Automatic Linux selection prefers
Wayland, then X11, then headless. The Wayland source is optional at CMake time
and requires wayland-client, wayland-protocols, wayland-scanner and xkbcommon.
This is a client-side workspace, not a Wayland compositor. The uploaded source
still does not include the production VM runtime `cppux/vm/vm.hpp`, so generated
CXScript applications have not been validated end to end against that runtime.
