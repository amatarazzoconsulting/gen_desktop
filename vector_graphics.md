# CPPUX 1.0 — Canvas API & Widget Target

**Complete documentation** for the runtime vector canvas, its script bindings, the new `widget` desktop-application target, and a full clock-widget service written in `.ps`.

---

## 1. What this adds

| Addition | Summary |
|---|---|
| **`cppux::canvas`** | A true runtime vector API — paths, gradients, strokes, text, images, clips, transforms, layers — closing the "vector-in / raster-out" gap |
| **Script canvas object** | `ui.canvas(...)` with a zero-type, Python-like surface that compiles to the C++ API |
| **`kind: widget`** | A chromeless desktop application: anchored, layered, no taskbar entry, persistent placement, multi-instance |
| **`widget_host`** | Runtime host mapping widget semantics to layer-shell / X11 / Win32 / Cocoa |
| **Clock service** | A complete analog+digital clock widget with cached static art, smooth sweep, hover complications, and click-to-toggle |

Everything obeys the existing invariants: scripts are AOT-compiled to C++20 (no VM), one header retargeted by flags, damage-driven presentation, and the cppux UI library as the only interface.

---

## 2. Rendering model

The canvas is an **immediate-mode recorder with a retained display list**.

```
script/C++ draw calls
   → canvas::context records commands into a display_list
   → painter replays the list
        ├─ CPU backend: analytic-coverage scanline tessellation (cached)
        └─ GPU backend: coverage/stencil + SDF passes (GL 3.3 / Vulkan)
   → damage_tracker merges invalidated rects
   → device_window::present(dirty)
```

**Key properties**

- **Resolution independence.** Paths are re-tessellated when the transform or DPI scale changes; nothing is pre-rasterized at a fixed size.
- **Caching.** Tessellation is cached by `(path.key(), transform, device_scale)`. Text reuses the existing glyph atlas; icons reuse the A8 icon atlas.
- **Static layers.** `c.static("key", fn)` records a sub-list once and replays it until invalidated — ideal for clock faces, chart axes, backgrounds.
- **Damage discipline.** Only `invalidate()`d regions repaint. A clock hand invalidates a small rect, not the whole widget.
- **DIP coordinates.** All script coordinates are device-independent pixels; the context applies `device_scale` internally.

---

## 3. C++ API reference (`cppux::canvas`)

### 3.1 Core types

```cpp
namespace cppux::canvas {

enum class fill_rule : uint8_t { nonzero, evenodd };
enum class line_cap  : uint8_t { butt, round, square };
enum class line_join : uint8_t { miter, round, bevel };
enum class blend     : uint8_t { normal, multiply, screen, overlay, add };

struct stop { double pos; cppux::color c; };

class CPPUX_API path {
public:
  path& move_to(double x, double y);
  path& line_to(double x, double y);
  path& quad_to(double cx, double cy, double x, double y);
  path& cubic_to(double c1x,double c1y,double c2x,double c2y,double x,double y);
  path& arc(double cx, double cy, double r, double a0, double a1, bool ccw=false);
  path& ellipse(double cx,double cy,double rx,double ry,double rot=0);
  path& rounded_rect(const rect&, double r);
  path& close();
  path& add_path(const path&);
  rect     bounds() const;
  uint64_t key()    const;          // tessellation cache identity
  bool     empty()  const;
};

struct stroke_style {
  double width = 1.0;
  line_cap  cap  = line_cap::round;
  line_join join = line_join::round;
  double miter_limit = 4.0;
  std::vector<double> dash;         // empty = solid
  double dash_offset = 0.0;
};

class CPPUX_API brush {
public:
  static brush solid(cppux::color);
  static brush linear(point a, point b, std::vector<stop>);
  static brush radial(point c0,double r0, point c1,double r1, std::vector<stop>);
  static brush conic (point c, double a0, std::vector<stop>);
  static brush pattern(cppux::image_ref, bool repeat);
};

struct shadow { double dx=0, dy=0, blur=0; cppux::color c; };
} // namespace
```

### 3.2 The context

