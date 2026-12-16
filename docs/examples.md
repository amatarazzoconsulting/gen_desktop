<!-- docs/examples.md -->
# Examples — Native C++ and Complete Devices

Runnable examples for both halves of the project. Native examples live in `cppux-package/cppux/examples/`; device projects below are complete and lint-clean against the schema. The ten-device interaction gallery at the end maps interaction styles to profiles.

## 0. Prerequisites

```sh
gen-desktop doctor                     # compiler environment
cmake -S cppux-package/cppux -B cppux-build -DCPPUX_BUILD_TESTS=ON
cmake --build cppux-build --parallel   # native library + examples
ctest --test-dir cppux-build --output-on-failure
```

## 1. Native: `hello.cpp` — the DOM in 40 lines

A `client_app` subclass builds a flex column under `root()`: title, paragraph, a `textbox`, and two buttons. `create<T>()` constructs in the arena; `root()->add(...)` adopts; `on_click` handlers mutate the tree and `request_repaint()`; Escape quits via `on_event`.

```sh
./cppux-build/cppux-hello        # uses the best device backend (X11/Win32/Cocoa)
```

Teaches: arena ownership, typed attributes (`bg padding gap display flex_direction`), event handlers, repaint discipline.

## 2. Native: `font_lab.cpp` — text policy laboratory

Renders one sample string under 14 rendering/positioning policies (fractional vs. cluster/glyph/integer advances, hinting none→full, kerning off, letter-spacing, LCD subpixel, gamma thin/heavy, synthetic embolden, justified+wrapped, optical margins) into a headless 980×760 surface, prints measured widths and glyph-cache stats, and saves a PPM via `cppux_save_headless`.

```sh
./cppux-build/cppux-font_lab out.ppm
```

Teaches: `render_options` as the appearance contract, `layout_text` constraints, backend enumeration (`font_manager::backend_names()`, `device_registry::available()`), deterministic headless rendering.

## 3. Native: `custom_device.cpp` — a third-party backend

Implements `surface`/`device_window`/`device_backend` that present ANSI art to stdout, registers it at priority 200, and selects it with `set_device("console-ascii")` — zero framework changes.

```sh
./cppux-build/cppux-custom_device
```

Teaches: the extension point (registry entry = name + priority + probe + factory), and that presentation is fully decoupled from the DOM.

## 4. Device: `hello-desktop` — first definition

The manual's quick start (manual §4): `full_desktop`, Linux shell, Wayland, taskbar, one `main.cx` with a boot toast and tree-shaken rounded icons. Build with `--cppux-source ../cppux-package/cppux` to link the bundled native library.

## 5. Device: `field-slate` — offline-first tablet (VM scripts)

```yaml
apiVersion: cppux/v1
kind: embedded
metadata: { name: field-slate, version: 1.0.0 }
scripts: [main.cx]
applications:
  - { name: survey, source: forms/survey.ps, mode: vm, sandbox: strict, fuel: 300000 }
target: { platform: linux, arch: aarch64, render: drm, role: appliance, gpu: gl }
interaction: { pointer: false, touch: true, target_min: 88px, focus_ring: high_contrast }
state:
  persistence: hybrid
  durability: append_only
  connector:
    endpoint: wss://sync.example.com
    offline: read_write_queue
    conflict: manual
capabilities: { vault.write: true }
security: { at_rest: aes-256-gcm, iterations: 600000 }
image: { mode: appliance, boot: both, drivers: [mesa, drm, input, firmware, wifi] }
```

```python
# main.cx
from "lib::ui" import ui
from "lib::net" import net
on net.change(online):
    ui.toast("Back online — syncing" if online else "Offline — queueing writes")
```

```python
# forms/survey.ps — hot-reloadable in the field
from "lib::ui" import ui
from "lib::vault" import vault
on create:
    ui.form("#survey", schema=state.load("schema"))
on submit(values):
    r = await vault.write(f"surveys/{values.id}", values)
    ui.toast("Saved" if r.ok else f"Queued: {r.err}")
```

```sh
gen-desktop build --input slate.yaml --script-mode hybrid --out out --boot kiosk
gen-desktop image slate.yaml --image-mode appliance --out out
```

Teaches: hybrid mode (native core, VM periphery), gloved touch targets, append-only durability with manual conflict resolution, offline write queues gated on `vault.write`, at-rest encryption.

## 6. Device: `pocket-phone` — one definition, two motherboards

`kind: mobile` (requires `role: shell`; navigation `gestures`; board display geometry required). Board files for `sm8550` (Vulkan, 120 Hz, 515 dpi) and `rk3588` (GL, 60 Hz, 280 dpi) as in manual §14 / usage §4; the definition stays identical:

```yaml
apiVersion: cppux/v1
kind: mobile
metadata: { name: pocket, version: 0.9.0 }
scripts: [shell.ps]
applications: [{ name: dialer, source: apps/dialer.ps }]
target: { role: shell, render: drm }
mobile: { navigation: gestures }
capabilities: { telephony: true }
```

```python
# shell.ps
from "lib::ui" import ui
from "lib::power" import power
on boot:
    ui.safe_area(board.safe_area)
on power.low(pct):
    ui.reduce_motion(True)
```

```python
# apps/dialer.ps
from "lib::ui" import ui
from "lib::telephony" import tel
on create:
    ui.pin_pad("#dial")
on dial(number):
    ok, err = await tel.dial(number)
    if not ok: ui.toast(err)
```

```sh
gen-desktop build --input phone.yaml --board boards/pocket-sm8550.yaml --out out/qcom
gen-desktop build --input phone.yaml --board boards/pocket-rk3588.yaml --out out/rock
gen-desktop image phone.yaml --board boards/pocket-rk3588.yaml --out out/rock
```

Teaches: board-driven icons/tokens/GPU/kernel/DTB, mobile interaction defaults, telephony gating, per-board images from one definition.

## 7. The ten-device interaction gallery

| Device | Kind | Interaction profile | Lesson |
|---|---|---|---|
| vault-atm | kiosk | keypad + pointer off, `focus_ring: high_contrast`, timeout | PIN pads, appliance timeouts, server state with `cache: none`. |
| campus-lab | full_desktop | keyboard/pointer, per-student VM scripts | hybrid mode, strict sandboxes, fuel budgets. |
| arcade-box | touch_grid | gamepad only, visible focus ring | gamepad events gated on `interaction.gamepad`. |
| ledger-server | dashboard | keyboard-first | `durability: revisioned`, long-term retention, envelope crypto. |
| clinic-intake | touch_grid | touch, `target_min: 88px`, high-contrast ring | accessibility-first sizing and semantics. |
| transit-board | signage | all inputs off (forced) | display-only normalization, ambient data visits. |
| forge-hmi | industrial_hmi | touch with gloves, `target_min: 88px`+ | gloved targets, serial/Modbus capabilities. |
| studio-daw | full_desktop | pointer + keyboard + **midi** | `interaction.midi` + `midi` capability, real-time paint rules. |
| pocket-phone | mobile | touch/gestures, board-tailored | §6 above. |
| field-slate | embedded | gloved touch, offline queue | §5 above. |

Every row is expressible with the schema and gates documented in this suite; the interaction matrix is enforced at lint time, not discovered at runtime.

## 8. What each build produces

`bin/<name>` + `bin/plugins/`, `gen/` (rebuildable C++20), `resources/` with the SHA-256 manifest, `deploy/` with `--boot`, `package/` and `image/` on demand — see manual §10 for the full tree and [gen_desktop.md](gen_desktop.md) for what the generator emits and why.
