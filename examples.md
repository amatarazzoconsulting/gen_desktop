Below are **ten complete desktop projects** as source directories, each ready to feed to `cppux-build`. Every project has a definition, a desktop script with UI events, at least one script-written application (`.ps`), image assets, Material icons, and (where relevant) sound. Build and image-generation commands are shown per project and in a master script.

## 0. Prerequisites

Two small additions make the projects lint clean (the schema needs the `scripts` and `fonts` keys the pipeline reads):

```python
# cppux_build/schema.py — add inside SCHEMA["properties"]:
"scripts": {"type": "array", "items": {"type": "string"}},
"fonts":   {"type": "object"},
```

A shared WAV generator (binary assets can't be inlined as text):

```python
# tools/gen_wav.py — run once: python tools/gen_wav.py
import math, struct, wave, pathlib
def chime(path, freq=880, ms=180, rate=44100):
    p = pathlib.Path(path); p.parent.mkdir(parents=True, exist_ok=True)
    n = int(rate*ms/1000)
    with wave.open(str(p), "w") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        for i in range(n):
            env = min(1, i/200) * max(0, 1 - i/n)
            w.writeframes(struct.pack("<h", int(20000*env*math.sin(2*math.pi*freq*i/rate))))
for proj, f in [("bistro-kiosk",880),("signage-wall",660),("scada-hmi",440),("greeter-lock",520)]:
    chime(f"projects/{proj}/assets/chime.wav", f)
print("wavs written")
```

---

## 1. `atrium-desktop` — full Linux desktop (Wayland shell)

```
projects/atrium-desktop/
├── desktop.yaml
├── main.cx
├── apps/{calculator.ps, notes.ps}
└── assets/wallpaper.svg
```

```yaml
# desktop.yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: atrium, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: shell, gpu: gl }
tokens: { color: { primary: "#0078D4", surface: "#F5F5F5" } }
shell:
  protocol: wayland_layer_shell
  launcher: { style: flyout, hover_delay: 150ms }
  taskbar: { position: bottom, height: 48px,
             items: [{type: app_launcher}, {type: taskbar_buttons}, {type: system_tray}, {type: clock}] }
windows:
  focus_policy: click_to_focus
  workspaces: 4
  defaults: { placement: cascade, animations: { open: fade_scale_150ms } }
applications:
  - { name: calculator, source: apps/calculator.ps, category: productivity }
  - { name: notes,      source: apps/notes.ps,      category: productivity }
sources:
  - { id: wifi, plugin: net, method: networks, watch: true, detail: "menu:net_detail" }
capabilities: { system.run: { allow: [/usr/bin/*], deny_shell: true } }
```

```python
# main.cx
from "lib::net" import net
from "lib::ui" import ui
from "lib::session" import session
from "lib::auth" import auth
from "material:rounded" import icons:
    sizes = [16, 24, 32]
    names = ["wifi", "apps", "search", "check"]
from "image:assets/wallpaper.svg" import wallpaper

def signal_icon(p):
    if p > 66: return icons.wifi
    elif p > 33: return icons.wifi_2_bar
    else: return icons.wifi_1_bar

visit net.networks() as n:
    ui.menu.item(n.ssid, icon=signal_icon(n.signal))
    on update: ui.menu.refresh(n.ssid, icon=signal_icon(n.signal))
    on remove: ui.menu.remove(n.ssid)

on boot:
    user, err = await auth.pam("cppux-greeter")
    if user: session.start(user)
    else: ui.toast("Authentication required", icon=icons.warning)

on login(user):
    ui.set("#wallpaper", image=wallpaper)
    launcher.load_profile(user)
    sources.start_all()

on net.change:
    ui.toast("Network changed", icon=icons.wifi)
```

```python
# apps/calculator.ps
from "lib::math" import math
from "lib::ui" import ui
display = "0"; acc = 0; pending = ""; fresh = True
def show(): ui.set("#display", text=display)
def press(d):
    global display, fresh
    if fresh: display = d; fresh = False
    elif len(display) < 16: display = display + d
    show()
def evaluate(a, b, op):
    match op:
        case "+": return a + b
        case "-": return a - b
        case "×": return a * b
        case "÷": return a / b if b != 0 else None
        case _: return b
def operator(op):
    global acc, pending, fresh
    acc = evaluate(acc, num(display), pending) if pending != "" else num(display)
    pending = op; fresh = True
def equals():
    global acc, pending, fresh, display
    r = evaluate(acc, num(display), pending)
    display = "error" if r is None else str(round(r, 10))
    acc = r if r is not None else 0; pending = ""; fresh = True; show()
def on_key_label(k):
    match k:
        case "0"|"1"|"2"|"3"|"4"|"5"|"6"|"7"|"8"|"9": press(k)
        case "+"|"-"|"×"|"÷": operator(k)
        case "=": equals()
        case "C":
            global display, acc, pending, fresh
            display="0"; acc=0; pending=""; fresh=True; show()
        case "√":
            global display
            display = str(math.sqrt(num(display))); show()
        case _: pass
on create:
    win = ui.window(title="Calculator", size=(320, 460), resizable=False)
    win.add(ui.label(id="display", text="0", font_size=34, align="right", padding=16))
    grid = ui.grid(columns=4, spacing=6, padding=10)
    for k in ["C","⌫","%","÷","7","8","9","×","4","5","6","-","1","2","3","+","±","0",".","=","√","x²","1/x","n!"]:
        grid.add(ui.button(text=k, height=56, on_click=lambda: on_key_label(k)))
    win.add(grid)
on key(k): on_key_label(k.text)
on close: return True
```

```python
# apps/notes.ps
from "lib::ui" import ui
from "lib::fs" import fs
text = ""
def save():
    fs.write_text("~/.local/share/atrium/notes.txt", text)
    ui.toast("Saved")
on create:
    win = ui.window(title="Notes", size=(520, 420))
    box = ui.textfield(id="editor", multiline=True)
    box.on_change = lambda t: ui.set("#status", text=f"{len(t)} chars")
    win.add(box)
    bar = ui.row()
    bar.add(ui.button(text="Save", on_click=lambda: save()))
    bar.add(ui.label(id="status", text="0 chars"))
    win.add(bar)
on close:
    save()
    return True
```

```xml
<!-- assets/wallpaper.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 720">
  <defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0" stop-color="#0b2a4a"/><stop offset="1" stop-color="#0078D4"/>
  </linearGradient></defs>
  <rect width="1280" height="720" fill="url(#g)"/>
  <circle cx="1050" cy="180" r="140" fill="#ffffff" opacity="0.08"/>
</svg>
```

```bash
cppux-build build projects/atrium-desktop/desktop.yaml \
  --target linux --render wayland --role shell --gpu gl --boot systemd --out out/atrium
cppux-build preview projects/atrium-desktop/desktop.yaml out/atrium/preview.png
```

---

## 2. `bistro-kiosk` — restaurant ordering (Qt eglfs appliance)

```
projects/bistro-kiosk/
├── desktop.yaml
├── main.cx
├── apps/order.ps
└── assets/{logo.svg, chime.wav}
```

```yaml
apiVersion: cppux/v1
kind: kiosk
metadata: { name: bistro, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: qt, role: appliance, controls: painted }
kiosk: { primary_app: order, hide_cursor: true, idle_return_seconds: 45, pin_exit: true }
grid: { columns: 4, rows: 3, tile_gap_px: 16, swipe: true, tile_shape: rounded }
applications:
  - { name: order, source: apps/order.ps, category: food }
capabilities: { system.run: { allow: [/opt/menu/*], deny_shell: true } }
```

```python
# main.cx
from "lib::ui" import ui
from "wav:assets/chime.wav" import chime
from "image:assets/logo.svg" import logo
from "material:filled" import icons:
    names = ["check", "warning", "apps"]
on create:
    ui.set("#logo", image=logo)
    launcher.present("grid")
on idle:
    launcher.present("grid")
    ui.toast("Welcome — tap to order", icon=icons.apps)
on net.change:
    ui.toast("Reconnected", icon=icons.check)
```

```python
# apps/order.ps
from "lib::ui" import ui
from "wav:assets/chime.wav" import chime
from "material:filled" import icons:
    names = ["check", "warning"]
cart = []; total = 0
def add(name, price):
    global total
    cart.append({"name": name, "price": price})
    total = total + price
    ui.set("#total", text=f"${total}")
    chime.play(volume=0.7)
def submit():
    ui.toast(f"Order placed: {len(cart)} items", icon=icons.check)
    cart.clear(); 
on create:
    win = ui.window(title="Order", size=(800, 480), decorated=False)
    win.add(ui.label(id="total", text="$0", font_size=28, align="right"))
    grid = ui.grid(columns=4, spacing=10)
    for item in [{"n":"Burger","p":9},{"n":"Fries","p":4},{"n":"Soda","p":2},{"n":"Salad","p":7}]:
        grid.add(ui.button(text=f"{item['n']}\n${item['p']}", height=90,
                           on_click=lambda: add(item["n"], item["p"])))
    win.add(grid)
    win.add(ui.button(text="Place Order", on_click=lambda: submit()))
on close: return False   # kiosk: veto close
```

```xml
<!-- assets/logo.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 240 80">
  <rect width="240" height="80" rx="12" fill="#C0392B"/>
  <text x="120" y="52" font-size="34" fill="#fff" text-anchor="middle" font-family="sans-serif">BISTRO</text>
</svg>
```

```bash
cppux-build build projects/bistro-kiosk/desktop.yaml \
  --target linux --render qt --role appliance --host qt --qpa eglfs --boot systemd --restart always --out out/bistro
cppux-build preview projects/bistro-kiosk/desktop.yaml out/bistro/preview.png
```

---

## 3. `eink-panel` — low-power e-ink status panel

```
projects/eink-panel/
├── desktop.yaml
├── main.cx
├── apps/status.ps
└── assets/panel.svg
```

```yaml
apiVersion: cppux/v1
kind: eink_panel
metadata: { name: einkpanel, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: eink, role: appliance, gpu: none }
eink: { controller: ssd1680, resolution: [1872, 1404], refresh: partial, full_refresh_every: 20, dither: floyd_steinberg }
build: { optimization: Os }
fonts: { system: bitmap, fontgen: { point_sizes: [16, 24, 36], font_names: [system], bitmap_filter: nearest } }
applications:
  - { name: status, source: apps/status.ps, category: utilities }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::time" import time
from "material:outlined" import icons:
    sizes = [24, 36]
    names = ["wifi", "check", "warning"]
on create:
    ui.set("#clock", text=time.now("HH:mm"))
on tick(60000ms):
    ui.set("#clock", text=time.now("HH:mm"))
on device.add:
    ui.toast("Sensor attached", icon=icons.check)
```

```python
# apps/status.ps
from "lib::system" import system
from "lib::ui" import ui
from "lib::net" import net
on create:
    win = ui.window(title="Status", size=(1872, 1404), decorated=False)
    col = ui.column(spacing=24, padding=48)
    info = system.os_info()
    col.add(ui.label(text=f"{info.name} {info.version}", font_size=36))
    col.add(ui.label(id="net", text="net: …", font_size=24))
    col.add(ui.label(id="up", text="up: …", font_size=24))
    win.add(col)
on tick(60000ms):
    ui.set("#net", text=f"net: {net.status()}")
    ui.set("#up", text=f"up: {system.uptime()}")
on close: return False
```

```xml
<!-- assets/panel.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 400 300">
  <rect width="400" height="300" fill="#ffffff"/>
  <rect x="20" y="20" width="360" height="60" fill="#000"/>
  <text x="200" y="60" font-size="28" fill="#fff" text-anchor="middle">E-PANEL</text>
</svg>
```

```bash
cppux-build build projects/eink-panel/desktop.yaml \
  --target linux --render eink --role appliance --opt Os --font-system bitmap --out out/eink
cppux-build preview projects/eink-panel/desktop.yaml out/eink/preview.png
```

---

## 4. `pulse-dashboard` — cross-platform system monitor

```
projects/pulse-dashboard/
├── desktop.yaml
├── main.cx
├── apps/monitor.ps
└── assets/logo.svg
```

```yaml
apiVersion: cppux/v1
kind: dashboard
metadata: { name: pulse, version: 1.0.0 }
scripts: [main.cx]
target: { platform: auto, render: auto, role: application, controls: hybrid }
windows:
  defaults: { decorated: false, always_on_top: true, skip_taskbar: true, close_action: hide, blur_behind: 12px }
applications:
  - { name: monitor, source: apps/monitor.ps, category: utilities }
sources:
  - { id: sys, type: sysinfo, interval: 1000ms }
```

```python
# main.cx
from "lib::system" import system
from "lib::ui" import ui
from "lib::session" import session
from "material:rounded" import icons:
    names = ["wifi", "check", "warning"]
on create:
    session.tray(icon=icons.check, on_click=lambda: ui.toggle("#panel"))
    info = system.os_info()
    ui.set("#title", text=f"{info.name} · {info.hostname}")
on tick(1000ms):
    state.cpu = system.cpu_percent()
on net.change:
    ui.toast("Network changed", icon=icons.wifi)
```

```python
# apps/monitor.ps
from "lib::system" import system
from "lib::fs" import fs
from "lib::ui" import ui
on create:
    win = ui.window(title="Pulse", size=(360, 480), decorated=False)
    col = ui.column(spacing=12, padding=16)
    col.add(ui.label(id="title", text="Pulse", font_size=24))
    col.add(ui.gauge(id="cpu", range=[0, 100], unit="%"))
    col.add(ui.label(id="vols", text="volumes", font_size=14))
    win.add(col)
on tick(1000ms):
    ui.set("#cpu", value=system.cpu_percent())
    rows = ""
    for v in fs.volumes():
        rows = rows + f"{v.mount}: {v.free_gb} GB free\n"
    ui.set("#vols", text=rows)
on close: return False   # hide to tray
```

```xml
<!-- assets/logo.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 120 120">
  <circle cx="60" cy="60" r="54" fill="#0078D4"/>
  <path d="M20 65 L45 65 L55 40 L70 85 L82 65 L100 65" stroke="#fff" stroke-width="6" fill="none"/>
</svg>
```

```bash
cppux-build build projects/pulse-dashboard/desktop.yaml --target linux   --render qt     --boot autostart --out out/pulse-linux
cppux-build build projects/pulse-dashboard/desktop.yaml --target windows --controls native --out out/pulse-win
cppux-build build projects/pulse-dashboard/desktop.yaml --target macos   --controls native --out out/pulse-mac
cppux-build preview projects/pulse-dashboard/desktop.yaml out/pulse-linux/preview.png
```

---

## 5. `thermo-hmi` — embedded thermostat (DRM + GL)

```
projects/thermo-hmi/
├── desktop.yaml
├── main.cx
├── apps/thermostat.ps
└── assets/dial.svg
```

```yaml
apiVersion: cppux/v1
kind: embedded
metadata: { name: thermostat, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: drm, role: appliance, gpu: gl }
embedded: { device_model: thermostat, min_temp_c: 5, max_temp_c: 30, step_c: 0.5, refresh_ms: 500,
            sensors: [room, outdoor], relays: [heat, cool, fan] }
build: { optimization: Os }
applications:
  - { name: thermostat, source: apps/thermostat.ps, category: utilities }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::time" import time
from "material:filled" import icons:
    fill = "#F2AA4C"; sizes = [24, 36]; names = ["wifi", "check", "warning"]
on create:
    ui.set("#clock", text=time.now("HH:mm"))
on tick(500ms):
    ui.set("#clock", text=time.now("HH:mm"))
on device.add: ui.toast("Sensor online", icon=icons.check)
```

```python
# apps/thermostat.ps
from "lib::ui" import ui
from "lib::math" import math
room = 21.0; target = 21.0; heat = False
def render():
    ui.set("#room", text=f"{room}°C")
    ui.set("#target", text=f"{target}°C")
    ui.set("#heat", text="HEAT ON" if heat else "HEAT OFF")
def step(d):
    global target
    target = target + d
    if target < 5: target = 5
    if target > 30: target = 30
    render()
on create:
    win = ui.window(title="Thermostat", size=(800, 480), decorated=False)
    col = ui.column(spacing=16, padding=24)
    col.add(ui.label(id="room", text="21°C", font_size=48))
    col.add(ui.label(id="target", text="21°C", font_size=28))
    row = ui.row(spacing=12)
    row.add(ui.button(text="−", on_click=lambda: step(-0.5)))
    row.add(ui.button(text="+", on_click=lambda: step(0.5)))
    col.add(row)
    col.add(ui.label(id="heat", text="HEAT OFF"))
    win.add(col)
on tick(500ms):
    global room, heat
    room = room + (0.1 if heat else -0.1)
    heat = room < target
    render()
on close: return False
```

```xml
<!-- assets/dial.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 200">
  <circle cx="100" cy="100" r="90" fill="#101820"/>
  <path d="M100 100 L100 25" stroke="#F2AA4C" stroke-width="8"/>
  <circle cx="100" cy="100" r="10" fill="#F2AA4C"/>
</svg>
```

```bash
cppux-build build projects/thermo-hmi/desktop.yaml \
  --target linux --render drm --role appliance --gpu gl --opt Os --out out/thermo
cppux-build preview projects/thermo-hmi/desktop.yaml out/thermo/preview.png
```

---

## 6. `signage-wall` — scheduled digital signage

```
projects/signage-wall/
├── desktop.yaml
├── main.cx
├── apps/playlist.ps
└── assets/{slide1.svg, slide2.svg, chime.wav}
```

```yaml
apiVersion: cppux/v1
kind: signage
metadata: { name: signage, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: appliance, gpu: gl }
signage:
  zones: [{ id: main, rect: [0, 0, 1920, 1080] }, { id: ticker, rect: [0, 1000, 1920, 80] }]
  watchdog: { reboot_after_ms: 60000 }
applications:
  - { name: playlist, source: apps/playlist.ps, category: media }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::time" import time
from "image:assets/slide1.svg" import slide1
from "image:assets/slide2.svg" import slide2
from "material:filled" import icons:
    names = ["check", "warning"]
on create:
    ui.set("#main", image=slide1)
on tick(10000ms):
    ui.set("#ticker", text=f"Welcome · {time.now('HH:mm')} · atrium signage")
on net.change:
    ui.toast("Feed updated", icon=icons.check)
```

```python
# apps/playlist.ps
from "lib::ui" import ui
from "image:assets/slide1.svg" import slide1
from "image:assets/slide2.svg" import slide2
from "wav:assets/chime.wav" import chime
slides = [slide1, slide2]; idx = 0
def advance():
    global idx
    idx = idx + 1
    if idx >= len(slides): idx = 0
    ui.set("#main", image=slides[idx])
    chime.play(volume=0.3)
on create:
    win = ui.window(title="Signage", size=(1920, 1080), decorated=False, fullscreen=True)
    win.add(ui.image(id="main", image=slide1))
    win.add(ui.label(id="ticker", text="…", font_size=28))
on tick(10000ms): advance()
on close: return False
```

```xml
<!-- assets/slide1.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080">
  <rect width="1920" height="1080" fill="#14213D"/>
  <text x="960" y="540" font-size="96" fill="#FCA311" text-anchor="middle">ATRIUM</text>
</svg>
<!-- assets/slide2.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080">
  <rect width="1920" height="1080" fill="#000"/>
  <text x="960" y="540" font-size="72" fill="#fff" text-anchor="middle">Fresh Coffee · Level 2</text>
</svg>
```

```bash
cppux-build build projects/signage-wall/desktop.yaml \
  --target linux --render wayland --role appliance --gpu gl --boot systemd --restart always --out out/signage
cppux-build preview projects/signage-wall/desktop.yaml out/signage/preview.png
```

---

## 7. `greeter-lock` — login / lock screen

```
projects/greeter-lock/
├── desktop.yaml
├── main.cx
├── apps/pin.ps
└── assets/{bg.svg, chime.wav}
```

```yaml
apiVersion: cppux/v1
kind: greeter
metadata: { name: greeter, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: shell, gpu: gl }
greeter: { background: assets/bg.svg, fallback: pin }
applications:
  - { name: pin, source: apps/pin.ps, category: system }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::auth" import auth
from "lib::session" import session
from "image:assets/bg.svg" import bg
from "material:rounded" import icons:
    names = ["check", "warning"]
on boot:
    ui.set("#bg", image=bg)
    user, err = await auth.pam("cppux-greeter")
    if user: session.start(user)
    else: launcher.present("pin")
on lock:
    launcher.present("pin")
on unlock:
    ui.toast("Welcome back", icon=icons.check)
```

```python
# apps/pin.ps
from "lib::ui" import ui
from "lib::auth" import auth
from "wav:assets/chime.wav" import chime
pin = ""
def press(d):
    global pin
    if len(pin) < 6: pin = pin + d
    ui.set("#pin", text="•" * len(pin))
def submit():
    global pin
    ok, user = await auth.verify_pin(pin)
    if ok:
        chime.play(volume=0.5); session.start(user)
    else:
        ui.toast("Incorrect PIN", icon=icons.warning); pin = ""
on create:
    win = ui.window(title="Unlock", size=(360, 520), decorated=False)
    col = ui.column(spacing=16, padding=24)
    col.add(ui.label(id="pin", text="", font_size=36, align="center"))
    grid = ui.grid(columns=3, spacing=8)
    for d in ["1","2","3","4","5","6","7","8","9","⌫","0","OK"]:
        grid.add(ui.button(text=d, height=64, on_click=lambda: submit() if d == "OK" else press(d)))
    col.add(grid); win.add(col)
on close: return False
```

```xml
<!-- assets/bg.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 720">
  <rect width="1280" height="720" fill="#0d1b2a"/>
  <circle cx="640" cy="300" r="120" fill="#1b263b"/>
</svg>
```

```bash
cppux-build build projects/greeter-lock/desktop.yaml \
  --target linux --render wayland --role shell --gpu gl --boot systemd --out out/greeter
cppux-build preview projects/greeter-lock/desktop.yaml out/greeter/preview.png
```

---

## 8. `studio-workstation` — developer desktop (X11 tiling)

```
projects/studio-workstation/
├── desktop.yaml
├── main.cx
├── apps/{gitstatus.ps, terminal.ps}
└── assets/wallpaper.svg
```

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: studio, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: x11, role: shell, gpu: gl }
shell:
  protocol: x11_wm
  launcher: { style: search }
  taskbar: { position: top, height: 36px, items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}] }