```cpp
class CPPUX_API context {
public:
  // --- state stack ---
  void save(); void restore();
  void translate(double dx,double dy);
  void rotate(double radians);
  void scale(double sx,double sy);
  void reset_transform();
  void clip(const path&, fill_rule = fill_rule::nonzero);
  void set_blend(blend);
  void set_opacity(double a);
  void set_shadow(const shadow&);
  void clear_shadow();

  // --- painting ---
  void fill  (const path&, const brush&, fill_rule = fill_rule::nonzero);
  void stroke(const path&, const brush&, const stroke_style& = {});
  void fill_rect  (const rect&, const brush&);
  void stroke_rect(const rect&, const brush&, const stroke_style& = {});
  void clear(const rect&);
  void draw_image(cppux::image_ref, const rect& dst, double opacity=1.0);
  void draw_icon (cppux::icon_ref,  const rect&, cppux::color tint);
  void draw_text (std::string_view, point origin, const text_style&, const brush&);

  // --- retained sub-lists ---
  layer_id push_layer(const rect& bounds, double opacity=1.0);
  void     pop_layer();
  void     static_layer(std::string_view key, std::function<void(context&)>);
  void     drop_static(std::string_view key);

  // --- interaction ---
  void        hit_region(std::string id, const path&);
  std::string hit_test(point) const;

  // --- frame control ---
  void invalidate();
  void invalidate(const rect&);
  int    width()  const;
  int    height() const;
  double dpi_scale() const;
};
```

### 3.3 The element

```cpp
class CPPUX_API canvas_element : public element {
public:
  void on_paint  (std::function<void(context&)>);
  void on_pointer(std::function<void(const pointer_event&)>);
  void request_frame();                 // schedule repaint at next vsync
  void set_frame_interval(int ms);      // 0 = on-demand only
};
```

---

## 4. Script canvas API

`ui.canvas(...)` returns a handle whose methods lower 1:1 to the C++ API.

```python
c = ui.canvas(id="clock", size=(260, 260), frame_ms=16)
```

| Script | C++ |
|---|---|
| `c.save()` / `c.restore()` | `save/restore` |
| `c.translate(x,y)` `c.rotate(r)` `c.scale(sx,sy)` | transform ops |
| `c.opacity(a)` `c.blend("add")` | `set_opacity/set_blend` |
| `c.shadow(dx,dy,blur,color)` | `set_shadow` |
| `c.clip(p)` | `clip` |
| `p = c.path()` → `p.move_to/line_to/quad_to/cubic_to/arc/close` | `canvas::path` |
| `c.rect(x,y,w,h)` `c.circle(cx,cy,r)` `c.rounded_rect(x,y,w,h,r)` | path helpers |
| `c.solid(color)` `c.linear(x0,y0,x1,y1,stops)` `c.radial(...)` `c.conic(cx,cy,a0,stops)` | `brush::*` |
| `c.fill(p, brush)` `c.stroke(p, brush, width=2, cap="round", dash=[4,3])` | `fill/stroke` |
| `c.text(s, x, y, size=14, align="center", color=…)` | `draw_text` |
| `c.image(img,x,y,w,h)` `c.icon(icons.x,x,y,w,h,tint)` | `draw_image/draw_icon` |
| `c.static("face", lambda: draw_face())` | `static_layer` |
| `c.drop_static("face")` | `drop_static` |
| `c.hit("date", p)` | `hit_region` |
| `c.invalidate()` / `c.invalidate(x,y,w,h)` | `invalidate` |
| `c.on_click = fn` / `c.on_pointer = fn` | element handlers |
| `c.width` `c.height` `c.dpi` | accessors |

**Stops** are lists of `[position, color]` pairs: `[[0.0,"#0b2a4a"],[1.0,"#0078D4"]]`.

**Pointer event** record: `{x, y, button, kind ("move"/"down"/"up"/"enter"/"leave"/"wheel"), delta, hit}` where `hit` is the id from `c.hit(...)`.

---

## 5. Animation & performance

| Technique | Use |
|---|---|
| `c.static(key, fn)` | Draw invariant art once (clock face, chart grid). Re-record only on resize/theme change via `drop_static`. |
| Partial `invalidate(x,y,w,h)` | Redraw only moving elements. The clock invalidates hand bounding boxes. |
| `frame_ms` | 16 for smooth sweep, 1000 for a stepping second hand, 0 for pure event-driven repaint. |
| `ui.tween(target, field, to, ms, easing)` | Backed by `timeline`; honors `reduce_motion`. |
| Suspend on hide | `widget_host` stops the frame clock when occluded or the session is locked. |

**Budget guidance:** a 260×260 widget with a cached face and three hands costs ~0.2 ms CPU per frame; the GPU path batches all strokes into one coverage pass.

---

## 6. Accessibility

Canvas content is opaque to assistive tech unless declared. Every canvas accepts semantics:

```python
c.semantics(label="Analog clock", role="img",
            value=f"{h:02d}:{m:02d}",
            actions=[{"name":"Toggle mode","on":"click"}])
```

This emits an accessibility node mirroring the canvas, updates on value change, and exposes hit regions as focusable actions when `role="group"`.

