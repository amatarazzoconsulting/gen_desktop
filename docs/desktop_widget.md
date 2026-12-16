# CPPUX 1.0 — Production Manual: Writing Desktop Widgets

**Audience:** engineers shipping widgets to real desktops. This manual covers authoring, structure, budgets, testing, packaging, deployment, and failure handling — not just the API surface.

---

## 1. Scope and the widget contract

A **widget** (`kind: widget`, `role: application`) is a chromeless, anchored, persistent desktop application. It is not a window with a title bar and not an appliance.

**Choose the right target:**

| Need | Use |
|---|---|
| Ambient, always-present, glanceable surface | `widget` |
| Full window with chrome, menus, documents | `dashboard` / `full_desktop` app |
| Locked single-purpose device UI | `kiosk` / `appliance` |

**The widget contract — six rules that production widgets must honor:**

1. **Never quit.** `on close` returns `False`; the host hides you.
2. **Draw is pure.** No I/O, no network, no mutation of external state inside the paint path.
3. **Cache invariant art.** Static layers re-record only on resize/theme change.
4. **Idle at zero.** Event-driven widgets set `frame_ms: 0`; animated widgets stop the clock when hidden.
5. **Declare semantics.** Every canvas exposes an accessibility node.
6. **Degrade visibly.** Offline/error states are designed, not blank.

---

## 2. Project anatomy

```
my-widget/
├── widget.yaml           # definition (kind: widget)
├── widget.ps             # service script
├── assets/
│   ├── mark.svg
│   └── tick.wav          # optional
├── tests/
│   ├── golden/           # reference preview images
│   └── interact.py       # headless event injection
├── CHANGELOG.md
└── README.md
```

**Naming conventions**

| Item | Convention | Example |
|---|---|---|
| `metadata.name` | snake_case, build symbol | `weather_card` |
| `widget.id` | reverse-DNS, stable forever | `com.acme.weather` |
| Script file | matches widget purpose | `weather.ps` |
| Instance names | lowercase slug | `paris`, `office` |

`widget.id` is the persistence key. **Never change it after release** — placement, size, and per-instance state are keyed on it.

---

## 3. Definition reference (with production guidance)

```yaml
apiVersion: cppux/v1
kind: widget
metadata: { name: weather_card, version: 1.2.0 }
scripts: [widget.ps]
target: { platform: auto, render: auto, role: application, controls: painted, gpu: gl }
widget:
  id: com.acme.weather
  title: Weather
  size: [300, 180]
  min_size: [240, 150]
  max_size: [480, 320]
  anchor: top_right
  margin: [16, 16]
  layer: desktop
  click_through: false
  show_in_taskbar: false
  resizable: true
  snap_grid: 8px
  frame_ms: 0
  persist: true
  instances: multiple
  theme_follow: true
  config: { city: "Paris", units: "metric" }
tokens:
  color: { card: "#101820", ink: "#E8EEF5", accent: "#4FC3F7", dim: "#7C8CA1", warn: "#F2AA4C" }
capabilities:
  fs.write: true          # only for the local cache
```

| Key | Production guidance |
|---|---|
| `size` / `min_size` / `max_size` | Always set all three. Design at `min_size` first; verify layout at `max_size`. |
| `layer` | `desktop` for ambient widgets; `overlay` only for HUDs. Expect **W212** fallback on hosts without a desktop layer. |
| `frame_ms` | `0` for data widgets, `16` for smooth animation, `1000` for stepping clocks. Never `16` on a widget that only updates hourly. |
| `click_through` | `true` only for pure decoration; it disables all interaction including a11y actions. |
| `instances` | `multiple` requires per-instance config and state keying (§10). |
| `persist` | Keep `true`; users expect placement to survive restarts. |
| `theme_follow` | Keep `true`; hard-coded colors are the most common production defect. |
| `config` | Defaults only. Instance overrides come from the host. |

---

## 4. The canonical script skeleton

Every production widget follows this shape. Copy it as your starting point.

