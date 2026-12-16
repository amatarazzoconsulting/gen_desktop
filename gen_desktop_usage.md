# CPPUX Usage Manual
## Building Devices with Tailored Interfaces

**gen-desktop 1.0**

This manual teaches you how to design a device, express it, gather its assets, and ship it as a production image. Part I builds your mental model. Part II explains the asset pipeline in detail. Part III walks four complete devices: a desktop, a restaurant ordering kiosk with generative art, an AI-rendered music workstation, and a cellphone tailored to its motherboard.

---

# Part I. Foundations

## 1. What you are building

A device is a screen with a job. Answer three questions before you write anything.

| Question | Becomes |
|---|---|
| Who touches it, and how? | `kind` plus the input model |
| May they leave the application? | `role`: application, shell, or appliance |
| What must never break? | your real-time and fallback rules |

Device taxonomy:

| Device | Kind | Role |
|---|---|---|
| Workstation | `full_desktop` | shell |
| Ordering terminal | `kiosk` | appliance |
| Table-side menu | `touch_grid` | appliance |
| Control panel | `embedded`, `industrial_hmi` | appliance |
| Wall display | `signage` | appliance |
| Ambient gadget | `widget` | application |
| Music workstation | `ai_desktop` | shell |
| Phone | `mobile` | shell |

The kind selects layout mechanics and lifecycle. The role selects who owns the screen. A kiosk is an appliance because leaving the application is a defect. A phone is a shell because it owns the whole device.

---

## 2. Mental model and first build

```
definition.yaml + script.cx / app.ps + assets
        |
        v  gen-desktop
  validate -> parse -> acquire -> materialize -> emit -> compile
        |
        v
  native component + self-contained asset tree
        |
        v  package / image
  .deb  .AppImage  .msi  .dmg  |  bootable ISO / USB / phone image
```

Three languages, three jobs:

- **YAML** declares what the device *is*: kind, target, board, theme, capabilities.
- **CXScript** declares what it *does*: events, data, behavior.
- **CXM markup** declares how it *looks*: elastic layout bound to data.

Native C++ plugins do the work a script must not do: real-time audio, hardware protocols, heavy compute.

First commands:

```bash
gen-desktop doctor
gen-desktop lint device.yaml --strict
gen-desktop build device.yaml --out build --verbose
gen-desktop preview device.yaml build/preview.png
```

If a tool is missing, the build stops and names it. `--download` authorizes fetching it.

---

## 3. Tailoring: one definition, many devices

| Mechanism | Applies at | Use for |
|---|---|---|
| Tokens | build | palette, spacing, type scale |
| Profiles | build | device variants |
| Overlays (`extends`) | build | shared base, local difference |
| Board file | build and image | SoC, GPU, panel, modem, drivers |
| Context | runtime | who is here, daypart, explicit choice |

```yaml
tokens:
  color: { primary: "#4FC3F7", surface: "#12181F", ink: "#E8EEF5", dim: "#7C8CA1" }
  space: { base: 8px, radius: 8px }
  font:  { body: 11pt, title: 18pt }

profiles:
  dev:  { target: { role: application }, vm: { hot_reload: true } }
  lite: { target: { gpu: none } }
```

Rule: tailor at the latest moment that is still cheap. Palette at build time. Density in a profile. Content at runtime. Never recompile to change a headline.

---

## 4. Board tailoring

A phone or kiosk is not "Linux on ARM". It is a specific board: a SoC, a GPU driver, a panel timing, a touch controller, a modem, an audio codec. Declare it in a board file.

```yaml
board:
  id: qcom-sm8550
  arch: aarch64
  cpu_flags: ["-march=armv8.2-a+crypto+fp16"]
  gpu:     { vendor: adreno, model: 740, driver: freedreno, api: vulkan }
  display: { connector: DSI-1, width: 1080, height: 2400, dpi: 395, refresh_hz: 120,
             safe_area: { top: 96, bottom: 64 } }
  touch:   { controller: goodix-gt9916, bus: i2c, points: 10 }
  modem:   { stack: modemmanager, protocol: qmi, device: /dev/cdc-wdm0 }
  audio:   { card: sm8550-snd, ucm: WCD9385, rate: 48000, block: 128 }
  sensors: [accel, gyro, proximity, ambient]
  power:   { battery: qcom-pmic, thermal_zones: [cpu, gpu, battery] }
  kernel:  { defconfig: sm8550_defconfig, dtb: qcom/sm8550-mtp.dtb,
             fragments: [cppux-mobile.config] }
  drivers: [mesa-freedreno, adreno-firmware, goodix, qmi, alsa-ucm-conf]
```

The board drives compile flags, kernel configuration and device tree, driver selection into the image, and runtime geometry (DPI, safe areas, refresh).

```bash
gen-desktop build phone.yaml --board boards/pocket-sm8550.yaml --out out/pocket
gen-desktop image phone.yaml --board boards/pocket-sm8550.yaml --media usb --out out/pocket
```

The same definition builds for a different board by swapping the board file. The interface adapts through DPI and safe-area tokens; the image adapts through kernel, device tree, and drivers.

---

## 5. Layout and markup

Markup is elastic and data-driven. Repeaters expand to the size of their source.

