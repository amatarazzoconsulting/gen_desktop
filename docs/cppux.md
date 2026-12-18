<!-- docs/cppux.md -->
# CPPUX 4.1 — Native C++ Library Reference

The native library in `cppux-package/cppux/` implements the UI and rendering side of the CPPUX contract: a DOM-style element tree, a multiplexed font/text system, CPU painting, a vector canvas, pluggable device backends, and an optional VM canvas plugin. It builds as **C++17** (the VM adapter and its test use C++20) and reports version **4.1.0** (`cppux::CPPUX_VERSION`). MIT licensed.

This document replaces the former 4.1 source listing; the headers under `include/cppux/` are authoritative. The canvas API has its own reference ([vector_graphics.md](vector_graphics.md)); the plugin's 46 VM bindings are in [vector_graphics_usage.md](vector_graphics_usage.md).

## 1. Architecture

```
cppux.h ── single client include
 ├─ platform.h            OS detection, CPPUX_API export, version
 ├─ common.h              units/value/color, events, keys, geometry, IPC types
 ├─ backend/registry.h    generic priority-ordered backend registry
 ├─ backend/device.h      surface / device_window / device_backend
 ├─ text/utf8.h           UTF-8 indexing/encoding + character classes
 ├─ text/font.h           render_options, font contracts (face/backend)
 ├─ text/font_manager.h   backend multiplexing, fallback chains, caches
 ├─ text/layout.h         line breaking + glyph placement + snapping
 ├─ render/painter.h      CPU painter over a surface
 ├─ canvas.h              vector canvas (paths, brushes, state, layers)
 ├─ element.h             DOM: style, typed attributes, elements, arena
 └─ client.h              client_app lifecycle
plugin.h / vm_adapter.hpp  ABI-2 C boundary + C++20 VM adapter (plugin side)
```

Sources mirror this: `src/canvas.cpp`, `src/element.cpp`, `src/client.cpp`, `src/render/painter.cpp`, `src/text/{font_manager,layout}.cpp`, and `src/backends/` (builtin font, headless, remote, X11, Win32, Cocoa devices; FreeType, DirectWrite, GDI, CoreText fonts). `src/vm_plugin.cpp` builds the separate `cppux_vm_plugin` shared library.

**Design rule:** optional capabilities are defined by the *build system* only after headers/libraries are found (`CPPUX_HAS_FREETYPE`, `CPPUX_HAS_X11`, `CPPUX_HAS_DWRITE`, …) — never inferred from the OS. The builtin font backend and headless device are always compiled, so a dependency-free build always works.

## 2. Building

```sh
cmake -S . -B build -DCPPUX_BUILD_VM_PLUGIN=ON -DCPPUX_BUILD_TESTS=ON -DCPPUX_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix ./install     # lib + plugin + headers
```

| CMake option | Default | Effect |
|---|---|---|
| `CPPUX_BUILD_EXAMPLES` | ON | `cppux-hello`, `cppux-font_lab`, `cppux-custom_device`. |
| `CPPUX_BUILD_TESTS` | ON | `cppux-tests`, `cppux-vm-plugin-tests`, `cppux-vm-adapter-tests` (CTest). |
| `CPPUX_BUILD_VM_PLUGIN` | ON | `cppux_vm_plugin` shared library (no `lib` prefix). |
| `CPPUX_USE_HARFBUZZ` | ON | Complex shaping via HarfBuzz when found (non-Windows). |
| `CPPUX_USE_FONTCONFIG` | ON | Font discovery via fontconfig when found (Linux). |
| `BUILD_SHARED_LIBS` | off | Shared `cppux` (defines `CPPUX_SHARED`; Windows dllexport/import handled by `CPPUX_API`). |

Dependency-free configuration (validated):

```sh
cmake -S . -B build-builtin -DCPPUX_USE_FONTCONFIG=OFF -DCPPUX_USE_HARFBUZZ=OFF
```

