<!-- docs/gen_desktop_usage.md -->
# CPPUX Usage Manual — Building Devices with Tailored Interfaces

A task-oriented companion to the [production manual](gen_desktop_manual.md). This guide walks the workflows you will actually use: tailoring one definition to many devices, moving assets from source to production image, and shipping complete devices. Reference material lives in the manual, [cxscript.md](cxscript.md), and [system_lib.md](system_lib.md).

## Part I — Foundations

### 1. What you are building

A *device definition* describes **what the device is** (kind, target, board, interaction, state) and CXScript describes **what it does** (events, data, drawing). The compiler bakes everything into one native program. The same definition can produce a Linux desktop shell, a Windows application, a macOS application, an appliance image, or a phone tailored to its motherboard — without changing the generated `app.cpp`.

### 2. Mental model and first build

```
device.yaml ─┬─ extends/profiles/board merge ─→ validated doc
scripts ─────┼─ parse → semantic gates ─→ AOT C++20 and/or embedded bytecode
imports ─────┼─ resolve → acquire → materialize ─→ resources + manifest
             └─ emit CMake → compile/link (+ native CPPUX) ─→ bin/<name>
```

```sh
gen-desktop doctor
gen-desktop lint device.yaml --strict
gen-desktop build --input device.yaml --out build --verbose
```

Read the log top to bottom when anything fails: each stage is a section, each external command is recorded with its exit code.

### 3. Tailoring: one definition, many devices

Three composition tools, applied in order (`extends` → board → profile):

```yaml
# base.yaml — shared truth
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: atrium, version: 2.1.0 }
tokens:
  color: { primary: "#0078D4", surface: "#F7F7F7" }
  space: { gap: 8px }
scripts: [main.cx]

profiles:
  lab:                      # gen-desktop build --input atrium.yaml --profile lab
    target: { role: application }
    scripts:
      - { source: student.ps, mode: vm, sandbox: strict, fuel: 300000 }
  kiosk-day:
    kind: kiosk
    kiosk: { primary_app: lobby, hide_cursor: true }
```

```yaml
# atrium.yaml
extends: [base.yaml]
metadata: { name: atrium }
target: { platform: linux, render: wayland, role: shell }
shell:
  taskbar: { position: bottom, height: 48px }
```

Tokens are referenced anywhere as strings: `height: $space.gap`, `bg: $color.primary`. Merge strategies `replace` (default), `append`, and `by_name` let overlays patch named list entries (e.g. one taskbar item) without restating the list.

### 4. Board tailoring

Put hardware truth in a board file and let it flow into targets, icon sizes, display tokens, audio, and the image recipe (manual §14). One phone definition, two boards:

```sh
gen-desktop build --input phone.yaml --board boards/pocket-sm8550.yaml --out out/qcom
gen-desktop build --input phone.yaml --board boards/pocket-rk3588.yaml --out out/rock
```

The Qualcomm build gets Vulkan, 120 Hz tokens, 515 dpi icon sizes `[24,32]`; the Rockchip build gets GL, 60 Hz, `[16,24,32]` — no script changes. Arch conflicts between board and target are hard errors, never silent overrides.

### 5. Layout, scripting, events

Scripts register handlers with `on`, react to live data with `visit … as`, and call system libraries through imports. The full language is in [cxscript.md](cxscript.md); the library catalog is in [system_lib.md](system_lib.md). The rules that shape everyday code:

- Desktop lifecycle events (`boot shutdown restart login logout lock unlock`) require the Linux **shell** role.
- Application events (`create close resize activate deactivate suspend resume key drop show hide theme.change`) and ambient events (`idle tick net.change device.add device.remove power.low connector.*`) work everywhere.
- Device events (`gesture.* gamepad.* midi.* sensors.* telephony.*`) require the matching interaction flag and capability.
- Paint code is pure. Do I/O in events or async calls, then invalidate.

### 6. Real-time rules

No allocation, locking, or I/O inside paint or audio callbacks. Async library calls (`await`) run on plugin worker threads and resume on the UI loop. Use `ui.frame_ms` budgets and static canvas layers for expensive art ([vector_graphics_usage.md](vector_graphics_usage.md)).

## Part II — Assets: from source to production image

### 7. The five asset sources

| Source | Declaration | Materialized as |
|---|---|---|
| System library | `from "lib::fs" import fs` | host-registry binding (no file) |
| Native component | `from "lib:cppux-netinfo" import netinfo:` | `bin/plugins/<lib>` + generated bridge |
| URL bundle | `from "https://…/brand.cxpkg" import brand:` with `sha256 = "…"` | expanded per `cxmanifest.json` |
| Material icons | `from "material:rounded" import icons:` | A8 atlases + `map.json` + NOTICE |
| Local media | `from "image:assets/logo.svg" import logo`, `from "wav:assets/chime.wav" import chime` | `resources/images/logo.bgra`, `resources/sounds/chime.wav` |

### 8. Resolution and tree shaking

Icons are shaken to the names your scripts actually reference (`names = [...]` narrows further; without it the 12-icon fallback set is the offline floor). Sizes come from CLI > import options > board DPI defaults. Styles: `filled outlined rounded sharp`. `fill = "#0078D4"` additionally emits pre-tinted BGRA atlases; otherwise icons stay tintable A8 masks the runtime colors per theme.

### 9. Acquisition: cache, lock, verify

```sh
gen-desktop fetch device.yaml     # downloads, verifies, extracts, locks
```

Every URL import is checksum-pinned (libraries **must** declare `sha256`), size-capped (`--max-download`, default 64M), and extraction rejects traversal, symlinks, hardlinks, and special files. The cache lives at `~/.cache/cppux/downloads/<digest>/` with an `.ok` marker; `cppux.lock.json` records URL → digest → cache path. `--offline` turns any cache miss into `E432`.