```xml
<dock edge="bottom" size="56px">
  <button icon="material/apps" on:click="launcher.toggle()"/>
  <flow>
    <repeat source="cart.items" as="i">
      <label text="{i.name} x {i.qty}"/>
    </repeat>
  </flow>
  <spacer/>
  <label text="{cart.total}"/>
</dock>
```

Sizing: `fit`, `fill`, `weight=n`, `min`, `max`. A source can declare `detail="panel:item_detail"`, which gives drill-down navigation without navigation code.

---

## 6. Scripting and events

```python
from "lib::ui" import ui

total = 0

def add(item):
    global total
    total = total + item.price
    ui.set("#total", text=f"${total}")

on create:
    ui.set("#total", text="$0")

on idle:
    ui.toast("Still there?")
```

| Family | Events | Scope |
|---|---|---|
| Desktop lifecycle | boot, login, logout, lock, shutdown | Linux shell only |
| Application | create, close, resize, activate, suspend, resume | all |
| Ambient | tick(ms), idle, net.change, device.add | all |
| Interaction | on_click, on key, on_pointer, on gesture | per object |
| Data | visit ... on add / update / remove | live sources |

Rule: paint handlers are pure. Do work in an `async def`, then invalidate.

---

## 7. Imports and capabilities

Every capability enters through `import`. The import set is the sandbox.

```yaml
capabilities:
  system.run: { allow: [/opt/menu/*], deny_shell: true }
  fs.write: true
  ai: true
  telephony: true
```

If your capability list is long, your component is doing too much.

---

## 8. Graphics

Two routes:

- **Canvas** (`ui.canvas`) for live, resolution-independent interface art.
- **Draw plugin** (`lib:cppux-draw`) for geometry, hit testing, offscreen raster, export.

```python
c.static("chrome", lambda: draw_chrome())   # recorded once
c.invalidate(x, y, w, h)                    # only what moved
c.semantics(label="Level", role="img", value=f"{db} dB")
```

Three habits: cache static art, invalidate narrowly, stop the frame clock when hidden.

---

## 9. Real-time rules

| Layer | Thread | Allowed |
|---|---|---|
| Interface and script | main loop | layout, state, messages |
| Control | worker | file I/O, network, AI requests |
| Audio | real-time callback | lock-free DSP only |

The audio callback allocates nothing, locks nothing, logs nothing, and performs no I/O. Parameters arrive through a lock-free queue; graphs swap between blocks.

Budgets: MIDI to sound under 10 ms; block 64 to 256 frames; interface frame 16 ms; meters 30 to 60 Hz locally; AI 100 ms to 3 s and never in the audio path.

---

## 10. The AI plane

The server proposes; the device disposes. It supplies declarative interface streams and gated verbs. It never supplies code, never touches a real-time thread, and never reaches a window where AI is off.

```yaml
windows:
  rules:
    - match: { class: "daw-mixer" }
      set: { ai: false }
```

Use AI where latency is forgiving and taste matters: art, layout, suggestions. Use native code where latency is unforgiving: audio, input, safety.

---

## 11. Context and people

Tailor in this order: neutral default, explicit choice, ambient signals, loyalty tap, enrolled member match.

Biometrics ship disabled. Enabling requires enrollment-only matching, on-device inference, no frame retention, revocable templates with expiry, a visible notice, an equal-prominence opt-out, no sensitive-attribute inference, and legal review for the jurisdiction.

The neutral experience must be complete, not degraded. Otherwise consent is not free.

---

# Part II. Assets: From Source to Production Image

This part answers the question that decides whether a device ships: how do icons, images, and remote content become bytes inside the image, reproducibly?

## 12. The five asset sources

| Source | Declaration | Compiler action |
|---|---|---|
| Material icons | `from "material:rounded" import icons` | fetch pinned SVG, style, rasterize, atlas plus name map |
| Local images | `from "image:assets/hero.svg" import hero` | parse or decode, convert to BGRA, optional mip chain |
| Local sounds | `from "wav:assets/chime.wav" import chime` | validate PCM, copy |
| URL content | `from "https://cdn/pack.cxpkg" import brand` | download, verify, extract, classify, operate |
| Plugin binaries | `from "lib:cppux-audio" import audio` | locate, verify, copy to `bin/plugins` |

Everything is declared. Nothing is discovered at runtime. The runtime reads only baked paths.

---

## 13. Resolution and tree shaking

The compiler walks every script and markup file and collects references.

```python
from "material:rounded" import icons:
    sizes = [16, 24, 32]
    names = ["wifi", "apps", "check", "warning"]
```

The shipped set is the union of explicit `names` and every `icons.*` or `material/*` reference found in code and markup. A 300-icon library with 12 references produces a 12-entry atlas. The name map still covers the declared set, so a typo fails loudly at build time rather than silently at runtime.

Size arithmetic worth memorizing:

| Format | 16 px | 24 px | 32 px | 60 icons at 3 sizes |
|---|---|---|---|---|
| A8 coverage, tintable | 256 B | 576 B | 1 KiB | about 110 KiB |
| BGRA, baked color | 1 KiB | 2.3 KiB | 4 KiB | about 440 KiB |

Rule: ship A8 and tint at runtime from tokens. Bake BGRA only for a fixed brand color that never themes.