Platform linkage: Windows → `dwrite gdi32 user32 gdiplus shcore`; macOS → CoreText/CoreGraphics/Foundation/AppKit frameworks (Objective-C++ sources enabled); Linux/BSD → optional FreeType/fontconfig/X11 via pkg-config, plus `rt` and Threads. Missing FreeType/X11 degrade to builtin-font/headless builds with a status message — never a silent broken build.

From gen-desktop: `--cppux-source` performs exactly this configure/build (examples/tests OFF) and links the result; see manual §20.

## 3. Backend registries

`backend_registry<Interface>` is a thread-safe, priority-ordered factory: entries carry `name`, `priority` (higher wins), a runtime `probe`, a `make` factory, and a description. `create_best()` walks available entries; `create_all()` returns every usable backend (this is what the font fallback chain consumes). Registration is explicit and order-independent via `register_all_backends()` (idempotent, also called lazily by `open_device`).

**Device backends** (as built in this tree):

| Name | Priority | Probe | Notes |
|---|---|---|---|
| `cppux-remote` | 100 | POSIX shm `/cppux_desktop` exists | Shared-memory transport to a running CPPUX desktop manager; the factory is supplied by the separate `cppux_desktop` library (null in this tree). |
| `win32` | 90 | always (Windows) | Layered-window GDI presentation, full input pump. |
| `cocoa` | 90 | always (macOS) | NSWindow + CoreGraphics presentation. |
| `x11` | 80 | `XOpenDisplay` succeeds | XShm/XImage presentation, event pump. |
| `headless` | 0 | always | Memory surface; `cppux_save_headless(window*, path)` writes PPM. |

**Font backends:** `directwrite` 90 (Windows), `coretext` 90 (macOS), `freetype` 80 (when found), `gdi` 40 (Windows), `builtin` 1 (always — a dependency-free face guaranteeing a working font path everywhere).

Third parties add devices/fonts by implementing the interface and registering an entry — zero framework changes (see `examples/custom_device.cpp` in [examples.md](examples.md)).

## 4. Common types (`common.h`)

