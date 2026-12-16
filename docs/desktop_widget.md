<!-- docs/desktop_widget.md -->
# Writing Desktop Widgets — Production Manual

Widgets are small, always-on surfaces pinned to the desktop: clocks, weather, meters, launchers. This manual covers the widget contract as validated by the compiler and the production discipline that makes widgets good citizens. Canvas API: [vector_graphics.md](vector_graphics.md); script rules: [cxscript.md](cxscript.md).

> **Status:** the compiler fully validates and builds `kind: widget`. The platform `widget_host` service (desktop-layer pinning, anchors, placement persistence) is a runtime contract not implemented in the bundled native tree — see [README.md](README.md).

## 1. The widget contract

A widget is a component with: a stable reverse-DNS **id**; a default **size** with min/max bounds; an **anchor** and **layer**; pure paint; declared data access; and accessibility semantics for every interactive region. Multiple instances are independent; configuration and placement persist per instance.

## 2. Definition

```yaml
apiVersion: cppux/v1
kind: widget
metadata: { name: acme-clock, version: 1.2.0, description: Analog clock }
scripts:
  - { source: clock.ps, mode: vm, sandbox: strict, fuel: 300000 }
widget:
  id: com.acme.clock            # required (E012)
  size: [260, 260]
  min_size: [180, 180]
  max_size: [520, 520]
  anchor: bottom_right          # free|top_left|top_right|bottom_left|bottom_right|center
  layer: desktop                # desktop|normal|overlay
target: { platform: linux, render: wayland, controls: painted }
interaction: { pointer: true, touch: true, target_min: 44px }
icons: { sizes: [16, 24, 32] }
```

Validation: id required; `min_size ≤ size ≤ max_size` per axis (`E012`); anchor/layer enums (`E013`). CLI overrides: `--widget-layer --widget-anchor --widget-size WxH`. VM mode with a strict sandbox and modest fuel is the recommended hosting profile: widgets are the natural hot-reload surface.

## 3. Script skeleton

```python
# clock.ps — state → static art → dynamic content → one pure paint → events
from "lib::ui" import ui
from "lib::time" import time

theme = None
size_px = 260

on create:
    theme = ui.config("theme")
    ui.canvas.static("dial", draw_dial)      # recorded once per size/theme

def draw_dial(ctx):
    ctx.save()
    # face, ticks, numerals — invariant art only
    ctx.restore()

on paint(ctx):                               # pure: no I/O, no allocation
    t = time.parts()
    ctx.save()
    draw_hands(ctx, t.hour, t.minute, t.second)
    ctx.restore()

on resize(w, h):
    size_px = min(w, h)
    ui.canvas.drop_static("dial")
    ui.canvas.static("dial", draw_dial)
    ui.canvas.invalidate()

on theme.change(th):
    theme = th
    ui.canvas.drop_static("dial")
    ui.canvas.static("dial", draw_dial)

on tick:
    ui.canvas.invalidate(hand_bounds())      # smallest damaged region
```

(The `ui.canvas` static/damage helpers are the script-level lowering of the native `static_layer`/`invalidate` API — a runtime contract; the native C++ side is implemented and tested.)

## 4. Production discipline

- **Paint purity** (design rule 1): no I/O, network, or allocation in paint. Fetch in events/async, store, invalidate.
- **Damage discipline**: invalidate the hands' bounding box, not the face. Full invalidation only on resize/theme.
- **Resolution independence**: draw in DIPs; derive stroke widths and font sizes from `size_px`; test at min and max sizes.
- **Text & icons**: use the text system (never hand-rolled glyph math); tint A8 Material icons per theme.
- **Lifecycle & power**: pause animation on `screen_off`/`suspend`; respect `ui.reduce_motion`; coalesce ticks; budget with `ui.frame_ms` (a 60 fps widget that costs 4 ms/frame is a defect on battery).
- **Accessibility**: `ui.semantics` label/role/value for the widget and every hit region; focusable controls participate in the focus ring; motion honors reduce-motion.
- **Failure states**: data unavailable → draw a calm stale/offline state with timestamp, never a blank or a spinner forever.

## 5. Data, config, persistence

Read configuration via `ui.config`/`ui.instance`; persist per-instance state through `lib::vault` (capability-gated writes) or the state block. Async fetch pattern:

```python
on tick:
    if due():
        r = await vault.read("weather/current")
        if r.ok: data = r.value
        ui.canvas.invalidate()
```

## 6. Testing & CI

```sh
gen-desktop lint clock.yaml --strict
gen-desktop preview clock.yaml out/clock.png --at 10:09 --widget-size 260x260
gen-desktop preview clock.yaml out/clock-dark.png --state theme=dark
gen-desktop build --input clock.yaml --script-mode vm --out out
```

Freeze time (`--at`) for deterministic golden images; render state variants (offline/stale/error) and size extremes; build the cross-platform matrix. (`preview` is plan-level today; golden-image automation is on the roadmap.)

## 7. Distribution & hosting

Package as `cxpkg` (component bundle) or platform packages; host from a desktop definition via the `widgets:` list. Placement persistence and layer pinning are the `widget_host` runtime contract: Wayland layer-shell desktop layer, Windows desktop band, macOS desktop window level. Until that service ships in your runtime distribution, widgets run as ordinary framed surfaces (`layer: normal`).

## 8. Pre-ship checklist

- [ ] lint strict clean; id/size/anchor/layer validated
- [ ] paint pure; static art cached; damage minimal; frame budget measured
- [ ] min/max size and dark/light themes rendered; reduce-motion honored
- [ ] semantics on all hit regions; keyboard/gamepad focus works if enabled
- [ ] offline/stale states designed; persistence per instance; no capability creep
- [ ] VM sandbox strict + fuel budget set; hot-reload smoke-tested
