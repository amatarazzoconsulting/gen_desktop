# CPPUX native VM canvas plugin

The plugin is built from the CPPUX native library; it is not a second renderer.
It calls `cppux::canvas::context` and publishes the rendered RGBA surface through
an explicit host callback.

## Build

```sh
cmake -S . -B build -DCPPUX_BUILD_VM_PLUGIN=ON -DCPPUX_BUILD_TESTS=ON
cmake --build build --target cppux cppux_vm_plugin
ctest --test-dir build --output-on-failure
cmake --install build --prefix /opt/cppux
```

`cppux_vm_plugin` is emitted as `cppux_vm_plugin.so` on ELF platforms and as a
platform shared library on Windows/macOS. The CMake install target installs the
plugin as well as the native library and headers.

## ABI 2 host contract

`include/cppux/plugin.h` defines the stable C boundary. A host must implement:

- `register_native(user, module, name, callback, plugin_state)`
- `unregister_native(user, module, name)`
- `publish_surface(user, handle, width, height, rgba, stride)`
- optional `log(user, level, message)`

The unregister callback must prevent future invocations and wait for in-flight
calls to finish before it returns. This is required so plugin state can be
released safely. Initialization rolls back all earlier registrations if a later
registration fails. Shutdown unregisters every native before freeing canvas
handles. Calls validate handle ownership and numeric arguments; canvas calls are
serialized per plugin state.

`include/cppux/vm_adapter.hpp` supplies a C++20 adapter for VM types exposing
`register_native`, `unregister_native`, and `publish_surface`. The `gen-desktop`
VM bootstrap generator emits `cppux::vm_plugin::attach(vm)` when
`--cppux-vm-plugin` is selected. The VM implementation itself must provide those
three methods; this source package does not contain the separate
`cppux/vm/vm.hpp` runtime, so an end-to-end build against that concrete VM remains
a host integration test, not something this plugin-only test can claim.

## Registered `cppux.canvas` native functions (46 bindings)

| Function | Arguments after canvas handle |
|---|---|
| `create` | width, height → handle |
| `destroy` | — |
| `begin` | — |
| `rect` | x, y, w, h, r, g, b [, a] |
| `circle` | cx, cy, radius, r, g, b [, a] |
| `line` | x1, y1, x2, y2, width, r, g, b [, a] |
| `path_begin` | — |
| `move_to`, `line_to` | x, y |
| `quad_to` | cx, cy, x, y |
| `cubic_to` | c1x, c1y, c2x, c2y, x, y |
| `arc` | cx, cy, radius, a0, a1 [, ccw: 0/1] |
| `path_ellipse` | cx, cy, rx, ry, rotation |
| `path_rounded_rect` | x, y, w, h, radius |
| `close` | — |
| `fill` | r, g, b, a [, evenodd: 0/1] |
| `stroke` | r, g, b, width [, a] |
| `solid_brush` | r, g, b [, a] |
| `linear_gradient` | x0, y0, x1, y1, r0, g0, b0, r1, g1, b1 |
| `radial_gradient` | c0x, c0y, r0, c1x, c1y, r1, r0, g0, b0, r1, g1, b1 |
| `conic_gradient` | cx, cy, angle, r0, g0, b0, r1, g1, b1 |
| `fill_brush` | [evenodd: 0/1] — fills the current path with the active brush |
| `stroke_brush` | [width] — strokes the current path with the active brush |
| `rounded_rect`, `stroke_rect` | geometry, radius/width, color components |
| `save`, `restore`, `reset_transform` | — |
| `translate`, `scale` | x, y / sx, sy |
| `rotate` | radians |
| `opacity` | 0..1 |
| `blend` | enum: normal=0, multiply=1, screen=2, overlay=3, add=4 |
| `shadow` | dx, dy, blur, r, g, b, a |
| `clear_shadow`, `clear`, `clip` | — / x,y,w,h / current path [, evenodd] |
| `hit` | UTF-8 id for current path |
| `hit_test` | x, y → string result |
| `invalidate` | — or x,y,w,h |
| `push_layer` | x, y, w, h [, opacity] |
| `pop_layer` | — |
| `text` | UTF-8 string, x, y, size, r, g, b |
| `image_rgba` | base64 RGBA bytes, source width/height, destination x/y/width/height [, opacity] |
| `icon_rgba` | base64 RGBA bytes, source width/height, destination x/y/width/height, tint r/g/b [, a] |
| `present` | —; calls host `publish_surface` |

Gradient calls set the canvas' active brush; `fill_brush` and `stroke_brush`
apply that brush to the current path. This mirrors the native API's
brush-then-paint model rather than painting an implicit full-canvas rectangle.

The VM binding covers path construction (including ellipse and rounded-rect),
solid and gradient brushes, fill/stroke, RGBA image and tinted-icon drawing,
transforms, clipping, text, hit-testing, layers, invalidation, and presentation. VM-managed image/icon byte
assets, callback-based `static_layer`/`drop_static`, and accessibility
`semantics` are not bound yet: those require explicit asset-lifetime and
callback/semantics contracts in the host ABI. The native C++ canvas API does
provide image/icon drawing and static layers.

## Tests

- `cppux-tests`: native value, color, UTF-8, backend registry, builtin font,
  text layout, DOM elements, event routing, headless rendering, canvas geometry,
  brushes, clipping, transforms, damage, hit regions, and canvas element bounds.
- `cppux-vm-plugin-tests`: loads the built shared object through the C ABI,
  exercises all 46 registered natives, verifies re-entrant surface publication,
  rejects bad arguments/duplicate handles, and verifies registration rollback
  and shutdown.
- `cppux-vm-adapter-tests`: attaches/detaches a mock C++20 VM and checks native
  registration/unregistration and surface publication.
