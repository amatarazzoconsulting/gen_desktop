# CPPUX native component — build and test report

## Delivered native targets

- `cppux`: native C++ library (C++17), including the built-in font backend,
  headless device, DOM/widget elements, text layout, painter, and vector canvas.
- `cppux_vm_plugin`: shared library compiled from `src/vm_plugin.cpp` and linked
  to `cppux`; exports ABI 2 plugin entry points and registers 46 `cppux.canvas`
  natives with a VM host.
- `cppux-vm-adapter-tests`: C++20 adapter test proving registration,
  surface publication, and clean detachment against a mock VM host.

## Validation performed in this environment

| Build/test | Result |
|---|---|
| Dependency-free built-in-font build (`CPPUX_USE_FONTCONFIG=OFF`, `CPPUX_USE_HARFBUZZ=OFF`) | Pass |
| Default Linux configuration (X11 backend, built-in font fallback) | Pass |
| Native test executable | 32 tests pass |
| VM plugin C ABI test | all 46 registered natives directly exercised |
| VM adapter test | Pass |
| AddressSanitizer + UndefinedBehaviorSanitizer build | Pass, all 3 CTest targets |
| `cmake --install` to a clean prefix | Pass; static library, shared plugin, and headers installed |
| Font lab headless render | Pass; generated 980x760 PPM |

The native suite includes built-in element types, font fallback and metrics,
UTF-8, layout and snapping, DOM ownership/attributes/serialization, event
routing, headless rendering, path geometry, solid/linear/radial/conic/pattern
brush sampling, clipping, transforms, dash/shadow, image/icon drawing,
static-layer caching, hit regions, damage, and canvas-element callbacks.

Additional regression fixes in this continuation:

1. Corrected RGBA framebuffer channel order during alpha and blend-mode
   compositing; `surface::fill` now honors BGRA, RGBA, and A8 formats.
2. Hardened arc sweep normalization against extreme finite angle inputs and
   full-circle sweeps.
3. Changed VM `present` to snapshot the frame under the plugin lock and invoke
   the host's `publish_surface` callback after releasing that lock. A test
   re-enters the plugin from the host callback to ensure this cannot deadlock.
4. Made VM gradient natives composable: gradient calls configure the active
   brush; `fill_brush` and `stroke_brush` apply it to the current path. Added
   VM bindings for ellipse and rounded-rectangle path construction.
5. Added bounded base64 RGBA image and tinted-icon natives, with malformed
   payload and dimension checks.
6. Aligned plugin version metadata with the native library version (4.1.0).

## Explicit integration boundary

The uploaded model specifies a larger desktop widget host and a script-level
`ui.canvas` lowering. This native source implements the native canvas API and
its C ABI plugin, but the uploaded material does not include the concrete
`cppux/vm/vm.hpp` runtime or a script compiler/runtime capable of executing the
clock `.ps` sample. Therefore the mock VM adapter validates the host contract,
not a complete end-to-end application running inside that absent VM. The VM
plugin binds image/icon data through bounded base64 RGBA natives, but does not yet
bind callback-based `static_layer`/`drop_static` or accessibility semantics.
Those require callback and semantics contracts in the VM host ABI. The native
C++ API supports image/icon drawing and static layers. The platform-specific
`widget_host` layer/anchor/persistence service described in the second model is
also not implemented in this native source yet; the `gen-desktop` schema accepts
`kind: widget`, but that alone is not a functioning desktop widget host.

Platform verification here was on Linux. Windows and macOS backend sources are
included but were not cross-compiled in this environment; their native window,
font, widget-layer, and packaging behavior remains to be tested on those OSes.