```python
from "lib::ui" import ui
from "lib::time" import time
from "lib::math" import math

# ---- 1. state (module-level, per instance) ------------------------------
c = None
data = None
err = ""

# ---- 2. invariant art ---------------------------------------------------
def draw_chrome():
    c.fill(c.rounded_rect(0, 0, c.width, c.height, 14), c.solid(token.color.card))

# ---- 3. dynamic content -------------------------------------------------
def draw_content():
    if err != "":
        c.text("Unavailable", c.width / 2, c.height / 2, size=15,
               align="center", color=token.color.warn)
    elif data is None:
        c.text("Loading…", c.width / 2, c.height / 2, size=15,
               align="center", color=token.color.dim)
    else:
        c.text(f"{data.temp_c}°", c.width / 2, c.height / 2, size=40,
               align="center", color=token.color.ink)

# ---- 4. the single paint entry point (pure) -----------------------------
def draw():
    c.clear(0, 0, c.width, c.height)
    c.static("chrome", lambda: draw_chrome())
    draw_content()
    c.semantics(label="Weather", role="img",
                value=f"{data.temp_c} degrees" if data else "loading")

# ---- 5. events ----------------------------------------------------------
on create:
    c = ui.canvas(id="main", size=(300, 180), frame_ms=0)
    ui.add(c)
    draw()
    refresh()

def refresh():
    pass                      # async work lives here, never in draw()

on resize(w, h):
    c.drop_static("chrome")
    draw()

on theme.change:
    c.drop_static("chrome")
    draw()

on show:
    draw()

on hide:
    c.frame_ms = 0

on suspend:
    c.frame_ms = 0

on resume:
    draw()

on close:
    return False
```

---

## 5. Canvas production patterns

### 5.1 Static layers

Record expensive, unchanging art once:

```python
c.static("chrome", lambda: draw_chrome())
```

Invalidate it **only** on the events that change it:

| Event | Drop static? |
|---|---|
| `on resize` | Yes — geometry changed |
| `on theme.change` | Yes — colors changed |
| DPI change (delivered as resize) | Yes |
| Data update | **No** |
| Pointer hover | **No** |

### 5.2 Damage discipline

For animated widgets, invalidate the moving region rather than the surface:

```python
c.invalidate(cx - r, cy - r, 2 * r, 2 * r)     # hands only
```

Full-surface `invalidate()` every frame is the leading cause of widget CPU complaints.

### 5.3 Resolution independence

Draw in DIPs; never multiply by DPI yourself. The context applies `device_scale`. Re-tessellation happens automatically when scale changes — that is why `on resize` must drop static layers.

### 5.4 Text and icons

Use `c.text(...)` and `c.icon(...)` — they share the glyph/icon atlases. Do not bake text into SVG assets; it will not scale or theme.

---

## 6. Lifecycle, power, and scheduling

| Event | Required action |
|---|---|
| `on create` | Build canvas, register handlers, first draw, kick off initial fetch |
| `on tick(ms)` | Only if `frame_ms > 0`. Check staleness; do not fetch every tick |
| `on show` / `on hide` | Restore / zero the frame clock |
| `on suspend` / `on resume` | Zero the clock; on resume, redraw and refresh if stale |
| `on resize` | Drop static layers, redraw |
| `on theme.change` | Drop static layers, redraw |
| `on close` | Return `False` |

**Scheduling rule:** separate *frame rate* from *data rate*.

```python
on tick(60000ms):            # cheap staleness check
    if time.monotonic() - last_fetch > 600000:
        refresh()
```

A weather widget with `frame_ms: 0` and a 10-minute data TTL consumes **zero CPU while idle**.

---

## 7. Interaction and accessibility

### 7.1 Hit regions

```python
c.hit("refresh", c.rounded_rect(c.width - 34, 8, 26, 26, 6))
c.on_pointer = lambda e: pointer(e)

def pointer(e):
    if e.kind == "down" and e.hit == "refresh":
        refresh()
    c.invalidate()
```

### 7.2 Semantics (mandatory)

```python
c.semantics(label="Weather in Paris", role="img",
            value="12 degrees, light rain",
            actions=[{"name": "Refresh", "on": "refresh"}])
```

Missing semantics raises **W321** and fails `--strict`. Update `value` whenever the displayed data changes.

### 7.3 Motion

Honor `reduce_motion`: skip tweens and jump to the end state.

```python
if ui.reduce_motion():
    mode_t = target
else:
    ui.tween(state, "mode_t", target, 220, "ease-out-cubic")
```

---

