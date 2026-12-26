<!-- docs/vector_graphics.md -->
# CPPUX Canvas — C++ API Reference & the Widget Target

The native vector canvas (`cppux::canvas`, `include/cppux/canvas.h`, `src/canvas.cpp`) serves dashboards, animated panels, diagrams, device controls, and custom visualizations. It records drawing commands and renders them to any `cppux::surface`. The **same implementation** backs the native `canvas_element`, the `static_layer` cache, and the VM plugin — there is no second renderer. Script/VM usage: [vector_graphics_usage.md](vector_graphics_usage.md).

## 1. Rendering model

- A `context(width, height, dpi)` accumulates an ordered command list (fill/stroke/image/text/clear), each capturing the full state at record time: affine `matrix`, opacity, blend mode, rect clip + clip paths with fill rules, and shadow.
- `render(surface&)` replays commands into the framebuffer (BGRA/RGBA/A8 honored). `reset()` clears commands and state; `invalidate()` / `invalidate(rect)` maintain the damage rect.
- **Static layers**: `static_layer(name, fn)` records `fn(context&)` once per name and replays it cheaply every frame; `drop_static(name)` evicts (e.g. on theme/size change). `push_layer(rect, opacity)` / `pop_layer()` compose offscreen groups.
- **Hit regions**: `hit_region(id, path)` associates a string id with a shape; `hit_test(point)` returns the topmost matching id ("" when none).
- Paths flatten curves at construction: `path::verb` is only `move/line/close`; `quad_to/cubic_to/arc/ellipse/rounded_rect` append flattened line segments. `key()` hashes the geometry for caching; `bounds()` returns the extent; `add_path` composes.

## 2. Types

| Type | Definition |
|---|---|
| `fill_rule` | `nonzero, evenodd` |
| `line_cap` / `line_join` | `butt, round, square` / `miter, round, bevel` |
| `blend` | `normal, multiply, screen, overlay, add` |
| `stop` | `{double pos; color c;}` gradient stop |
| `stroke_style` | `width=1, cap=round, join=round, miter_limit=4, dash{}, dash_offset=0` |
| `shadow` | `{dx, dy, blur, color}` |
| `text_style` | `{size=14, align=left, text::render_options options}` |
| `image_data` / `image_ref` / `icon_ref` | `{width, height, stride, pixel_format format=rgba8888, vector<uint8_t> pixels}`; refs are `shared_ptr<const image_data>` |
| `pointer_event` | `{x, y, delta, mouse_button button, string kind, string hit}` |
| `layer_id` | `uint64_t` |

### `path`

```cpp
path& move_to(x, y);  path& line_to(x, y);
path& quad_to(cx, cy, x, y);
path& cubic_to(c1x, c1y, c2x, c2y, x, y);
path& arc(cx, cy, r, a0, a1, bool ccw = false);       // radians
path& ellipse(cx, cy, rx, ry, rot = 0);
path& rounded_rect(const rect&, double r);
path& close();  path& add_path(const path&);
rect bounds() const;  uint64_t key() const;  bool empty() const;
```

### `brush`

```cpp
brush::solid(color);
brush::linear(point a, point b, std::vector<stop>);
brush::radial(point c0, double r0, point c1, double r1, std::vector<stop>);
brush::conic(point center, double angle, std::vector<stop>);
brush::pattern(image_ref, bool repeat);
color sample(point) const;    // brushes are samplable — tested directly
kind  type() const;           // solid | linear | radial | conic | pattern
```

## 3. `context`