```bash
gen-desktop build device.yaml --icon-style rounded --icon-sizes 16,24,32
gen-desktop build device.yaml --icon-fill "#FFFFFF"     # baked, four times larger
```

---

## 14. Acquisition: cache, lock, verify

Every remote item passes the same gate.

```
resolve URL -> check lockfile -> cache hit?
  -> download (HTTPS, timeout, size cap)
  -> SHA-256 verify
  -> extract with traversal guard
  -> classify by extension, content type, or bundle manifest
  -> operate (rasterize, decode, validate, ABI check)
  -> materialize into the tree
  -> update cppux.lock.json
```

Controls:

| Control | Behavior |
|---|---|
| HTTPS required | `http://` needs `--allow-insecure` |
| Checksum pinning | mandatory for URL plugin binaries; recommended for assets |
| Size cap | `--max-download`, default 64 MB |
| Traversal guard | archive entries with `..` or absolute paths are rejected |
| Offline | `--offline` uses cache only and fails on a miss |

Prefetch for a network-free build:

```bash
gen-desktop fetch device.yaml            # populate cache and lockfile
gen-desktop build device.yaml --offline  # reproducible, no network
```

Material icons come from a pinned release of Google's Material set under Apache 2.0. The compiler emits the NOTICE file into the tree. `--material-offline` restricts it to cache and the vendored fallback set.

### URL bundles

A `.cxpkg` is a zip with a manifest describing its contents, so one URL can supply many objects.

```json
{ "name": "bistro", "version": "1.2.0", "contents": [
  { "kind": "image", "name": "logo",  "path": "images/logo.svg" },
  { "kind": "wav",   "name": "chime", "path": "sounds/chime.wav" },
  { "kind": "icons", "name": "brand", "path": "icons/", "style": "filled" },
  { "kind": "lib",   "name": "menu_api", "path": "plugins/", "manifest": "menu_api.cxmanifest" }
]}
```

```python
from "https://cdn.example.com/packs/bistro-1.2.0.cxpkg" import brand:
    sha256 = "77aa..."
# brand.logo, brand.chime, brand.brand, brand.menu_api
```

---

## 15. Transformation

Each kind is converted to a runtime-ready form.

**Icons.** SVG path data is parsed (move, line, horizontal, vertical, cubic, quadratic, close), flattened, and filled by a supersampled scanline rasterizer at 4x. Output is A8 coverage, or BGRA when a fill is baked. One atlas file per style and size, plus `map.json`.

**Images.** Decoded or converted to BGRA with a header; a mip chain is generated when the GPU path is enabled. Vector art stays vector only if you keep it as a draw-plugin path; otherwise it is rasterized at the sizes you declare.

**Sounds.** Validated as 16-bit PCM, mono or stereo, then copied unchanged.

**Fonts.** When `fonts.fontgen` is present, the generator produces bitmap families at the declared point sizes with the chosen filter (`lanczos3`, `bilinear`, `nearest`).

**DPI buckets for phones.** Declare the sizes the panel actually needs. A 395 dpi phone typically uses 24 and 32 logical pixels; shipping 16 as well costs little, shipping 48 doubles the atlas.

---

## 16. Materialization and the manifest

All assets land in one tree with a manifest recording provenance.

```
out/
  resources/
    icons/
      rounded_a8_16.atlas
      rounded_a8_24.atlas
      rounded_a8_32.atlas
      map.json
    images/
      hero.bgra
      logo.bgra
    sounds/
      chime.wav
    fonts/
      system_16.bitmap
    manifest.json
    component.json
    NOTICE
  bin/
    device
    plugins/libcppux-audio.so
```

A manifest entry:

```json
{
  "name": "icons",
  "kind": "icons",
  "style": "rounded",
  "sizes": [16, 24, 32],
  "source": "material:rounded",
  "material_tag": "v1.0.0",
  "license": "Apache-2.0",
  "sha256": "9f2c...",
  "bytes": 112640
}
```

The manifest is your audit trail: what came from where, under which license, at which hash, costing how many bytes.

---

## 17. Into the production image

Assets reach the device by one of three routes.

| Route | Where assets live | Use for |
|---|---|---|
| Package | `/usr/share/<name>/` | desktop applications, updates via package manager |
| Root filesystem | squashfs inside the ISO or phone image | appliances, kiosks, phones |
| Initramfs | inside the initial ramdisk | assets needed before the root filesystem mounts (boot splash, early UI) |

Assembly:

```bash
gen-desktop build kiosk.yaml --board boards/counter-rk3588.yaml --out out/kiosk
gen-desktop image kiosk.yaml --board boards/counter-rk3588.yaml \
    --image-mode appliance --boot-mode both --media iso --out out/kiosk
```

Inside the image stage:

1. The binary is copied to `/usr/bin/<name>`.
2. `resources/` is copied to `/usr/share/<name>/`.
3. The session script and Wayland session entry are written.
4. Drivers named by the board are fetched and extracted into the root filesystem.
5. The kernel and device tree are built or extracted.
6. The root filesystem is compressed with `mksquashfs -comp zstd`.
7. The initramfs is built, including any early-boot assets.
8. The bootloader and hybrid ISO or USB image are produced.

Runtime paths are baked at build time. Use `@exe/resources` for a relocatable application, or an absolute path for a fixed appliance:

```yaml
paths:
  runtime:
    resource_root: /usr/share/bistro
    plugin_dirs: [/usr/lib/bistro/plugins]
```

### Budget and trimming

| Device class | Asset budget | Technique |
|---|---|---|
| Phone | 2 to 6 MB | two icon sizes, A8 only, zstd squashfs |
| Kiosk | 5 to 20 MB | larger hero art, one sound, fewer sizes |
| Embedded HMI | under 1 MB | bitmap fonts, `nearest` filter, 8 to 12 icons |
| Desktop | 10 to 40 MB | full icon set, multiple themes |

Trim by reducing sizes first, then icon count, then switching baked BGRA to A8, then compressing harder.

### Updates

Ship asset-only updates when only content changed: the manifest hashes tell you exactly which files differ. For appliances, use A/B root filesystem partitions and update the whole image; for desktops, use the package manager.

---

# Part III. Four Complete Devices

---

## 18. Device A: "Atrium", a tailored desktop

### Definition

```yaml
# atrium/desktop.yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: atrium, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: shell, gpu: gl }

tokens:
  color: { primary: "#4FC3F7", surface: "#12181F", ink: "#E8EEF5", dim: "#7C8CA1" }
  space: { base: 8px, radius: 8px }

shell:
  protocol: wayland_layer_shell
  launcher: { style: flyout, hover_delay: 150ms }
  taskbar:
    position: bottom
    height: 48px
    items: [{type: app_launcher}, {type: taskbar_buttons}, {type: system_tray}, {type: clock}]

windows:
  focus_policy: click_to_focus
  workspaces: 4
  defaults: { placement: cascade, animations: { open: fade_scale_150ms } }

applications:
  - { name: notes, source: apps/notes.ps, category: productivity }

capabilities: { fs.write: true }

profiles:
  dev:  { target: { role: application }, vm: { hot_reload: true } }
  lite: { shell: { launcher: { style: grid } }, target: { gpu: none } }
```

### Desktop script

```python
# atrium/main.cx
from "lib::ui" import ui
from "lib::apps" import apps
from "lib::net" import net
from "lib::session" import session
from "lib::auth" import auth
from "material:rounded" import icons:
    sizes = [16, 24, 32]
    names = ["apps", "wifi", "check", "warning"]
from "image:assets/wallpaper.svg" import wallpaper

def signal_icon(p):
    if p > 66:
        return icons.wifi
    elif p > 33:
        return icons.wifi_2_bar
    else:
        return icons.wifi_1_bar

visit apps.list() as app:
    launcher.item(app.name, icon=app.icon, on_click=lambda: apps.launch(app.id))
    on remove:
        launcher.remove(app.id)

visit net.networks() as n:
    ui.menu.item(n.ssid, icon=signal_icon(n.signal))
    on update:
        ui.menu.refresh(n.ssid, icon=signal_icon(n.signal))
    on remove:
        ui.menu.remove(n.ssid)

on boot:
    ui.set("#wallpaper", image=wallpaper)
    user, err = await auth.pam("cppux-greeter")
    if user:
        session.start(user)
    else:
        ui.toast("Authentication required", icon=icons.warning)

on login(user):
    launcher.load_profile(user)
    sources.start_all()
    ui.toast(f"Welcome, {user}", icon=icons.check)
```

### Application

```python
# atrium/apps/notes.ps
from "lib::ui" import ui
from "lib::fs" import fs

text = ""

def save():
    fs.write_text("~/.local/share/atrium/notes.txt", text)
    ui.toast("Saved")

on create:
    win = ui.window(title="Notes", size=(560, 440))
    editor = ui.textfield(id="editor", multiline=True)
    editor.on_change = lambda t: ui.set("#count", text=f"{len(t)} chars")
    win.add(editor)
    bar = ui.row()
    bar.add(ui.button(text="Save", on_click=lambda: save()))
    bar.add(ui.label(id="count", text="0 chars"))
    win.add(bar)

on close:
    save()
    return True
```

### Build

```bash
gen-desktop lint atrium/desktop.yaml --strict
gen-desktop build atrium/desktop.yaml --boot systemd --out out/atrium
gen-desktop build atrium/desktop.yaml --profile lite --out out/atrium-lite
gen-desktop preview atrium/desktop.yaml out/atrium/preview.png
gen-desktop package atrium/desktop.yaml --format deb --format appimage --out out/atrium
```

---

## 19. Device B: "Bistro", a kiosk with generative art

The kiosk shows a menu, takes an order, and displays generated art. The art and the menu ordering adapt to **consented context**, never to inferred demographics of strangers.

### Context design

| Provider | Signal | Consent |
|---|---|---|
| `explicit` | customer taps "Family", "Vegan", "Quick lunch" | by tapping |
| `daypart` | breakfast, lunch, dinner | none |
| `party_count` | anonymous head count for portion suggestions | none, no identity |
| `loyalty` | QR or NFC tap | explicit action |
| `member_match` | enrolled members only, on device | written enrollment plus on-screen notice, disabled by default |

### Definition