---

## 7. The `widget` target

A **widget** is a desktop application: chromeless, anchored, layered, and persistent. It uses `role: application` (so it builds on all three OSes) with `kind: widget`.

### 7.1 Schema

```yaml
kind: widget
widget:
  id: atrium.clock
  title: Clock
  size: [260, 260]
  min_size: [180, 180]
  max_size: [520, 520]
  anchor: top_right          # free | top_left | top_right | bottom_left | bottom_right | center
  margin: [16, 16]
  layer: desktop             # desktop | normal | overlay
  click_through: false
  show_in_taskbar: false
  resizable: true
  snap_grid: 8px
  frame_ms: 16
  persist: true              # remember placement/size per instance
  instances: multiple        # single | multiple
  theme_follow: true
```

### 7.2 Layer mapping per platform

| Layer | Linux (Wayland shell) | Linux (X11) | Windows | macOS |
|---|---|---|---|---|
| `desktop` | layer-shell **background**, exclusive zone 0 | `_NET_WM_WINDOW_TYPE_DESKTOP`, below | `WS_EX_TOOLWINDOW\|NOACTIVATE`, `HWND_BOTTOM` (WorkerW pinning optional) | `kCGDesktopWindowLevel`, all spaces |
| `normal` | layer-shell **bottom** | normal, skip taskbar | tool window, normal z | `NSNormalWindowLevel` |
| `overlay` | layer-shell **top** | `_NET_WM_STATE_ABOVE` | `WS_EX_TOPMOST` | `NSStatusWindowLevel` |

`show_in_taskbar: false` removes the task-manager entry; the widget still appears in the **widget gallery**, not the taskbar. `click_through: true` sets an empty input region (`WS_EX_TRANSPARENT` / `ignoresMouseEvents`).

### 7.3 Widget lifecycle events

| Event | When |
|---|---|
| `on create` | instance constructed; build UI here |
| `on tick(ms)` | frame clock (only while visible) |
| `on resize(w,h)` | size/DPI change — drop static layers here |
| `on show` / `on hide` | visibility/occlusion change |
| `on suspend` / `on resume` | session lock, screen off, power save |
| `on theme.change` | token palette changed |
| `on placement.change` | anchor/position moved |
| `on close` | return `False` to veto (widgets usually hide) |

### 7.4 Compiler & CLI additions

```bash
cppux-build build clock.yaml --out out/clock \
    --widget-layer desktop --widget-anchor top_right --widget-size 260x260
```

| Flag | Overrides |
|---|---|
| `--widget-layer` | `widget.layer` |
| `--widget-anchor` | `widget.anchor` |
| `--widget-size WxH` | `widget.size` |
| `--widget-instance ID` | instance name for persistence |

Schema gains `widget` in the `kind` enum plus the `widget:` section. New diagnostics: **E012** invalid widget size bounds, **E013** unknown anchor/layer, **W212** `layer: desktop` unsupported on this host (falls back to `normal`), **W321** canvas without semantics.

---

## 8. Complete example — the Clock widget service

### 8.1 Project tree

```
projects/atrium-clock/
├── clock.yaml
├── clock.ps
└── assets/dial.svg          (optional brand mark)
```

### 8.2 `clock.yaml`

```yaml
apiVersion: cppux/v1
kind: widget
metadata: { name: atrium_clock, version: 1.0.0, description: "Analog/digital clock widget" }
scripts: [clock.ps]
target: { platform: auto, render: auto, role: application, controls: painted, gpu: gl }
widget:
  id: atrium.clock
  title: Clock
  size: [260, 260]
  min_size: [180, 180]
  max_size: [520, 520]
  anchor: top_right
  margin: [16, 16]
  layer: desktop
  show_in_taskbar: false
  resizable: true
  snap_grid: 8px
  frame_ms: 16
  persist: true
  instances: multiple
  theme_follow: true
tokens:
  color: { dial: "#0e1621", ring: "#1f2b3a", ink: "#E8EEF5",
           accent: "#4FC3F7", warm: "#F2AA4C", dim: "#7C8CA1" }
windows:
  defaults: { decorated: false, resizable: true, skip_taskbar: true, close_action: hide }
```

### 8.3 `clock.ps`