## 8. Theming

- Reference `token.color.*` everywhere; never inline hex for themeable surfaces.
- Provide a token block with sane defaults so the widget renders standalone.
- Test both light and dark palettes in CI (§12).
- Maintain **4.5:1** contrast for body text against the card fill; verify at `min_size`.

---

## 9. Data, async, and failure states

**Rules**

1. All I/O happens in an `async def`, never in `draw()`.
2. Guard against overlapping fetches with a `fetching` flag.
3. Cache last-good data locally; render it while refreshing.
4. Back off on failure; never hot-loop a failing endpoint.
5. Render three explicit states: **loading**, **ready**, **error/offline**.

```python
async def refresh():
    global fetching, data, err, last_fetch, backoff
    if fetching:
        return
    fetching = True
    result, e = await weather.current(city)
    fetching = False
    last_fetch = time.monotonic()
    if e == "":
        data = result
        err = ""
        backoff = 60000
        cache_write(result)
    else:
        err = e
        backoff = math.min(backoff * 2, 900000)
    draw()
```

---

## 10. Multi-instance, config, and persistence

Each instance runs its own script state. Read instance config through `ui.config`:

```python
city  = ui.config("city", "Paris")
units = ui.config("units", "metric")
```

Host-side placement and per-instance overrides:

```yaml
shell:
  widgets:
    - { id: com.acme.weather, anchor: top_right,  instance: paris,  config: { city: "Paris" } }
    - { id: com.acme.weather, anchor: bottom_left, instance: oslo,   config: { city: "Oslo" } }
```

Key any local cache by instance:

```python
def cache_path():
    return f"~/.cache/cppux/widgets/com.acme.weather/{ui.instance()}.json"
```

---

## 11. Performance budgets

| Metric | Budget | How to verify |
|---|---|---|
| Static art record | < 2 ms, once per resize/theme | `--verbose` build log + runtime trace |
| Per-frame draw (300×300) | < 1 ms CPU | headless frame timing |
| Idle CPU, data widget | ~0% | `frame_ms: 0` + TTL scheduling |
| Idle CPU, animated widget | < 1% | partial invalidate + static layers |
| Memory per instance | < 8 MB | tessellation cache bounded |
| Cold start to first paint | < 150 ms | preview timing |

If you exceed budget: drop static-layer complexity, reduce invalidated area, lower `frame_ms`, or move heavy computation into a C plugin.

---

## 12. Testing and CI

```bash
# 1. static validation
cppux-build lint widget.yaml --strict

# 2. deterministic golden image (freeze time for reproducibility)
cppux-build preview widget.yaml tests/golden/ready.png --at "2026-12-14T10:09:36"

# 3. state variants
cppux-build preview widget.yaml tests/golden/loading.png --state loading
cppux-build preview widget.yaml tests/golden/error.png   --state error --offline

# 4. size extremes
cppux-build preview widget.yaml tests/golden/min.png --widget-size 240x150
cppux-build preview widget.yaml tests/golden/max.png --widget-size 480x320

# 5. cross-platform build matrix
cppux-build build widget.yaml --target linux   --render wayland --out ci/linux
cppux-build build widget.yaml --target windows --out ci/windows
cppux-build build widget.yaml --target macos   --out ci/macos
```

**Required test coverage:** loading / ready / error / offline, min and max size, light and dark theme, hover and hit-region interaction, suspend→resume, and multi-instance isolation.

---

## 13. Packaging, signing, and distribution

```bash
cppux-build package widget.ps \
    --kind utilities \
    --sign ./keys/acme.key \
    --repo https://apps.acme.com/repo
```

The `.cxpkg` carries the script, assets, and a manifest with `widget.id`, version, and minimum runtime version. Consumers install under policy:

```yaml
repositories:
  - { name: acme, url: "https://apps.acme.com/repo", pinned: true, signing_key: ./keys/acme.pub }
policy:
  source_lock: single
  require_signature: true
  allow_kinds: [utilities, productivity]
  max_programs: 50
```

**Release discipline:** bump `metadata.version`, never reuse a version, keep `widget.id` stable, and ship a CHANGELOG. Use `installer.update_channel: stable` for production and stage rollouts through a `beta` channel.

---

## 14. Deployment and hosting