### 10. Materialization and the manifest

`resources/manifest.json` lists every asset with `name, kind, source, path, sha256, bytes` (icons add style/sizes/map/license/material_tag) plus a total `budget_bytes`. Use it to audit footprint and provenance; use `resources/component.json` to confirm kind/mode/arch/board/interaction/state actually baked into the build.

### 11. Into the production image

Three routes: packages install resources under `/usr/share/<name>`; bootable images copy the same tree into the rootfs and initramfs; `cxpkg` bundles carry `bin/` + `resources/` for component distribution. Trim budgets by narrowing icon `names`/`sizes`, preferring A8 over pre-tinted BGRA, and checking `budget_bytes` in CI.

## Part III — Two complete devices

### 12. Device A: "Atrium", a tailored desktop

```
atrium/
├── desktop.yaml
├── main.cx
└── apps/notes.ps
```

**desktop.yaml**

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: atrium, version: 2.1.0, description: Lobby desktop }
scripts: [main.cx]
applications:
  - { name: notes, source: apps/notes.ps, mode: vm }
target: { platform: linux, render: wayland, role: shell, controls: painted }
interaction: { pointer: true, keyboard: true, focus_ring: standard }
tokens:
  color: { primary: "#0078D4", surface: "#F7F7F7" }
shell:
  taskbar: { position: bottom, height: 48px,
             items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}] }
capabilities:
  fs.write: true
  vault.write: true
state: { persistence: local, durability: revisioned }
package: { formats: [deb, appimage], maintainer: "Ops <ops@example.com>" }
```

**main.cx**

```python
from "lib::ui" import ui
from "lib::session" import session
from "material:rounded" import icons:
    sizes = [16, 24, 32]

on boot:
    ui.toast(f"Welcome, {session.current_user()}", icon=icons.check)

on theme.change(theme):
    ui.set("#taskbar", bg=theme.surface)
```

**apps/notes.ps** (VM-hosted, hot-reloadable)

```python
from "lib::ui" import ui
from "lib::vault" import vault

text = ""

on create:
    text = await vault.read("notes/today") or ""
    ui.textfield("#editor", value=text)

on key(k):
    if k == "ctrl+s":
        r = await vault.write("notes/today", ui.get("#editor"))
        ui.toast("Saved" if r.ok else r.err)
```

Build and deliver:

```sh
gen-desktop lint desktop.yaml --strict
gen-desktop build --input desktop.yaml --script-mode hybrid --out out \
    --cppux-source ../cppux --build-cppux-plugin --boot systemd
gen-desktop package desktop.yaml --format deb --format appimage --out out
```

### 13. Device B: "Bistro", a kiosk with generative art

```yaml
# bistro/kiosk.yaml
apiVersion: cppux/v1
kind: kiosk
metadata: { name: bistro, version: 1.4.0 }
scripts: [kiosk.ps]
target: { platform: linux, render: drm, role: appliance, gpu: gl }
kiosk: { primary_app: menu, hide_cursor: false }
interaction: { pointer: false, touch: true, target_min: 88px, focus_ring: none }
state:
  persistence: server
  connector: { endpoint: "wss://menu.example.com", cache: none, offline: deny }
image:
  boot: both
  media: iso
  mode: appliance
  drivers: [mesa, drm, input, firmware]
```

```python
# bistro/kiosk.ps — generative background is pure paint; data arrives via events
from "lib::ui" import ui
from "lib::time" import time

menu = []
on create:
    menu = state.load("menu") or []

on connector.update(items):
    menu = items
    ui.canvas.invalidate("#art")

on paint(ctx):                      # pure: no I/O, no allocation
    t = time.monotonic()
    ctx.save()
    for i, item in enumerate(menu):
        hue = (i * 0.13 + t * 0.02) % 1.0
        ctx.fill_rect(item.card, ui.brush.hsl(hue, 0.5, 0.22))
    ctx.restore()
```

```sh
gen-desktop build --input kiosk.yaml --out out --boot kiosk
gen-desktop image kiosk.yaml --image-mode appliance --out out
```

The appliance boots straight into the app under `cage` (or direct DRM for shell-role builds); server state with `cache: none` means nothing sensitive persists on the device.

## Part IV — Checklists and troubleshooting

### 14. Pre-ship checklist

- [ ] `gen-desktop lint --strict` clean; `--report json` archived in CI.
- [ ] `doctor` clean on the build host; all stage tools present or explicitly downloaded.
- [ ] `cppux.lock.json` committed; `--offline` rebuild reproduces the binary.
- [ ] `resources/manifest.json` budget reviewed; NOTICE present when icons are used.
- [ ] Interaction profile matches the physical input (target sizes, focus ring).
- [ ] Capabilities minimal; `system.run` allow-lists reviewed; biometrics gates satisfied.
- [ ] State/security block matches the data classification (cipher, iterations, offline policy).
- [ ] Native tests run (`ctest`) if `--cppux-source` is used; plugin attached in a VM smoke test.
- [ ] Packages install cleanly; image boots on the target board (or QEMU) before USB writes.

### 15. Troubleshooting

Start with the log section that failed; the manual's §22 table covers the common exits. For script-level rejections (`E3xx`), see [cxscript.md §6–7](cxscript.md); for asset/acquisition failures (`E4xx`), §9 above; for image failures (`E9xx`), manual §9. Remember the honest boundaries: `preview` and `conform` are plan/catalog-level today, and end-to-end VM execution requires the concrete runtime from the `libcppux` distribution.