```yaml
# bistro/kiosk.yaml
apiVersion: cppux/v1
kind: kiosk
metadata: { name: bistro, version: 1.0.0 }
scripts: [context.ps, art.ps, kiosk.ps]
target: { platform: linux, render: drm, role: appliance, gpu: gl, controls: painted }

kiosk:
  primary_app: order
  hide_cursor: true
  idle_return_seconds: 45
  pin_exit: true

grid: { columns: 4, rows: 3, tile_gap_px: 16, tile_shape: rounded }

tokens:
  color: { primary: "#C0392B", surface: "#FFF8F0", ink: "#2B2118", dim: "#8A7A6A" }

context:
  providers: [explicit, daypart, party_count, loyalty]
  biometrics:
    enabled: false
    enrollment: required
    processing: on_device
    retain_frames: false
    template_ttl_days: 90
    infer_sensitive: false
    notice: "Personalize your menu? Enrolled members are matched on this device only."
    opt_out: always_visible

copilot:
  endpoints: { session: "wss://ai.bistro.example/session" }
  capabilities: [ui.stream]
  policy:
    default: enabled
    confirm_actions: true
    egress_allow: ["ai.bistro.example"]
    offline_fallback: static_art

applications:
  - { name: order, source: apps/order.ps, category: food }

capabilities: { ai: true, fs.write: true }
```

### Context service

```python
# bistro/context.ps
from "lib::ui" import ui
from "lib::time" import time

persona = "neutral"
party = 1

def daypart():
    h = time.parts().h
    if h < 11:
        return "breakfast"
    elif h < 16:
        return "lunch"
    return "dinner"

def key():
    return f"{persona}:{daypart()}:{party}"

def set_persona(p):
    global persona
    persona = p
    ui.set("#mode", text=p)
    art.request(key())

on create:
    ui.set("#mode", text="neutral")
    art.request(key())

on tick(60000ms):
    art.request(key())
```

### Generative art client

```python
# bistro/art.ps
from "lib::ui" import ui
from "lib::ai" import ai
from "lib::fs" import fs

current_key = ""
busy = False

async def request(k):
    global busy, current_key
    if busy or k == current_key:
        return
    busy = True
    # Brand-constrained prompt. The style guide is fixed; only the scene varies.
    prompt = ("Menu hero art, flat vector, brand palette, no text, "
              "subject: " + k + ", 1024x512, safe for all audiences")
    frame, err = await ai.send(prompt)
    busy = False
    if err == "":
        current_key = k
        ui.set("#hero", image=frame)      # validated declarative frame
        ui.set("#credit", text="Generated art")
        c.invalidate()
    else:
        ui.set("#hero", image=static_fallback)   # neutral, complete fallback
```

Rules that keep this honest:

- The **style guide is fixed** by the brand; the model varies only the scene.
- Every generated image carries a visible **provenance label**.
- The **offline fallback is a complete design**, not a blank panel.
- No prompt contains personal identity, only the coarse context key.

### Kiosk interface

```python
# bistro/kiosk.ps
from "lib::ui" import ui
from "wav:assets/chime.wav" import chime
from "material:filled" import icons:
    names = ["check", "warning", "apps"]

cart = []
total = 0

def add(item):
    global total
    cart.append(item)
    total = total + item.price
    ui.set("#total", text=f"${total}")
    chime.play(volume=0.6)

def submit():
    global total
    ui.toast(f"Order placed: {len(cart)} items", icon=icons.check)
    cart.clear()
    total = 0
    ui.set("#total", text="$0")

on create:
    ui.set("#total", text="$0")
    # Consent and persona selection are equally prominent.
    ui.row(id="personas", children=[
        ui.button(text="Standard",  on_click=lambda: context.set_persona("neutral")),
        ui.button(text="Family",    on_click=lambda: context.set_persona("family")),
        ui.button(text="Plant-based", on_click=lambda: context.set_persona("vegan")),
        ui.button(text="Quick lunch", on_click=lambda: context.set_persona("quick")),
    ])

on idle:
    cart.clear()
    context.set_persona("neutral")
    launcher.present("grid")

on close:
    return False
```

### Build and image

```bash
gen-desktop build bistro/kiosk.yaml --board boards/counter-rk3588.yaml --out out/bistro
gen-desktop preview bistro/kiosk.yaml out/bistro/ready.png
gen-desktop preview bistro/kiosk.yaml out/bistro/offline.png --state error --offline
gen-desktop image bistro/kiosk.yaml --board boards/counter-rk3588.yaml \
    --image-mode appliance --boot-mode both --media iso --restart always --out out/bistro
```

---

## 20. Device C: "Studio", an AI-rendered music workstation

The AI server composes the arrangement and mixer **presentation**. Audio and MIDI run locally in native code. The performer can turn AI off with one key.

### Architecture

```
MIDI controller -> native MIDI plugin -> script (control) -> native audio engine
                                                              |
                                              RT thread: DSP graph, mixer, transport
                                                              |
                                                        audio interface

AI server -> CXUI-B arrangement view -> validated -> rendered locally
        -> patch suggestions -> capability check -> confirm -> applied off the RT thread

Local canvas: meters, playhead, waveforms at 60 Hz (never server-rendered)
```

### Definition