- **Units & value:** `unit {px, pt, em, pct, auto_}`; `value(double, unit)` with `to_px(parent, font)`, `str()`, `is_auto()`; literals `24_px`, `12_pt`, `1.5_em`, `100_pct`. (This CSS-style `value` lives in `cppux`; the script runtime's dynamic value is `cx::value`, so the two namespaces never collide.)
- **Color:** double RGBA; constructors from components, name, or `0xRRGGBB`; `rgb/hsl/hex` factories; `lighter/darker/alpha`; `hex()`/`rgb()` packing; named constants incl. `transparent()`.
- **Geometry:** `point`, `rect` with `right/bottom/contains/intersect`.
- **Events:** `event_type` (click/double_click/mouse_*/key_*/focus/blur/resize/paint/close/touch_*/scroll/wheel/client_*); `serialized_event` is a POD covering mouse, wheel, key + modifiers, resize, touch points (up to 10), and client id — the same struct is used for local dispatch and the remote transport. `key` and `mouse_button` enums; `cursor_type`.
- **IPC contract (remote desktop):** `SHM_PREFIX "/cppux_"`, `MAX_CLIENTS 256`, `MAX_DOM_SIZE 1 MiB`, `MAX_BUFFER_SIZE 3840×2160×4`; `message_type` (register/unregister client, dom_update, buffer_update, event_ack/dispatch, ping/pong, sync_request/response); `message_header`, `client_info`.

## 5. Devices and surfaces (`backend/device.h`)

- `surface`: CPU-addressable framebuffer — `width/height/stride/pixels`, `format()` (`bgra8888` default, `rgba8888`, `a8`), and `fill(color)` honoring all three formats.
- `window_desc`: title, size, position (−1 = WM decides), resizable/decorated/visible, `scale` (0 = query system DPI).
- `device_window`: `get_surface()` (valid until resize), `present(dirty?)`, `set_title/resize/show/set_cursor`, `dpi_scale()`, `native_handle()`, non-blocking `pump(events&)` (false = closed), `wait_events(ms)`.
- `device_backend`: `name()`, `headless()`, `create_window(desc)`.
- `open_device(preferred)` honors an explicit name, else best available; `register_all_backends()` is safe to call repeatedly.

## 6. The font system (`text/`)

### 6.1 `render_options` — every knob that affects raster and position

Grouped summary (defaults in parentheses):

| Group | Fields |
|---|---|
| Size/device | `font_size_px` (16), `dpi` (96), `device_scale` (1) — layout in DIPs, raster in device px |
| Rasterization | `hint` (slight: none/slight/normal/full), `aa` (gray: none/gray/lcd_rgb/lcd_bgr), `gamma` (1.0), `contrast` (1.0), `embolden` (0), `stem_darkening` (false) |
| Shaping | `shaping` (true), `kerning` (pair_table: none/pair_table/shaped), `ligatures` (standard: none/standard/discretionary/all), `dir` (auto: ltr/rtl/auto), `features` (e.g. `{"tnum","-liga"}`) |
| Positioning | `rounding` (fractional: fractional/cluster_snap/glyph_snap/integer), `baseline` (pixel_snap: fractional/pixel_snap/half_pixel), `subpixel` (quarter: off/quarter/third/eighth), `letter_spacing`, `word_spacing`, `tab_size` (4), `hanging_punctuation`, `optical_margin`, `snap_glyph_origin` (true) |
| Lines | `lh_mode` (font_metrics/explicit_/multiplier), `line_height`, `paragraph_spacing`, `align` (left), `valign` (top), `wrap` (word: none/word/character/word_or_char), `overflow` (clip: clip/ellipsis_end/middle/start), `max_lines` (0 = ∞) |

`advance_rounding` is the single biggest lever on appearance: fractional keeps exact float pen positions; cluster_snap rounds at grapheme boundaries; glyph_snap rounds per glyph; integer is GDI-classic. `raster_key()` quantizes options for the glyph cache; `metrics_equal()` compares metric-affecting fields.

### 6.2 Contracts

`font_request` (families, weight 100–900, slant, size, dpi, language, explicit file) → `font_backend::open` → `font_face` with `metrics()` (ascender/descender/line_gap, x/cap height, underline/strikeout, advances, fixed_pitch), `capabilities()` (complex shaping, kerning pairs, color glyphs, variable, LCD), `has_codepoint/glyph_index/measure/kerning`, optional `shape()` (backend complex shaping; return false to let the engine do it), and `rasterize(raster_spec) → glyph_bitmap` (a8/mono/lcd_rgb/bgra). `fallback_for(cp)` provides coverage-driven fallback.

### 6.3 `font_manager`

One logical font = primary face + ordered fallback chain, possibly across backends (e.g. DirectWrite Latin + FreeType CJK + builtin symbols). API: backend plumbing (`add_backend`, `adopt_registry_backends`, `set_backend_order`, `set_enabled`), resolution (`resolve(request)`, `add_fallback_directory`, `load_font_file(path, alias)`), services (`shape` → `shaped_run`s with RTL flags, `measure`, `rasterize`), and an LRU glyph cache (default 8192 entries) with `stats()` (hits/misses/fallback lookups). Thread-safe (shared mutex).

### 6.4 Layout

`layout_text(utf8, resolved_font, options, constraints)` → `layout_result`: `placed_glyph`s (pen origin on the baseline in DIPs, subpixel phase, cluster index, metrics), `line_box`es (baseline, ascent/descent, justification), total width/height, `first_baseline`, `truncated`, `ink_bounds()`. `overflow` supports all three ellipsis placements: `ellipsis_end` truncates the line tail, `ellipsis_start` keeps the tail and prefixes the marker, and `ellipsis_middle` keeps a head and tail around a centred marker. `wrap` breaks lines at UAX#14-lite opportunities in `word` mode, at every glyph in `character` mode, and `word_or_char` combines the two. `hanging_punctuation` lets trailing marks sit in the margin and excludes them from the visible line width, so centring and justification are unaffected. Snapping helpers `snap_advance`, `snap_baseline`, `quantise_phase` are exported and unit-tested directly. UTF-8 helpers (`utf8_index`, `utf8_encode`, space/break/CJK/RTL/punctuation classes) live in `text/utf8.h`; malformed sequences map to U+FFFD.

## 7. Painter (`render/painter.h`)

CPU painter over a `surface`: `push_clip/pop_clip` (intersecting rect clips), `fill_rect`, `stroke_rect`, `fill_rounded`, `draw_layout(layout_result, color, options)`, `blit_glyph`. Alpha/blend compositing honors BGRA, RGBA, and A8 target formats (a correctness fix validated by tests).

## 8. Elements / DOM (`element.h`)

- **`style`**: sizing/margins/padding/gap, offsets, bg/fg/border colors, border style/width/radius, font family/size/weight, display (`block inline_ inline_block flex grid`), position (`static_ relative absolute fixed`), flex direction, alignment, line height, opacity, z-index, cursor, id/class/placeholder, `text_opts`.
- **Typed attributes**: `cppux::x/y/w/h/top/left/right/bottom/width/height/margin/padding/gap/bg/fg/border_color/font_family/font_size/font_weight/text_alignment/line_height/display/position/border/radius/opacity/z_index/cursor/id/class_/placeholder/flex_direction/text_options` — each applies itself to the style. `el.attr(a, b, …)` variadic; `el.set(a)`; `el.get<T>()`; `el.css()` escape hatch.
- **Tree & ownership**: children are `unique_ptr`s; `add(unique_ptr)` or `add(arena_ref)` adopts; `remove/detach/clear`. `create<T>(args…)` constructs in the global arena and returns a reference; `make<T>` returns a `unique_ptr`. The arena/adopt protocol eliminates the 4.0 double-free class of bugs.
- **Content & interaction**: `text()`, `operator<<`, `insert/erase_left/erase_right/cursor_left/cursor_right/cursor_home/cursor_end` (edit controls), `focus/disabled`, `on(event_type, handler)`, `on_click`, virtual `dispatch` (bubbling), `layout(avail, painter)`, virtual `paint`, `hit_test`, `serialize()` for the remote transport.
- **Keyboard focus**: `focusable(bool)` marks a control for traversal; `focus_self()` focuses it and clears the rest of the tree; `focus_next(backward)` implements Tab/Shift+Tab; `dispatch_key(event)` handles Tab traversal and routes other keys to the focused element via virtual `key_press(event)`. Clicking a focusable element focuses it, focus/blur handlers fire on transitions, disabled and `display:none` elements are skipped, and the focused element paints a 2px accent ring. Built-in key behaviour: text fields accept characters plus Backspace/Delete/Left/Right/Home/End (textarea also Enter); checkbox/radio/toggle activate on Space or Enter; slider responds to arrows, Page Up/Down and Home/End; dropdown changes selection with Up/Down/Home/End; menu items move with Up/Down and activate on Enter/Space; tabs move and select with Left/Right.
- **Built-ins**: `document, title, heading1/2/3, paragraph, div, span, button, textbox` (with `value()`), `label, link` (`url()`), `textarea` (with `value()`), `list, list_item`, `separator`, and the stateful controls `checkbox, radio, toggle` (`checked()`) plus `slider, progress` (`value()` clamped to 0–1). Content and layout elements: `image` (alt text), `icon`, `badge`, `card`, `tooltip`, `dialog`, `spinner`, `table, table_row, table_cell`. Navigation and selection: `dropdown` (options/select_index/value), `menu, menu_item`, `tabs, tab` (`selected()`). Controls paint their own chrome and are meant to be composed with a separate label inside a flex row. A click toggles `checkbox`/`toggle`, sets the exclusive selection of a `radio` or `tab` among its siblings, positions a `slider` from the click x, and focuses the target; disabled controls ignore clicks. Also **`canvas_element`**: `on_paint(fn(context&))`, `on_pointer(fn(pointer_event))`, `request_frame()`, `set_frame_interval(ms)` — a native vector surface participating in the ordinary DOM ([vector_graphics.md](vector_graphics.md)).

## 9. `client_app` (`client.h`)

```cpp
class my_app : public cppux::client_app {
public: my_app() : client_app("Demo") {}
protected:
  void on_create() override { /* build the tree under root() */ }
  void on_event(const cppux::serialized_event&) override {}
  void on_render() override {}
  void on_destroy() override {}
};
int main() { my_app a; if (!a.init(800, 600)) return 1; a.run(); }
```

Lifecycle: `init(w,h)` selects a device (best available unless `set_device(name)`), creates the window, calls `on_create`; `run()` pumps events, dispatches, lays out, paints, presents; `request_repaint()` marks dirty; `render_once()` renders a single frame (tests); `stop()/quit()` end the loop. `set_transport(auto_|local|remote)` and `set_font_backend_order({...})` are explicit escape hatches. Focus/hover tracking and window close are handled internally.

> Boundary: generated applications from gen-desktop use the richer `cppux::application` facade from the runtime contract header `cppux_app.hpp` (not in this tree). `client_app` here is the native core it builds upon.

## 10. The VM plugin boundary (`plugin.h`, `vm_adapter.hpp`)

**C ABI (version 2).** Values are tagged unions (`NULL/NUMBER/STRING/HANDLE`); a native is `int fn(void* plugin_state, const cppux_vm_value_v1* args, size_t argc, cppux_vm_value_v1* result)`. The host provides `cppux_vm_host_api_v1 { abi_version=2, user, register_native, unregister_native, publish_surface, log? }`. Entry points: `cppux_vm_plugin_info()` (name `cppux.native.canvas`, version 4.1.0), `cppux_vm_plugin_init(host)`, `cppux_vm_plugin_shutdown(host_user)`.

Contract guarantees (implemented and tested): init validates the ABI and required callbacks; registration is all-or-nothing with **rollback** on failure; duplicate init per host user is rejected; **unregister must block future calls and drain in-flight ones** before returning; shutdown unregisters all 46 natives before freeing canvas handles; every call validates handle ownership and finite numeric args; canvas calls serialize per plugin state; `present` snapshots the frame under the lock and invokes `publish_surface` **outside** the lock (host callbacks may re-enter the plugin without deadlock).

**C++20 adapter.** `cppux::vm_plugin::attach(vm)` / `detach(vm)` adapt any VM type exposing `register_native(string_view, string_view, fn, void*)`, `unregister_native(string_view, string_view)`, `publish_surface(void*, int, int, const uint8_t*, size_t)` (returning bool/int/void; optional `log(string_view)`), checked with a `requires` expression — incompatible VMs fail at compile time to `false`, not UB. Attachment is idempotent per VM instance and thread-safe. gen-desktop's `vm_boot.cpp` emits the `attach` call when a plugin is selected.

The concrete production VM (`cppux/vm/vm.hpp`) is **not** in this repository; the adapter/plugin are validated against mock hosts. The 46 bindings and their limits: [vector_graphics_usage.md §3](vector_graphics_usage.md).

## 11. Tests and validation status

`ctest` targets: **cppux-tests** (32 tests: values/colors, UTF-8, registry, builtin font metrics/fallback, layout/snapping, DOM ownership/attributes/serialization, event routing, headless rendering, path geometry, all brush kinds, clipping, transforms, dash/shadow, image/icon drawing, static-layer caching, hit regions, damage, canvas-element bounds); **cppux-vm-plugin-tests** (loads the built shared object, exercises all 46 natives, argument/handle rejection, re-entrant present, rollback, shutdown); **cppux-vm-adapter-tests** (mock C++20 VM attach/detach).

Validated on Linux x86_64: default and dependency-free configurations, ASan+UBSan builds (all three targets), `cmake --install` to a clean prefix, and the headless font lab (980×760 PPM). Windows/macOS sources are included but were not cross-compiled in this validation. Not implemented here: the platform `widget_host` desktop layer/anchor/persistence service, and VM bindings for callback static layers / accessibility semantics (see [README.md](README.md) status table).