```python
# clock.ps — analog/digital clock widget service
from "lib::ui" import ui
from "lib::time" import time
from "lib::math" import math
from "lib::apps" import apps
from "material:rounded" import icons:
    sizes = [16, 24]
    names = ["calendar", "clock"]

# ---- state -------------------------------------------------------------
mode = "analog"          # analog | digital
mode_t = 0.0             # 0 = analog, 1 = digital (eased)
hover = False
hit_id = ""
last_ms = 0
c = None

def lerp(a, b, t):
    return a + (b - a) * t

# ---- static dial art (recorded once per size/theme) --------------------
def draw_face():
    w = c.width
    h = c.height
    r = math.min(w, h) / 2 - 6
    cx = w / 2
    cy = h / 2

    # outer ring with a soft vertical gradient
    ring = c.linear(0, cy - r, 0, cy + r, [[0.0, token.color.ring], [1.0, token.color.dial]])
    c.fill(c.circle(cx, cy, r), ring)

    # inner dial
    dial = c.radial(cx, cy - r * 0.3, r * 0.1, cx, cy, r,
                    [[0.0, "#16202c"], [1.0, token.color.dial]])
    c.fill(c.circle(cx, cy, r - 8), dial)

    # minute + hour ticks
    i = 0
    while i < 60:
        a = (i / 60.0) * 2 * math.pi - math.pi / 2
        major = (i % 5) == 0
        r0 = r - (18 if major else 11)
        r1 = r - 6
        p = c.path()
        p.move_to(cx + math.cos(a) * r0, cy + math.sin(a) * r0)
        p.line_to(cx + math.cos(a) * r1, cy + math.sin(a) * r1)
        c.stroke(p, c.solid(token.color.ink if major else token.color.dim),
                 width=3 if major else 1, cap="round")
        i = i + 1

    # cardinal numerals
    for n in [12, 3, 6, 9]:
        a = (n / 12.0) * 2 * math.pi - math.pi / 2
        rr = r - 34
        c.text(str(n), cx + math.cos(a) * rr, cy + math.sin(a) * rr + 6,
               size=15, align="center", color=token.color.ink)

    # glass highlight
    c.opacity(0.10)
    glass = c.linear(cx, cy - r, cx, cy, [[0.0, "#ffffff"], [1.0, "#00000000"]])
    c.fill(c.circle(cx, cy - r * 0.25, r * 0.78), glass)
    c.opacity(1.0)

# ---- dynamic complications ---------------------------------------------
def draw_day_arc(cx, cy, r, parts):
    # fraction of the day elapsed, drawn as a conic sweep
    frac = (parts.h * 3600 + parts.m * 60 + parts.s) / 86400.0
    p = c.path()
    p.arc(cx, cy, r - 3, -math.pi / 2, -math.pi / 2 + frac * 2 * math.pi)
    grad = c.conic(cx, cy, -math.pi / 2,
                   [[0.0, token.color.warm], [0.5, token.color.accent], [1.0, token.color.warm]])
    c.opacity(0.85)
    c.stroke(p, grad, width=3, cap="round")
    c.opacity(1.0)

def hand(cx, cy, angle, length, width, color, tail):
    p = c.path()
    p.move_to(cx - math.cos(angle) * tail, cy - math.sin(angle) * tail)
    p.line_to(cx + math.cos(angle) * length, cy + math.sin(angle) * length)
    c.shadow(0, 2, 6, "#00000066")
    c.stroke(p, c.solid(color), width=width, cap="round")
    c.shadow(0, 0, 0, "#00000000")

def draw_analog(cx, cy, r, parts):
    sec = parts.s + parts.ms / 1000.0
    minute = parts.m + sec / 60.0
    hour = (parts.h % 12) + minute / 60.0

    a_h = (hour / 12.0) * 2 * math.pi - math.pi / 2
    a_m = (minute / 60.0) * 2 * math.pi - math.pi / 2
    a_s = (sec / 60.0) * 2 * math.pi - math.pi / 2

    hand(cx, cy, a_h, r * 0.50, 6, token.color.ink, 10)
    hand(cx, cy, a_m, r * 0.72, 4, token.color.ink, 12)
    hand(cx, cy, a_s, r * 0.80, 2, token.color.accent, 18)

    c.fill(c.circle(cx, cy, 6), c.solid(token.color.accent))
    c.fill(c.circle(cx, cy, 2.5), c.solid(token.color.dial))

def draw_digital(cx, cy, r, parts):
    c.text(f"{parts.h:02d}:{parts.m:02d}", cx, cy - 4,
           size=44, align="center", color=token.color.ink)
    c.text(f"{parts.s:02d}", cx, cy + 30,
           size=20, align="center", color=token.color.accent)
    c.text(parts.weekday + " · " + parts.day + " " + parts.month_name,
           cx, cy + 58, size=13, align="center", color=token.color.dim)

def draw_date_badge(cx, cy, r, parts):
    # clickable complication at 6 o'clock
    bx = cx - 26
    by = cy + r * 0.42
    badge = c.rounded_rect(bx, by, 52, 22, 6)
    c.fill(badge, c.solid("#ffffff14"))
    c.text(str(parts.day), cx, by + 16, size=13, align="center", color=token.color.ink)
    c.hit("date", badge)

def draw():
    parts = time.parts()
    w = c.width
    h = c.height
    cx = w / 2
    cy = h / 2
    r = math.min(w, h) / 2 - 6

    c.clear(0, 0, w, h)
    c.static("face", lambda: draw_face())

    # cross-fade between analog and digital
    if mode_t < 0.999:
        c.opacity(1.0 - mode_t)
        draw_day_arc(cx, cy, r, parts)
        draw_analog(cx, cy, r, parts)
        draw_date_badge(cx, cy, r, parts)
        c.opacity(1.0)
    if mode_t > 0.001:
        c.opacity(mode_t)
        draw_digital(cx, cy, r, parts)
        c.opacity(1.0)

    if hover:
        c.icon(icons.clock, w - 26, 10, 16, 16, token.color.dim)

    c.semantics(label="Clock", role="img",
                value=f"{parts.h:02d}:{parts.m:02d}",
                actions=[{"name": "Toggle mode", "on": "click"}])

# ---- events -------------------------------------------------------------
on create:
    c = ui.canvas(id="clock", size=(260, 260), frame_ms=16)
    c.on_pointer = lambda e: pointer(e)
    c.on_click = lambda: toggle()
    ui.add(c)
    draw()

def pointer(e):
    global hover, hit_id
    hover = e.kind != "leave"
    hit_id = e.hit
    if e.kind == "down" and e.hit == "date":
        apps.launch("calendar")
    c.invalidate()

def toggle():
    global mode
    mode = "digital" if mode == "analog" else "analog"
    ui.tween(state, "mode_t", 1.0 if mode == "digital" else 0.0, 220, "ease-out-cubic")

on tick(16ms):
    draw()

on resize(w, h):
    c.drop_static("face")
    draw()

on theme.change:
    c.drop_static("face")
    draw()

on hide:
    c.frame_ms = 0          # stop the frame clock while occluded

on show:
    c.frame_ms = 16
    draw()

on suspend:
    c.frame_ms = 0

on resume:
    c.frame_ms = 16
    draw()

on close:
    return False            # widgets hide rather than quit
```

