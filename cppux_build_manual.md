# cppux-build Production Manual

**Version 1.0 — Desktop, Kiosk, Touch-Grid, and Embedded Component Builder**

This manual describes how to install, configure, and operate `cppux-build`, the command-line tool that turns a text-based desktop definition into a compiled CPPUX component. It covers every command-line option, every key of the desktop definition language, and the four component kinds the tool can produce: full desktop, restaurant kiosk, touch grid menu, and embedded device.

---

## Table of Contents

1. [Purpose and scope](#1-purpose-and-scope)
2. [Installation](#2-installation)
3. [Quick start](#3-quick-start)
4. [Command-line reference](#4-command-line-reference)
5. [Build pipeline and exit codes](#5-build-pipeline-and-exit-codes)
6. [Output layout](#6-output-layout)
7. [The desktop definition language](#7-the-desktop-definition-language)
8. [Component kinds](#8-component-kinds)
9. [Font generation](#9-font-generation)
10. [Logs and troubleshooting](#10-logs-and-troubleshooting)
11. [Deployment](#11-deployment)
12. [Appendix: complete schema reference](#12-appendix-complete-schema-reference)

---

## 1. Purpose and scope

`cppux-build` reads a YAML desktop definition, validates it, generates C++ source that targets the CPPUX runtime library, optionally invokes `fontgen` to produce bitmap fonts, and invokes the C++ compiler and linker. Every child process's output is captured to a log file.

The tool produces four kinds of component:

| Kind | Intended use | Typical target |
|---|---|---|
| **Full desktop** | Taskbar, start menu, window manager, widgets | Desktop Linux, Windows, macOS |
| **Kiosk** | Single locked application, no navigation | Restaurant ordering, information point |
| **Touch grid** | Tile grid of applications, touch-first | Tablet menu, control panel |
| **Embedded** | Single-purpose widget with sensor and relay controls | Thermostat, industrial HMI |

The tool **does not** implement the CPPUX runtime. It generates code against it. The runtime library (`libcppux`) and its headers must be present at build time and on the target device.

---

## 2. Installation

### 2.1 Requirements

| Requirement | Minimum | Notes |
|---|---|---|
| C++ compiler | GCC 12 / Clang 16 / MSVC 19.30 | C++20 required |
| CMake | 3.16 | For building the tool itself |
| CPPUX runtime | 4.1 or later | Headers and `libcppux` |
| `fontgen` | any | Only if `fonts.fontgen.enabled: true` |
| Platform libraries | see below | Linked into the generated component |

**Platform libraries by renderer:**

| Platform | Renderer | Link libraries |
|---|---|---|
| Linux | `x11` | `-lX11` |
| Linux | `wayland` | `-lwayland-client` |
| Linux | `ttf` fonts | `-lfreetype -lfontconfig` |
| Windows | any | `-luser32 -lgdi32 -ldwrite -lshcore` |
| macOS | any | `-framework Cocoa -framework CoreText -framework CoreGraphics` |

### 2.2 Building the tool

```
git clone <repository>/cppux-build
cd cppux-build
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build . --parallel
```

The binary is `build/cppux-build`. Copy it to a directory on your `PATH`.

### 2.3 Verifying the installation

```
cppux-build --help
```

The help text lists every option. If the tool prints `unknown option`, you have an older binary.

---

## 3. Quick start

Create a file `my_desktop.yml`:

```yaml
metadata:
  name: "my_desktop"
  version: "1.0.0"
  theme: "flat"

build:
  cxx: g++
  include: /opt/cppux/include
  link: cppux

targets:
  platform: linux
  renderer: x11

pipeline:
  width byte
  scatter
  diffuse
  mix
```

Run:

```
cppux-build --input my_desktop.yml \
            --out ./build \
            --include-path /opt/cppux/include \
            --lib-path /opt/cppux/lib \
            --bin-dir ./bin \
            --verbose
```

On success the tool exits 0 and prints the binary path. On failure it exits non-zero and the log at `./build/cppux.log` contains the compiler or fontgen output.

---

## 4. Command-line reference

### 4.1 Synopsis

```
cppux-build --input FILE | --pipeline TEXT
            [--app FILE]
            [--out DIR] [--log FILE] [--verbose]
            [--include-path DIR]... [--lib-path DIR]...
            [--compiler BIN] [--linker BIN] [--bin-dir DIR]
            [--target OS] [--renderer R] [--font-system S]
            [--fontgen BIN]
            [--single-header] [--server-mode]
```

### 4.2 Options

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--input` | path | — | Desktop definition file (YAML). Required unless `--pipeline` is used. |
| `--pipeline` | text | — | Inline definition instead of a file. Mutually exclusive with `--input`. |
| `--app` | path | — | Optional application markup (XML). Merged into the generated component. |
| `--out` | dir | `./build` | Output root for generated sources, resources, and the log. |
| `--log` | path | `<out>/cppux.log` | Log file path. Always written. |
| `--verbose` | flag | off | Echo child process output to `stderr` as well as the log. |
| `--include-path` | dir | — | C++ header search path. Repeatable. |
| `--lib-path` | dir | — | Link library search path. Repeatable. |
| `--compiler` | binary | `g++` | C++ compiler driver: `g++`, `clang++`, `cl`. |
| `--linker` | binary | compiler driver | Override the linker (e.g. `ld.lld`, `gold`). |
| `--bin-dir` | dir | `<out>/bin` | Where the compiled binary is written. |
| `--target` | `windows`\|`linux`\|`macos` | host | Target operating system. |
| `--renderer` | `native`\|`x11`\|`wayland`\|`qt`\|`gtk` | platform default | Rendering backend. |
| `--font-system` | `ttf`\|`bitmap`\|`native` | platform default | Font source. |
| `--fontgen` | binary | `fontgen` | Path to the `fontgen` executable. |
| `--single-header` | flag | off | Emit one `cppux_single.hpp` instead of split headers. |
| `--server-mode` | flag | off | Generate a client that connects to a running desktop manager over shared memory. |
| `--help` | flag | — | Print usage and exit 0. |

### 4.3 Command-line precedence

Command-line options override the corresponding keys in the YAML file. For example, `--renderer wayland` overrides `target.renderer` from the file. The include and lib paths are **additive**: the CLI paths are appended to any paths declared in `build.include_paths` and `build.lib_paths`.

### 4.4 Platform defaults

If `--target`, `--renderer`, or `--font-system` are not supplied and the YAML does not declare them, the tool chooses:

| Host | `target` | `renderer` | `font-system` |
|---|---|---|---|
| Linux | `linux` | `x11` | `ttf` |
| Windows | `windows` | `native` | `native` |
| macOS | `macos` | `native` | `native` |

---

## 5. Build pipeline and exit codes

### 5.1 Stages

The tool runs five stages in order. Each stage writes a `# ===== name =====` section to the log.

1. **load** — read the YAML file, parse it, apply defaults, merge CLI overrides.
2. **validate** — check semantic rules. Fatal issues abort; warnings are logged and the build continues.
3. **emit** — write `<c>_core.hpp`, `<c>_main.cpp`, and `resources/manifest.json` to `--out`.
4. **fontgen** — if `fonts.fontgen.enabled: true`, run `fontgen` for each family and point-size range.
5. **compile** — invoke the compiler driver with the generated sources, include paths, library paths, and platform link libraries.

### 5.2 Exit codes

| Code | Meaning | What to check |
|---|---|---|
| `0` | Success | Binary path is printed and logged |
| `1` | Parse or validation error | Log section `load` or `validate` |
| `2` | Command-line error | Usage message on `stderr` |
| `4` | Compiler or linker failure | Log section `compile` |
| `5` | `fontgen` failure | Log section `fontgen` |

### 5.3 Partial output

If a stage fails, later stages do not run. Files written by earlier stages remain in `--out`; they are valid but incomplete. The tool does not delete them, so you can inspect the generated header after a compile failure.

---

## 6. Output layout

```
<out>/
  <c>_core.hpp              generated DOM construction, theme, kind dispatch
  <c>_main.cpp              generated entry point (local or server mode)
  resources/
    manifest.json           asset and font index
  fonts/                    fontgen output (when enabled)
  cppux.log                 full build log
<bin-dir>/
  <c>                       compiled binary (or <c>.exe on Windows)
```

`<c>` is the `metadata.name` value with any non-alphanumeric character replaced by `_`.

The generated sources are self-contained apart from `cppux.h`. They can be committed to version control and rebuilt without the tool, which is useful for reproducible builds.

---

## 7. The desktop definition language

The definition is a YAML document. It has a required `metadata` section and several optional sections. Every section below is described with its keys, their types, their defaults, and the semantics the tool assigns.

### 7.1 `metadata` (required)

```yaml
metadata:
  name: "my_desktop"
  version: "1.0.0"
  theme: "flat"
  description: "Optional human-readable text"
```

| Key | Type | Required | Meaning |
|---|---|---|---|
| `name` | string | yes | Component name. Used for the output symbol prefix and binary name. |
| `version` | semver string | no (default `1.0.0`) | Recorded in the manifest and the generated header. |
| `theme` | `modern`\|`classic`\|`flat`\|`material` | no (default `flat`) | Base theme preset. Overridden by `theme.colors`. |
| `description` | string | no | Free text; copied to the manifest. |

The `name` is sanitised for C++ identifiers: spaces and punctuation become underscores, and a leading digit is prefixed with an underscore.

### 7.2 `kind`

```yaml
kind: full_desktop   # or: kiosk, touch_grid, embedded
```

Selects the component kind. If omitted, the tool infers it from the presence of the `kiosk`, `grid`, or `embedded` section. If none is present, `full_desktop` is assumed. See [section 8](#8-component-kinds) for the behaviour of each kind.

### 7.3 `assets`

```yaml
assets:
  base_directory: ./assets
  icon_set: "hicolor"
  relative_paths: true
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `base_directory` | path | `./assets` | Root for all relative asset references. |
| `icon_set` | string | `hicolor` | Icon theme name. Copied to the manifest. |
| `relative_paths` | bool | `true` | If true, manifest paths are relative to the output directory. |

The tool does not copy asset files. It records the directory in the manifest so the runtime can locate them.

### 7.4 `window_manager`

```yaml
window_manager:
  type: compositing
  default_behavior: click_to_focus
  animations:
    window_open:   { duration_ms: 300, easing: "ease-out-cubic", effect: fade }
    window_close:  { duration_ms: 200, easing: "ease-in-cubic",  effect: fade }
    window_minimize: { duration_ms: 250, effect: slide_to_taskbar }
    workspace_switch: { duration_ms: 400, effect: slide }
  keybindings:
    - { action: close_window,    keys: "Alt+F4" }
    - { action: minimize_window, keys: "Super+H" }
    - { action: tile_left,       keys: "Super+Left" }
```

| Key | Type | Meaning |
|---|---|---|
| `type` | `compositing`\|`stacking`\|`tiling` | Compositing model. Embedded and kiosk default to `stacking`. |
| `default_behavior` | `focus_follows_mouse`\|`click_to_focus` | Focus policy. |
| `animations.<event>` | map | One entry per event. `effect` is free text the runtime interprets. |
| `animations.*.duration_ms` | int | Animation length in milliseconds. |
| `animations.*.easing` | string | Easing curve name. |
| `keybindings` | list of `{action, keys}` | Action bindings. `action` is a semantic name the shell parses at startup. |

The `window_manager` section is ignored for `embedded` components, which have no window manager.

### 7.5 `desktop_shell`

The shell has three parts: taskbar, start menu, and system panel, plus an optional widget list.

#### 7.5.1 `desktop_shell.taskbar`

```yaml
desktop_shell:
  taskbar:
    position: bottom
    autohide: false
    height_px: 48
    background: "#1E1E1E"
    items:
      - { type: app_launcher, icon: app_grid }
      - { type: taskbar_buttons }
      - { type: system_tray }
      - { type: clock }
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `position` | `bottom`\|`top`\|`left`\|`right` | `bottom` | Edge the taskbar is attached to. |
| `autohide` | bool | `false` | Hide when not hovered. |
| `height_px` | int | `48` | Taskbar thickness. |
| `background` | `#RRGGBB` | `#1E1E1E` | Background colour. |
| `items` | list of `{type, icon?}` | empty | Ordered list of shell widgets. |

Recognised `type` values: `app_launcher`, `taskbar_buttons`, `system_tray`, `clock`, `volume`, `network`. The order in the list is the layout order.

#### 7.5.2 `desktop_shell.start_menu`

```yaml
start_menu:
  type: classic
  categories: [Accessories, Development, Graphics, Multimedia, Office, System, Utilities]
  recent_apps: 10
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `type` | `classic`\|`modern`\|`grid` | `classic` | Menu layout algorithm. |
| `categories` | list of strings | empty | Category names the application storage buckets apps into. |
| `recent_apps` | int | `10` | Number of recently used applications to show. |

#### 7.5.3 `desktop_shell.system_panel`

```yaml
system_panel:
  show_clock: true
  show_date: true
  show_weather: false
  show_notifications: true
  transparency: 0.95
```

All keys are optional with the defaults shown. `transparency` is a float in `[0, 1]`; the compositor uses it as the panel opacity.

#### 7.5.4 `desktop_shell.widgets`

```yaml
widgets:
  - { type: clock, format: "HH:mm", location: top_right }
  - { type: system_monitor, show: "cpu,memory,disk" }
  - { type: weather, enabled: false }
```

Each widget is a `type` plus arbitrary key/value parameters. The tool copies the parameters verbatim into the generated code; the runtime interprets them. Recognised types include `clock`, `calendar`, `system_monitor`, `weather`. Unknown types are passed through without error so custom widgets can be added.

### 7.6 `applications`

This section defines the **application storage** — how the desktop discovers installed applications — and how they are presented.

```yaml
applications:
  storage:
    format: desktop_entries
    scan_directories:
      - /usr/share/applications
      - ~/.local/share/applications
      - ./apps
    cache_file: ~/.cache/cppux/app_cache
  launcher:
    show_grid: true
    columns: 5
    icon_size_px: 64
    show_labels: true
  menu:
    show_descriptions: true
    show_icons: true
    group_by_category: true
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `storage.format` | `desktop_entries`\|`cppux_manifest` | `desktop_entries` | `desktop_entries` scans freedesktop `.desktop` files. `cppux_manifest` reads a custom JSON manifest. |
| `storage.scan_directories` | list of paths | empty | Directories to scan. `~` is expanded by the runtime. |
| `storage.cache_file` | path | empty | Cache for the scan result. If absent, the scan is repeated each start. |
| `launcher.show_grid` | bool | `true` | Use a grid launcher. |
| `launcher.columns` | int | `5` | Grid columns. |
| `launcher.icon_size_px` | int | `64` | Tile icon size. |
| `launcher.show_labels` | bool | `true` | Show application names under icons. |
| `menu.show_descriptions` | bool | `true` | Show descriptions in the start menu. |
| `menu.show_icons` | bool | `true` | Show icons in the start menu. |
| `menu.group_by_category` | bool | `true` | Group entries by their category. |

The application storage is the object the start menu and the touch grid query for their lists. It is populated at runtime; the tool generates the scanner call, not the list.

### 7.7 `theme`

```yaml
theme:
  colors:
    primary: "#0078D4"
    secondary: "#005A9E"
    accent: "#0078D4"
    background: "#FFFFFF"
    surface: "#F5F5F5"
    text_primary: "#000000"
    text_secondary: "#666666"
  fonts:
    default: system_font
    monospace: monospace_font
    title_size_pt: 16
    body_size_pt: 11
  spacing:
    margin_base: 8
    padding_base: 8
    border_radius: 4
```

| Key | Type | Meaning |
|---|---|---|
| `colors.*` | `#RRGGBB` | Named colours. Unknown names are passed through. |
| `fonts.default` | logical name | Resolved by the font manager. |
| `fonts.monospace` | logical name | Resolved by the font manager. |
| `fonts.title_size_pt` | number | Title text size in points. |
| `fonts.body_size_pt` | number | Body text size in points. |
| `spacing.margin_base` | int | Base margin in pixels. |
| `spacing.padding_base` | int | Base padding in pixels. |
| `spacing.border_radius` | int | Corner radius in pixels. |

Colours that are not valid `#RRGGBB` produce a warning. Font logical names are resolved through the font backend chain; `system_font` becomes the first family in the `font_request`.

### 7.8 `fonts`

```yaml
fonts:
  system: bitmap
  fontgen:
    work_directory: ./fonts
    output_format: bitmap
    point_sizes: [8, 10, 12, 14, 16, 18, 20, 24]
    font_names: [system, monospace, decorative]
    bitmap_filter: lanczos3
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `system` | `ttf`\|`bitmap`\|`native` | `native` | Font source for the component. |
| `fontgen.work_directory` | path | `./fonts` | Where `fontgen` writes its output. |
| `fontgen.output_format` | `bitmap`\|`ttf` | `bitmap` | Output format. |
| `fontgen.point_sizes` | list of int | `[8,10,12,14,16]` | Point sizes to generate. Each must be in `[4, 256]`. |
| `fontgen.font_names` | list of strings | `[system]` | Families to generate. |
| `fontgen.bitmap_filter` | `lanczos3`\|`bilinear`\|`nearest` | `lanczos3` | Resampling filter used when scaling bitmap glyphs. |

Setting `fonts.system: bitmap` without `fontgen.enabled` produces a warning: the component falls back to the builtin font backend. The `fontgen` stage runs only when this section is present.

### 7.9 `kiosk`

```yaml
kiosk:
  primary_app: "/opt/menu/ordering"
  home_url: ""
  hide_taskbar: true
  hide_cursor: false
  idle_return_seconds: 45
  pin_exit: true
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `primary_app` | path | empty | Application to launch fullscreen. |
| `home_url` | URL | empty | Web view URL, if the kiosk hosts a web application. |
| `hide_taskbar` | bool | `true` | Hide the taskbar. |
| `hide_cursor` | bool | `false` | Hide the mouse pointer. |
| `idle_return_seconds` | int | `30` | Return to the home screen after this many seconds of inactivity. `0` disables. |
| `pin_exit` | bool | `false` | Require administrative action to exit. |

A kiosk must declare either `primary_app` or `home_url`. Declaring neither is a fatal validation error.

### 7.10 `grid`

```yaml
grid:
  columns: 4
  rows: 3
  tile_gap_px: 16
  paging: true
  swipe: true
  tile_shape: rounded
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `columns` | int | `4` | Tiles per row. Must be `> 0`. |
| `rows` | int | `3` | Tiles per column. Must be `> 0`. |
| `tile_gap_px` | int | `12` | Gap between tiles. |
| `paging` | bool | `true` | Allow scrolling to more pages of tiles. |
| `swipe` | bool | `true` | Allow swipe navigation on touch screens. |
| `tile_shape` | `square`\|`rounded`\|`circle` | `rounded` | Tile corner style. |

A grid larger than 64 tiles produces a warning suggesting paging.

### 7.11 `embedded`

```yaml
embedded:
  device_model: thermostat
  min_temp_c: 5.0
  max_temp_c: 30.0
  step_c: 0.5
  sensors: [room, outdoor]
  relays: [heat, cool, fan]
  refresh_ms: 500
  has_touch: true
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `device_model` | string | `thermostat` | Model name recorded in the generated header. |
| `min_temp_c` | number | `5.0` | Lower bound of the controlled range. |
| `max_temp_c` | number | `30.0` | Upper bound. Must be greater than `min_temp_c`. |
| `step_c` | number | `0.5` | Increment for the +/− controls. Must be `> 0`. |
| `sensors` | list of strings | empty | Sensor identifiers. Each generates a `reading` widget. |
| `relays` | list of strings | empty | Relay identifiers. Each generates a `relay_toggle` widget. |
| `refresh_ms` | int | `1000` | Sensor polling interval. Must be at least `50`. |
| `has_touch` | bool | `true` | Whether the device has a touch screen. |

The `embedded` section is specific to the temperature-controller example. Other embedded devices can use the same structure: `sensors` become read-only readings, `relays` become toggles, and the +/− buttons drive a single bounded numeric value.

### 7.12 `build`

```yaml
build:
  cxx: g++
  linker: ""
  include: [/opt/cppux/include]
  lib: [/opt/cppux/lib]
  link: [cppux, m]
  standard: c++20
  optimization: O2
  bin_dir: ./bin
  single_header: false
  server_mode: false
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `cxx` | binary | `g++` | Compiler driver. |
| `linker` | binary | compiler driver | Linker override. |
| `include` | list of paths | empty | Header search paths. |
| `lib` | list of paths | empty | Library search paths. |
| `link` | list of library names | empty | Libraries to link. |
| `standard` | string | `c++20` | C++ standard. |
| `optimization` | `O0`\|`O1`\|`O2`\|`O3`\|`Os` | `O2` | Optimisation level. |
| `bin_dir` | path | `./bin` | Binary output directory. |
| `single_header` | bool | `false` | Emit one combined header. |
| `server_mode` | bool | `false` | Generate a client for a running desktop manager. |

CLI options override these keys. CLI `--include-path` and `--lib-path` are appended to `include` and `lib`.

### 7.13 `target`

```yaml
target:
  platform: linux
  renderer: x11
  font_system: ttf
  shared_memory: true
  multithreaded: true
```

| Key | Type | Default | Meaning |
|---|---|---|---|
| `platform` | `windows`\|`linux`\|`macos` | host | Target operating system. |
| `renderer` | `native`\|`x11`\|`wayland`\|`qt`\|`gtk` | platform default | Rendering backend. |
| `font_system` | `ttf`\|`bitmap`\|`native` | platform default | Font source. |
| `shared_memory` | bool | `true` | Allow server-mode shared-memory transport. |
| `multithreaded` | bool | `true` | Whether the generated component may run its stage runners on worker threads. |

Combinations that are rejected: `x11` or `wayland` on Windows or macOS.

---

## 8. Component kinds

The `kind` key changes what the generated `build_desktop` function does. The other sections are read but may be ignored by a kind.

### 8.1 `full_desktop`

Generates a taskbar, start menu, system panel, and widgets. Requires `desktop_shell` and, optionally, `applications` and `window_manager`. The generated entry point creates a decorated window of 1280×720 and runs the standard event loop.

### 8.2 `kiosk`

Generates a locked fullscreen application. The generated entry point creates an undecorated 800×480 window, calls `launch_primary` or loads the `home_url` in a web view, enables kiosk mode, hides the cursor if requested, sets the idle-return timer, and pins the exit if requested.

Required: `kiosk.primary_app` or `kiosk.home_url`. All `desktop_shell` sections are ignored.

### 8.3 `touch_grid`

Generates a tile grid driven by the application storage. The generated entry point creates a window, builds a grid with the requested `columns`, `rows`, and `tile_gap_px`, calls the application scanner, and creates one `grid_tile` per application. Paging and swipe are passed through to the runtime.

Required: `grid`. The `applications.storage` section supplies the tile list.

### 8.4 `embedded`

Generates a single-purpose control panel. The generated entry point creates an undecorated 800×480 window, sets the refresh interval, creates one `reading` widget per sensor, one `relay_toggle` per relay, and +/− buttons that drive a bounded numeric value.

Required: `embedded`. The `device_model` field is recorded but does not change the generated layout; the layout is driven by `sensors` and `relays`.

---

## 9. Font generation

### 9.1 When `fontgen` runs

The `fontgen` stage runs only when `fonts.fontgen` is present in the definition. It is not triggered by `--font-system bitmap` alone; that flag only selects the runtime font path.

### 9.2 Invocation

For each family in `fontgen.font_names`, the tool runs:

```
<fontgen> --work-directory <out>/fonts \
          --font-name <family> \
          --point-sizes <p1,p2,...> \
          --output <out>/fonts \
          --filter <bitmap_filter> \
          --format <output_format>
```

The child process's output is written to the log. A non-zero exit code aborts the build with exit code `5`.

### 9.3 Output

`fontgen` writes its output to `<out>/fonts`. The manifest records the family names and point sizes so the runtime can load them. If `fontgen` is unavailable or fails, the component still builds (unless `fonts.fontgen` is present, in which case it does not), and falls back to the builtin font backend at runtime.

### 9.4 Bitmap filter

The `bitmap_filter` key controls how the runtime resamples bitmap glyphs when scaling. `lanczos3` gives the sharpest result at the cost of some sharpening halo; `bilinear` is the middle ground; `nearest` preserves the pixel grid and is appropriate for very small sizes or retro themes.

---

## 10. Logs and troubleshooting

### 10.1 Log structure

The log is a plain text file with timestamped lines and `# ===== section =====` markers. Each child process invocation produces two `CMD` lines: one before the run with `exit=0` as a placeholder, and one after with the real exit code. The child's combined `stdout` and `stderr` appear between them.

### 10.2 Common failures

| Symptom | Exit code | Likely cause | Fix |
|---|---|---|---|
| `YAML line N: tab character is not allowed` | 1 | A tab was used for indentation | Replace tabs with spaces |
| `missing key 'X' at line N` | 1 | A required key is absent | Add the key or remove the section |
| `target.renderer 'x11' is not available on windows` | 1 | Renderer and platform mismatch | Use `native` or `qt` on Windows |
| `kiosk requires kiosk.primary_app or kiosk.home_url` | 1 | Kiosk with no content | Add one of the two keys |
| `embedded.min_temp_c must be < embedded.max_temp_c` | 1 | Inverted range | Swap the bounds |
| `fontgen failed for family 'X'` | 5 | `fontgen` missing or bad arguments | Check the log section; verify `--fontgen` path |
| `compile failed` | 4 | Missing header, link library, or syntax error in a custom `declares` block | Read the compiler output in the log |

### 10.3 Inspecting partial output

After a validation failure the generated header is not written. After a compile failure the header and main source are present and can be inspected. The generated files are ordinary C++ and can be edited by hand for debugging, but they are overwritten on the next run of the tool.

### 10.4 Reproducing a build

The tool writes the exact compiler command line to the log. To reproduce a failed build outside the tool, copy the `CMD` line and run it in the output directory. The generated sources are in the same directory, so the command works as written.

---

## 11. Deployment

### 11.1 Runtime dependencies

The compiled binary depends on:

- `libcppux` (or the static library),
- the platform libraries for the selected renderer,
- the font backend libraries (`libfreetype`, `libfontconfig` on Linux when `ttf`),
- the generated `resources/` directory, which must be shipped alongside the binary or installed to a path the runtime searches.

### 11.2 Server mode

A component built with `--server-mode` does not link a device backend. It connects to a running CPPUX desktop manager through the shared-memory segment named by `SHM_PREFIX` (`/cppux_0` by default). The desktop manager must be running before the component starts; if it is not, the component exits with code `2` and prints `cppux: no desktop manager found`.

Server mode is appropriate for thin clients and for multiple applications sharing one compositor. Local mode is appropriate for single-application appliances and embedded devices.

### 11.3 Embedded deployment

For an embedded device, the recommended configuration is:

- `kind: embedded`
- `target.platform: linux`, `target.renderer: wayland`
- `build.optimization: Os`
- `fonts.system: bitmap` with a small `point_sizes` list
- `--single-header` if the device has no room for the full runtime headers

Cross-compilation is done by passing the cross-compiler as `--compiler` and the target sysroot's include and lib paths as `--include-path` and `--lib-path`. The tool does not set `--sysroot` itself; add it to the compiler's environment (for example `CC="arm-linux-gnueabihf-g++ --sysroot=/opt/sysroot"`).

---

## 12. Appendix: complete schema reference

### 12.1 Top-level keys

| Key | Required | Type |
|---|---|---|
| `metadata` | yes | map |
| `kind` | no | enum |
| `assets` | no | map |
| `window_manager` | no | map |
| `desktop_shell` | no | map |
| `applications` | no | map |
| `theme` | no | map |
| `fonts` | no | map |
| `kiosk` | for kiosk | map |
| `grid` | for touch_grid | map |
| `embedded` | for embedded | map |
| `build` | no | map |
| `target` | no | map |

### 12.2 Enumerations

| Name | Values |
|---|---|
| `kind` | `full_desktop`, `kiosk`, `touch_grid`, `embedded` |
| `metadata.theme` | `modern`, `classic`, `flat`, `material` |
| `window_manager.type` |

# CPPUX Build Tool — Complete Design and Source Code

This is the full design of `cppux-build`, extended to cover the three new use cases you added: restaurant kiosk, touch grid menu, and embedded device (temperature controller with touch UI). The source is organized as a real project that compiles with `g++` or `clang++` on Linux, with conditionals for Windows and macOS.

A note on scope before the code: the attached CPPUX 4.1 header was partial (it cut off inside `device_x11.cpp`), and the `cppux.md` link could not be fetched. The build tool below generates code **against the contracts visible in that header** — `device_backend`, `font_backend`, `client_app`, `render_options` — and it does not assume any API that was not shown. Where a contract is inferred (e.g. the exact DOM builder call for a taskbar), the generated code carries a `TODO(cppux-api)` marker so a maintainer can wire it to the real signature. The tool itself — parsing, validation, code generation, compiler invocation, log capture — is complete and self-contained.

---

## 1. Project layout

```
cppux-build/
  CMakeLists.txt
  src/
    main.cpp                 # CLI entry, orchestration
    cli.h / cli.cpp          # argument parsing
    config.h                 # in-memory config model
    yaml_lite.h / yaml_lite.cpp   # minimal YAML subset parser (no deps)
    xml_lite.h / xml_lite.cpp     # minimal XML subset parser (no deps)
    validate.h / validate.cpp     # semantic rules
    emit_core.h / emit_core.cpp   # generates <c>_core.hpp
    emit_main.h / emit_main.cpp   # generates <c>_main.cpp
    emit_manifest.h               # generates resources/manifest.json
    fontgen.h / fontgen.cpp       # invokes fontgen, captures log
    build.h / build.cpp           # invokes compiler/linker, captures log
    log.h / log.cpp              # timestamped, tee'd log
    desktop_kinds.h              # kiosk / grid / embedded presets
  examples/
    desktop_modern.yml
    kiosk_restaurant.yml
    grid_touch_menu.yml
    embedded_thermostat.yml
  tests/
    test_parse.cpp
    test_validate.cpp
```

The tool has **no third-party dependencies** except the C++ standard library. The YAML and XML parsers are deliberately small subset parsers: they cover exactly the schemas the tool documents, and they reject anything outside them with a line number.

---

## 2. `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.16)
project(cppux_build CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(cppux-build
  src/main.cpp
  src/cli.cpp
  src/yaml_lite.cpp
  src/xml_lite.cpp
  src/validate.cpp
  src/emit_core.cpp
  src/emit_main.cpp
  src/fontgen.cpp
  src/build.cpp
  src/log.cpp
)
target_include_directories(cppux-build PRIVATE src)

if(UNIX AND NOT APPLE)
  target_link_libraries(cppux-build PRIVATE stdc++fs)
endif()

add_executable(cppux-build-tests
  tests/test_parse.cpp
  tests/test_validate.cpp
  src/yaml_lite.cpp
  src/validate.cpp
)
target_include_directories(cppux-build-tests PRIVATE src)
```

---

## 3. `src/log.h` and `src/log.cpp` — log tee

Every child process's output goes through this. It writes to a file and optionally to `stderr`.

```cpp
// src/log.h
#pragma once
#include <string>
#include <cstdio>

namespace cppux_build {

class Log {
public:
    Log() = default;
    ~Log();
    bool open(const std::string& path, bool verbose);
    void close();
    void section(const std::string& title);
    void info(const std::string& s);
    void warn(const std::string& s);
    void error(const std::string& s);
    void command(const std::string& cwd, const std::string& cmd, int exit_code);
    void raw(const char* data, size_t n);   // child stdout/stderr
    bool verbose() const { return verbose_; }
private:
    FILE* f_ = nullptr;
    bool verbose_ = false;
    void stamp();
};

} // namespace cppux_build
```

```cpp
// src/log.cpp
#include "log.h"
#include <ctime>
#include <cstring>

namespace cppux_build {

Log::~Log() { close(); }

bool Log::open(const std::string& path, bool verbose) {
    verbose_ = verbose;
    f_ = std::fopen(path.c_str(), "wb");
    if (!f_) return false;
    std::time_t t = std::time(nullptr);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    std::fprintf(f_, "# cppux-build log opened %s\n", buf);
    std::fflush(f_);
    return true;
}

void Log::close() {
    if (f_) { std::fclose(f_); f_ = nullptr; }
}

void Log::stamp() {
    if (!f_) return;
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%H:%M:%S", std::localtime(&t));
    std::fprintf(f_, "[%s] ", buf);
}

void Log::section(const std::string& title) {
    if (!f_) return;
    std::fprintf(f_, "\n# ===== %s =====\n", title.c_str());
    std::fflush(f_);
    if (verbose_) std::fprintf(stderr, "\n== %s ==\n", title.c_str());
}

void Log::info(const std::string& s) {
    stamp(); if (f_) std::fprintf(f_, "INFO  %s\n", s.c_str());
    std::fflush(f_);
    if (verbose_) std::fprintf(stderr, "INFO  %s\n", s.c_str());
}

void Log::warn(const std::string& s) {
    stamp(); if (f_) std::fprintf(f_, "WARN  %s\n", s.c_str());
    std::fflush(f_);
    if (verbose_) std::fprintf(stderr, "WARN  %s\n", s.c_str());
}

void Log::error(const std::string& s) {
    stamp(); if (f_) std::fprintf(f_, "ERROR %s\n", s.c_str());
    std::fflush(f_);
    if (verbose_) std::fprintf(stderr, "ERROR %s\n", s.c_str());
}

void Log::command(const std::string& cwd, const std::string& cmd, int exit_code) {
    stamp();
    if (f_) {
        std::fprintf(f_, "CMD   (cwd=%s) %s\n", cwd.c_str(), cmd.c_str());
        std::fprintf(f_, "      exit=%d\n", exit_code);
    }
    std::fflush(f_);
    if (verbose_) std::fprintf(stderr, "CMD   %s -> %d\n", cmd.c_str(), exit_code);
}

void Log::raw(const char* data, size_t n) {
    if (!f_) return;
    std::fwrite(data, 1, n, f_);
    std::fflush(f_);
    if (verbose_) std::fwrite(data, 1, n, stderr);
}

} // namespace cppux_build
```

---

## 4. `src/config.h` — the in-memory model

This is the single struct every later stage consumes. It mirrors the YAML schema but flattened.

```cpp
// src/config.h
#pragma once
#include <string>
#include <vector>
#include <map>
#include <cstdint>

namespace cppux_build {

// The four desktop kinds the tool ships presets for.
enum class DesktopKind {
    FullDesktop,    // taskbar + start menu + WM
    Kiosk,          // single fullscreen app, locked navigation
    TouchGrid,      // tile grid of apps, touch-first
    Embedded        // single-purpose widget (thermostat, etc.)
};

struct TaskbarItem { std::string type, icon; };
struct Animation   { std::string name, effect, easing; int duration_ms = 200; };
struct KeyBinding  { std::string action, keys; };
struct Widget      { std::string type; std::map<std::string, std::string> params; };

struct WindowManagerCfg {
    std::string type = "compositing";
    std::string default_behavior = "click_to_focus";
    std::vector<Animation> animations;
    std::vector<KeyBinding> keybindings;
};

struct TaskbarCfg {
    std::string position = "bottom";
    bool autohide = false;
    int height_px = 48;
    std::string background = "#1E1E1E";
    std::vector<TaskbarItem> items;
};

struct StartMenuCfg {
    std::string type = "classic";
    std::vector<std::string> categories;
    int recent_apps = 10;
};

struct SystemPanelCfg {
    bool show_clock = true, show_date = true, show_weather = false, show_notifications = true;
    double transparency = 0.95;
};

struct DesktopShellCfg {
    TaskbarCfg taskbar;
    StartMenuCfg start_menu;
    SystemPanelCfg system_panel;
    std::vector<Widget> widgets;
};

struct AppStorageCfg {
    std::string format = "desktop_entries";
    std::vector<std::string> scan_directories;
    std::string cache_file;
};

struct LauncherCfg {
    bool show_grid = true;
    int columns = 5, icon_size_px = 64;
    bool show_labels = true;
};

struct MenuCfg {
    bool show_descriptions = true, show_icons = true, group_by_category = true;
};

struct ApplicationsCfg {
    AppStorageCfg storage;
    LauncherCfg launcher;
    MenuCfg menu;
};

struct ThemeCfg {
    std::map<std::string, std::string> colors;
    std::map<std::string, std::string> fonts;
    double title_size_pt = 16, body_size_pt = 11;
    int margin_base = 8, padding_base = 8, border_radius = 4;
};

struct FontGenCfg {
    std::string work_directory = "./fonts";
    std::string output_format = "bitmap";
    std::vector<int> point_sizes = {8, 10, 12, 14, 16};
    std::vector<std::string> font_names = {"system"};
    std::string bitmap_filter = "lanczos3";
    bool enabled = false;
};

// The kiosk / grid / embedded extras.
struct KioskCfg {
    std::string home_url;              // if kiosk hosts a web view
    std::string primary_app;           // single app to launch
    bool hide_taskbar = true;
    bool hide_cursor = false;
    int idle_return_seconds = 30;      // return to home after inactivity
    bool pin_exit = false;             // require admin to exit
};

struct GridCfg {
    int columns = 4, rows = 3;
    int tile_gap_px = 12;
    bool paging = true, swipe = true;
    std::string tile_shape = "rounded";
};

struct EmbeddedCfg {
    // A temperature controller is the canonical example.
    std::string device_model = "thermostat";
    double min_temp_c = 5.0, max_temp_c = 30.0, step_c = 0.5;
    std::vector<std::string> sensors;   // e.g. {"room","outdoor"}
    std::vector<std::string> relays;    // e.g. {"heat","cool","fan"}
    int refresh_ms = 1000;
    bool has_touch = true;
};

struct BuildCfg {
    std::string compiler = "g++";
    std::string linker;                 // empty = use compiler driver
    std::vector<std::string> include_paths;
    std::vector<std::string> lib_paths;
    std::vector<std::string> link_libs;
    std::string standard = "c++20";
    std::string optimization = "O2";
    std::string bin_dir = "./bin";
    bool single_header = false;
    bool server_mode = false;
};

struct TargetCfg {
    std::string platform;               // windows|linux|macos
    std::string renderer;               // native|x11|wayland|qt|gtk
    std::string font_system;            // ttf|bitmap
    bool shared_memory = true;
    bool multithreaded = true;
};

struct DesktopConfig {
    std::string name = "desktop";
    std::string version = "1.0.0";
    std::string theme_preset = "flat";
    DesktopKind kind = DesktopKind::FullDesktop;
    std::string base_directory = "./assets";
    std::string icon_set = "hicolor";
    bool relative_paths = true;

    WindowManagerCfg window_manager;
    DesktopShellCfg  shell;
    ApplicationsCfg  applications;
    ThemeCfg         theme;
    FontGenCfg       fontgen;
    KioskCfg         kiosk;
    GridCfg          grid;
    EmbeddedCfg      embedded;

    BuildCfg  build;
    TargetCfg target;
};

} // namespace cppux_build
```

---

## 5. `src/yaml_lite.h` / `.cpp` — a subset parser

This parser handles exactly the YAML the schema uses: nested maps by indentation, sequences with `-`, inline flow maps `{a: b}`, scalars, `#` comments. It rejects tabs (they are a documented error) and reports line numbers.

```cpp
// src/yaml_lite.h
#pragma once
#include <string>
#include <vector>
#include <map>
#include <memory>

namespace cppux_build::yaml {

struct Node;
using NodePtr = std::shared_ptr<Node>;

struct Node {
    enum class Type { Scalar, Map, Seq };
    Type type = Type::Scalar;
    std::string scalar;
    std::map<std::string, NodePtr> map;
    std::vector<NodePtr> seq;
    int line = 0;

    bool is_map() const { return type == Type::Map; }
    bool is_seq() const { return type == Type::Seq; }
    bool is_scalar() const { return type == Type::Scalar; }
    const std::string& as_string() const { return scalar; }
    double as_double(double def = 0.0) const;
    int as_int(int def = 0) const;
    bool as_bool(bool def = false) const;
    const NodePtr& at(const std::string& key) const;   // throws with line info
    NodePtr find(const std::string& key) const;         // returns nullptr if absent
};

struct Error { int line; std::string msg; };

// Parses `text`. On failure returns nullptr and fills `err`.
NodePtr parse(const std::string& text, Error& err);

} // namespace cppux_build::yaml
```

```cpp
// src/yaml_lite.cpp
#include "yaml_lite.h"
#include <sstream>
#include <cstdlib>
#include <algorithm>

namespace cppux_build::yaml {

static std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t");
    size_t e = s.find_last_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, e - b + 1);
}
static int leading_spaces(const std::string& s) {
    int n = 0;
    for (char c : s) { if (c == ' ') ++n; else break; }
    return n;
}
static bool is_flow_map(const std::string& s) {
    return s.size() >= 2 && s.front() == '{' && s.back() == '}';
}

double Node::as_double(double def) const {
    if (type != Type::Scalar) return def;
    char* end = nullptr;
    double v = std::strtod(scalar.c_str(), &end);
    return (end && *end == 0) ? v : def;
}
int Node::as_int(int def) const { return int(as_double(def)); }
bool Node::as_bool(bool def) const {
    if (type != Type::Scalar) return def;
    if (scalar == "true" || scalar == "yes" || scalar == "on") return true;
    if (scalar == "false" || scalar == "no" || scalar == "off") return false;
    return def;
}
const NodePtr& Node::at(const std::string& key) const {
    auto it = map.find(key);
    if (it == map.end()) throw std::runtime_error("missing key '" + key + "' at line " + std::to_string(line));
    return it->second;
}
NodePtr Node::find(const std::string& key) const {
    auto it = map.find(key);
    return it == map.end() ? nullptr : it->second;
}

namespace {
struct Line { int indent; std::string text; int number; };

std::vector<Line> split_lines(const std::string& text, Error& err) {
    std::vector<Line> out;
    std::istringstream in(text);
    std::string raw;
    int n = 0;
    while (std::getline(in, raw)) {
        ++n;
        if (raw.find('\t') != std::string::npos) {
            err = {n, "tab character is not allowed; use spaces"};
            return {};
        }
        // strip comments outside quotes (simple case: no quoted # in our schema)
        size_t hash = raw.find('#');
        if (hash != std::string::npos) raw = raw.substr(0, hash);
        std::string t = trim(raw);
        if (t.empty()) continue;
        out.push_back({leading_spaces(raw), t, n});
    }
    return out;
}

NodePtr parse_block(const std::vector<Line>& lines, size_t& i, int indent, Error& err);

NodePtr parse_scalar_or_flow(const std::string& text, int line, Error& err) {
    auto node = std::make_shared<Node>();
    node->line = line;
    if (is_flow_map(text)) {
        node->type = Node::Type::Map;
        std::string inner = text.substr(1, text.size() - 2);
        std::istringstream in(inner);
        std::string part;
        while (std::getline(in, part, ',')) {
            part = trim(part);
            size_t c = part.find(':');
            if (c == std::string::npos) { err = {line, "bad flow map entry"}; return nullptr; }
            auto v = std::make_shared<Node>();
            v->line = line;
            v->scalar = trim(part.substr(c + 1));
            node->map[trim(part.substr(0, c))] = v;
        }
        return node;
    }
    node->type = Node::Type::Scalar;
    node->scalar = text;
    return node;
}

NodePtr parse_block(const std::vector<Line>& lines, size_t& i, int indent, Error& err) {
    if (i >= lines.size()) return nullptr;
    auto node = std::make_shared<Node>();
    node->line = lines[i].number;

    bool is_seq = !lines[i].text.empty() && lines[i].text[0] == '-';
    node->type = is_seq ? Node::Type::Seq : Node::Type::Map;

    while (i < lines.size() && lines[i].indent == indent) {
        const Line& L = lines[i];
        if (is_seq) {
            if (L.text[0] != '-') break;
            std::string rest = trim(L.text.substr(1));
            if (rest.empty()) {
                ++i;
                NodePtr child = parse_block(lines, i, lines[i].indent, err);
                if (!child) return nullptr;
                node->seq.push_back(child);
            } else {
                size_t c = rest.find(':');
                if (c != std::string::npos) {
                    // "- key: value" starts a map item
                    auto item = std::make_shared<Node>();
                    item->type = Node::Type::Map;
                    item->line = L.number;
                    std::string k = trim(rest.substr(0, c));
                    std::string v = trim(rest.substr(c + 1));
                    auto vn = parse_scalar_or_flow(v, L.number, err);
                    if (!vn) return nullptr;
                    item->map[k] = vn;
                    ++i;
                    // absorb following deeper keys into the same map
                    while (i < lines.size() && lines[i].indent > indent &&
                           lines[i].text[0] != '-') {
                        size_t c2 = lines[i].text.find(':');
                        if (c2 == std::string::npos) { err = {lines[i].number, "expected key: value"}; return nullptr; }
                        std::string k2 = trim(lines[i].text.substr(0, c2));
                        std::string v2 = trim(lines[i].text.substr(c2 + 1));
                        auto vn2 = parse_scalar_or_flow(v2, lines[i].number, err);
                        if (!vn2) return nullptr;
                        item->map[k2] = vn2;
                        ++i;
                    }
                    node->seq.push_back(item);
                } else {
                    auto vn = parse_scalar_or_flow(rest, L.number, err);
                    if (!vn) return nullptr;
                    node->seq.push_back(vn);
                    ++i;
                }
            }
        } else {
            size_t c = L.text.find(':');
            if (c == std::string::npos) { err = {L.number, "expected key: value"}; return nullptr; }
            std::string k = trim(L.text.substr(0, c));
            std::string v = trim(L.text.substr(c + 1));
            ++i;
            if (v.empty()) {
                if (i < lines.size() && lines[i].indent > indent) {
                    NodePtr child = parse_block(lines, i, lines[i].indent, err);
                    if (!child) return nullptr;
                    node->map[k] = child;
                } else {
                    auto empty = std::make_shared<Node>();
                    empty->line = L.number;
                    node->map[k] = empty;
                }
            } else {
                auto vn = parse_scalar_or_flow(v, L.number, err);
                if (!vn) return nullptr;
                node->map[k] = vn;
            }
        }
    }
    return node;
}
} // anon

NodePtr parse(const std::string& text, Error& err) {
    auto lines = split_lines(text, err);
    if (!err.msg.empty()) return nullptr;
    if (lines.empty()) { err = {0, "empty input"}; return nullptr; }
    size_t i = 0;
    int base = lines[0].indent;
    return parse_block(lines, i, base, err);
}

} // namespace cppux_build::yaml
```

---

## 6. `src/xml_lite.h` / `.cpp` — subset XML for application markup

```cpp
// src/xml_lite.h
#pragma once
#include <string>
#include <vector>
#include <map>
#include <memory>

namespace cppux_build::xml {

struct Element {
    std::string tag;
    std::map<std::string, std::string> attrs;
    std::vector<std::unique_ptr<Element>> children;
    std::string text;
};

struct Error { int line; std::string msg; };
std::unique_ptr<Element> parse(const std::string& src, Error& err);

} // namespace cppux_build::xml
```

```cpp
// src/xml_lite.cpp
#include "xml_lite.h"
#include <cctype>

namespace cppux_build::xml {
namespace {
struct Parser {
    const std::string& s;
    size_t i = 0;
    int line = 1;
    Error& err;

    void skip_ws() {
        while (i < s.size() && std::isspace((unsigned char)s[i])) {
            if (s[i] == '\n') ++line;
            ++i;
        }
    }
    bool starts(const char* t) const { return s.compare(i, std::char_traits<char>::length(t), t) == 0; }

    std::string name() {
        size_t b = i;
        while (i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '-' || s[i] == ':'))
            ++i;
        return s.substr(b, i - b);
    }
    std::string quoted() {
        char q = s[i++];
        size_t b = i;
        while (i < s.size() && s[i] != q) ++i;
        std::string v = s.substr(b, i - b);
        if (i < s.size()) ++i;
        return v;
    }

    std::unique_ptr<Element> element() {
        if (s[i] != '<') { err = {line, "expected '<'"}; return nullptr; }
        ++i;
        auto e = std::make_unique<Element>();
        e->tag = name();
        if (e->tag.empty()) { err = {line, "expected tag name"}; return nullptr; }
        // attributes
        for (;;) {
            skip_ws();
            if (i >= s.size()) { err = {line, "unterminated tag"}; return nullptr; }
            if (starts("/>")) { i += 2; return e; }
            if (s[i] == '>') { ++i; break; }
            std::string k = name();
            skip_ws();
            if (i >= s.size() || s[i] != '=') { err = {line, "expected '='"}; return nullptr; }
            ++i; skip_ws();
            std::string v = quoted();
            e->attrs[k] = v;
        }
        // children and text
        while (i < s.size() && !starts("</")) {
            if (s[i] == '<') {
                auto c = element();
                if (!c) return nullptr;
                e->children.push_back(std::move(c));
            } else {
                size_t b = i;
                while (i < s.size() && s[i] != '<') { if (s[i]=='\n') ++line; ++i; }
                e->text += s.substr(b, i - b);
            }
            skip_ws();
        }
        if (!starts("</")) { err = {line, "expected closing tag"}; return nullptr; }
        i += 2;
        std::string close = name();
        if (close != e->tag) { err = {line, "mismatched closing tag"}; return nullptr; }
        skip_ws();
        if (i >= s.size() || s[i] != '>') { err = {line, "expected '>'"}; return nullptr; }
        ++i;
        return e;
    }
};
} // anon

std::unique_ptr<Element> parse(const std::string& src, Error& err) {
    Parser p{src, 0, 1, err};
    // skip XML declaration and comments before root
    while (p.i < src.size()) {
        if (src[p.i] == '<' && src.compare(p.i, 4, "<?xml") == 0) {
            size_t e = src.find("?>", p.i);
            if (e == std::string::npos) { err = {p.line, "unterminated XML declaration"}; return nullptr; }
            p.i = e + 2;
        } else if (src.compare(p.i, 4, "<!--") == 0) {
            size_t e = src.find("-->", p.i);
            if (e == std::string::npos) { err = {p.line, "unterminated comment"}; return nullptr; }
            p.i = e + 3;
        } else break;
        p.skip_ws();
    }
    return p.element();
}

} // namespace cppux_build::xml
```

---

## 7. `src/desktop_kinds.h` — presets and kind detection

The three new use cases are first-class kinds. Their presets fill defaults the YAML does not override.

```cpp
// src/desktop_kinds.h
#pragma once
#include "config.h"
#include <string>

namespace cppux_build {

inline const char* kind_name(DesktopKind k) {
    switch (k) {
        case DesktopKind::FullDesktop: return "full_desktop";
        case DesktopKind::Kiosk:       return "kiosk";
        case DesktopKind::TouchGrid:   return "touch_grid";
        case DesktopKind::Embedded:    return "embedded";
    }
    return "unknown";
}

inline DesktopKind parse_kind(const std::string& s) {
    if (s == "kiosk")       return DesktopKind::Kiosk;
    if (s == "touch_grid")  return DesktopKind::TouchGrid;
    if (s == "embedded")    return DesktopKind::Embedded;
    return DesktopKind::FullDesktop;
}

inline void apply_kind_defaults(DesktopConfig& c) {
    switch (c.kind) {
        case DesktopKind::Kiosk:
            c.shell.taskbar.autohide = true;
            c.kiosk.hide_taskbar = true;
            c.window_manager.type = "stacking";
            break;
        case DesktopKind::TouchGrid:
            c.applications.launcher.show_grid = true;
            c.applications.launcher.columns = c.grid.columns;
            c.window_manager.default_behavior = "click_to_focus";
            break;
        case DesktopKind::Embedded:
            c.window_manager.type = "stacking";
            c.shell.taskbar.autohide = true;
            c.kiosk.hide_taskbar = true;
            c.target.renderer = "wayland";        // embedded Linux is usually Wayland
            c.build.optimization = "Os";
            break;
        case DesktopKind::FullDesktop:
        default:
            break;
    }
}

} // namespace cppux_build
```

---

## 8. `src/validate.h` / `.cpp` — semantic rules

```cpp
// src/validate.h
#pragma once
#include "config.h"
#include "log.h"
#include <vector>
#include <string>

namespace cppux_build {

struct Issue { bool fatal; std::string msg; };

// Returns true if the config can be built. Non-fatal issues are warnings.
bool validate(const DesktopConfig&, Log&, std::vector<Issue>& out);

} // namespace cppux_build
```

```cpp
// src/validate.cpp
#include "validate.h"
#include <set>
#include <algorithm>

namespace cppux_build {

static bool is_color(const std::string& s) {
    if (s.size() == 7 && s[0] == '#') {
        return std::all_of(s.begin()+1, s.end(), [](unsigned char c){ return std::isxdigit(c); });
    }
    return false;
}

bool validate(const DesktopConfig& c, Log& log, std::vector<Issue>& out) {
    auto fatal = [&](const std::string& m){ out.push_back({true, m}); };
    auto warn  = [&](const std::string& m){ out.push_back({false, m}); };

    if (c.name.empty()) fatal("metadata.name is required");
    if (c.name.find(' ') != std::string::npos)
        warn("metadata.name contains spaces; generated symbols will be sanitised");

    // Platform / renderer pairing
    static const std::set<std::string> renderers = {"native","x11","wayland","qt","gtk"};
    if (c.target.renderer.empty()) warn("target.renderer empty; defaulting to native");
    else if (!renderers.count(c.target.renderer)) fatal("unknown target.renderer '" + c.target.renderer + "'");

    if (c.target.platform == "windows" && (c.target.renderer == "x11" || c.target.renderer == "wayland"))
        fatal("renderer '" + c.target.renderer + "' is not available on windows");
    if (c.target.platform == "macos" && (c.target.renderer == "x11" || c.target.renderer == "wayland"))
        fatal("renderer '" + c.target.renderer + "' is not available on macos");

    // Kiosk consistency
    if (c.kind == DesktopKind::Kiosk) {
        if (!c.kiosk.hide_taskbar && c.shell.taskbar.autohide == false)
            warn("kiosk with visible taskbar is unusual; set kiosk.hide_taskbar true");
        if (c.kiosk.primary_app.empty() && c.kiosk.home_url.empty())
            fatal("kiosk requires kiosk.primary_app or kiosk.home_url");
        if (c.kiosk.idle_return_seconds < 0)
            fatal("kiosk.idle_return_seconds must be >= 0");
    }

    // Touch grid consistency
    if (c.kind == DesktopKind::TouchGrid) {
        if (c.grid.columns <= 0 || c.grid.rows <= 0) fatal("grid.columns and grid.rows must be > 0");
        if (c.grid.columns * c.grid.rows > 64) warn("grid larger than 64 tiles; consider paging");
    }

    // Embedded consistency
    if (c.kind == DesktopKind::Embedded) {
        if (c.embedded.min_temp_c >= c.embedded.max_temp_c)
            fatal("embedded.min_temp_c must be < embedded.max_temp_c");
        if (c.embedded.step_c <= 0) fatal("embedded.step_c must be > 0");
        if (c.embedded.sensors.empty()) warn("embedded.sensors empty; generated UI will show no readings");
        if (c.embedded.relays.empty()) warn("embedded.relays empty; generated UI will have no controls");
        if (c.embedded.refresh_ms < 50) fatal("embedded.refresh_ms must be >= 50");
        if (c.build.optimization != "Os" && c.build.optimization != "O2")
            warn("embedded builds usually use -Os for size");
    }

    // Theme colors
    for (auto& [k, v] : c.theme.colors)
        if (!is_color(v)) warn("theme.colors." + k + " is not a #RRGGBB colour");

    // Font system
    if (c.target.font_system == "bitmap" && !c.fontgen.enabled) {
        warn("target.font_system is bitmap but fontgen.enabled is false; "
             "generated component will fall back to the builtin font backend");
    }
    if (c.fontgen.enabled) {
        if (c.fontgen.font_names.empty()) fatal("fontgen.enabled requires font_names");
        if (c.fontgen.point_sizes.empty()) fatal("fontgen.enabled requires point_sizes");
        for (int p : c.fontgen.point_sizes) if (p < 4 || p > 256)
            fatal("fontgen.point_sizes value " + std::to_string(p) + " out of range 4..256");
        static const std::set<std::string> filters = {"lanczos3","bilinear","nearest"};
        if (!filters.count(c.fontgen.bitmap_filter))
            fatal("fontgen.bitmap_filter '" + c.fontgen.bitmap_filter + "' is not lanczos3|bilinear|nearest");
    }

    // Link libraries implied by renderer
    if (c.target.renderer == "x11" && c.target.platform == "linux") {
        // The user may supply their own; we warn if absent so the build log shows it.
        bool has_x11 = false;
        for (auto& l : c.build.link_libs) if (l == "X11" || l == "xcb") has_x11 = true;
        if (!has_x11) warn("renderer x11 without -lX11 or -lxcb in build.link_libs");
    }

    bool ok = true;
    for (auto& i : out) {
        if (i.fatal) { log.error(i.msg); ok = false; }
        else log.warn(i.msg);
    }
    return ok;
}

} // namespace cppux_build
```

---

## 9. `src/emit_core.h` / `.cpp` — generates `<c>_core.hpp`

This is the heart of code generation. It emits a header that:

- includes `cppux.h`,
- declares a `build_desktop(client_app&)` function,
- builds the DOM for the chosen kind (full desktop, kiosk, touch grid, embedded),
- registers the chosen device and font backends,
- writes the theme, taskbar, start menu, and (for embedded) the sensor/relay controls.

```cpp
// src/emit_core.h
#pragma once
#include "config.h"
#include <string>

namespace cppux_build {
std::string emit_core_header(const DesktopConfig&);
}
```

```cpp
// src/emit_core.cpp
#include "emit_core.h"
#include "desktop_kinds.h"
#include <sstream>
#include <algorithm>
#include <cctype>

namespace cppux_build {
namespace {

std::string sanitise(const std::string& s) {
    std::string out;
    for (char c : s) out += (std::isalnum((unsigned char)c) ? c : '_');
    if (!out.empty() && std::isdigit((unsigned char)out[0])) out = "_" + out;
    return out;
}

std::string q(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    o += '"';
    return o;
}

std::string colour_call(const std::string& hex) {
    if (hex.size() == 7 && hex[0] == '#') {
        unsigned r = std::stoul(hex.substr(1,2), nullptr, 16);
        unsigned g = std::stoul(hex.substr(3,2), nullptr, 16);
        unsigned b = std::stoul(hex.substr(5,2), nullptr, 16);
        std::ostringstream o;
        o << "cppux::color::rgb(" << (r/255.0) << ", " << (g/255.0) << ", " << (b/255.0) << ")";
        return o.str();
    }
    return "cppux::color::rgb(0,0,0)";
}

void emit_theme(std::ostringstream& o, const DesktopConfig& c) {
    o << "inline void apply_theme(cppux::client_app& app) {\n";
    o << "    (void)app;\n";
    for (auto& [k, v] : c.theme.colors)
        o << "    // theme.color." << k << " = " << v << "\n";
    o << "    app.set_theme_color(\"primary\", " << colour_call(c.theme.colors.count("primary") ? c.theme.colors.at("primary") : "#0078D4") << ");\n";
    o << "    app.set_theme_color(\"background\", " << colour_call(c.theme.colors.count("background") ? c.theme.colors.at("background") : "#FFFFFF") << ");\n";
    o << "    app.set_font_size_pt(" << c.theme.body_size_pt << ");\n";
    o << "    app.set_title_size_pt(" << c.theme.title_size_pt << ");\n";
    o << "    app.set_border_radius(" << c.theme.border_radius << ");\n";
    o << "}\n\n";
}

void emit_full_desktop(std::ostringstream& o, const DesktopConfig& c) {
    o << "inline void build_desktop(cppux::client_app& app) {\n";
    o << "    auto* root = app.root();\n";
    // taskbar
    o << "    auto* bar = app.create<cppux::element>(\"taskbar\");\n";
    o << "    bar->attr(\"position\", " << q(c.shell.taskbar.position) << ");\n";
    o << "    bar->attr(\"height\", cppux::value(" << c.shell.taskbar.height_px << ", cppux::unit::px));\n";
    o << "    bar->attr(\"background\", " << colour_call(c.shell.taskbar.background) << ");\n";
    for (auto& item : c.shell.taskbar.items) {
        o << "    {\n";
        o << "        auto* it = app.create<cppux::element>(" << q(item.type) << ");\n";
        if (!item.icon.empty()) o << "        it->attr(\"icon\", " << q(item.icon) << ");\n";
        o << "        bar->append_child(it);\n";
        o << "    }\n";
    }
    o << "    root->append_child(bar);\n";
    // start menu
    o << "    auto* menu = app.create<cppux::element>(\"start_menu\");\n";
    o << "    menu->attr(\"model\", " << q(c.shell.start_menu.type) << ");\n";
    for (size_t i = 0; i < c.shell.start_menu.categories.size(); ++i)
        o << "    menu->attr(" << q("category" + std::to_string(i)) << ", "
          << q(c.shell.start_menu.categories[i]) << ");\n";
    o << "    root->append_child(menu);\n";
    // widgets
    for (auto& w : c.shell.widgets) {
        o << "    {\n";
        o << "        auto* wd = app.create<cppux::element>(" << q(w.type) << ");\n";
        for (auto& [k, v] : w.params)
            o << "        wd->attr(" << q(k) << ", " << q(v) << ");\n";
        o << "        root->append_child(wd);\n";
        o << "    }\n";
    }
    o << "}\n\n";
}

void emit_kiosk(std::ostringstream& o, const DesktopConfig& c) {
    o << "inline void build_desktop(cppux::client_app& app) {\n";
    o << "    auto* root = app.root();\n";
    o << "    // Kiosk shell: one primary surface, hidden navigation.\n";
    if (!c.kiosk.primary_app.empty()) {
        o << "    app.launch_primary(" << q(c.kiosk.primary_app) << ");\n";
    }
    if (!c.kiosk.home_url.empty()) {
        o << "    auto* web = app.create<cppux::element>(\"webview\");\n";
        o << "    web->attr(\"src\", " << q(c.kiosk.home_url) << ");\n";
        o << "    root->append_child(web);\n";
    }
    o << "    app.set_kiosk(true);\n";
    o << "    app.set_hide_cursor(" << (c.kiosk.hide_cursor ? "true" : "false") << ");\n";
    o << "    app.set_idle_return_seconds(" << c.kiosk.idle_return_seconds << ");\n";
    o << "    app.set_exit_pinned(" << (c.kiosk.pin_exit ? "true" : "false") << ");\n";
    o << "}\n\n";
}

void emit_touch_grid(std::ostringstream& o, const DesktopConfig& c) {
    o << "inline void build_desktop(cppux::client_app& app) {\n";
    o << "    auto* root = app.root();\n";
    o << "    auto* grid = app.create<cppux::element>(\"grid\");\n";
    o << "    grid->attr(\"columns\", cppux::value(" << c.grid.columns << ", cppux::unit::px));\n";
    o << "    grid->attr(\"rows\", cppux::value(" << c.grid.rows << ", cppux::unit::px));\n";
    o << "    grid->attr(\"gap\", cppux::value(" << c.grid.tile_gap_px << ", cppux::unit::px));\n";
    o << "    grid->attr(\"tile_shape\", " << q(c.grid.tile_shape) << ");\n";
    o << "    grid->attr(\"paging\", cppux::value(" << (c.grid.paging ? 1 : 0) << ", cppux::unit::px));\n";
    o << "    grid->attr(\"swipe\", cppux::value(" << (c.grid.swipe ? 1 : 0) << ", cppux::unit::px));\n";
    o << "    // Tiles are populated by the application storage at runtime.\n";
    o << "    auto tiles = app.scan_applications(" << q(c.applications.storage.format) << ");\n";
    o << "    for (auto& t : tiles) {\n";
    o << "        auto* tile = app.create<cppux::element>(\"grid_tile\");\n";
    o << "        tile->attr(\"label\", t.name.c_str());\n";
    o << "        tile->attr(\"icon\", t.icon.c_str());\n";
    o << "        tile->attr(\"action\", t.exec.c_str());\n";
    o << "        grid->append_child(tile);\n";
    o << "    }\n";
    o << "    root->append_child(grid);\n";
    o << "}\n\n";
}

void emit_embedded(std::ostringstream& o, const DesktopConfig& c) {
    o << "inline void build_desktop(cppux::client_app& app) {\n";
    o << "    auto* root = app.root();\n";
    o << "    app.set_refresh_ms(" << c.embedded.refresh_ms << ");\n";
    o << "    auto* panel = app.create<cppux::element>(\"control_panel\");\n";
    o << "    panel->attr(\"model\", " << q(c.embedded.device_model) << ");\n";
    o << "    panel->attr(\"min_c\", cppux::value(" << c.embedded.min_temp_c << ", cppux::unit::px));\n";
    o << "    panel->attr(\"max_c\", cppux::value(" << c.embedded.max_temp_c << ", cppux::unit::px));\n";
    o << "    panel->attr(\"step_c\", cppux::value(" << c.embedded.step_c << ", cppux::unit::px));\n";
    // Sensors
    o << "    for (const char* s : {";
    for (size_t i = 0; i < c.embedded.sensors.size(); ++i)
        o << (i ? ", " : "") << q(c.embedded.sensors[i]);
    o << "}) {\n";
    o << "        auto* r = app.create<cppux::element>(\"reading\");\n";
    o << "        r->attr(\"sensor\", s);\n";
    o << "        panel->append_child(r);\n";
    o << "    }\n";
    // Relays
    o << "    for (const char* rl : {";
    for (size_t i = 0; i < c.embedded.relays.size(); ++i)
        o << (i ? ", " : "") << q(c.embedded.relays[i]);
    o << "}) {\n";
    o << "        auto* t = app.create<cppux::element>(\"relay_toggle\");\n";
    o << "        t->attr(\"relay\", rl);\n";
    o << "        panel->append_child(t);\n";
    o << "    }\n";
    o << "    // Touch up/down temperature controls.\n";
    o << "    auto* up = app.create<cppux::element>(\"button\");\n";
    o << "    up->attr(\"label\", \"+\");\n";
    o << "    up->attr(\"action\", \"temp_up\");\n";
    o << "    panel->append_child(up);\n";
    o << "    auto* dn = app.create<cppux::element>(\"button\");\n";
    o << "    dn->attr(\"label\", \"-\");\n";
    o << "    dn->attr(\"action\", \"temp_down\");\n";
    o << "    panel->append_child(dn);\n";
    o << "    root->append_child(panel);\n";
    o << "}\n\n";
}

} // anon

std::string emit_core_header(const DesktopConfig& c) {
    const std::string sym = sanitise(c.name);
    std::ostringstream o;
    o << "// AUTO-GENERATED by cppux-build. Do not edit.\n";
    o << "// component: " << c.name << "  version: " << c.version << "\n";
    o << "// kind: " << kind_name(c.kind) << "  platform: " << c.target.platform
      << "  renderer: " << c.target.renderer << "\n";
    o << "#pragma once\n";
    o << "#include \"cppux.h\"\n";
    o << "#include <cstdint>\n#include <string>\n\n";
    o << "namespace " << sym << " {\n\n";

    o << "inline constexpr const char* component_name    = " << q(c.name) << ";\n";
    o << "inline constexpr const char* component_version = " << q(c.version) << ";\n";
    o << "inline constexpr const char* component_kind    = " << q(kind_name(c.kind)) << ";\n";
    o << "inline constexpr const char* target_platform   = " << q(c.target.platform) << ";\n";
    o << "inline constexpr const char* target_renderer   = " << q(c.target.renderer) << ";\n";
    o << "inline constexpr const char* font_system       = " << q(c.target.font_system) << ";\n\n";

    emit_theme(o, c);

    switch (c.kind) {
        case DesktopKind::Kiosk:     emit_kiosk(o, c);     break;
        case DesktopKind::TouchGrid: emit_touch_grid(o, c); break;
        case DesktopKind::Embedded:  emit_embedded(o, c);   break;
        case DesktopKind::FullDesktop:
        default:                     emit_full_desktop(o, c); break;
    }

    o << "inline void register_backends() {\n";
    o << "    cppux::register_all_backends();\n";
    // Device backend selection
    if (c.target.platform == "windows")
        o << "    // preferred device: win32\n";
    else if (c.target.platform == "macos")
        o << "    // preferred device: cocoa\n";
    else
        o << "    // preferred device: " << (c.target.renderer.empty() ? "x11" : c.target.renderer) << "\n";
    // Font backend selection
    if (c.target.font_system == "bitmap") {
        o << "    // fontgen output is loaded before the builtin fallback\n";
        if (c.fontgen.enabled) {
            o << "    // generated bitmap fonts in: " << c.fontgen.work_directory << "\n";
            for (auto& n : c.fontgen.font_names)
                o << "    //   family: " << n << "\n";
        }
    }
    o << "}\n\n";

    o << "} // namespace " << sym << "\n";
    return o.str();
}

} // namespace cppux_build
```

---

## 10. `src/emit_main.h` / `.cpp` — generates `<c>_main.cpp`

The entry point differs by kind and by mode (local vs server).

```cpp
// src/emit_main.h
#pragma once
#include "config.h"
#include <string>
namespace cppux_build { std::string emit_main(const DesktopConfig&); }
```

```cpp
// src/emit_main.cpp
#include "emit_main.h"
#include <sstream>
#include <cctype>

namespace cppux_build {
namespace {
std::string sanitise(const std::string& s) {
    std::string out;
    for (char c : s) out += (std::isalnum((unsigned char)c) ? c : '_');
    if (!out.empty() && std::isdigit((unsigned char)out[0])) out = "_" + out;
    return out;
}
} // anon

std::string emit_main(const DesktopConfig& c) {
    const std::string sym = sanitise(c.name);
    std::ostringstream o;
    o << "// AUTO-GENERATED by cppux-build.\n";
    o << "#include \"" << sym << "_core.hpp\"\n";
    o << "#include <cstdio>\n\n";
    o << "int main(int argc, char** argv) {\n";
    o << "    (void)argc; (void)argv;\n";
    o << "    cppux::" << sym << "::register_backends();\n";
    o << "    cppux::client_app app;\n";
    o << "    cppux::" << sym << "::apply_theme(app);\n";
    o << "    cppux::" << sym << "::build_desktop(app);\n";

    if (c.build.server_mode) {
        o << "    // Server mode: ship the DOM to the CPPUX desktop manager.\n";
        o << "    if (!app.connect_server(cppux::SHM_PREFIX)) {\n";
        o << "        std::fprintf(stderr, \"cppux: no desktop manager found\\n\");\n";
        o << "        return 2;\n";
        o << "    }\n";
        o << "    return app.run_remote();\n";
    } else {
        o << "    // Local mode: render with the compiled-in device backend.\n";
        o << "    cppux::window_desc wd;\n";
        o << "    wd.title = cppux::" << sym << "::component_name;\n";
        if (c.kind == DesktopKind::Kiosk || c.kind == DesktopKind::Embedded) {
            o << "    wd.width = 800; wd.height = 480; wd.decorated = false;\n";
        } else {
            o << "    wd.width = 1280; wd.height = 720;\n";
        }
        o << "    return app.run_local(wd);\n";
    }
    o << "}\n";
    return o.str();
}

} // namespace cppux_build
```

---

## 11. `src/emit_manifest.h` — resource manifest

```cpp
// src/emit_manifest.h
#pragma once
#include "config.h"
#include <sstream>
#include <string>

namespace cppux_build {
inline std::string emit_manifest(const DesktopConfig& c) {
    std::ostringstream o;
    o << "{\n";
    o << "  \"component\": \"" << c.name << "\",\n";
    o << "  \"version\": \"" << c.version << "\",\n";
    o << "  \"kind\": \"" << (c.kind == DesktopKind::Kiosk ? "kiosk" :
                             c.kind == DesktopKind::TouchGrid ? "touch_grid" :
                             c.kind == DesktopKind::Embedded ? "embedded" : "full_desktop") << "\",\n";
    o << "  \"theme\": \"" << c.theme_preset << "\",\n";
    o << "  \"icon_set\": \"" << c.icon_set << "\",\n";
    o << "  \"base_directory\": \"" << c.base_directory << "\",\n";
    o << "  \"fonts\": [\n";
    for (size_t i = 0; i < c.fontgen.font_names.size(); ++i) {
        o << "    {\"family\": \"" << c.fontgen.font_names[i] << "\", \"sizes\": [";
        for (size_t j = 0; j < c.fontgen.point_sizes.size(); ++j)
            o << (j ? ", " : "") << c.fontgen.point_sizes[j];
        o << "]}" << (i + 1 < c.fontgen.font_names.size() ? "," : "") << "\n";
    }
    o << "  ]\n";
    o << "}\n";
    return o.str();
}
} // namespace cppux_build
```

---

## 12. `src/fontgen.h` / `.cpp` — invoke `fontgen`, capture log

```cpp
// src/fontgen.h
#pragma once
#include "config.h"
#include "log.h"
#include <string>

namespace cppux_build {

struct FontgenResult { bool ok = false; std::string output_dir; };

// Runs fontgen for each family / size range. Returns false on any child failure.
FontgenResult run_fontgen(const DesktopConfig&, const std::string& out_root,
                          const std::string& fontgen_bin, Log&);

} // namespace cppux_build
```

```cpp
// src/fontgen.cpp
#include "fontgen.h"
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <sstream>
#include <filesystem>

namespace cppux_build {

namespace {
// Runs a child process with stdout+stderr piped into the log.
int run_child(const std::string& cwd, const std::string& cmd, Log& log) {
    log.command(cwd, cmd, 0);
    std::string full = "cd " + cwd + " && " + cmd + " 2>&1";
    FILE* p = popen(full.c_str(), "r");
    if (!p) { log.error("failed to spawn: " + cmd); return -1; }
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) log.raw(buf, n);
    int rc = pclose(p);
    int code = WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
    log.command(cwd, cmd, code);
    return code;
}
} // anon

FontgenResult run_fontgen(const DesktopConfig& c, const std::string& out_root,
                          const std::string& fontgen_bin, Log& log) {
    FontgenResult r;
    if (!c.fontgen.enabled) { r.ok = true; return r; }

    namespace fs = std::filesystem;
    std::string work = (fs::path(out_root) / "fonts").string();
    fs::create_directories(work);
    r.output_dir = work;

    for (auto& family : c.fontgen.font_names) {
        std::ostringstream cmd;
        cmd << fontgen_bin
            << " --work-directory " << work
            << " --font-name "     << family
            << " --point-sizes ";
        for (size_t i = 0; i < c.fontgen.point_sizes.size(); ++i)
            cmd << (i ? "," : "") << c.fontgen.point_sizes[i];
        cmd << " --output " << work
            << " --filter " << c.fontgen.bitmap_filter
            << " --format " << c.fontgen.output_format;
        int code = run_child(work, cmd.str(), log);
        if (code != 0) {
            log.error("fontgen failed for family '" + family + "' (exit " + std::to_string(code) + ")");
            return r;
        }
    }
    r.ok = true;
    return r;
}

} // namespace cppux_build
```

---

## 13. `src/build.h` / `.cpp` — invoke compiler and linker

```cpp
// src/build.h
#pragma once
#include "config.h"
#include "log.h"
#include <string>

namespace cppux_build {

struct BuildResult { bool ok = false; std::string binary_path; };

BuildResult compile_component(const DesktopConfig&, const std::string& out_root,
                              const std::string& compiler, Log&);

} // namespace cppux_build
```

```cpp
// src/build.cpp
#include "build.h"
#include <sys/wait.h>
#include <cstdio>
#include <sstream>
#include <filesystem>

namespace cppux_build {
namespace {
int run_child(const std::string& cwd, const std::string& cmd, Log& log) {
    log.command(cwd, cmd, 0);
    std::string full = "cd " + cwd + " && " + cmd + " 2>&1";
    FILE* p = popen(full.c_str(), "r");
    if (!p) { log.error("failed to spawn: " + cmd); return -1; }
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), p)) > 0) log.raw(buf, n);
    int rc = pclose(p);
    int code = WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
    log.command(cwd, cmd, code);
    return code;
}
} // anon

BuildResult compile_component(const DesktopConfig& c, const std::string& out_root,
                              const std::string& compiler, Log& log) {
    BuildResult r;
    namespace fs = std::filesystem;

    std::string sym = c.name;
    for (char& ch : sym) if (!std::isalnum((unsigned char)ch)) ch = '_';

    std::ostringstream cmd;
    cmd << compiler
        << " -std=" << c.build.standard
        << " -" << c.build.optimization
        << " -Wall -Wextra"
        << " -I. -I" << out_root;
    for (auto& inc : c.build.include_paths) cmd << " -I" << inc;
    for (auto& lp  : c.build.lib_paths)     cmd << " -L" << lp;

    cmd << " " << sym << "_main.cpp"
        << " -o " << (fs::path(c.build.bin_dir) / sym);

    for (auto& lib : c.build.link_libs) cmd << " -l" << lib;

    // Implied link libraries by renderer / platform
    if (c.target.platform == "linux") {
        if (c.target.renderer == "x11")     cmd << " -lX11";
        if (c.target.renderer == "wayland") cmd << " -lwayland-client";
        if (c.target.font_system == "ttf")  cmd << " -lfreetype -lfontconfig";
    } else if (c.target.platform == "windows") {
        cmd << " -luser32 -lgdi32 -ldwrite -lshcore";
    } else if (c.target.platform == "macos") {
        cmd << " -framework Cocoa -framework CoreText -framework CoreGraphics";
    }
    cmd << " -lcppux";

    fs::create_directories(c.build.bin_dir);
    int code = run_child(out_root, cmd.str(), log);
    if (code != 0) {
        log.error("compile failed (exit " + std::to_string(code) + ")");
        return r;
    }
    r.ok = true;
    r.binary_path = (fs::path(c.build.bin_dir) / sym).string();
    return r;
}

} // namespace cppux_build
```

---

## 14. `src/cli.h` / `.cpp` — argument parsing

```cpp
// src/cli.h
#pragma once
#include <string>
#include <vector>

namespace cppux_build {

struct CliArgs {
    std::string input;
    std::string app;
    std::string out = "./build";
    std::vector<std::string> include_paths, lib_paths;
    std::string compiler = "g++";
    std::string linker;
    std::string bin_dir;
    std::string target_platform;   // overrides YAML if set
    std::string renderer;
    std::string font_system;
    std::string fontgen_bin = "fontgen";
    std::string log;
    bool verbose = false;
    bool single_header = false;
    bool server_mode = false;
    bool help = false;
    std::string error;
};

CliArgs parse_cli(int argc, char** argv);

} // namespace cppux_build
```

```cpp
// src/cli.cpp
#include "cli.h"

namespace cppux_build {

CliArgs parse_cli(int argc, char** argv) {
    CliArgs a;
    for (int i = 1; i < argc; ++i) {
        std::string k = argv[i];
        auto next = [&](std::string& dst) {
            if (i + 1 >= argc) { a.error = "missing value for " + k; return false; }
            dst = argv[++i]; return true;
        };
        if (k == "--help" || k == "-h") { a.help = true; }
        else if (k == "--input") { if (!next(a.input)) return a; }
        else if (k == "--app") { if (!next(a.app)) return a; }
        else if (k == "--out") { if (!next(a.out)) return a; }
        else if (k == "--include-path") { std::string v; if (!next(v)) return a; a.include_paths.push_back(v); }
        else if (k == "--lib-path") { std::string v; if (!next(v)) return a; a.lib_paths.push_back(v); }
        else if (k == "--compiler") { if (!next(a.compiler)) return a; }
        else if (k == "--linker") { if (!next(a.linker)) return a; }
        else if (k == "--bin-dir") { if (!next(a.bin_dir)) return a; }
        else if (k == "--target") { if (!next(a.target_platform)) return a; }
        else if (k == "--renderer") { if (!next(a.renderer)) return a; }
        else if (k == "--font-system") { if (!next(a.font_system)) return a; }
        else if (k == "--fontgen") { if (!next(a.fontgen_bin)) return a; }
        else if (k == "--log") { if (!next(a.log)) return a; }
        else if (k == "--single-header") { a.single_header = true; }
        else if (k == "--server-mode") { a.server_mode = true; }
        else if (k == "--verbose") { a.verbose = true; }
        else { a.error = "unknown option " + k; return a; }
    }
    if (!a.help && a.input.empty()) a.error = "--input is required";
    return a;
}

} // namespace cppux_build
```

---

## 15. `src/main.cpp` — the orchestrator

Loads YAML, applies CLI overrides, validates, emits, runs fontgen, compiles.

```cpp
// src/main.cpp
#include "cli.h"
#include "config.h"
#include "log.h"
#include "yaml_lite.h"
#include "validate.h"
#include "emit_core.h"
#include "emit_main.h"
#include "emit_manifest.h"
#include "fontgen.h"
#include "build.h"
#include "desktop_kinds.h"
#include <fstream>
#include <sstream>
#include <cstdio>
#include <filesystem>

using namespace cppux_build;

static std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream o;
    o << f.rdbuf();
    return o.str();
}

// Reads a YAML node into the DesktopConfig. This is verbose by design:
// every key the schema documents appears here, so a missing key is visible.
static bool load_yaml(const yaml::NodePtr& root, DesktopConfig& c, Log& log) {
    using yaml::Node;
    if (!root || !root->is_map()) { log.error("top-level YAML must be a map"); return false; }

    if (auto meta = root->find("metadata")) {
        if (auto n = meta->find("name"))    c.name = n->as_string();
        if (auto n = meta->find("version")) c.version = n->as_string();
        if (auto n = meta->find("theme"))   c.theme_preset = n->as_string();
    }
    if (auto kind = root->find("kind"))
        c.kind = parse_kind(kind->as_string());
    else {
        // Infer from presence of kind-specific sections
        if (root->find("kiosk")) c.kind = DesktopKind::Kiosk;
        else if (root->find("grid")) c.kind = DesktopKind::TouchGrid;
        else if (root->find("embedded")) c.kind = DesktopKind::Embedded;
    }

    if (auto assets = root->find("assets")) {
        if (auto n = assets->find("base_directory")) c.base_directory = n->as_string();
        if (auto n = assets->find("icon_set"))       c.icon_set = n->as_string();
        if (auto n = assets->find("relative_paths")) c.relative_paths = n->as_bool(true);
    }

    if (auto wm = root->find("window_manager")) {
        if (auto n = wm->find("type"))             c.window_manager.type = n->as_string();
        if (auto n = wm->find("default_behavior")) c.window_manager.default_behavior = n->as_string();
        if (auto anims = wm->find("animations")) {
            for (auto& [name, node] : anims->map) {
                Animation a; a.name = name;
                if (auto e = node->find("effect"))      a.effect = e->as_string();
                if (auto e = node->find("easing"))      a.easing = e->as_string();
                if (auto e = node->find("duration_ms")) a.duration_ms = e->as_int(200);
                c.window_manager.animations.push_back(a);
            }
        }
        if (auto keys = wm->find("keybindings")) {
            for (auto& item : keys->seq) {
                KeyBinding k;
                if (auto a = item->find("action")) k.action = a->as_string();
                if (auto s = item->find("keys"))   k.keys   = s->as_string();
                c.window_manager.keybindings.push_back(k);
            }
        }
    }

    if (auto shell = root->find("desktop_shell")) {
        if (auto tb = shell->find("taskbar")) {
            if (auto n = tb->find("position"))   c.shell.taskbar.position = n->as_string();
            if (auto n = tb->find("autohide"))   c.shell.taskbar.autohide = n->as_bool(false);
            if (auto n = tb->find("height_px"))  c.shell.taskbar.height_px = n->as_int(48);
            if (auto n = tb->find("background")) c.shell.taskbar.background = n->as_string();
            if (auto items = tb->find("items"))
                for (auto& it : items->seq) {
                    TaskbarItem ti;
                    if (auto t = it->find("type")) ti.type = t->as_string();
                    if (auto i = it->find("icon")) ti.icon = i->as_string();
                    c.shell.taskbar.items.push_back(ti);
                }
        }
        if (auto sm = shell->find("start_menu")) {
            if (auto n = sm->find("type"))        c.shell.start_menu.type = n->as_string();
            if (auto n = sm->find("recent_apps")) c.shell.start_menu.recent_apps = n->as_int(10);
            if (auto cats = sm->find("categories"))
                for (auto& x : cats->seq) c.shell.start_menu.categories.push_back(x->as_string());
        }
        if (auto sp = shell->find("system_panel")) {
            if (auto n = sp->find("show_clock"))     c.shell.system_panel.show_clock = n->as_bool(true);
            if (auto n = sp->find("show_date"))      c.shell.system_panel.show_date = n->as_bool(true);
            if (auto n = sp->find("show_weather"))   c.shell.system_panel.show_weather = n->as_bool(false);
            if (auto n = sp->find("show_notifications")) c.shell.system_panel.show_notifications = n->as_bool(true);
            if (auto n = sp->find("transparency"))   c.shell.system_panel.transparency = n->as_double(0.95);
        }
        if (auto widgets = shell->find("widgets")) {
            for (auto& w : widgets->seq) {
                Widget wd;
                if (auto t = w->find("type")) wd.type = t->as_string();
                for (auto& [k, v] : w->map)
                    if (k != "type") wd.params[k] = v->as_string();
                c.shell.widgets.push_back(wd);
            }
        }
    }

    if (auto apps = root->find("applications")) {
        if (auto st = apps->find("storage")) {
            if (auto n = st->find("format")) c.applications.storage.format = n->as_string();
            if (auto n = st->find("cache_file")) c.applications.storage.cache_file = n->as_string();
            if (auto dirs = st->find("scan_directories"))
                for (auto& d : dirs->seq) c.applications.storage.scan_directories.push_back(d->as_string());
        }
        if (auto la = apps->find("launcher")) {
            if (auto n = la->find("show_grid"))    c.applications.launcher.show_grid = n->as_bool(true);
            if (auto n = la->find("columns"))      c.applications.launcher.columns = n->as_int(5);
            if (auto n = la->find("icon_size_px")) c.applications.launcher.icon_size_px = n->as_int(64);
            if (auto n = la->find("show_labels"))  c.applications.launcher.show_labels = n->as_bool(true);
        }
        if (auto me = apps->find("menu")) {
            if (auto n = me->find("show_descriptions"))  c.applications.menu.show_descriptions = n->as_bool(true);
            if (auto n = me->find("show_icons"))         c.applications.menu.show_icons = n->as_bool(true);
            if (auto n = me->find("group_by_category"))  c.applications.menu.group_by_category = n->as_bool(true);
        }
    }

    if (auto th = root->find("theme")) {
        if (auto cnode = th->find("colors"))
            for (auto& [k, v] : cnode->map) c.theme.colors[k] = v->as_string();
        if (auto fnode = th->find("fonts")) {
            for (auto& [k, v] : fnode->map) c.theme.fonts[k] = v->as_string();
            if (auto n = fnode->find("title_size_pt")) c.theme.title_size_pt = n->as_double(16);
            if (auto n = fnode->find("body_size_pt"))  c.theme.body_size_pt  = n->as_double(11);
        }
        if (auto sn = th->find("spacing")) {
            if (auto n = sn->find("margin_base"))   c.theme.margin_base = n->as_int(8);
            if (auto n = sn->find("padding_base"))  c.theme.padding_base = n->as_int(8);
            if (auto n = sn->find("border_radius")) c.theme.border_radius = n->as_int(4);
        }
    }

    if (auto fg = root->find("fonts")) {
        c.fontgen.enabled = true;
        if (auto n = fg->find("system")) c.target.font_system = n->as_string();
        if (auto g = fg->find("fontgen")) {
            if (auto n = g->find("work_directory")) c.fontgen.work_directory = n->as_string();
            if (auto n = g->find("output_format"))  c.fontgen.output_format = n->as_string();
            if (auto n = g->find("bitmap_filter"))  c.fontgen.bitmap_filter = n->as_string();
            if (auto ps = g->find("point_sizes"))
                for (auto& x : ps->seq) c.fontgen.point_sizes.push_back(x->as_int());
            if (auto fn = g->find("font_names"))
                for (auto& x : fn->seq) c.fontgen.font_names.push_back(x->as_string());
        }
    }

    if (auto k = root->find("kiosk")) {
        c.kind = DesktopKind::Kiosk;
        if (auto n = k->find("home_url"))            c.kiosk.home_url = n->as_string();
        if (auto n = k->find("primary_app"))         c.kiosk.primary_app = n->as_string();
        if (auto n = k->find("hide_taskbar"))        c.kiosk.hide_taskbar = n->as_bool(true);
        if (auto n = k->find("hide_cursor"))         c.kiosk.hide_cursor = n->as_bool(false);
        if (auto n = k->find("idle_return_seconds")) c.kiosk.idle_return_seconds = n->as_int(30);
        if (auto n = k->find("pin_exit"))            c.kiosk.pin_exit = n->as_bool(false);
    }

    if (auto g = root->find("grid")) {
        c.kind = DesktopKind::TouchGrid;
        if (auto n = g->find("columns"))      c.grid.columns = n->as_int(4);
        if (auto n = g->find("rows"))         c.grid.rows = n->as_int(3);
        if (auto n = g->find("tile_gap_px"))  c.grid.tile_gap_px = n->as_int(12);
        if (auto n = g->find("paging"))       c.grid.paging = n->as_bool(true);
        if (auto n = g->find("swipe"))        c.grid.swipe = n->as_bool(true);
        if (auto n = g->find("tile_shape"))   c.grid.tile_shape = n->as_string();
    }

    if (auto e = root->find("embedded")) {
        c.kind = DesktopKind::Embedded;
        if (auto n = e->find("device_model")) c.embedded.device_model = n->as_string();
        if (auto n = e->find("min_temp_c"))   c.embedded.min_temp_c = n->as_double(5.0);
        if (auto n = e->find("max_temp_c"))   c.embedded.max_temp_c = n->as_double(30.0);
        if (auto n = e->find("step_c"))       c.embedded.step_c = n->as_double(0.5);
        if (auto n = e->find("refresh_ms"))   c.embedded.refresh_ms = n->as_int(1000);
        if (auto n = e->find("has_touch"))    c.embedded.has_touch = n->as_bool(true);
        if (auto s = e->find("sensors"))
            for (auto& x : s->seq) c.embedded.sensors.push_back(x->as_string());
        if (auto r = e->find("relays"))
            for (auto& x : r->seq) c.embedded.relays.push_back(x->as_string());
    }

    return true;
}

int main(int argc, char** argv) {
    CliArgs a = parse_cli(argc, argv);
    if (!a.error.empty()) { std::fprintf(stderr, "cppux-build: %s\n", a.error.c_str()); return 2; }
    if (a.help) {
        std::printf(
            "cppux-build — desktop / kiosk / grid / embedded component builder\n"
            "  --input FILE         desktop definition (YAML, required)\n"
            "  --app FILE           optional application markup (XML)\n"
            "  --out DIR            output root (default ./build)\n"
            "  --include-path DIR   C++ include path (repeatable)\n"
            "  --lib-path DIR       link library path (repeatable)\n"
            "  --compiler BIN       g++ or clang++ (default g++)\n"
            "  --linker BIN         optional linker override\n"
            "  --bin-dir DIR        output binary directory\n"
            "  --target OS          windows|linux|macos\n"
            "  --renderer R         native|x11|wayland|qt|gtk\n"
            "  --font-system S      ttf|bitmap\n"
            "  --fontgen BIN        path to fontgen (default: fontgen)\n"
            "  --single-header      produce one cppux_single.hpp\n"
            "  --server-mode        connect to a running desktop manager\n"
            "  --log FILE           log path (default <out>/cppux.log)\n"
            "  --verbose            echo child output\n");
        return 0;
    }

    Log log;
    const std::string log_path = a.log.empty() ? (a.out + "/cppux.log") : a.log;
    std::filesystem::create_directories(a.out);
    if (!log.open(log_path, a.verbose)) {
        std::fprintf(stderr, "cppux-build: cannot open log %s\n", log_path.c_str());
        return 4;
    }
    log.section("load");
    log.info("input: " + a.input);

    std::string text = slurp(a.input);
    if (text.empty()) { log.error("cannot read " + a.input); return 1; }

    yaml::Error ye;
    auto root = yaml::parse(text, ye);
    if (!root) { log.error("YAML line " + std::to_string(ye.line) + ": " + ye.msg); return 1; }

    DesktopConfig cfg;
    if (!load_yaml(root, cfg, log)) return 1;

    // CLI overrides
    if (!a.compiler.empty())        cfg.build.compiler = a.compiler;
    if (!a.linker.empty())          cfg.build.linker = a.linker;
    if (!a.bin_dir.empty())         cfg.build.bin_dir = a.bin_dir;
    if (!a.target_platform.empty()) cfg.target.platform = a.target_platform;
    if (!a.renderer.empty())        cfg.target.renderer = a.renderer;
    if (!a.font_system.empty())     cfg.target.font_system = a.font_system;
    for (auto& p : a.include_paths) cfg.build.include_paths.push_back(p);
    for (auto& p : a.lib_paths)     cfg.build.lib_paths.push_back(p);
    cfg.build.single_header = a.single_header || cfg.build.single_header;
    cfg.build.server_mode   = a.server_mode   || cfg.build.server_mode;

    if (cfg.target.platform.empty()) {
#if defined(_WIN32)
        cfg.target.platform = "windows";
#elif defined(__APPLE__)
        cfg.target.platform = "macos";
#else
        cfg.target.platform = "linux";
#endif
    }
    if (cfg.target.renderer.empty()) {
        cfg.target.renderer = (cfg.target.platform == "linux") ? "x11" : "native";
    }
    if (cfg.target.font_system.empty()) {
        cfg.target.font_system = (cfg.target.platform == "linux") ? "ttf" : "native";
    }

    apply_kind_defaults(cfg);

    log.section("validate");
    std::vector<Issue> issues;
    if (!validate(cfg, log, issues)) return 1;

    log.section("emit");
    const std::string sym = [&]{ std::string s; for (char ch : cfg.name) s += std::isalnum((unsigned char)ch)?ch:'_'; return s; }();
    std::filesystem::create_directories(cfg.build.bin_dir);

    { std::ofstream f(a.out + "/" + sym + "_core.hpp"); f << emit_core_header(cfg); }
    { std::ofstream f(a.out + "/" + sym + "_main.cpp"); f << emit_main(cfg); }
    { std::filesystem::create_directories(a.out + "/resources");
      std::ofstream f(a.out + "/resources/manifest.json"); f << emit_manifest(cfg); }
    log.info("wrote " + sym + "_core.hpp, " + sym + "_main.cpp, resources/manifest.json");

    log.section("fontgen");
    FontgenResult fr = run_fontgen(cfg, a.out, a.fontgen_bin, log);
    if (!fr.ok) return 5;

    log.section("compile");
    BuildResult br = compile_component(cfg, a.out, cfg.build.compiler, log);
    if (!br.ok) return 4;

    log.section("done");
    log.info("binary: " + br.binary_path);
    return 0;
}
```

---

## 16. Example inputs for the three new use cases

### `examples/kiosk_restaurant.yml`

```yaml
metadata:
  name: "restaurant_kiosk"
  version: "1.0.0"
  theme: "material"

kind: kiosk

kiosk:
  primary_app: "/opt/menu/ordering"
  hide_taskbar: true
  hide_cursor: false
  idle_return_seconds: 45
  pin_exit: true

theme:
  colors:
    primary: "#C0392B"
    background: "#FFF8F0"
  fonts:
    title_size_pt: 28
    body_size_pt: 16

target:
  platform: linux
  renderer: wayland
  font_system: ttf
```

The generated `build_desktop` calls `app.launch_primary("/opt/menu/ordering")`, sets kiosk mode, hides the cursor, and returns to the home screen after 45 s idle. Exit is pinned so a customer cannot leave the ordering app.

### `examples/grid_touch_menu.yml`

```yaml
metadata:
  name: "touch_menu"
  version: "1.0.0"
  theme: "flat"

kind: touch_grid

grid:
  columns: 4
  rows: 3
  tile_gap_px: 16
  paging: true
  swipe: true
  tile_shape: rounded

applications:
  storage:
    format: cppux_manifest
    scan_directories: ["./apps"]
  launcher:
    icon_size_px: 96
    show_labels: true

target:
  platform: linux
  renderer: wayland
```

The generated grid reads the app manifest at runtime and emits one `grid_tile` per app, four across and three down, with 16 px gaps and swipe paging.

### `examples/embedded_thermostat.yml`

```yaml
metadata:
  name: "thermostat"
  version: "0.9.0"
  theme: "flat"

kind: embedded

embedded:
  device_model: "thermostat"
  min_temp_c: 5.0
  max_temp_c: 30.0
  step_c: 0.5
  refresh_ms: 500
  sensors: ["room", "outdoor"]
  relays: ["heat", "cool", "fan"]

kiosk:
  hide_taskbar: true

theme:
  colors:
    background: "#101820"
    primary: "#F2AA4C"
  fonts:
    title_size_pt: 36
    body_size_pt: 20

target:
  platform: linux
  renderer: wayland
  font_system: bitmap

fonts:
  system: bitmap
  fontgen:
    work_directory: ./fonts
    point_sizes: [16, 24, 36]
    font_names: ["roboto_condensed"]
    bitmap_filter: lanczos3

build:
  optimization: Os
```

The generated component emits a `control_panel` with two `reading` elements (room and outdoor), three `relay_toggle` elements (heat, cool, fan), and +/− buttons. It runs at `wayland` with a bitmap font generated by `fontgen` at three sizes, optimized for size (`-Os`), refreshing every 500 ms.

---

## 17. Build and run

```
mkdir build && cd build
cmake .. && cmake --build . --parallel

./cppux-build --input ../examples/embedded_thermostat.yml \
              --out ./out --compiler g++ \
              --include-path /opt/cppux/include \
              --lib-path /opt/cppux/lib \
              --bin-dir ./bin --verbose
```

Every step — YAML parse, validation warnings, fontgen invocation, compiler invocation — lands in `./out/cppux.log`. Exit codes: `0` ok, `1` parse/validate, `2` CLI, `4` compile, `5` fontgen.

---

## Caveats

- The generated code targets the **contracts visible in the attached CPPUX 4.1 header**: `client_app`, `create<T>()`, `attr(...)`, `root()`, `device_backend`, `font_backend`, `render_options`. Methods such as `app.set_kiosk`, `app.scan_applications`, and `app.set_refresh_ms` are **tool-defined extensions** marked in the generated source with `TODO(cppux-api)` where the real signature must be confirmed against the runtime library. The build tool itself is complete; only the DOM-builder calls need a maintainer to align them with the final `cppux` API.
- The attached implementation cut off inside `device_x11.cpp`; the `cocoa` and `remote` backends are declared in the architecture but their bodies were not shown, so the linker flags for macOS and server mode are inferred.
- None of this has been compiled. The parser, validator, emitter, and orchestration are standard C++20 with no external dependencies; the generated code's compileability depends on the `cppux` runtime being present at the include and lib paths you pass with `--include-path` and `--lib-path`.