```yaml
# studio/daw.yaml
apiVersion: cppux/v1
kind: ai_desktop
metadata: { name: studio, version: 1.0.0 }
scripts: [transport.ps, midi.ps, mixer.ps, arrange.ps]
target: { platform: linux, render: wayland, role: shell, gpu: gl }

shell:
  presentation: hybrid          # AI composes layout; local canvas draws time-critical art
  fallback: static              # required: a complete static workspace when AI is off
  taskbar: { items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}] }

copilot:
  endpoints: { session: "wss://ai.studio.example/session" }
  capabilities: [ui.stream]
  policy: { default: enabled, confirm_actions: true }

windows:
  rules:
    - match: { class: "daw-mixer" }
      set: { ai: false }        # no context leaves the mixer window
    - match: { class: "daw-arrange" }
      set: { ai: true }

capabilities:
  ai: true
  fs.write: true
  audio: true
  midi: true

audio:
  backend: pipewire             # pipewire | jack | alsa | wasapi | coreaudio
  rate: 48000
  block: 128
  rt_priority: 80
```

### Native audio plugin contract

The engine is a C++ component using the standard abstract template. The script never touches the audio thread.

```python
from "lib:cppux-audio" import audio:
    def open(backend: str, rate: number, block: number) -> object
    def track_add(name: str, kind: str) -> number
    def clip_place(track: number, start_beats: number, length_beats: number, path: str) -> bool
    def dsp_add(track: number, kind: str, params: object) -> number
    def dsp_set(handle: number, param: str, value: number) -> bool     # lock-free queue
    def transport_play() -> bool
    def transport_stop() -> bool
    def set_tempo(bpm: number) -> bool
    def meters() -> array                                             # lock-free snapshot
    def xruns() -> number
```

### Transport and meters

```python
# studio/transport.ps
from "lib::ui" import ui
from "lib::math" import math
from "lib:cppux-audio" import audio:
    def open(backend: str, rate: number, block: number) -> object
    def transport_play() -> bool
    def transport_stop() -> bool
    def set_tempo(bpm: number) -> bool
    def meters() -> array
    def xruns() -> number

playing = False
bpm = 120.0
c = None

def draw_meters():
    levels = audio.meters()          # snapshot, never blocks
    i = 0
    for m in levels:
        h = math.max(2, m.peak * 120)
        c.fill(c.rounded_rect(12 + i * 26, 140 - h, 18, h, 3),
               c.solid(token.color.primary if m.peak < 0.9 else "#C0392B"))
        i = i + 1
    c.invalidate(0, 0, c.width, 150)

on create:
    st = audio.open("pipewire", 48000, 128)
    if not st.ok:
        ui.toast("Audio engine unavailable")
        return
    c = ui.canvas(id="meters", size=(320, 160), frame_ms=16)
    ui.add(c)
    ui.set("#tempo", text=f"{bpm} BPM")

def toggle():
    global playing
    if playing:
        audio.transport_stop()
    else:
        audio.transport_play()
    playing = not playing

on tick(16ms):
    draw_meters()
    if audio.xruns() > 0:
        ui.set("#xruns", text=f"xruns {audio.xruns()}")

on key(k):
    match k.text:
        case " ":
            toggle()
        case "F12":
            ui.ai("#window", False)      # performance mode: AI off, instantly
            ui.toast("Performance mode: AI off")
        case _:
            pass
```

### MIDI controller

```python
# studio/midi.ps
from "lib::ui" import ui
from "lib:cppux-midi" import midi:
    def open(port: string) -> object
    def learn(target: string) -> bool

on create:
    st = midi.open("auto")
    if not st.ok:
        ui.toast("No MIDI controller found")

on midi.note_on(note, velocity, channel):
    audio.note_on(note, velocity)        # forwarded to the RT engine, not processed here

on midi.note_off(note, channel):
    audio.note_off(note)

on midi.cc(controller, value, channel):
    match controller:
        case 1:
            audio.mod_wheel(value / 127.0)
        case 7:
            audio.master_gain(value / 127.0)
        case _:
            audio.cc_mapped(controller, value)

on midi.clock:
    audio.sync_clock()
```

### Mixer with AI suggestions, safely applied

```python
# studio/mixer.ps
from "lib::ui" import ui
from "lib::ai" import ai
from "lib:cppux-audio" import audio:
    def dsp_add(track: number, kind: str, params: object) -> number
    def dsp_set(handle: number, param: str, value: number) -> bool

handles = {}

async def suggest(track):
    # AI returns a patch as DATA, never as code and never on the audio thread.
    patch, err = await ai.send("Suggest a mixing chain for a close-miked vocal, "
                               "return JSON: eq, compressor, reverb send")
    if err != "":
        ui.toast("No suggestion available")
        return
    if ui.confirm("Apply suggested chain?"):        # capability gate plus confirmation
        for stage in patch.stages:
            h = audio.dsp_add(track, stage.kind, stage.params)   # applied between blocks
            handles[stage.kind] = h

def trim(track, kind, param, value):
    audio.dsp_set(handles[kind], param, value)       # lock-free parameter queue

on create:
    ui.set("#ai_badge", text="AI on")

on ai.off:
    ui.set("#ai_badge", text="AI off")
```

### Server-rendered arrangement