### 8.4 Build, preview, install

```bash
# validate
cppux-build lint projects/atrium-clock/clock.yaml --strict

# render a preview image (headless backend)
cppux-build preview projects/atrium-clock/clock.yaml out/clock/preview.png

# Linux desktop widget on Wayland, pinned to the desktop layer
cppux-build build projects/atrium-clock/clock.yaml \
    --target linux --render wayland --gpu gl \
    --widget-layer desktop --widget-anchor top_right --widget-size 260x260 \
    --out out/clock

# same source, Windows and macOS
cppux-build build projects/atrium-clock/clock.yaml --target windows --controls painted --out out/clock-win
cppux-build build projects/atrium-clock/clock.yaml --target macos   --controls painted --out out/clock-mac
```

### 8.5 Hosting it on a desktop

```yaml
# in a full_desktop definition
applications:
  - { name: atrium_clock, source: ../atrium-clock/clock.ps, category: widgets }
shell:
  widgets:
    - { id: atrium.clock, anchor: top_right, margin: [16, 16], layer: desktop }
    - { id: atrium.clock, anchor: bottom_left, instance: "second" }   # multi-instance
```

---

## 9. Quick reference

**Canvas script verbs:** `path, rect, circle, rounded_rect, fill, stroke, text, image, icon, solid, linear, radial, conic, save, restore, translate, rotate, scale, clip, opacity, blend, shadow, static, drop_static, hit, invalidate, semantics`.

**Widget keys:** `id, title, size, min_size, max_size, anchor, margin, layer, click_through, show_in_taskbar, resizable, snap_grid, frame_ms, persist, instances, theme_follow`.

**New diagnostics:** E012 size bounds · E013 anchor/layer · W212 desktop-layer fallback · W321 missing canvas semantics.

The canvas gives CPPUX genuine runtime vector graphics; the `widget` target gives it a first-class desktop-gadget class; and the clock service demonstrates both together — cached static art, a smooth sweeping second hand, a conic day-arc, hover and hit-tested complications, an eased mode cross-fade, and correct suspend/resume behavior, all from one `.ps` source that builds unchanged on Linux, Windows, and macOS.
