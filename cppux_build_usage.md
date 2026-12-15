# CPPUX 1.0 Production Manual

**cppux-build 1.0 — Complete User & Operator Guide**
*Dual-Backend Edition: AOT C++20 and Bytecode VM*

---

## Table of Contents

1. [Introduction](#1-introduction)
2. [Installation](#2-installation)
3. [Quick Start](#3-quick-start)
4. [Project Structure](#4-project-structure)
5. [The Definition File (YAML)](#5-the-definition-file-yaml)
6. [Execution Modes: AOT, VM, Hybrid](#6-execution-modes-aot-vm-hybrid)
7. [Desktop Kinds](#7-desktop-kinds)
8. [Targets, Renderers, and Roles](#8-targets-renderers-and-roles)
9. [CXScript Language](#9-cxscript-language)
10. [Imports and Capabilities](#10-imports-and-capabilities)
11. [VM Configuration and Sandboxing](#11-vm-configuration-and-sandboxing)
12. [Assets, Icons, and Fonts](#12-assets-icons-and-fonts)
13. [Command-Line Reference](#13-command-line-reference)
14. [Building for Each Platform](#14-building-for-each-platform)
15. [Boot and Deployment](#15-boot-and-deployment)
16. [AI Features (CXUI-B)](#16-ai-features-cxui-b)
17. [Diagnostics and Troubleshooting](#17-diagnostics-and-troubleshooting)
18. [Complete Examples](#18-complete-examples)
19. [Security Model](#19-security-model)
20. [Best Practices](#20-best-practices)

---

## 1. Introduction

### 1.1 What CPPUX Is

`cppux-build` is the compiler front end of **CPPUX 1.0**, a declarative desktop and application framework. It reads a YAML definition, CXScript source files, and optional markup, then produces a **native, portable C++20 component** with a self-contained asset tree.

### 1.2 The Two Backends

CPPUX 1.0 introduces **two execution backends sharing one contract**:

| Backend | What scripts become | Use when |
|---|---|---|
| **AOT** (default) | C++20 compiled into the binary | Production desktops, appliances, widgets — maximum performance |
| **VM** | `.cxb` bytecode run by an embedded interpreter | Hot-reload, user scripts, sandboxed extensions |
| **Hybrid** | Main script → C++; marked scripts → bytecode | AI/user-extensible apps with a fast core |

Both backends share:

- The same `cppux::value` runtime type
- The same host ABI (`cx_pod`, `cx_callback`, plugin hooks)
- The same import set and capability sandbox
- The same event model and lifecycle

A script behaves identically regardless of backend.

### 1.3 Design Commitments

1. **Two backends, one contract** — values, imports, events, and C ABI identical across modes.
2. **One header, flags only** — no platform `#if`s in generated code; OS logic lives behind flags.
3. **Everything is an import** — the import set *is* the sandbox.
4. **Path control is absolute** — CLI > configuration > defaults; runtime reads only baked paths.
5. **The output stands alone** — generated sources, bytecode, CMake, and assets rebuild without Python or network.
6. **The AI plane never emits code** — CXUI-B stays declarative; runtime source parsing is a developer capability, never an AI capability.

---

## 2. Installation

### 2.1 Requirements

- **Python** 3.11 or newer
- **C++20 compiler**: GCC 11+, Clang 14+, MSVC 2022+
- **CMake** 3.20+
- **PyYAML** ≥ 6.0 and **jsonschema** ≥ 4.0 (installed automatically)

### 2.2 Install from Source

```bash
cd cppux-build
pip install -e .
```

This installs the `cppux-build` console script.

### 2.3 Verify

```bash
cppux-build --version
cppux-build doctor
```

`doctor` checks your toolchain, Python version, and available backends.

### 2.4 Platform Toolchains

| Platform | Compiler | Notes |
|---|---|---|
| Linux | `g++` / `clang++` | X11, Wayland, DRM, Qt, GTK, E-Ink supported |
| Windows | MSVC 2022 | Win32, Qt supported |
| macOS | Apple Clang | Cocoa, Qt supported |

The `shell` role (desktop shell replacement) is **Linux-only**; on Windows and macOS use `application` plus services.

---

## 3. Quick Start

### 3.1 Minimal Desktop

Create `cppux.yaml`:

```yaml
apiVersion: cppux/v1
metadata:
  name: hello
  version: 0.1.0
kind: full_desktop
target:
  platform: linux
  render: wayland
  role: shell
scripts:
  - main.cx
```

Create `main.cx`:

```python
from lib::ui import ui

on boot():
    ui.window(title="Hello", size=[800, 600])
    ui.label(text="Welcome to CPPUX")
```

Build:

```bash
cppux-build build cppux.yaml -o out
```

Run:

```bash
./out/hello
```

### 3.2 Same App on the VM Backend

```bash
cppux-build build cppux.yaml -o out-vm --script-mode vm
```

The script is now compiled to `out-vm/bytecode/main.cxb` and executed by the embedded VM. Behavior is identical.

### 3.3 Inspect and Run

```bash
# Disassemble bytecode
cppux-build dis out-vm/bytecode/main.cxb

# Headless execution (no window)
cppux-build run main.cx --vm

# Compile-only (no link)
cppux-build bytecode main.cx -o main.cxb
```

---

## 4. Project Structure

A typical CPPUX project:

```
my-project/
├── cppux.yaml              # definition (required)
├── main.cx                 # desktop shell script
├── apps/
│   ├── notes.ps            # application script
│   └── browser.ps
├── widgets/
│   └── clock.ps            # widget script
├── overrides/
│   └── dev.yaml            # profile overlay
├── resources/
│   ├── images/
│   └── sounds/
└── out/                    # build output (generated)
    ├── app.cpp
    ├── CMakeLists.txt
    ├── bytecode/
    │   └── main.cxb
    ├── bin/
    │   └── plugins/
    ├── resources/
    │   ├── icons/
    │   ├── images/
    │   ├── sounds/
    │   └── manifest.json
    └── build.log
```

### 4.1 Build Output

The output directory is **self-contained**. It rebuilds without Python and without network:

- Generated C++ sources (`app.cpp`, `imports/*.hpp`, `vm_boot.cpp`)
- Bytecode files (`bytecode/*.cxb`)
- `CMakeLists.txt`
- Hash-manifested asset tree (`resources/manifest.json`)
- Compiled binary

---

## 5. The Definition File (YAML)

### 5.1 Top-Level Structure

```yaml
apiVersion: cppux/v1          # required, must be exactly this
metadata:                     # required
  name: my-desktop            # required, used for binary name
  version: 1.0.0
  description: "My desktop"
kind: full_desktop            # required
extends:                      # optional, inherit from other definitions
  - base/base.yaml
profiles:                     # optional, profile overlays
  dev: { ... }
  production: { ... }
tokens:                       # optional, $token resolution
  primary: "#3b82f6"
scripts:                      # optional
fonts:                        # optional
target:                       # optional
vm:                           # optional
paths:                        # optional
build:                        # optional
shell:                        # optional
windows:                      # optional
state:                        # optional
sources:                      # optional
widgets:                      # optional
applications:                 # optional
icons:                        # optional
repositories:                 # optional
policy:                       # optional
capabilities:                 # optional
installer:                    # optional
copilot:                      # optional
widget:                       # optional (kind: widget)
kiosk:                        # optional (kind: kiosk)
grid:                         # optional (kind: touch_grid)
embedded:                     # optional (kind: embedded)
signage:                      # optional (kind: signage)
hmi:                          # optional (kind: industrial_hmi)
greeter:                      # optional (kind: greeter)
dashboard:                    # optional (kind: dashboard)
eink:                         # optional (kind: eink_panel)
```

### 5.2 Required Fields

- `apiVersion` — must equal `cppux/v1`
- `metadata.name` — used for binary and namespace names
- `kind` — one of the supported kinds (see §7)

### 5.3 The `target` Section

```yaml
target:
  platform: linux              # auto | linux | windows | macos
  render: wayland              # auto | x11 | wayland | win32 | cocoa | qt | gtk | drm | headless | remote | eink
  role: shell                  # application | shell | appliance
  controls: painted            # painted | native | hybrid
  gpu: none                    # none | gl | vulkan
  font_system: auto            # auto | ttf | bitmap | native | builtin
  script_mode: aot             # aot | vm | hybrid
```

### 5.4 The `vm` Section

```yaml
vm:
  heap_mb: 16                  # VM heap ceiling per instance
  fuel: 2000000                # max opcodes per handler; 0 = unlimited
  stack_depth: 256             # max call depth
  sandbox: standard            # strict | standard | off
  allow_source: false          # embed runtime parser (load .ps text at runtime)
  allow_dynamic_import: false  # permit runtime DLL import
  hot_reload: false            # watch + reload VM scripts (dev only)
  trace: false                 # instruction tracing to log
  jit: off                     # off | baseline
```

### 5.5 The `scripts` Section

Scripts may be a plain string or an object with per-script overrides:

```yaml
scripts:
  - main.cx                                        # string shorthand
  - source: user.ps
    mode: vm
    sandbox: strict
    fuel: 500000
```

### 5.6 The `applications` Section

Applications are scripts with their own window and identity:

```yaml
applications:
  - name: notes
    source: apps/notes.ps
    mode: vm
  - name: browser
    source: apps/browser.ps
    mode: aot
```

### 5.7 `extends` and `profiles`

`extends` merges another definition before applying your own:

```yaml
extends:
  - base/desktop.yaml
  - base/theme-dark.yaml
```

`profiles` are selected with `--profile`:

```yaml
profiles:
  dev:
    target: { script_mode: vm }
    vm: { hot_reload: true, allow_source: true }
  production:
    target: { script_mode: aot }
    vm: { sandbox: strict }
```

```bash
cppux-build build cppux.yaml --profile dev -o out-dev
```

### 5.8 Tokens

Tokens resolve `$` references anywhere in the document:

```yaml
tokens:
  colors:
    primary: "#3b82f6"
    background: "#0f172a"
  sizes:
    window: [1280, 800]

shell:
  accent: $colors.primary
  window_default: $sizes.window
```

Unresolvable tokens produce **E030**.

---

## 6. Execution Modes: AOT, VM, Hybrid

### 6.1 Mode Comparison

| Aspect | AOT | VM | Hybrid |
|---|---|---|---|
| Script → | C++20 | `.cxb` bytecode | Main → C++; marked → `.cxb` |
| VM linked | No | Yes | Yes |
| Performance | Highest | Interpreter speed | Fast core + flexible extensions |
| Hot reload | No | Yes (`--vm-hot-reload`) | Yes, for VM scripts |
| Runtime source | No | With `--vm-allow-source` | With `--vm-allow-source` |
| Binary size | Smaller | Larger (VM included) | Larger |
| Use for | Production desktops | User scripts, extensions | AI-extensible apps |

### 6.2 Selecting a Mode

**Global:**

```bash
cppux-build build cppux.yaml --script-mode aot
cppux-build build cppux.yaml --script-mode vm
cppux-build build cppux.yaml --script-mode hybrid
```

**In the definition:**

```yaml
target:
  script_mode: vm
```

**Per script:**

```yaml
scripts:
  - { source: main.cx, mode: aot }
  - { source: user.ps, mode: vm, sandbox: strict, fuel: 500000 }
```

Precedence: per-script > CLI `--script-mode` > `target.script_mode` > default (`aot`).

### 6.3 What Changes and What Doesn't

**Unchanged across backends:**

- `cppux::value` semantics (null/bool/num/str/list/record/handle)
- Import bindings and host registry
- Event registration and dispatch
- Closure capture semantics (by value in both)
- Async/await behavior (coroutine in AOT, frame suspend in VM)
- `and`/`or` short-circuiting
- Error propagation

**Changed:**

- Bytecode files appear in `<out>/bytecode/` in vm/hybrid
- `vm_boot.cpp` registers VM modules
- `app.cpp` includes `<cppux/vm/vm.hpp>` and loads `.cxb` files

### 6.4 Hybrid Mode in Practice

```yaml
target:
  script_mode: hybrid
scripts:
  - { source: main.cx, mode: aot }        # fast core
  - { source: apps/notes.ps, mode: vm }   # user-extensible
  - { source: apps/calc.ps, mode: aot }   # performance-critical
```

The main shell and performance-critical apps are compiled to C++; user-facing or hot-reloadable apps run as bytecode.

### 6.5 VM Runtime Limits

| Limit | Option | Default | Behavior on exceed |
|---|---|---|---|
| Heap | `--vm-heap-mb` | 16 MB | Catchable VM error |
| Fuel (opcodes/handler) | `--vm-fuel` | 2,000,000 | Catchable VM error |
| Call depth | `--vm-stack-depth` | 256 | Catchable VM error |

`fuel: 0` means unlimited (use with caution). Exceeding any limit raises a **catchable** VM error — never a hang.

---

## 7. Desktop Kinds

CPPUX supports eleven kinds. Each has its own validation rules and section.

### 7.1 `full_desktop`

A complete desktop environment with shell, panels, and applications.

```yaml
kind: full_desktop
target: { role: shell, platform: linux, render: wayland }
shell:
  presentation: classic        # classic | modern | ai
  panel: top
  launcher: grid
windows:
  rules:
    - match: { class: "browser" }
      set: { workspace: 1 }
```

### 7.2 `kiosk`

Single-app or home-URL kiosk. Requires `kiosk.primary_app` or `kiosk.home_url`.

```yaml
kind: kiosk
kiosk:
  primary_app: apps/info.ps
  home_url: "https://intranet.local"   # alternative to primary_app
  idle_return_seconds: 30
  block_exit: true
```

### 7.3 `touch_grid`

Tile-based launcher for touchscreens. `columns × rows` should stay ≤ 64 (W101 warns beyond).

```yaml
kind: touch_grid
grid:
  columns: 4
  rows: 3
  tile_size: [180, 180]
  pages: true
```

### 7.4 `embedded`

Embedded device with environmental constraints.

```yaml
kind: embedded
embedded:
  min_temp_c: -20
  max_temp_c: 60
  watchdog_seconds: 30
  power_profile: low
```

`min_temp_c` must be strictly less than `max_temp_c` (E011).

### 7.5 `signage`

Digital signage with scheduling and remote content.

```yaml
kind: signage
signage:
  playlist:
    - { source: "https://cdn.local/ad1.mp4", duration: 15 }
    - { source: "https://cdn.local/ad2.mp4", duration: 10 }
  schedule:
    - { days: "mon-fri", start: "08:00", end: "18:00" }
```

### 7.6 `industrial_hmi`

Human-machine interface for industrial control.

```yaml
kind: industrial_hmi
hmi:
  safety_level: sil2
  alarm_priority: critical
  watchdog_ms: 500
  reconnect_ms: 2000
```

### 7.7 `greeter`

Login/greeter screen.

```yaml
kind: greeter
greeter:
  users: ["alice", "bob", "guest"]
  allow_guest: true
  background: resources/images/login.bgra
  timeout_seconds: 60
```

### 7.8 `dashboard`

Multi-widget monitoring dashboard.

```yaml
kind: dashboard
dashboard:
  refresh_ms: 1000
  widgets:
    - { id: cpu, source: widgets/cpu.ps, span: [2, 1] }
    - { id: net, source: widgets/net.ps, span: [2, 1] }
```

### 7.9 `eink_panel`

E-ink display with low-refresh constraints.

```yaml
kind: eink_panel
eink:
  refresh_mode: partial       # full | partial
  partial_interval: 5
  full_interval: 100
  rotate_interval: 60
```

### 7.10 `widget`

Standalone desktop widget. Requires `widget.id` and valid size bounds.

```yaml
kind: widget
widget:
  id: clock-widget
  size: [260, 260]
  min_size: [200, 200]
  max_size: [400, 400]
  anchor: top_right            # free | top_left | top_right | bottom_left | bottom_right | center
  layer: normal                # desktop | normal | overlay
  source: widgets/clock.ps
```

**Notes:**
- `size` must be within `min_size` and `max_size` (E012)
- Unknown `anchor` or `layer` → E013
- On Windows/macOS, `layer: desktop` emits W212 (may fall back to normal)

### 7.11 `ai_desktop`

Desktop with an AI copilot. Requires a `copilot` section and a shell fallback.

```yaml
kind: ai_desktop
shell:
  presentation: ai
  fallback: classic            # required when presentation is ai
copilot:
  model: "local-llama-3"
  capabilities: [ui, ai, speech]
  confirm_destructive: true
```

**Validation:**
- `shell.presentation: ai` without `shell.fallback` → E710
- Missing `copilot` section → E711

---

## 8. Targets, Renderers, and Roles

### 8.1 Platform

| Value | Meaning |
|---|---|
| `auto` | Detect host |
| `linux` | Linux (X11, Wayland, DRM, Qt, GTK, E-Ink) |
| `windows` | Windows (Win32, Qt) |
| `macos` | macOS (Cocoa, Qt) |

### 8.2 Renderer

| Renderer | Platforms | Notes |
|---|---|---|
| `auto` | all | Best available |
| `x11` | Linux | X11 windowing |
| `wayland` | Linux | Wayland compositor |
| `win32` | Windows | Native Win32 |
| `cocoa` | macOS | Native Cocoa |
| `qt` | all | Qt backend |
| `gtk` | Linux | GTK backend |
| `drm` | Linux | Direct DRM/KMS (no compositor) |
| `headless` | all | No display (testing, CI) |
| `remote` | all | Remote rendering |
| `eink` | Linux | E-ink displays |

Using `x11`, `wayland`, `drm`, `qt`, `gtk`, or `eink` on Windows/macOS → **E201**.

### 8.3 Role

| Role | Meaning | Restrictions |
|---|---|---|
| `application` | Normal app window | Cannot use shell-only window keys (W211) |
| `shell` | Desktop shell | Linux-only (E210); unlocks desktop lifecycle events and workspace keys |
| `appliance` | Fixed-function device | Hot reload warns (W330) |

### 8.4 Controls and GPU

```yaml
target:
  controls: painted            # painted | native | hybrid
  gpu: none                    # none | gl | vulkan
```

- `painted` — all controls drawn by CPPUX (consistent look, larger binary)
- `native` — platform controls (native look, smaller)
- `hybrid` — mixed

### 8.5 Font System

```yaml
target:
  font_system: auto            # auto | ttf | bitmap | native | builtin
```

`bitmap` without `fonts.fontgen` emits W110 and falls back to builtin.

---

## 9. CXScript Language

### 9.1 Lexical Rules

- Python-like indentation (spaces only; **tabs rejected** with E002)
- Inconsistent indentation → E003
- Comments start with `#`
- Strings: `"..."`, `'...'`, and f-strings `f"..."`
- Numbers: integers and decimals

### 9.2 Keywords

```
def  on  visit  if  elif  else  while  for  in
match  case  return  pass  break  continue  global
await  from  import  and  or  not  True  False
None  lambda  as  callback
```

### 9.3 Imports

```python
from lib::ui import ui
from lib:myplugin.so import myplugin:
    def do_thing(a, b) -> value
    def do_async(x) -> value callback on_done
from material:filled import icons:
    names = ["wifi", "apps", "search"]
    sizes = [16, 24, 32]
from image:resources/logo.png import logo
from wav:resources/ding.wav import ding
from https://example.com/pkg.tar.gz import pkg:
    sha256 = "abc123..."
```

Import kinds:

| Scheme | Kind | Meaning |
|---|---|---|
| `lib::module` | builtin | CPPUX builtin module |
| `lib:path.so` | lib | Local plugin |
| `https://...` | url | Remote bundle (requires sha256 for libs) |
| `material:style` | material | Material icons |
| `image:path` | image | Image asset |
| `wav:path` | wav | Sound asset |
| `application:path.ps` | application | Another CXScript app |

### 9.4 Functions

```python
def greet(name):
    return f"Hello, {name}!"

def async_fetch(url):
    data = await net.get(url)
    return data
```

Async functions are detected automatically when `await` appears in the body.

### 9.5 Event Handlers

```python
on boot():
    ui.window(title="My Desktop")

on key(code, mods):
    if code == "Escape":
        ui.toast("Escape pressed")

on tick(seconds):
    clock.update(seconds)
```

### 9.6 Desktop Lifecycle Events

Only valid with `role: shell` on Linux (E300 otherwise):

```
boot  shutdown  restart  login  logout  lock  unlock
```

Application events (always valid for apps):

```
create  close  resize  activate  deactivate  suspend  resume
key  drop  show  hide  theme.change  placement.change
```

Common events:

```
idle  device.add  device.remove  net.change  tick
```

### 9.7 Visit Blocks

`visit` iterates a reactive source and maintains handlers:

```python
visit sources.apps as app:
    ui.tile(app.name, app.icon)
    on update():
        ui.refresh(app.name)
    on remove():
        ui.remove_tile(app.name)
```

### 9.8 Control Flow

```python
if cond:
    ...
elif other:
    ...
else:
    ...

while running:
    ...

for item in items:
    ...
    break
    continue

match command:
    case "quit":
        app.exit()
    case ["open", path]:
        app.open(path)
    case x if x.startswith("http"):
        app.browse(x)
    case _:
        app.unknown(command)
```

### 9.9 Expressions

```python
# Arithmetic
x = a + b * 2 - c / 3 % 4

# Comparison and membership
if item in items:
    ...
if item not in items:
    ...

# Logical (short-circuit)
if a and b or not c:
    ...

# Ternary
label = "on" if active else "off"

# Lambdas (capture by value in both backends)
double = lambda x: x * 2
adder = lambda x: (lambda y: x + y)   # captures x by value

# Lists and records
items = [1, 2, 3]
record = {"name": "Alice", "age": 30}

# Indexing and attributes
first = items[0]
name = record.name
record.age = 31
```

**Closure semantics:** lambdas capture **by value** in both backends, matching AOT `[=]` capture. `for k in items: lambda: f(k)` behaves identically in AOT and VM.

### 9.10 Global Variables

```python
global count, last_time

def increment():
    global count
    count = count + 1
```

### 9.11 Host Modules

Builtin modules (from `hostabi.py`):

| Module | Functions |
|---|---|
| `system` | spawn, run, detach, os_info, computer, hostname, uptime, env, cpu_percent |
| `time` | now, parts, date, monotonic, timezone, sleep, timer |
| `fs` | volumes, usage, list, watch, read_text, write_text |
| `net` | wireless_state, networks, connect, status |
| `ui` | window, column, row, grid, stack, scroll, label, button, textfield, toggle, slider, image, panel, canvas, copilot, set, get, add, toast, toggle_widget, tween, config, instance, ai, reduce_motion |
| `session` | start, lock, logout, tray, autostart, single_instance |
| `apps` | list, launch, recent, categories |
| `audio` | play, stop, volume, devices |
| `math` | sqrt, pow, abs, floor, ceil, round, sin, cos, tan, atan2, log, exp, min, max |
| `installer` | search, install, remove, update, download, list |
| `auth` | pam, verify_pin |
| `ai` | send, edit, confirm, on_text, on_ui, on_citation |
| `speech` | wake_word, listen, speak, barge_in |
| `vault` | search, read, write, stat, list, hydrate, evict, sync, index_status |

Async builtins (require `await`): `system.run`, `time.sleep`, `net.connect`, `installer.*`, `auth.*`, `ai.send`, `ai.edit`, `ai.confirm`, `vault.search`, `vault.read`, `vault.write`, `vault.sync`.

---

## 10. Imports and Capabilities

### 10.1 The Sandbox Model

**The import set is the sandbox.** A script can only call host functions it explicitly imports. The semantic analyzer (`cx/semantic.py`) enforces this at compile time.

Calling an unimported module root emits **W301**.

### 10.2 Capabilities

Capabilities grant privileged operations. Declare them in the definition:

```yaml
capabilities:
  system.run:
    allow:
      - "/usr/bin/notify-send"
      - "/usr/bin/systemctl"
    allow_shell: false
  system.spawn: {}
  dynamic_import: {}
  ai: {}
  speech: {}
  vault.write: {}
```

### 10.3 Capability Validation

| Violation | Code |
|---|---|
| `system.run`/`system.spawn` used without capability | E310 |
| Executable outside allow-list | E311 |
| `shell=True` without `allow_shell` | E312 |
| `ai.*` without `ai` capability | E712 |
| `speech.*` without `speech` capability | E713 |
| `vault.write` without capability | E714 |

### 10.4 Example: Capability-Gated Process Launch

```yaml
capabilities:
  system.run:
    allow: ["/usr/bin/notify-send"]
```

```python
from lib::system import system

def notify(msg):
    # OK: matches allow-list
    system.run(["/usr/bin/notify-send", "CPPUX", msg])
```

Attempting `system.run(["/bin/rm", "-rf", "/"])` → **E311**.

---

## 11. VM Configuration and Sandboxing

### 11.1 Sandbox Levels

| Level | Behavior |
|---|---|
| `strict` | Imports only; no dynamic import; no source loading |
| `standard` | Imports + declared capabilities |
| `off` | Development only — no restrictions |

```yaml
vm:
  sandbox: strict
```

### 11.2 Runtime Source Loading

`--vm-allow-source` embeds a compact single-pass C++ parser that emits bytecode directly (no AST). This allows loading `.ps` text at runtime — for hot-reload and user scripts.

**It is never exposed to the AI plane.** CXUI-B remains declarative and cannot express execution.

Validation:
- `allow_source: true` with `sandbox: off` → **E331**
- `allow_dynamic_import: true` without `dynamic_import` capability → **E332**

### 11.3 Dynamic Import

Dynamic import (loading a DLL/so at runtime) requires **both**:

1. `--vm-allow-dynamic-import` CLI flag
2. `dynamic_import` capability in the definition

It runs the identical verification path as static plugins:
- Locate in baked plugin dirs
- `dlopen`/`LoadLibrary`
- `cppux_plugin_abi()` → ABI check (E403)
- Signature check vs manifest (E404)
- Bind each `cx_*` (E402)
- Register asset pack

URL-sourced libraries still require sha256 pinning.

### 11.4 Hot Reload

```bash
cppux-build build cppux.yaml --script-mode vm --vm-hot-reload -o out-dev
```

File watch → recompile → swap module → re-register events. State is preserved where names match.

**Warnings:**
- Hot reload on `role: appliance` → W330
- VM options in `aot` mode → W331

### 11.5 Tracing

```bash
cppux-build build cppux.yaml --script-mode vm --vm-trace -o out-trace
```

Instruction tracing is written to the build/runtime log.

### 11.6 JIT Hook

```yaml
vm:
  jit: baseline    # off | baseline
```

`baseline` is an optional lowering of hot functions. The interpreter remains the reference semantics.

---

## 12. Assets, Icons, and Fonts

### 12.1 Material Icons

```python
from material:filled import icons:
    names = ["wifi", "apps", "search", "check", "warning", "refresh", "clock", "calendar"]
    sizes = [16, 24, 32]
```

The compiler:
1. Fetches SVGs from the pinned Material tag (default `v1.0.0`)
2. Rasterizes to A8 coverage atlases
3. Optionally tints to BGRA (`fill: "#ffffff"`)
4. Writes `resources/icons/map.json`

**Offline fallback:** built-in paths for wifi, apps, search, check, warning, refresh, clock, calendar.

### 12.2 Image Assets

```python
from image:resources/logo.png import logo
```

The image is wrapped in `CPXIMG01` format and placed in `resources/images/logo.bgra`.

### 12.3 Sound Assets

```python
from wav:resources/ding.wav import ding
```

Must be 16-bit PCM mono or stereo (E410 otherwise).

### 12.4 URL Bundles

```yaml
scripts:
  - source: main.cx
```

```python
from https://example.com/pkg.tar.gz import pkg:
    sha256 = "abc123..."
```

The compiler downloads, verifies sha256, extracts (with archive-traversal protection), and reads `cxmanifest.json` to place contents.

### 12.5 Fonts

```yaml
fonts:
  system: ttf
  fontgen: true
  families:
    - { name: "Inter", source: "https://..." }
```

Bitmap fonts without `fontgen` → W110 (falls back to builtin).

---

## 13. Command-Line Reference

### 13.1 Global Options

```
cppux-build [--version] [--help] COMMAND [OPTIONS]
```

### 13.2 `build`

```
cppux-build build DEFINITION [-o OUT] [OPTIONS]
```

| Option | Values | Default | Meaning |
|---|---|---|---|
| `-o, --out` | dir | `out` | Output directory |
| `--profile` | name | — | Select a profile |
| `--script-mode` | `aot/vm/hybrid` | `aot` | Backend selection |
| `--vm-heap-mb` | int | 16 | VM heap ceiling |
| `--vm-fuel` | int | 2000000 | Max opcodes/handler; 0 = unlimited |
| `--vm-stack-depth` | int | 256 | Max call depth |
| `--vm-allow-source` | flag | off | Embed runtime parser |
| `--vm-allow-dynamic-import` | flag | off | Permit runtime DLL import |
| `--vm-hot-reload` | flag | off | Watch + reload (dev only) |
| `--vm-sandbox` | `strict/standard/off` | `standard` | VM capability surface |
| `--vm-trace` | flag | off | Instruction tracing |
| `--vm-jit` | `off/baseline` | `off` | Baseline JIT hook |
| `--bytecode-dir` | dir | `<out>/bytecode` | `.cxb` output |
| `--emit-bytecode` | flag | on for vm/hybrid | Write `.cxb` |
| `--strip-bytecode` | flag | off | Drop debug/name tables |
| `--strict` | flag | off | Treat warnings as errors |
| `--offline` | flag | off | Fail if downloads needed |
| `--allow-insecure` | flag | off | Permit `http://` |
| `--no-verify` | flag | off | Skip sha256 (dev only) |
| `--verbose` | flag | off | Verbose log |

### 13.3 `dis`

Disassemble a `.cxb` file:

```bash
cppux-build dis out/bytecode/main.cxb
```

Output shows constants, names, function headers, and instructions with offsets.

### 13.4 `run`

Headless execution:

```bash
cppux-build run main.cx --vm
cppux-build run main.cx --aot
```

### 13.5 `bytecode`

Compile only (no link):

```bash
cppux-build bytecode main.cx -o main.cxb
```

### 13.6 Other Commands

| Command | Purpose |
|---|---|
| `doctor` | Check toolchain, Python, backends |
| `migrate` | Upgrade older definitions |
| `scaffold` | Generate a new project |
| `plugin` | Plugin management |
| `package` | Package for distribution |
| `repo` | Repository management |
| `icons` | Icon inspection |
| `preview` | Preview rendering |
| `validate` | Validate only (no build) |

---

## 14. Building for Each Platform

### 14.1 Linux — Wayland Shell

```yaml
kind: full_desktop
target: { platform: linux, render: wayland, role: shell, controls: painted, gpu: gl }
```

```bash
cppux-build build cppux.yaml -o out-linux
```

### 14.2 Linux — DRM Kiosk

```yaml
kind: kiosk
target: { platform: linux, render: drm, role: appliance, gpu: gl }
kiosk:
  primary_app: apps/info.ps
  block_exit: true
```

### 14.3 Linux — E-Ink Panel

```yaml
kind: eink_panel
target: { platform: linux, render: eink, role: appliance, gpu: none }
eink:
  refresh_mode: partial
```

### 14.4 Windows — Application

```yaml
kind: full_desktop
target: { platform: windows, render: win32, role: application, controls: native }
```

Shell role on Windows → **E210** (use `application` + services).

### 14.5 macOS — Application

```yaml
kind: full_desktop
target: { platform: macos, render: cocoa, role: application, controls: native }
```

### 14.6 Cross-Platform Qt

```yaml
kind: dashboard
target: { platform: auto, render: qt, role: application, controls: hybrid }
```

### 14.7 Headless (CI/Testing)

```yaml
target: { render: headless, role: application }
```

---

## 15. Boot and Deployment

### 15.1 Boot Artifacts

The `boot.py` module generates deployment artifacts:

- **systemd** unit files (Linux)
- **autostart** desktop entries
- **kiosk** configuration
- **Boot-to-Qt** init scripts

### 15.2 systemd

```yaml
shell:
  systemd: true
  service_name: cppux-desktop
```

Generates a unit file that starts the binary on boot.

### 15.3 Autostart

```yaml
shell:
  autostart: true
```

### 15.4 Kiosk Boot

```yaml
kind: kiosk
kiosk:
  boot_to_kiosk: true
  block_exit: true
```

### 15.5 Path Baking

Runtime paths must be **absolute** or **`@exe`-relative** (E421 otherwise):

```yaml
paths:
  runtime:
    resource_root: "@exe/resources"
    plugin_dirs:
      - "@exe/bin/plugins"
      - "/opt/cppux/plugins"
```

The runtime reads only baked paths — no path resolution at runtime.

---

## 16. AI Features (CXUI-B)

### 16.1 The AI Plane Is Declarative

**CXUI-B never emits code.** It describes UI intent and data bindings. Runtime source parsing (`--vm-allow-source`) is a developer/user capability, never an AI capability.

### 16.2 `ai_desktop` Kind

```yaml
kind: ai_desktop
shell:
  presentation: ai
  fallback: classic
copilot:
  model: "local-llama-3"
  confirm_destructive: true
capabilities:
  ai: {}
  speech: {}
```

### 16.3 AI Capabilities

```python
from lib::ai import ai
from lib::speech import speech

on boot():
    ai.on_text(handle_text)
    ai.on_ui(handle_ui)
    speech.wake_word("hey cppux")

def handle_text(text):
    response = await ai.send(text)
    ui.label(text=response)
```

### 16.4 Mock Server and Replay

`ai.py` provides validation helpers, a mock server, and replay for testing AI interactions without a live model.

### 16.5 Confirm Destructive Actions

```yaml
copilot:
  confirm_destructive: true
```

When enabled, destructive AI actions (file deletion, process kill) require explicit confirmation via `ai.confirm`.

---

## 17. Diagnostics and Troubleshooting

### 17.1 Exit Codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | Validation error |
| 2 | CLI error |
| 4 | Compile error |
| 5 | Fontgen error |
| 6 | Asset error |
| 7 | Acquire error |
| 8 | Policy error |
| 9 | VM runtime error |

### 17.2 Diagnostic Codes

**Lexer/Parser:**

| Code | Meaning |
|---|---|
| E001 | Top-level YAML not a mapping / schema error |
| E002 | Tab character in source |
| E003 | Inconsistent indentation / unknown profile |
| E004 | Unterminated string |
| E005 | Unexpected character |
| E010 | Parser: expected token / kiosk missing primary_app or home_url |
| E011 | Unexpected token / embedded temp bounds |
| E012 | Widget id/size errors |
| E013 | Unknown widget anchor/layer |

**Validation:**

| Code | Meaning |
|---|---|
| E201 | Renderer not available on platform |
| E210 | Shell role on Windows/macOS |
| E300 | Desktop lifecycle event without shell role |
| E320 | Desktop event in application / invalid assignment target |
| E321 | Break outside loop |
| E322 | Continue outside loop |

**Capabilities:**

| Code | Meaning |
|---|---|
| E310 | Process capability not declared |
| E311 | Executable outside allow-list |
| E312 | `shell=True` without grant |
| E331 | `allow_source` requires sandbox |
| E332 | Dynamic import requires capability |

**Imports/Assets:**

| Code | Meaning |
|---|---|
| E401 | Plugin not found |
| E402 | Plugin symbol missing |
| E403 | Plugin ABI mismatch |
| E404 | Plugin signature mismatch |
| E410 | Asset not found / invalid wav |
| E421 | Runtime path not absolute or `@exe` |
| E430 | sha256 mismatch / missing pin |
| E431 | `http://` without `--allow-insecure` |
| E432 | Offline and not cached |
| E433 | Archive traversal |
| E434 | Download exceeds size cap |

**AI:**

| Code | Meaning |
|---|---|
| E710 | AI presentation without fallback |
| E711 | `ai_desktop` missing copilot |
| E712 | `ai.*` without capability |
| E713 | `speech.*` without capability |
| E714 | `vault.write` without capability |

**Warnings:**

| Code | Meaning |
|---|---|
| W101 | Grid > 64 tiles |
| W110 | Bitmap fonts without fontgen |
| W211 | Shell-only window key ignored |
| W212 | Desktop layer may fall back |
| W301 | Unimported module call |
| W330 | Hot reload on appliance |
| W331 | VM options in aot mode |

### 17.3 Common Issues

**"tab character is not allowed" (E002)**
Convert tabs to spaces. CXScript uses Python-like indentation.

**"shell role is Linux-only" (E210)**
Set `target.role: application` and use services for system integration.

**"plugin not found" (E401)**
Check `paths.runtime.plugin_dirs` and ensure the `.so`/`.dll` is in a search directory.

**"sha256 mismatch" (E430)**
Verify the `sha256` in your import matches the actual file. For development, `--no-verify` skips verification (never in production).

**"offline and not cached" (E432)**
Run once online to populate the cache, or remove `--offline`.

**"VM error: fuel exceeded"**
Increase `--vm-fuel` or optimize the handler. Check for infinite loops.

**"VM error: stack depth"**
Increase `--vm-stack-depth` or reduce recursion.

**"widget size outside min/max" (E012)**
Ensure `size` is within `[min_size, max_size]`.

---

## 18. Complete Examples

### 18.1 Classic Desktop Shell (AOT)

```yaml
apiVersion: cppux/v1
metadata:
  name: classic-desktop
  version: 1.0.0
kind: full_desktop

target:
  platform: linux
  render: wayland
  role: shell
  controls: painted
  gpu: gl
  script_mode: aot

tokens:
  colors:
    accent: "#3b82f6"
    bg: "#0f172a"

shell:
  presentation: classic
  panel: top
  accent: $colors.accent
  background: $colors.bg

windows:
  rules:
    - match: { class: "browser" }
      set: { workspace: 1, tiling: true }
    - match: { class: "terminal" }
      set: { workspace: 2 }

scripts:
  - main.cx

capabilities:
  system.run:
    allow: ["/usr/bin/notify-send", "/usr/bin/systemctl"]
```

`main.cx`:

```python
from lib::ui import ui
from lib::session import session
from lib::apps import apps
from lib::system import system

on boot():
    ui.window(title="Classic Desktop", size=[1920, 1080])
    ui.panel(position="top", height=32)
    ui.label(text="CPPUX", style="brand")
    ui.button(text="Apps", on_click=show_launcher)

    visit sources.apps as app:
        ui.tile(app.name, app.icon)
        on update():
            ui.refresh(app.name)

def show_launcher():
    for app in apps.list():
        ui.tile(app.name, app.icon)

on key(code, mods):
    if code == "Super":
        show_launcher()
    elif code == "Escape":
        ui.toast("Escape")
```

Build and run:

```bash
cppux-build build cppux.yaml -o out-classic
./out-classic/classic-desktop
```

### 18.2 Kiosk with VM User Scripts (Hybrid)

```yaml
apiVersion: cppux/v1
metadata:
  name: info-kiosk
  version: 2.0.0
kind: kiosk

target:
  platform: linux
  render: drm
  role: appliance
  controls: painted
  gpu: gl
  script_mode: hybrid

kiosk:
  primary_app: apps/kiosk.ps
  idle_return_seconds: 30
  block_exit: true
  boot_to_kiosk: true

scripts:
  - { source: main.cx, mode: aot }
  - { source: apps/kiosk.ps, mode: vm, sandbox: strict, fuel: 1000000 }
  - { source: apps/attract.ps, mode: vm, sandbox: strict, fuel: 500000 }

vm:
  heap_mb: 32
  fuel: 1000000
  stack_depth: 128
  sandbox: strict
  hot_reload: false
```

`apps/kiosk.ps`:

```python
from lib::ui import ui
from lib::time import time

state = {"page": 0, "pages": ["welcome", "menu", "help"]}

on boot():
    ui.window(title="Info Kiosk", size=[1080, 1920])
    show_page()

on tick(seconds):
    state.page = (state.page + 1) % len(state.pages)
    show_page()

on key(code, mods):
    if code == "Right":
        state.page = (state.page + 1) % len(state.pages)
        show_page()
    elif code == "Left":
        state.page = (state.page - 1) % len(state.pages)
        show_page()

def show_page():
    page = state.pages[state.page]
    if page == "welcome":
        ui.label(text="Welcome", size=72)
    elif page == "menu":
        ui.label(text="Menu", size=48)
        ui.button(text="Directions", on_click=show_directions)
    else:
        ui.label(text="Help", size=48)
```

Build with hot reload for development:

```bash
cppux-build build cppux.yaml --profile dev -o out-kiosk-dev
```

### 18.3 Desktop Widget

```yaml
apiVersion: cppux/v1
metadata:
  name: clock-widget
  version: 1.0.0
kind: widget

target:
  platform: linux
  render: wayland
  role: application
  script_mode: aot

widget:
  id: clock-widget
  size: [260, 260]
  min_size: [200, 200]
  max_size: [400, 400]
  anchor: top_right
  layer: normal
  source: widgets/clock.ps

scripts:
  - widgets/clock.ps
```

`widgets/clock.ps`:

```python
from lib::ui import ui
from lib::time import time

on boot():
    ui.window(title="Clock", size=[260, 260], frameless=True)

on tick(seconds):
    parts = time.parts()
    ui.label(text=f"{parts.hour:02d}:{parts.minute:02d}", size=48)
    ui.label(text=f"{parts.day_name} {parts.month_name} {parts.day}", size=16)
```

### 18.4 AI Desktop

```yaml
apiVersion: cppux/v1
metadata:
  name: ai-desktop
  version: 1.0.0
kind: ai_desktop

target:
  platform: linux
  render: wayland
  role: shell
  script_mode: hybrid

shell:
  presentation: ai
  fallback: classic

copilot:
  model: "local-llama-3"
  confirm_destructive: true

capabilities:
  ai: {}
  speech: {}
  system.run:
    allow: ["/usr/bin/notify-send"]

scripts:
  - { source: main.cx, mode: aot }
  - { source: apps/copilot.ps, mode: vm, sandbox: strict }

vm:
  sandbox: strict
  fuel: 2000000
  heap_mb: 32
```

`main.cx`:

```python
from lib::ui import ui
from lib::ai import ai
from lib::speech import speech

on boot():
    ui.window(title="AI Desktop", size=[1920, 1080])
    ui.copilot(panel="right", width=380)
    ai.on_text(handle_text)
    speech.wake_word("hey cppux")

def handle_text(text):
    response = await ai.send(text)
    ui.toast(response)

on key(code, mods):
    if code == "space" and "super" in mods:
        ui.copilot_focus()
```

`apps/copilot.ps`:

```python
from lib::ai import ai
from lib::ui import ui

state = {"history": []}

def ask(question):
    answer = await ai.send(question)
    state.history.append({"q": question, "a": answer})
    ui.label(text=answer)

def confirm(action):
    ok = await ai.confirm(action)
    if ok:
        ui.toast("Confirmed")
    else:
        ui.toast("Cancelled")
```

### 18.5 Touch Grid Launcher

```yaml
apiVersion: cppux/v1
metadata:
  name: touch-launcher
  version: 1.0.0
kind: touch_grid

target:
  platform: linux
  render: wayland
  role: shell
  controls: painted
  gpu: gl

grid:
  columns: 4
  rows: 3
  tile_size: [180, 180]
  pages: true

scripts:
  - main.cx
```

`main.cx`:

```python
from lib::ui import ui
from lib::apps import apps

on boot():
    ui.window(title="Launcher", size=[1080, 1920])
    for app in apps.list():
        ui.tile(app.name, app.icon, on_click=lambda: apps.launch(app.id))
```

### 18.6 Dashboard with Multiple Widgets

```yaml
apiVersion: cppux/v1
metadata:
  name: system-dashboard
  version: 1.0.0
kind: dashboard

target:
  platform: linux
  render: qt
  role: application
  controls: hybrid

dashboard:
  refresh_ms: 1000
  widgets:
    - { id: cpu, source: widgets/cpu.ps, span: [2, 1] }
    - { id: net, source: widgets/net.ps, span: [2, 1] }
    - { id: disk, source: widgets/disk.ps, span: [2, 1] }

scripts:
  - main.cx
  - { source: widgets/cpu.ps, mode: vm }
  - { source: widgets/net.ps, mode: vm }
  - { source: widgets/disk.ps, mode: vm }
```

### 18.7 Greeter

```yaml
apiVersion: cppux/v1
metadata:
  name: login-greeter
  version: 1.0.0
kind: greeter

target:
  platform: linux
  render: wayland
  role: shell
  script_mode: aot

greeter:
  users: ["alice", "bob", "guest"]
  allow_guest: true
  background: resources/images/login.bgra
  timeout_seconds: 60

capabilities:
  auth: {}

scripts:
  - main.cx
```

`main.cx`:

```python
from lib::ui import ui
from lib::auth import auth

on boot():
    ui.window(title="Login", size=[1920, 1080])
    ui.label(text="Welcome", size=72)
    ui.textfield(placeholder="Username", on_submit=login)

def login(username):
    ok = await auth.pam(username)
    if ok:
        ui.toast("Welcome, " + username)
```

### 18.8 Signage with Scheduling

```yaml
apiVersion: cppux/v1
metadata:
  name: lobby-signage
  version: 1.0.0
kind: signage

target:
  platform: linux
  render: drm
  role: appliance
  gpu: gl

signage:
  playlist:
    - { source: "resources/images/ad1.bgra", duration: 15 }
    - { source: "resources/images/ad2.bgra", duration: 10 }
  schedule:
    - { days: "mon-fri", start: "08:00", end: "18:00" }
    - { days: "sat-sun", start: "10:00", end: "16:00" }

scripts:
  - main.cx
```

### 18.9 Industrial HMI

```yaml
apiVersion: cppux/v1
metadata:
  name: pump-hmi
  version: 1.0.0
kind: industrial_hmi

target:
  platform: linux
  render: drm
  role: appliance
  controls: painted
  gpu: none

hmi:
  safety_level: sil2
  alarm_priority: critical
  watchdog_ms: 500
  reconnect_ms: 2000

capabilities:
  system.run:
    allow: ["/usr/bin/notify-send"]

scripts:
  - main.cx
```

### 18.10 E-Ink Panel

```yaml
apiVersion: cppux/v1
metadata:
  name: hallway-display
  version: 1.0.0
kind: eink_panel

target:
  platform: linux
  render: eink
  role: appliance
  gpu: none
  font_system: builtin

eink:
  refresh_mode: partial
  partial_interval: 5
  full_interval: 100
  rotate_interval: 60

scripts:
  - main.cx
```

---

## 19. Security Model

### 19.1 Defense Layers

1. **Import sandbox** — a script can only call what it imports
2. **Capability grants** — privileged operations need explicit declaration
3. **VM sandbox** — `strict`/`standard`/`off` control the VM surface
4. **Runtime limits** — heap, fuel, stack depth (VM)
5. **Plugin verification** — ABI check, signature check, sha256 pinning
6. **Path baking** — runtime reads only absolute or `@exe` paths
7. **Archive protection** — no path traversal on extraction

### 19.2 What Each Backend Enforces

| Control | AOT | VM |
|---|---|---|
| Import sandbox | ✓ (compile time) | ✓ (compile time) |
| Capability grants | ✓ (compile time) | ✓ (compile time) |
| Runtime limits | No (native) | ✓ (heap/fuel/stack) |
| Dynamic import | No (static link) | ✓ (gated) |
| Hot reload | No | ✓ (dev only) |
| Runtime source parsing | No | ✓ (gated) |

### 19.3 Production Recommendations

- Use `target.script_mode: aot` for critical shells and appliances
- Set `vm.sandbox: strict` for user scripts
- Never enable `--vm-allow-source` in production unless needed
- Never use `--no-verify` in production
- Pin sha256 for all URL imports
- Use minimal `system.run` allow-lists
- Keep `allow_shell: false` unless absolutely necessary
- Build with `--strict` to treat warnings as errors
- Use `--profile production` with `sandbox: strict`

### 19.4 AI Safety

- CXUI-B never emits executable code
- `--vm-allow-source` is never exposed to the AI plane
- `copilot.confirm_destructive: true` requires confirmation for destructive actions
- `ai` and `speech` capabilities must be explicitly declared
- `vault.write` requires explicit capability

---

## 20. Best Practices

### 20.1 Choose the Right Mode

- **AOT** — production desktops, appliances, widgets, anything performance-critical
- **VM** — user scripts, extensions, hot-reloadable components
- **Hybrid** — AI-extensible apps with a fast core

### 20.2 Structure Your Scripts

- `main.cx` — shell/desktop entry point (AOT in hybrid)
- `apps/*.ps` — applications (VM in hybrid)
- `widgets/*.ps` — widgets (VM or AOT as appropriate)

### 20.3 Use Profiles

```yaml
profiles:
  dev:
    target: { script_mode: vm }
    vm: { hot_reload: true, allow_source: true, trace: true }
  staging:
    target: { script_mode: hybrid }
    vm: { sandbox: standard }
  production:
    target: { script_mode: aot }
    vm: { sandbox: strict }
```

### 20.4 Pin Everything

- Pin `material` tag (`material_tag: "v1.0.0"`)
- Pin sha256 for all URL imports
- Pin plugin versions
- Pin font sources

### 20.5 Validate Before Building

```bash
cppux-build validate cppux.yaml
cppux-build build cppux.yaml --strict
```

### 20.6 Inspect Bytecode

```bash
cppux-build dis out/bytecode/main.cxb | head -50
```

Use the disassembler to verify generated code and debug VM behavior.

### 20.7 Keep Capabilities Minimal

Only declare capabilities you actually use. Review `system.run` allow-lists carefully. Keep `allow_shell: false` unless required.

### 20.8 Use Tokens for Theming

```yaml
tokens:
  colors:
    accent: "#3b82f6"
    bg: "#0f172a"
```

Reference `$colors.accent` throughout. Change once, update everywhere.

### 20.9 Test Both Backends

```bash
# Verify AOT
cppux-build build cppux.yaml --script-mode aot -o out-aot

# Verify VM
cppux-build build cppux.yaml --script-mode vm -o out-vm

# Verify headless
cppux-build run main.cx --vm
cppux-build run main.cx --aot
```

### 20.10 Use `doctor`

```bash
cppux-build doctor
```

Check toolchain, Python version, and available backends before building.

### 20.11 Keep the Output Self-Contained

The output directory rebuilds without Python and without network. Don't rely on external caches at runtime. Use `@exe`-relative paths for resources and plugins.

### 20.12 Use `@exe` Paths

```yaml
paths:
  runtime:
    resource_root: "@exe/resources"
    plugin_dirs: ["@exe/bin/plugins"]
```

Absolute paths work too, but `@exe`-relative paths make the output relocatable.

### 20.13 Review Warnings

- W101 — grid > 64 tiles
- W110 — bitmap fonts without fontgen
- W211 — shell-only window keys ignored
- W212 — desktop layer fallback
- W301 — unimported module call
- W330 — hot reload on appliance
- W331 — VM options in aot mode

Build with `--strict` in CI to treat warnings as errors.

### 20.14 Version Control

Commit:
- `cppux.yaml`
- CXScript sources
- `resources/` (if using local assets)
- `lockfile.json` (if using URL imports)

Do not commit:
- `out/` (generated)
- `cache/` (downloaded)

---

## Appendix A — Quick Reference Card

```
BUILD
  cppux-build build cppux.yaml -o out
  cppux-build build cppux.yaml --script-mode vm -o out-vm
  cppux-build build cppux.yaml --profile production --strict -o out-prod

VALIDATE
  cppux-build validate cppux.yaml

RUN
  cppux-build run main.cx --vm
  cppux-build run main.cx --aot

BYTECODE
  cppux-build bytecode main.cx -o main.cxb
  cppux-build dis main.cxb

DOCTOR
  cppux-build doctor
```

## Appendix B — Mode Decision Tree

```
Is it a production desktop/appliance/widget?
  → aot

Does it need hot reload or user scripts?
  → vm (sandbox: strict)

Does it need a fast core + user-extensible apps?
  → hybrid

Is it being developed/debugged?
  → vm with --vm-hot-reload --vm-allow-source --vm-trace

Is it an AI desktop?
  → hybrid (main AOT, copilot VM with strict sandbox)
```

## Appendix C — Kind Decision Tree

```
Full desktop environment?        → full_desktop
Single-app kiosk?                → kiosk
Touch tile launcher?             → touch_grid
Embedded device?                 → embedded
Digital signage?                 → signage
Industrial control?              → industrial_hmi
Login screen?                    → greeter
Monitoring dashboard?            → dashboard
E-ink display?                   → eink_panel
Standalone widget?               → widget
AI copilot desktop?              → ai_desktop
```

---

*CPPUX 1.0 — cppux-build 1.0.0 — Dual-Backend Edition*
*Generated manual for production use.*