```python
# studio/arrange.ps
from "lib::ui" import ui
from "lib::ai" import ai

on create:
    ai.on_ui = lambda frame: ui.render(frame)     # validated CXUI-B, then committed
    ai.on_citation = lambda c: ui.cite(c)
    ai.send("Compose an arrangement view: 8 tracks, 32 bars, grouped by section")

# Time-critical overlays are always local, never server-rendered.
on tick(16ms):
    ui.canvas_overlay("#playhead", x=audio.playhead_px())
```

### Build

```bash
gen-desktop build studio/daw.yaml --script-mode hybrid --gpu gl --out out/studio
gen-desktop preview studio/daw.yaml out/studio/arrange.png
gen-desktop preview studio/daw.yaml out/studio/offline.png --offline   # static fallback
gen-desktop package studio/daw.yaml --format deb --format flatpak --out out/studio
```

**What this teaches:** the AI is a layout and taste engine. The instrument is native. One key separates them.

---

## 21. Device D: "Pocket", a cellphone tailored to its motherboard

### Board files

```yaml
# boards/pocket-sm8550.yaml
board:
  id: qcom-sm8550
  arch: aarch64
  cpu_flags: ["-march=armv8.2-a+crypto+fp16"]
  gpu:     { vendor: adreno, model: 740, driver: freedreno, api: vulkan }
  display: { connector: DSI-1, width: 1080, height: 2400, dpi: 395, refresh_hz: 120,
             safe_area: { top: 96, bottom: 64 } }
  touch:   { controller: goodix-gt9916, bus: i2c, points: 10 }
  modem:   { stack: modemmanager, protocol: qmi, device: /dev/cdc-wdm0 }
  audio:   { card: sm8550-snd, ucm: WCD9385, rate: 48000, block: 128 }
  sensors: [accel, gyro, proximity, ambient]
  power:   { battery: qcom-pmic, thermal_zones: [cpu, gpu, battery] }
  kernel:  { defconfig: sm8550_defconfig, dtb: qcom/sm8550-mtp.dtb,
             fragments: [cppux-mobile.config] }
  drivers: [mesa-freedreno, adreno-firmware, goodix, qmi, alsa-ucm-conf]
```

```yaml
# boards/pocket-rk3588.yaml
board:
  id: rockchip-rk3588
  arch: aarch64
  cpu_flags: ["-march=armv8.2-a"]
  gpu:     { vendor: mali, model: g610, driver: panfrost, api: gl }
  display: { connector: DSI-0, width: 720, height: 1600, dpi: 280, refresh_hz: 60,
             safe_area: { top: 32, bottom: 48 } }
  touch:   { controller: gt911, bus: i2c, points: 5 }
  modem:   { stack: modemmanager, protocol: mbim, device: /dev/cdc-wdm0 }
  audio:   { card: rk3588-es8316, ucm: ES8316, rate: 48000, block: 256 }
  sensors: [accel, ambient]
  power:   { battery: rk817, thermal_zones: [soc] }
  kernel:  { defconfig: rockchip_linux_defconfig, dtb: rockchip/rk3588-phone.dtb,
             fragments: [cppux-mobile.config] }
  drivers: [mesa-panfrost, gt911, mbim, alsa-ucm-conf]
```

### Phone definition

```yaml
# pocket/phone.yaml
apiVersion: cppux/v1
kind: mobile
metadata: { name: pocket, version: 1.0.0 }
scripts: [shell.ps, dialer.ps]
target: { platform: linux, arch: aarch64, render: drm, role: shell, gpu: vulkan }

tokens:
  color: { primary: "#4FC3F7", surface: "#0D1117", ink: "#E8EEF5", dim: "#7C8CA1" }
  space: { base: 8px, radius: 14px }
  font:  { body: 12pt, title: 20pt }

mobile:
  status_bar: { height: 32px, items: [signal, wifi, battery, clock] }
  navigation: gestures            # gestures | three_button
  drawer: { columns: 4, icon_size: 56px }
  quick_settings: [airplane, wifi, bluetooth, flashlight, dnd, rotation]
  reach: one_handed               # biases primary actions to the lower third
  haptics: true
  always_on_display: false
  rotation: auto

icons:
  set: material
  style: rounded
  sizes: [24, 32]                 # DPI buckets for this panel class

applications:
  - { name: dialer,   source: apps/dialer.ps,   category: telephony }
  - { name: messages, source: apps/messages.ps, category: telephony }

capabilities:
  telephony: true
  sensors: true
  power: true
  fs.write: true

image:
  boot: uefi
  media: usb
  mode: appliance
  bootloader: systemd-boot
  drivers: [mesa, drm, input, firmware, wifi, audio]
  install: { user: owner, locale: "en_US.UTF-8", confirm: true }
```

### Mobile shell

