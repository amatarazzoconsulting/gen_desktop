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