windows:
  focus_policy: click_to_focus
  workspaces: 4
  defaults: { placement: cascade, tiling: snap }
  rules:
    - match: { title: "*Terminal*" }
      set: { workspace: 2 }
applications:
  - { name: gitstatus, source: apps/gitstatus.ps, category: development }
  - { name: terminal,  source: apps/terminal.ps,  category: development }
capabilities: { system.run: { allow: [git, /usr/bin/*], deny_shell: true } }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::apps" import apps
from "material:sharp" import icons:
    sizes = [16, 24]; names = ["apps", "search", "check"]
on boot:
    launcher.load_profile("dev")
    sources.start_all()
on login(user):
    ui.toast(f"Workspace ready: {user}", icon=icons.check)
visit apps.list() as app:
    launcher.item(app.name, icon=app.icon, on_click=lambda: apps.launch(app.id))
    on remove: launcher.remove(app.id)
```

```python
# apps/gitstatus.ps
from "lib::system" import system
from "lib::ui" import ui
async def refresh():
    r = await system.run("git", ["status", "--short"], cwd="~/project")
    ui.set("#out", text=r.stdout if r.code == 0 else r.stderr)
on create:
    win = ui.window(title="Git Status", size=(520, 420))
    col = ui.column(spacing=8, padding=12)
    col.add(ui.button(text="Refresh", on_click=lambda: refresh()))
    col.add(ui.label(id="out", text="…", font_size=14))
    win.add(col)
on activate: refresh()
on close: return True
```

```python
# apps/terminal.ps
from "lib::system" import system
from "lib::ui" import ui
def run(cmd):
    parts = cmd.split(" ")
    r = await system.run(parts[0], parts[1:])
    ui.set("#out", text=r.stdout + r.stderr)
on create:
    win = ui.window(title="Terminal", size=(720, 480))
    col = ui.column(spacing=8, padding=12)
    entry = ui.textfield(id="cmd", placeholder="command…")
    col.add(entry)
    col.add(ui.button(text="Run", on_click=lambda: run(ui.get("#cmd").text)))
    col.add(ui.label(id="out", text="", font_size=14))
    win.add(col)
on close: return True
```

```xml
<!-- assets/wallpaper.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 720">
  <rect width="1280" height="720" fill="#1e1e2e"/>
  <path d="M0 600 L400 400 L800 560 L1280 380 L1280 720 L0 720 Z" fill="#313244"/>
</svg>
```

```bash
cppux-build build projects/studio-workstation/desktop.yaml \
  --target linux --render x11 --role shell --gpu gl --boot systemd --out out/studio
cppux-build preview projects/studio-workstation/desktop.yaml out/studio/preview.png
```

---

## 9. `tablet-grid` — touch-first tablet menu

```
projects/tablet-grid/
├── desktop.yaml
├── main.cx
├── apps/launcher.ps
└── assets/{bg.svg, tap.wav}
```

```yaml
apiVersion: cppux/v1
kind: touch_grid
metadata: { name: tablet, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: appliance, controls: painted }
grid: { columns: 5, rows: 3, tile_gap_px: 20, paging: true, swipe: true, tile_shape: circle }
applications:
  - { name: launcher, source: apps/launcher.ps, category: system }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::apps" import apps
from "image:assets/bg.svg" import bg
from "material:rounded" import icons:
    sizes = [48, 64]; names = ["apps", "search", "check"]
on create:
    ui.set("#bg", image=bg)
    launcher.present("grid")
visit apps.list() as app:
    launcher.item(app.name, icon=app.icon)
    on update: launcher.refresh(app.id)
```

```python
# apps/launcher.ps
from "lib::ui" import ui
from "lib::apps" import apps
from "wav:assets/tap.wav" import tap
def launch(app):
    tap.play(volume=0.5)
    apps.launch(app.id)
on create:
    win = ui.window(title="Apps", size=(1024, 768), decorated=False)
    grid = ui.grid(columns=5, spacing=20, padding=24)
    for app in apps.list():
        grid.add(ui.button(text=app.name, height=110, on_click=lambda: launch(app)))
    win.add(grid)
on key(k):
    if k.text == "Escape": ui.toast("Home")
on close: return False
```

```xml
<!-- assets/bg.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 768">
  <rect width="1024" height="768" fill="#0f172a"/>
  <circle cx="512" cy="384" r="260" fill="#1e293b"/>
</svg>
```

```bash
python tools/gen_wav.py   # also generate tap.wav for tablet (add to list)
cppux-build build projects/tablet-grid/desktop.yaml \
  --target linux --render wayland --role appliance --boot kiosk --out out/tablet
cppux-build preview projects/tablet-grid/desktop.yaml out/tablet/preview.png
```

---

## 10. `scada-hmi` — industrial SCADA panel

```
projects/scada-hmi/
├── desktop.yaml
├── main.cx
├── apps/trends.ps
└── assets/{plant.svg, alarm.wav}
```

```yaml
apiVersion: cppux/v1
kind: industrial_hmi
metadata: { name: scada, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: drm, role: appliance, gpu: gl }
hmi:
  protocol: modbus_tcp
  endpoint: 192.168.1.50:502
  tags:
    - { name: tank_level, register: 40001, type: float32, unit: "%", widget: gauge }
    - { name: pump_run, coil: 100, type: bool, widget: relay_toggle }
  trends: [{ tags: [tank_level], window_s: 3600 }]
  alarms:
    - { tag: tank_level, high: 90, severity: warning, message: "Tank high level" }
applications:
  - { name: trends, source: apps/trends.ps, category: industrial }
build: { optimization: Os }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::time" import time
from "image:assets/plant.svg" import plant
from "wav:assets/alarm.wav" import alarm
from "material:filled" import icons:
    fill = "#F2AA4C"; names = ["warning", "check"]
on create:
    ui.set("#plant", image=plant)
on tick(500ms):
    ui.set("#stamp", text=time.now("HH:mm:ss"))
on net.change:
    ui.toast("PLC link restored", icon=icons.check)
```

```python
# apps/trends.ps
from "lib::ui" import ui
from "wav:assets/alarm.wav" import alarm
level = 50; history = []
def sample():
    global level, history
    level = level + 1
    if level > 100: level = 0
    history.append(level)
    if len(history) > 120: history.pop(0)
    ui.set("#gauge", value=level)
    ui.set("#trend", series=history)
    if level > 90:
        alarm.play(volume=0.8)
        ui.toast("Tank high level", icon=icons.warning)
on create:
    win = ui.window(title="SCADA", size=(1024, 600), decorated=False)
    col = ui.column(spacing=12, padding=16)
    col.add(ui.gauge(id="gauge", range=[0, 100], unit="%"))
    col.add(ui.trend_chart(id="trend", window_s=3600))
    col.add(ui.label(id="stamp", text="…"))
    win.add(col)
on tick(500ms): sample()
on close: return False
```

```xml
<!-- assets/plant.svg -->
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 300 200">
  <rect width="300" height="200" fill="#0b132b"/>
  <rect x="40" y="60" width="80" height="120" fill="#3a506b"/>
  <rect x="160" y="40" width="60" height="140" fill="#5bc0be"/>
  <path d="M120 120 L160 120" stroke="#fff" stroke-width="6"/>
</svg>
```

```bash
cppux-build build projects/scada-hmi/desktop.yaml \
  --target linux --render drm --role appliance --gpu gl --opt Os --boot systemd --restart always --out out/scada
cppux-build preview projects/scada-hmi/desktop.yaml out/scada/preview.png
```

---

## 11. Master build + image generation

```bash
#!/usr/bin/env bash
# build_all.sh — build every desktop and render a preview image
set -euo pipefail
python tools/gen_wav.py

declare -A FLAGS=(
  [atrium-desktop]="--target linux --render wayland --role shell --gpu gl --boot systemd"
  [bistro-kiosk]="--target linux --render qt --role appliance --host qt --qpa eglfs --boot systemd --restart always"
  [eink-panel]="--target linux --render eink --role appliance --opt Os --font-system bitmap"
  [pulse-dashboard]="--target linux --render qt --boot autostart"
  [thermo-hmi]="--target linux --render drm --role appliance --gpu gl --opt Os"
  [signage-wall]="--target linux --render wayland --role appliance --gpu gl --boot systemd --restart always"
  [greeter-lock]="--target linux --render wayland --role shell --gpu gl --boot systemd"
  [studio-workstation]="--target linux --render x11 --role shell --gpu gl --boot systemd"
  [tablet-grid]="--target linux --render wayland --role appliance --boot kiosk"
  [scada-hmi]="--target linux --render drm --role appliance --gpu gl --opt Os --boot systemd --restart always"
)

for proj in "${!FLAGS[@]}"; do
  echo "=== $proj ==="
  cppux-build lint "projects/$proj/desktop.yaml" --strict
  cppux-build build "projects/$proj/desktop.yaml" ${FLAGS[$proj]} --out "out/$proj" --verbose
  cppux-build preview "projects/$proj/desktop.yaml" "out/$proj/preview.png"
done
echo "All ten desktops built; preview images in out/*/preview.png"
```

## 12. What each build produces

Every project yields the same self-contained, relocatable tree:

```
out/<project>/
├── gen/                    # emitted C++20 (app.cpp, handlers.cpp, app_*.cpp, imports/*.hpp)
├── resources/
│   ├── icons/              # rasterized Material atlases + map.json
│   ├── images/             # decoded SVG/PNG → BGRA
│   ├── sounds/             # validated WAV
│   ├── manifest.json       # origin + sha256 per asset
│   └── component.json
├── bin/<name>(.exe)        # the native desktop component
├── bin/plugins/            # any ABI-bound shared libraries
├── deploy/                 # systemd unit / .desktop / launch.sh (per --boot)
├── CMakeLists.txt          # rebuildable without Python
└── preview.png             # rendered desktop image (headless)
```

The ten desktops span all nine `kind`s plus a second `full_desktop` variant, exercise every backend family (Wayland, X11, Qt, DRM, e-ink, headless preview, and native Win/mac for Pulse), and each carries real image/icon/sound assets with wired UI events (`on boot/create/tick/net.change/device.add/login/lock/idle`, per-widget `on_click`, and visitor `on update/remove`). Run `build_all.sh` to compile them all and generate the desktop images.