```python
# pocket/shell.ps
from "lib::ui" import ui
from "lib::apps" import apps
from "lib::net" import net
from "lib::telephony" import telephony
from "lib::power" import power
from "lib::sensors" import sensors
from "lib::haptics" import haptics
from "material:rounded" import icons:
    sizes = [24, 32]
    names = ["wifi", "signal", "battery", "apps", "phone", "message", "settings"]

shade_open = False

def status():
    ui.set("#signal", icon=icons.signal, value=telephony.signal())
    ui.set("#wifi",   icon=icons.wifi,   value=net.status())
    ui.set("#battery", icon=icons.battery, value=power.percent())

visit apps.list() as app:
    launcher.item(app.name, icon=app.icon, on_click=lambda: apps.launch(app.id))
    on remove:
        launcher.remove(app.id)

on boot:
    status()
    ui.safe_area(board.display.safe_area)      # notch and gesture bar respected
    ui.set("#clock", text=time.now("HH:mm"))

on tick(30000ms):
    status()

on gesture(g):
    match g.kind:
        case "swipe_up":
            launcher.present("drawer")
            haptics.tap()
        case "swipe_down":
            shade_open = True
            ui.show("#shade")
        case "swipe_left":
            apps.back()
            haptics.tap()
        case _:
            pass

on power.low:
    ui.set("#refresh", value=60)               # drop from 120 Hz to save power
    ui.toast("Battery saver")

on thermal.throttle:
    ui.set("#refresh", value=60)

on sensors.proximity(near):
    if near:
        ui.screen_off()                        # during a call, against the ear

on suspend:
    ui.frame_ms = 0

on resume:
    status()
    ui.frame_ms = 16
```

### Dialer

```python
# pocket/apps/dialer.ps
from "lib::ui" import ui
from "lib::telephony" import telephony
from "lib::haptics" import haptics

number = ""

def press(d):
    global number
    number = number + d
    ui.set("#number", text=number)
    haptics.tap()
    telephony.dtmf(d)

def call():
    if number != "":
        telephony.dial(number)

on create:
    win = ui.window(title="Phone", decorated=False, fullscreen=True)
    win.add(ui.label(id="number", text="", font_size=34, align="center"))
    grid = ui.grid(columns=3, spacing=10)
    for d in ["1","2","3","4","5","6","7","8","9","*","0","#"]:
        grid.add(ui.button(text=d, height=72, on_click=lambda: press(d)))
    win.add(grid)
    # Primary action sits in the thumb zone.
    win.add(ui.button(text="Call", height=64, anchor="bottom", on_click=lambda: call()))

on telephony.incoming(caller):
    ui.show("#incoming", text=caller)

on close:
    return False
```

### Build for two boards, one definition

```bash
# Qualcomm board: Vulkan, 120 Hz, 395 dpi
gen-desktop build pocket/phone.yaml --board boards/pocket-sm8550.yaml \
    --compiler clang++ --gpu vulkan --out out/pocket-sm8550

# Rockchip board: GL, 60 Hz, 280 dpi
gen-desktop build pocket/phone.yaml --board boards/pocket-rk3588.yaml \
    --compiler clang++ --gpu gl --icon-sizes 24 --out out/pocket-rk3588

# Production images with kernel, device tree, and drivers
gen-desktop image pocket/phone.yaml --board boards/pocket-sm8550.yaml \
    --media usb --boot-mode uefi --bootloader systemd-boot --out out/pocket-sm8550

gen-desktop image pocket/phone.yaml --board boards/pocket-rk3588.yaml \
    --media usb --boot-mode uefi --out out/pocket-rk3588
```

The interface adapts through DPI, safe areas, and refresh tokens. The image adapts through kernel configuration, device tree, Mesa driver, modem stack, and audio UCM. The scripts do not change.

---

# Part IV. Checklists and Troubleshooting

## 22. Pre-ship checklist

- [ ] `lint --strict` clean
- [ ] Four states designed: ready, loading, error, offline
- [ ] Min and max size verified
- [ ] Light and dark verified
- [ ] Suspend and resume verified
- [ ] Static art cached; invalidation narrow; clock stopped when hidden
- [ ] Semantics declared on every canvas
- [ ] Capabilities minimal
- [ ] Assets: manifest hashes recorded, licenses present, budget met
- [ ] `fetch` then `--offline` build succeeds
- [ ] Board file matches the actual hardware (panel, touch, modem, audio)
- [ ] Kernel and device tree tested on the real board
- [ ] Biometrics disabled unless enrolled, consented, and legally reviewed
- [ ] Real-time paths contain no allocation, locks, I/O, or AI
- [ ] One-key AI disable tested on the DAW

## 23. Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Build stops with E920 | tool missing | install it, or `--download` |
| Icon missing at runtime | not referenced at build time | add to `names` or reference it |
| Blurry art on the phone | wrong DPI buckets | add the panel's size to `--icon-sizes` |
| Image will not boot on the board | wrong DTB or defconfig | correct the board file |
| No cellular data | modem stack mismatch | QMI versus MBIM in `board.modem` |
| No touch | controller driver absent | add the driver to `board.drivers` |
| Audio xruns | block too small, RT priority low | raise block, set `rt_priority` |
| MIDI feels late | buffer size, plugin path | reduce block, check the RT thread |
| Generated art absent | AI offline | verify the static fallback renders |
| Kiosk personalizes for strangers | biometrics misconfigured | disable; use explicit or loyalty context |
| Offline build fails | cache not populated | run `fetch` first |

---

## The summary

Declare the device. Tailor with tokens, profiles, and a board file. Gather every asset at build time, verify it, transform it, and record it in a manifest. Bake the tree into the image. Keep real-time work native, keep AI advisory, keep consent explicit, and keep the neutral experience complete. Do those things and one definition produces a desktop, a kiosk, a workstation, and a phone that each feel purpose-built.