| Group | Methods |
|---|---|
| Construction | `context(int w = 0, int h = 0, double dpi = 1.0)`; `width()/height()/dpi_scale()` |
| State | `save() restore()`; `set_opacity(double)`; `set_blend(blend)`; `set_shadow(shadow)`; `clear_shadow()` |
| Transform | `translate(dx, dy)` `rotate(rad)` `scale(sx, sy)` `reset_transform()` |
| Clipping | `clip(const path&, fill_rule = nonzero)` |
| Painting | `fill(path, brush, rule = nonzero)`; `stroke(path, brush, stroke_style = {})`; `fill_rect(rect, brush)`; `stroke_rect(rect, brush, style = {})`; `clear(rect)` |
| Assets | `draw_image(image_ref, dst_rect, opacity = 1)`; `draw_icon(icon_ref, dst_rect, color tint)` |
| Text | `draw_text(string_view, point origin, text_style, brush)` |
| Layers | `push_layer(rect, opacity = 1) → layer_id`; `pop_layer()`; `static_layer(name, fn)`; `drop_static(name)` |
| Interaction | `hit_region(std::string id, path)`; `hit_test(point) → std::string` |
| Output | `render(surface&)`; `invalidate()`; `invalidate(rect)`; `reset()` |

### Example — a native vector control

```cpp
#include <cppux.h>
#include <cppux/canvas.h>
using namespace cppux;

canvas::context cv(640, 360);
canvas::path panel;  panel.rounded_rect({40, 40, 560, 280}, 18);
cv.fill(panel, canvas::brush::linear({40, 40}, {600, 320},
        {{0.0, color{0.05, 0.20, 0.40}}, {1.0, color{0.10, 0.55, 0.75}}}));

canvas::path indicator;  indicator.ellipse(320, 180, 70, 70);
cv.fill(indicator, canvas::brush::solid(color{0.95, 0.98, 1.0}));
cv.hit_region("status-indicator", indicator);
cv.invalidate();
// cv.render(*window->get_surface());
```

### In the DOM: `canvas_element`

```cpp
auto& cv = create<canvas_element>("gauge");
cv.attr(w(260_px), h(260_px));
cv.on_paint([](canvas::context& c) { /* pure recording */ });
cv.on_pointer([](const canvas::pointer_event& e) { /* e.hit carries the region id */ });
cv.set_frame_interval(16);           // 0 = on-demand via request_frame()
root()->add(cv);
```

## 4. Animation & performance

Record cheaply, cache invariant art in `static_layer`, and invalidate only damaged rects. `path::key()` and brush sampling make memoization straightforward. Budget frames with `ui.frame_ms` on the script side; the paint contract forbids I/O and allocation in paint handlers (design rule 1). Damage tracking, layer bounds, and static caching are covered by the native test suite.

## 5. Accessibility

Native semantics are a runtime contract (`ui.semantics`, `CPPUX_*` accessibility resources). The VM plugin does **not** yet bind `semantics` — track it in the host ABI roadmap. Provide labels/roles for every hit region at the script/UI layer today.

## 6. The `widget` definition target

`kind: widget` produces a desktop widget component. Schema (validated by `validate.py`):

```yaml
kind: widget
widget:
  id: com.acme.clock          # required (E012)
  size: [260, 260]            # default [260, 260]
  min_size: [180, 180]        # must bound size (E012)
  max_size: [520, 520]
  anchor: free                # free|top_left|top_right|bottom_left|bottom_right|center (E013)
  layer: desktop              # desktop|normal|overlay (E013)
```

CLI overrides: `--widget-layer`, `--widget-anchor`, `--widget-size WxH` (`--widget-instance` reserved). Layer mapping per platform (desktop layer on Wayland layer-shell / Windows desktop band / macOS desktop window level) is a **runtime contract**: the native `widget_host` service that pins layers/anchors and persists placement is not implemented in this tree — `kind: widget` validates and builds, hosting comes from the runtime distribution. Widget lifecycle, paint discipline, and distribution: [desktop_widget.md](desktop_widget.md).

## 7. Quick reference

- Native: `path` → `brush` → `fill/stroke` → `hit_region` → `invalidate` → `render`.
- VM: `create → begin → path_* → *_gradient/solid_brush → fill_brush/stroke_brush → present` ([vector_graphics_usage.md](vector_graphics_usage.md)).
- Both paths share geometry, brushes, state semantics, and the RGBA output contract.
