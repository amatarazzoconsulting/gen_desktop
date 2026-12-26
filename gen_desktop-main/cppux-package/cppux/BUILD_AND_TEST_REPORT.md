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
| Native test executable | 50 test cases pass (including 7 desktop-host tests) |
| VM plugin C ABI test | all 46 registered natives directly exercised |
| VM adapter test | Pass |
| AddressSanitizer + UndefinedBehaviorSanitizer build | Pass, all 5 CTest targets in the sanitized native run |
| `cmake --install` to a clean prefix | Pass; static library, shared plugin, and headers installed |
| Font lab headless render | Pass; generated 980x760 PPM |

The native suite includes desktop workspace window lifecycle, title-bar actions, drag/resize, focus, taskbar behavior, and callback-safe self-close; built-in element types, font fallback and metrics,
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

## P0/P1 desktop and system-library continuation

The native API now exposes `cppux::desktop::backend_kind::wayland` and
`backend_kind::xserver` (`x11` remains an enum alias). The string overload
accepts `"wayland"`, `"xserver"`, and `"x11"`. Explicit backend requests fail
strictly when unavailable; Linux automatic selection prefers Wayland, then
X11, then headless.

- The X-server backend is the existing Xlib client and is runtime-tested under
  Xvfb. It emits pointer, wheel, keyboard, focus, resize, close and UTF-8 text
  events (using XIM/Xutf8 when available).
- An optional Wayland `xdg-shell` client uses shared-memory ARGB buffers and
  xkbcommon for keyboard translation. It supports pointer/keyboard events,
  resize, close, and title setting. It is a Wayland client, not a compositor.
- Wayland is enabled at CMake configure time only when `wayland-client`,
  `wayland-protocols`, `wayland-scanner`, and `xkbcommon` are present. This
  container did not have those packages, so the Wayland source was not compiled
  or run here. CI now installs those packages, starts headless Weston and Xvfb, and sets
  `CPPUX_REQUIRE_WAYLAND=1` / `CPPUX_REQUIRE_XSERVER=1`; the native integration
test fails if either display backend is not built and reachable. The actual
  hosted CI result remains pending until that workflow runs.
- `lib::ui` is linked to the native `cppux` target and now implements its
  documented subset: column/row/grid/stack/flow/scroll/spacer; label/button/
  textfield/toggle/checkbox/radio-group/slider/panel; focus traversal, radio
  keyboard handling, scrolling, and managed-window lifecycle methods.
- The system service adapters have concrete bounded implementations for local
  AI JSONL, ffplay playback, POSIX TTS, and optional ALSA MIDI. Their exact
  capabilities and unsupported methods are listed in the generated per-plugin
  READMEs. Stateful audio, speech, and MIDI calls are serialized to protect
  process and sequencer handles from concurrent script requests.

## Current validation for the continuation

| Check | Result |
|---|---|
| Native CPPUX test executable | 50 passed, 0 failed; run with Xvfb active and `CPPUX_REQUIRE_XSERVER=1` |
| Native CTest | 5/5 targets pass with Xvfb active |
| Full system-library build | 28/28 plugin targets built |
| Plugin ABI smoke | 28/28 shared libraries loaded and answered ABI/lifecycle calls |
| Priority backend integration | 7/7 tests pass (AI request/response and send/response deadlines, audio argv/volume/stop, MIDI capability handling, TTS argv, UI controls and window lifecycle) |
| Linux backend suite | 24 passed, 1 skipped (no `vcan` interface) |
| Python generator suite | 32/32 tests pass |
| Platform evidence tests | 4/4 tests pass |
| Wayland compile/runtime | Not locally verified; dependencies unavailable, CI installs them and runs headless Weston |
| FreeType `gen_font` end-to-end | Not verified in this environment; FreeType development files absent |
| Windows/macOS native builds | Not verified on native runners in this run |

The full production `cppux/vm/vm.hpp` runtime is still absent from the uploaded
source snapshot. The native C++ API and system-library plugin are usable in the
provided tests, but a generated CXScript application has not been executed
end-to-end against that production runtime. The workspace is an in-process
client-side shell, not an OS-level process/window manager or Wayland
compositor.