**Hosted on a desktop** (recommended): list the widget in `shell.widgets`; the shell owns placement, layering, and lifecycle.

**Standalone**: build with `--boot autostart` so the widget launches with the session.

| Platform | `layer: desktop` mechanism |
|---|---|
| Wayland shell | layer-shell background, exclusive zone 0 |
| X11 | `_NET_WM_WINDOW_TYPE_DESKTOP`, below |
| Windows | tool window, `HWND_BOTTOM` |
| macOS | desktop window level, all spaces |

---

## 15. Isolation, reliability, and security

**Isolation:** first-party widgets may link in-process. **Third-party widgets should build with `--app-mode module`** so a crash cannot take down the shell.

**Capability minimization:** a weather widget needs `fs.write` for its cache and a network plugin — nothing else. Do not declare `system.run`.

**Plugin pinning:** URL-sourced plugins require `sha256` (E430); under a locked policy they must come from the trusted repository (E501/E504).

**Crash recovery:** standalone widgets use `--restart on-failure`; hosted widgets are restarted by the shell with backoff.

---

## 16. Worked example — production weather widget

```python
# widget.ps — com.acme.weather
from "lib::ui" import ui
from "lib::time" import time
from "lib::math" import math
from "lib::fs" import fs
from "lib::net" import net
from "lib:weather" import weather:
    def current(city: str) -> object callback done(ok: object, err: string)
from "material:rounded" import icons:
    sizes = [16, 24]
    names = ["refresh", "warning", "wifi"]

city = ui.config("city", "Paris")
c = None
data = None
err = ""
fetching = False
last_fetch = 0
backoff = 60000
hover = False

def cache_path():
    return f"~/.cache/cppux/widgets/com.acme.weather/{ui.instance()}.txt"

def cache_write(d):
    fs.write_text(cache_path(), f"{d.temp_c}|{d.condition}|{d.wind_kph}")

def cache_read():
    global data
    t = fs.read_text(cache_path())
    if t != "":
        p = t.split("|")
        if len(p) == 3:
            data = {"temp_c": num(p[0]), "condition": p[1], "wind_kph": num(p[2])}

def draw_chrome():
    c.fill(c.rounded_rect(0, 0, c.width, c.height, 14), c.solid(token.color.card))
    c.text(city, 16, 26, size=13, color=token.color.dim)
    btn = c.rounded_rect(c.width - 34, 8, 26, 26, 6)
    c.fill(btn, c.solid("#ffffff14"))
    c.icon(icons.refresh, c.width - 30, 12, 18, 18, token.color.dim)
    c.hit("refresh", btn)

def draw_content():
    cx = c.width / 2
    cy = c.height / 2 + 10
    if data is not None:
        c.text(f"{data.temp_c}°", cx, cy, size=42, align="center", color=token.color.ink)
        c.text(data.condition, cx, cy + 26, size=13, align="center", color=token.color.dim)
        c.text(f"wind {data.wind_kph} km/h", cx, cy + 46, size=11,
               align="center", color=token.color.dim)
    elif err != "":
        c.icon(icons.warning, cx - 10, cy - 30, 20, 20, token.color.warn)
        c.text("Offline", cx, cy + 6, size=15, align="center", color=token.color.warn)
    else:
        c.text("Loading…", cx, cy, size=15, align="center", color=token.color.dim)
    if err != "" and data is not None:
        c.text("stale", c.width - 16, c.height - 12, size=10,
               align="right", color=token.color.warn)

def draw():
    c.clear(0, 0, c.width, c.height)
    c.static("chrome", lambda: draw_chrome())
    draw_content()
    c.semantics(label=f"Weather in {city}", role="img",
                value=f"{data.temp_c} degrees, {data.condition}" if data else "loading",
                actions=[{"name": "Refresh", "on": "refresh"}])

async def refresh():
    global fetching, data, err, last_fetch, backoff
    if fetching:
        return
    fetching = True
    result, e = await weather.current(city)
    fetching = False
    last_fetch = time.monotonic()
    if e == "":
        data = result
        err = ""
        backoff = 60000
        cache_write(result)
    else:
        err = e
        backoff = math.min(backoff * 2, 900000)
    draw()

def pointer(e):
    global hover
    hover = e.kind != "leave"
    if e.kind == "down" and e.hit == "refresh":
        refresh()
    c.invalidate()

on create:
    c = ui.canvas(id="main", size=(300, 180), frame_ms=0)
    c.on_pointer = lambda e: pointer(e)
    ui.add(c)
    cache_read()
    draw()
    refresh()

on tick(60000ms):
    if time.monotonic() - last_fetch > backoff:
        refresh()

on net.change:
    if net.status() != "offline" and time.monotonic() - last_fetch > backoff:
        refresh()

on resize(w, h):
    c.drop_static("chrome")
    draw()

on theme.change:
    c.drop_static("chrome")
    draw()

on show:
    draw()

on suspend:
    c.frame_ms = 0

on resume:
    if time.monotonic() - last_fetch > backoff:
        refresh()
    draw()

on close:
    return False
```

```bash
cppux-build lint widget.yaml --strict
cppux-build preview widget.yaml golden/ready.png --at "2026-12-14T10:09:36"
cppux-build build widget.yaml --target linux --render wayland --gpu gl \
    --widget-layer desktop --widget-anchor top_right --app-mode module --out out/weather
cppux-build package widget.ps --kind utilities --sign keys/acme.key --repo https://apps.acme.com/repo
```

---

## 17. Pre-ship checklist

- [ ] `lint --strict` clean (no W321, no W212 unhandled)
- [ ] `widget.id` stable and reverse-DNS; version bumped
- [ ] Loading / ready / error / offline states all designed
- [ ] Static layers dropped on resize **and** theme change
- [ ] `frame_ms` appropriate; idle CPU ~0 for data widgets
- [ ] Frame clock zeroed on hide/suspend, restored on show/resume
- [ ] `on close` returns `False`
- [ ] Semantics present and updated with data
- [ ] `reduce_motion` honored
- [ ] Contrast ≥ 4.5:1 at `min_size`, light and dark
- [ ] Golden images at min and max size
- [ ] Multi-instance config and cache keyed by instance
- [ ] Capabilities minimal; plugins pinned
- [ ] Third-party build uses `--app-mode module`
- [ ] Package signed; repository policy verified
- [ ] Builds clean on Linux, Windows, macOS

---

## 18. Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Widget invisible behind windows | `layer: desktop` unsupported → **W212** | Use `layer: normal`, or host on a compositor with a background layer |
| High idle CPU | `frame_ms: 16` on a data widget | Set `frame_ms: 0`, schedule by TTL |
| Blurry on HiDPI | Static layer not dropped on scale change | Drop static layers in `on resize` |
| Stale data forever | Fetch loop hot-failing, no backoff | Add exponential backoff; refresh on `net.change` |
| Clicks do nothing | `click_through: true` | Set `false`; verify hit regions |
| Colors wrong after theme switch | Hard-coded hex, or static not dropped | Use tokens; drop static on `theme.change` |
| Screen reader silent | Missing semantics → **W321** | Add `c.semantics(...)` |
| Widget quits on close | `on close` returns `True` | Return `False` |
| Plugin fails to load | E401/E402/E403/E404 | Check `paths.plugins`, ABI, manifest signatures |
| Install rejected | E501–E505 | Verify source lock, signature, kind, quota |

---

## 19. Appendix — CLI quick reference

| Command | Purpose |
|---|---|
| `lint widget.yaml --strict` | validation gate |
| `preview widget.yaml out.png [--at ISO] [--state S] [--offline]` | deterministic golden render |
| `build widget.yaml --widget-layer/--widget-anchor/--widget-size` | compile with placement overrides |
| `build … --app-mode module` | crash-isolated third-party widget |
| `package widget.ps --kind … --sign … --repo …` | signed distribution |
| `fetch widget.yaml` | prefetch URL imports for offline builds |

**Widget diagnostics:** E012 size bounds · E013 anchor/layer · W212 desktop-layer fallback · W321 missing semantics · E401–E404 plugin load · E430–E434 URL acquisition · E501–E505 install policy.

---

**The production summary:** keep the paint path pure, cache what does not change, invalidate only what moves, stop the clock when nobody is looking, design your failure states, declare your semantics, minimize your capabilities, and isolate third-party code. Do those eight things and a CPPUX widget is cheap, calm, accessible, and identical across Linux, Windows, and macOS.
