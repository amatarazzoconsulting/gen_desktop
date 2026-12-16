# gen-desktop 1.0 — Production Manual

**The CPPUX compiler: definitions and scripts in; native components, packages, and bootable images out.**

This edition supersedes all earlier manuals. It adds the dependency contract, board files, interaction profiles, state and connectors, the complete system-library catalog, the plugin mandate, the asset pipeline, and the normative rules that govern every subsystem.

---

## Table of Contents

1. [Purpose and scope](#1)
2. [Installation and verification](#2)
3. [The dependency contract](#3)
4. [Quick start](#4)
5. [Command overview](#5)
6. [`build` — complete option reference](#6)
7. [Utility commands](#7)
8. [`package` — delivery formats](#8)
9. [`image` — bootable OS images](#9)
10. [Build pipeline and exit codes](#10)
11. [Output layout](#11)
12. [The definition language](#12)
13. [Board files](#13)
14. [Interaction profiles](#14)
15. [State, connectors, and durability](#15)
16. [Component kinds](#16)
17. [Script backends and the embedded VM](#17)
18. [CXScript essentials](#18)
19. [Imports and the asset pipeline](#19)
20. [System libraries](#20)
21. [The plugin mandate and component ABI](#21)
22. [Graphics: canvas and draw](#22)
23. [Real-time and audio](#23)
24. [The AI plane](#24)
25. [Context, consent, and biometrics](#25)
26. [Toolchains and architectures](#26)
27. [Font generation](#27)
28. [Boot artifacts and deployment](#28)
29. [Logs and troubleshooting](#29)
30. [Diagnostic reference](#30)
31. [Normative rules](#31)
32. [Appendices](#32)

---

<a name="1"></a>
## 1. Purpose and scope

`gen-desktop` (also installed as `cppux-build`) is a **Python compiler front end**. It reads a **definition** (YAML, `apiVersion: cppux/v1`), **CXScript** sources (`.cx` for desktops, `.ps` for applications, widgets, and services), optional **CXM markup**, and an optional **board file**, and produces a **native C++20 component** plus a self-contained, hash-manifested asset tree. From that build it produces **delivery packages** and **bootable OS images**.

### 1.1 What it does

| Capability | Summary |
|---|---|
| Dual script backend | C++20 (`aot`), bytecode on a VM **embedded in the produced program** (`vm`), or both (`hybrid`) |
| Twelve component kinds | desktop, kiosk, touch grid, embedded, signage, industrial HMI, greeter, dashboard, e-ink, widget, AI desktop, mobile |
| Seven architectures | x86_64, i686, aarch64, armv7, riscv64, ppc64le, s390x |
| Board tailoring | SoC, GPU, panel, touch, modem, audio, sensors, power, kernel, drivers |
| Interaction profiles | pointer, keypad, touch, gamepad, voice, MIDI; focus ring and target sizing |
| State models | local, server-authoritative, hybrid; connectors with offline queues and conflict policy |
| Twenty-eight system libraries | every one a plugin with an identical cross-platform API |
| Standard component ABI | abstract C++ template family plus a stable C ABI, generated both directions |
| Fourteen package formats | native, distro, sandboxed, OS installers, container |
| Bootable images | kernel, initramfs, drivers, session, bootloader, hybrid UEFI+legacy ISO, direct USB |
| Dependency gating | missing tools or components are fatal unless `--download` authorizes acquisition |

### 1.2 What it does not do

It does **not** implement the CPPUX runtime. `libcppux` (and `libcppux-vm` for VM modes) must be present at build time and on the target. It does not fetch the runtime automatically; it reports precisely what is missing.

---

<a name="2"></a>
## 2. Installation and verification

### 2.1 Requirements

| Requirement | Minimum | Notes |
|---|---|---|
| Python | 3.11 | the compiler |
| PyYAML | 6.0 | definition parsing |
| jsonschema | 4.0 | schema validation |
| C++ compiler | GCC 12 / Clang 16 / MSVC 19.30 | C++20; coroutines required for `await` |
| CMake | 3.16 | emitted project files |
| CPPUX runtime | 1.0 | `libcppux`, headers; `libcppux-vm` for `vm`/`hybrid` |
| `fontgen` | any | only when `fonts.fontgen` is present |

### 2.2 Install

```bash
pip install gen-desktop
pip install -e ./gen-desktop      # from source
```

Two console scripts are installed: `gen-desktop` and `cppux-build`. They are identical.

### 2.3 Verify

```bash
gen-desktop --version
gen-desktop --help
gen-desktop doctor
gen-desktop libs list
```

`doctor` reports every registered tool and Python package:

```
host: linux/x86_64   download: disabled
  OK   g++                  /usr/bin/g++
  OK   cmake                /usr/bin/cmake
  MISS fontgen              cppux-fontgen
  MISS xorriso              xorriso
  OK   py:yaml
  OK   py:jsonschema
```

`doctor --download` additionally reports what could be fetched.

---

<a name="3"></a>
## 3. The dependency contract

**Rule:** every external tool, library, and component is verified before the stage that needs it. Missing items are **fatal**. The program never silently skips a stage or emits a partial artifact.

### 3.1 The failure

```
$ gen-desktop build device.yaml --out build
error E920: missing required dependencies for C++ compilation:
  - g++                  install: g++   |   or: --download g++
re-run with --download to fetch automatically, or install the items above.
$ echo $?
10
```

### 3.2 Authorizing acquisition

| Form | Meaning |
|---|---|
| *(omitted)* | downloads disabled; missing items are fatal |
| `--download` | allow every downloadable item |
| `--download a,b,c` | allow only the named items |
| `--download name=URL` | allow `name` and fetch from an explicit URL |
| `--download-from BASE` | fetch `BASE/tools.json`, an index of `{name: {url, sha256}}` |
| `--download-dir DIR` | tool cache root (default `~/.cache/cppux/tools`) |
| `--download-timeout N` | per-request timeout in seconds (default 60) |
| `--allow-insecure` | permit `http://` sources (otherwise E431) |
| `--no-verify` | skip checksum verification (warned) |

Downloads land in `<download-dir>/bin`, are verified against a pinned or index-supplied SHA-256, made executable, and recorded in `<name>.json` with URL, hash, and path.

### 3.3 Python packages

PyYAML and jsonschema are checked **before parsing**. With `--download` they are pip-installed; otherwise **E921** gives the exact `pip install` line.

### 3.4 Components

A `lib:` import not found in the declared plugin paths raises **E401**. If `--download name=URL` supplies a source, the import is promoted to a verified URL acquisition (§19.3). Without a source, **E925** states what to supply.

### 3.5 Registered tools

| Group | Tools |
|---|---|
| Toolchain | `g++`, `clang++`, `cl`, `cmake`, `pkg-config`, `make` |
| Components | `fontgen` |
| Packaging | `dpkg-deb`, `rpmbuild`, `appimagetool`, `flatpak-builder`, `snapcraft`, `makensis`, `wix`, `hdiutil`, `pkgbuild`, `podman` |
| OS image | `xorriso`, `mksquashfs`, `grub-mkimage`, `grub-mkstandalone`, `isohybrid`*, `mkfs.vfat`, `mmd`, `mcopy`, `cpio`, `gzip`, `busybox`, `dracut`*, `dd`, `cage`* |

\* optional: used when present, never fatal when absent.

---

<a name="4"></a>
## 4. Quick start

```yaml
# device.yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: my_desktop, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: shell }
interaction: { pointer: true, keyboard: true, focus_ring: standard, target_min: 44px }
tokens: { color: { primary: "#0078D4", surface: "#F5F5F5" } }
shell:
  taskbar: { position: bottom, height: 48px,
             items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}] }
```

```python
# main.cx
from "lib::ui" import ui
from "material:rounded" import icons:
    sizes = [16, 24, 32]
on boot:
    ui.toast("Desktop ready", icon=icons.check)
```

```bash
gen-desktop lint device.yaml --strict
gen-desktop build device.yaml --out build --verbose
```

On success the binary path is printed and logged. On failure the exit code identifies the stage (§10.2) and `build/cppux.log` holds the full child output.

---

<a name="5"></a>
## 5. Command overview

| Command | Purpose |
|---|---|
| `build` | full pipeline to a native component |
| `fetch` | prefetch URL imports for offline builds |
| `lint` | validate only; CI gate |
| `schema` | emit the JSON Schema for editor integration |
| `migrate` | upgrade an older definition to `cppux/v1` |
| `preview` | headless render to an image |
| `dis` | disassemble a `.cxb` bytecode file |
| `bytecode` | compile one script to `.cxb` |
| `package` | produce delivery packages |
| `image` | produce a bootable OS image |
| `component` | scaffold a C++ component from the abstract template |
| `plugin` | scaffold a plugin project |
| `repo` | manage package repositories |
| `icons` | list or add icon assets |
| `libs` | list system libraries, APIs, and backend status |
| `conform` | run the library conformance suite |
| `doctor` | probe the environment |

Global: `--version`, `--help`.

---

<a name="6"></a>
## 6. `build` — complete option reference

```
gen-desktop build --input FILE [options]
```

### 6.1 Input and validation

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--input` | path | — | definition file (**required**) |
| `--app` | path | — | CXM markup merged into the component |
| `--board` | path | — | board file (§13); merges into `board:` |
| `--profile` | name | — | apply a named profile |
| `--strict` | flag | off | warnings become errors |
| `--report` | `text` \| `json` | `text` | diagnostic format |

### 6.2 Target and backend

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--target` | `auto/linux/windows/macos` | host | target OS |
| `--arch` | §26.2 | `x86_64` or board value | target CPU |
| `--triple` | string | derived | explicit target triple |
| `--role` | `application/shell/appliance` | `application` | who owns the screen |
| `--render` | §16.3 | `auto` | device backend |
| `--controls` | `painted/native/hybrid` | per-OS | native peer policy |
| `--gpu` | `none/gl/vulkan` | `none` or board value | effects pipeline |
| `--host` | `qt/gtk/native` | `native` | host toolkit for boot artifacts |
| `--qpa` | `xcb/wayland/eglfs/linuxfb/offscreen` | — | Qt platform plugin |

### 6.3 Script backend and VM

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--script-mode` | `aot/vm/hybrid` | `aot` | lowering backend |
| `--vm-heap-mb` | int | 16 | heap ceiling per instance |
| `--vm-fuel` | int | 2000000 | opcode budget per handler; 0 unlimited |
| `--vm-stack-depth` | int | 256 | maximum call depth |
| `--vm-sandbox` | `strict/standard/off` | `standard` | capability surface |
| `--vm-allow-source` | flag | off | embed the runtime source parser |
| `--vm-allow-dynamic-import` | flag | off | permit runtime DLL import (capability-gated) |
| `--vm-hot-reload` | flag | off | watch and reload VM scripts |
| `--vm-trace` | flag | off | instruction tracing |
| `--vm-jit` | `off/baseline` | `off` | baseline JIT hook |
| `--strip-bytecode` | flag | off | drop debug and name tables |

### 6.4 Toolchain

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--compiler` | binary | `g++` | `g++`, `clang++`, `cl`, `clang-cl`, or a cross driver |
| `--linker` | binary | driver | linker override |
| `--std` | string | `c++20` | language standard |
| `--opt` | `O0/O1/O2/O3/Os` | `O2` | optimization |
| `--lto` | flag | off | link-time optimization |
| `--sanitize` | name (repeatable) | — | `-fsanitize=...` |
| `--toolchain` | path | — | CMake toolchain file |
| `--sysroot` | path | — | cross sysroot |
| `--include-path` | dir (repeatable) | — | header search (**additive**) |
| `--lib-path` | dir (repeatable) | — | library search (**additive**) |
| `--jobs` | int | cores | parallelism hint |

### 6.5 Output

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--out` | dir | `./build` | output root |
| `--bin-dir` | dir | `<out>/bin` | binary directory |
| `--resources-dir` | dir | `<out>/resources` | asset directory |
| `--plugins-dir` | dir | `<out>/bin/plugins` | plugin directory |
| `--runtime-root` | path | `@exe/resources` | baked runtime resource root |
| `--asset-mode` | `copy/move` | `copy` | materialization behavior |
| `--app-mode` | `inprocess/module` | `inprocess` | use `module` for third-party isolation |

### 6.6 Paths, downloads, offline

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--plugin-path` | dir (repeatable) | — | binary import search (replaces config) |
| `--asset-path` | dir (repeatable) | — | image and wav search (replaces config) |
| `--cache-dir` | dir | `~/.cache/cppux` | download and Material cache |
| `--offline` | flag | off | no network; cache only |
| `--max-download` | size | `64M` | per-download cap |
| `--lockfile` | path | `cppux.lock.json` | reproducibility lock |
| `--download*` | §3.2 | disabled | dependency acquisition |

### 6.7 Icons and fonts

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--icon-style` | `filled/outlined/rounded/sharp` | `filled` | Material style |
| `--icon-fill` | `#RRGGBB` | tintable | bake a fixed fill (BGRA) instead of A8 |
| `--icon-sizes` | list | `16,24,32` | raster sizes (DPI buckets) |
| `--material-offline` | flag | off | cache and vendored icons only |
| `--material-tag` | tag | pinned | icon set release |
| `--font-system` | `ttf/bitmap/native/builtin` | auto | runtime font source |
| `--fontgen` | binary | `fontgen` | bitmap font generator |

### 6.8 Widget placement

| Option | Value | Meaning |
|---|---|---|
| `--widget-layer` | `desktop/normal/overlay` | overrides `widget.layer` |
| `--widget-anchor` | anchor name | overrides `widget.anchor` |
| `--widget-size` | `WxH` | overrides `widget.size` |
| `--widget-instance` | name | instance key for persistence |

### 6.9 Boot and diagnostics

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--boot` | `autostart/systemd/kiosk/boot2qt/none` | `none` | deployment artifact |
| `--restart` | `on-failure/always/no` | `on-failure` | systemd restart policy |
| `--verbose` | flag | off | echo child output to stderr |
| `--log` | path | `<out>/cppux.log` | log file |

### 6.10 Precedence

**CLI > board file > configuration > defaults.** `--include-path` and `--lib-path` are additive; `--plugin-path` and `--asset-path` replace. A board file supplies arch, CPU flags, GPU API, and display geometry unless explicitly overridden.

---

<a name="7"></a>
## 7. Utility commands

### 7.1 `fetch`

```bash
gen-desktop fetch device.yaml [--cache-dir DIR] [--offline] [--lockfile FILE] [--download...]
```

Parses every script, collects URL imports, populates the cache and lockfile. A later `build --offline` needs no network.

### 7.2 `lint`

```bash
gen-desktop lint device.yaml [--strict] [--report text|json]
```

Schema and semantic validation only. Exit 0 or 1.

### 7.3 `schema`

```bash
gen-desktop schema > cppux-v1.schema.json
```

JSON Schema (2020-12) for editor completion and inline errors.

### 7.4 `migrate`

```bash
gen-desktop migrate old_desktop.yml
```

Inserts `apiVersion`, infers `kind`, renames `targets` to `target` and `desktop_shell` to `shell`.

### 7.5 `preview`

```bash
gen-desktop preview device.yaml out.png [--at ISO8601] [--state NAME] [--offline] [--widget-size WxH]
```

Headless render. `--at` freezes time for deterministic golden images; `--state` selects a declared variant.

### 7.6 `dis` and `bytecode`

```bash
gen-desktop dis module.cxb
gen-desktop bytecode apps/notes.ps -o notes.cxb [--strip]
```

### 7.7 `component`

```bash
gen-desktop component netinfo --kind service --from-import lib:cppux-netinfo --out ./scaffold
```

Scaffolds a C++ component from the abstract template (§21). Kinds: `plugin`, `service`, `widget`, `source`. `--from-import` accepts a file or the declaration text; signatures become the method table.

### 7.8 `libs` and `conform`

```bash
gen-desktop libs list                     # all 28 libraries, level, capability, backend
gen-desktop libs show telephony           # full API and platform matrix
gen-desktop conform --target linux        # run the conformance suite (§21.6)
gen-desktop conform --lib net --target windows
```

### 7.9 `plugin`, `repo`, `icons`, `doctor`

```bash
gen-desktop plugin new myplugin
gen-desktop repo add https://apps.example.com/repo
gen-desktop repo list | verify
gen-desktop icons list | add brand.svg
gen-desktop doctor [--download]
```

---

<a name="8"></a>
## 8. `package` — delivery formats

```bash
gen-desktop package device.yaml --format deb --format appimage --arch x86_64 \
    --maintainer "You <you@example.com>" --out build
```

Requires a completed build (`build/bin` must exist, else **E900**). `--format` repeats; each format's tools are gated.

| Format | Output | Required tool | Notes |
|---|---|---|---|
| `cxpkg` | `.cxpkg` | — | bin + resources + manifest |
| `tar` | `.tar.gz` | — | includes `deploy/` when present |
| `zip` | `.zip` | — | portable archive |
| `deb` | `.deb` | `dpkg-deb` | control, `/usr/bin`, `/usr/share/<name>`, unit |
| `rpm` | `.spec` + build | `rpmbuild` | spec generated then built |
| `appimage` | `.AppImage` | `appimagetool` | AppDir, AppRun, `.desktop` |
| `flatpak` | manifest + build | `flatpak-builder` | Wayland/X11/OpenGL portals |
| `snap` | `snapcraft.yaml` + build | `snapcraft` | strict confinement, plugs |
| `nsis` | `-setup.exe` | `makensis` | install dir, shortcut, uninstaller |
| `msi` | `.wxs` + build | `wix` | WiX product |
| `macapp` | `.app` | — | Info.plist, MacOS, Resources |
| `dmg` | `.dmg` | `hdiutil` | wraps the `.app` |
| `pkg` | `.pkg` | `pkgbuild` | installs to `/Applications` |
| `oci` | container image | `podman` | Dockerfile + build |

Other options: `--out`, `--arch`, `--maintainer`, `--sign`, `--repo`, plus the `--download` family. Distro architecture names are mapped automatically (`x86_64` to `amd64`, `aarch64` to `arm64`, `armv7` to `armhf`, and so on).

---

<a name="9"></a>
## 9. `image` — bootable OS images

```bash
gen-desktop image device.yaml --board boards/counter-rk3588.yaml \
    --boot-mode both --media iso --image-mode appliance --out out/iso
```

### 9.1 Options

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--board` | path | — | board file; supplies kernel, DTB, drivers |
| `--boot-mode` | `uefi/legacy/both` | `both` | firmware support |
| `--media` | `iso/usb` | `iso` | output medium |
| `--image-mode` | `live/installer/appliance` | `live` | boot behavior |
| `--bootloader` | `grub/systemd-boot/limine` | `grub` | bootloader |
| `--kernel-source` | path | board value | build kernel from source |
| `--kernel-config` | path | defconfig | kernel `.config` |
| `--kernel-package` | name | `linux-image-amd64` | distro kernel instead |
| `--usb-device` | `/dev/sdX` | — | write directly (destructive) |
| `--jobs` | int | 4 | kernel build parallelism |
| `--arch`, `--out`, `--verbose`, `--download...` | | | as elsewhere |

### 9.2 Pipeline

| Stage | Action |
|---|---|
| kernel | build `bzImage`/`Image` and modules (DRM, KMS, evdev, USB, initrd, EFI stub, devtmpfs), or extract a distro kernel; apply board defconfig, DTB, fragments |
| drivers | fetch and extract board-selected groups: `mesa`, `drm`, `input`, `firmware`, `wifi`, `audio`, plus board-specific firmware |
| payload | copy binary to `/usr/bin`, resources to `/usr/share/<name>`, write session entry and `session.sh` |
| initramfs | dracut when available; otherwise busybox initramfs with cpio and gzip; early-boot assets included here |
| install | write `/etc/cppux/install.json` (hostname, locale, timezone, keyboard, user and groups, disk, filesystem, encryption, ESP size, packages, post-install, confirmation) and a firmware-detecting installer |
| bootloader | GRUB menu (live and install), systemd-boot entries, or limine config |
| iso | squashfs rootfs (zstd); FAT ESP with `BOOTX64.EFI` or `BOOTAA64.EFI`; GRUB BIOS `core.img` plus `cdboot.img`; `xorriso` El Torito plus UEFI; `isohybrid --uefi` when present |
| usb | `dd` the hybrid image, or emit `write-usb.sh` when no device is given |

### 9.3 Session integration

`role: shell` with `render: drm` runs the component directly on KMS with no display server. Otherwise it runs under a compositor (`image.compositor`, default `cage`).

### 9.4 Firmware selection

`--boot-mode both` produces a hybrid image. The installer detects firmware at runtime through `/sys/firmware/efi` and installs the matching bootloader.

---

<a name="10"></a>
## 10. Build pipeline and exit codes

### 10.1 Stages

Each writes a `# ===== name =====` log section.

1. **deps** — Python packages, then stage tools
2. **load** — YAML, overlays, board merge, profiles, tokens, CLI overrides
3. **validate** — schema and semantics
4. **parse** — lex, parse, analyze every `.cx` and `.ps`
5. **acquire** — resolve local imports; download and verify URL imports
6. **materialize** — icons, images, sounds, plugins into the tree
7. **emit** — ABI header, bridges, host registry, C++ or embedded bytecode, CMake, manifests
8. **fontgen** — only when `fonts.fontgen` is present
9. **compile** — driver invocation
10. **boot** — deployment artifacts
11. **done** — binary path logged and printed

### 10.2 Exit codes

| Code | Meaning | Log section |
|---|---|---|
| 0 | success | `done` |
| 1 | parse or validation error | `load` / `validate` / `parse` |
| 2 | command-line error | usage on stderr |
| 4 | compiler or linker failure | `compile` |
| 5 | fontgen failure | `fontgen` |
| 6 | asset processing failure | `materialize` |
| 7 | acquisition failure | `acquire` |
| 8 | package or image failure | `package` / `image:*` |
| 9 | VM runtime fault | runtime |
| 10 | missing dependency | `deps` |

### 10.3 Partial output

Earlier stages keep their files. After a compile failure the generated C++ is inspectable and the exact command line is in the log; copy the `CMD` line and run it in `--out` to reproduce.

---

<a name="11"></a>
## 11. Output layout

```
<out>/
  gen/
    app.cpp                    entry point, identical across OSes
    host_registry.cpp          shared host bindings for AOT and VM
    imports.inc                include list
    imports/<name>.hpp         generated bridges
    imports_load.cpp           loader
    abi/component.hpp          standard abstract template
    <name>.cpp, app_<n>.cpp    AOT-lowered scripts
    vm/<name>_bc.cpp           embedded bytecode arrays
    vm_boot.cpp                VM instantiation inside main()
    vm_config.json
  resources/
    icons/  images/  sounds/  fonts/
    manifest.json              origin, license, sha256, bytes per asset
    component.json             name, version, kind, mode, arch, driver, board
    NOTICE                     third-party licenses
  bin/
    <name>(.exe)
    plugins/*.so|dll|dylib
  deploy/                      systemd unit, .desktop, launch.sh
  package/                     delivery artifacts
  image/                       kernel, initramfs, rootfs, ISO or USB
  CMakeLists.txt               rebuildable without Python
  toolchain.cmake              when cross-compiling
  cppux.log
```

The generated tree rebuilds with CMake alone: no Python, no network.

---

<a name="12"></a>
## 12. The definition language

YAML, `apiVersion: cppux/v1`. **Unknown keys are errors. Tabs are errors.** Scalars carry units (`48px`, `300ms`, `12pt`, `50%`). `$token.path` references resolve against `tokens:`.

### 12.1 Top-level sections

| Section | Required | Purpose |
|---|---|---|
| `apiVersion` | yes | `cppux/v1` |
| `metadata` | yes | name, version, description |
| `kind` | yes | one of twelve kinds |
| `extends` | no | overlay chain, deep merge |
| `profiles` | no | named overrides; list strategies `replace/append/by_name` |
| `tokens` | no | color, space, font |
| `scripts` | no | string or `{source, mode, sandbox, fuel}` |
| `board` | devices | SoC and hardware description (§13) |
| `interaction` | recommended | input model and target sizing (§14) |
| `state` | no | persistence, durability, connector (§15) |
| `target` | no | platform, arch, render, role, controls, gpu, font_system, script_mode |
| `vm` | no | heap, fuel, stack, sandbox, source, dynamic import, hot reload, trace, jit |
| `build` | no | compiler, standard, optimization, include, lib, link, arch, lto, sanitize |
| `paths` | no | compile-time search and baked runtime paths |
| `shell` | shell | taskbar, launcher, workspaces, keybindings, protocol, presentation, fallback |
| `windows` | no | focus_policy, workspaces, defaults, rules |
| `mobile` | mobile | status bar, navigation, drawer, quick settings, reach, haptics |
| `sources` | no | data feeds: plugin, method, interval, watch, detail |
| `widgets` | no | widget instances with bind and on_* |
| `applications` | no | bundled `.ps` apps and storage/launcher/menu config |
| `icons` | no | set, style, sizes, extra |
| `fonts` | no | system, fontgen |
| `audio` | DAW | backend, rate, block, rt_priority |
| `accessibility` | no | screen_reader, reduce_motion, high_contrast |
| `security` | sensitive | at_rest, key derivation, envelope, rotation, audit |
| `context` | tailoring | providers and biometric policy (§25) |
| `capabilities` | no | grants and allow-lists |
| `repositories` | no | package sources |
| `policy` | no | install limits |
| `installer` | no | auto_update, channel |
| `copilot` | AI | endpoints, transport, auth, TLS, policy, speech |
| `widget` | widget | id, size, anchor, layer, persistence, instances |
| `package` | no | formats, app_id, maintainer |
| `image` | no | boot, media, mode, bootloader, kernel, drivers, install |
| kind sections | per kind | kiosk, grid, embedded, signage, hmi, greeter, dashboard, eink |

### 12.2 `paths`

```yaml
paths:
  plugins: [./vendor/plugins]
  assets:  [./assets]
  cache:   ~/.cache/cppux
  runtime:
    resource_root: "@exe/resources"
    plugin_dirs:   ["@exe/plugins"]
```

Runtime paths must be `@exe`-relative or explicit absolute (**E421**). Imports resolved outside declared search paths are **E420**.

### 12.3 `windows`

```yaml
windows:
  focus_policy: click_to_focus
  workspaces: 4
  defaults:
    decorated: true
    resizable: true
    placement: center
    close_action: quit          # quit | hide | minimize
    start: normal               # normal | minimized | maximized | hidden
    animations: { open: fade_scale_150ms, close: fade_120ms }
  rules:
    - match: { class: "cppux-panel" }
      set: { decorated: false, always_on_top: true, skip_taskbar: true,
             sticky: true, blur_behind: 12px, opacity: 0.95 }
    - match: { class: "daw-mixer" }
      set: { ai: false }
```

Behavior keys: decorated, resizable, size/min/max, always_on_top, fullscreen, placement, opacity, blur_behind, skip_taskbar, sticky, modal, close_action, start, click_through, dpi, workspace, tiling/snap, animations, ai. Shell-only keys in application role produce **W211**.

### 12.4 `capabilities`

```yaml
capabilities:
  system.run: { allow: [git, /usr/bin/*], deny_shell: true }
  fs.write: true
  net.connect: false
  ai: true
  speech: true
  telephony: true
  camera: false
  biometrics: false
  vault.write: true
  crypto: true
  midi: true
  audio: true
  serial: true
  dynamic_import: false
```

The import set is the sandbox; capabilities bound it. Enforcement is compile-time (E310–E312, E712–E714) and runtime.

### 12.5 `policy` and `repositories`

```yaml
repositories:
  - { name: corp, url: "https://apps.example.com/repo", pinned: true, signing_key: ./keys/corp.pub }
policy:
  source_lock: single
  max_programs: 50
  allow_kinds: [productivity, utilities]
  require_signature: true
  allow_external_script: false
```

---

<a name="13"></a>
## 13. Board files

A device is a specific board, not "Linux on ARM". The board file describes the hardware and drives four things: compile flags, kernel configuration and device tree, driver selection into the image, and runtime geometry.

```yaml
# boards/counter-rk3588.yaml
board:
  id: rockchip-rk3588
  soc: rk3588
  arch: aarch64
  cpu_flags: ["-march=armv8.2-a"]
  gpu:     { vendor: mali, model: g610, driver: panfrost, api: gl }
  display:
    connector: DSI-0
    panel: innolux-p120
    width: 1080
    height: 1920
    dpi: 220
    refresh_hz: 60
    rotation: 90
    safe_area: { top: 0, bottom: 0, left: 0, right: 0 }
  touch:   { controller: gt911, bus: i2c, points: 5 }
  modem:   { stack: modemmanager, protocol: mbim, device: /dev/cdc-wdm0 }
  audio:   { card: rk3588-es8316, ucm: ES8316, rate: 48000, block: 256 }
  sensors: [accel, ambient]
  power:   { battery: rk817, thermal_zones: [soc] }
  kernel:
    defconfig: rockchip_linux_defconfig
    dtb: rockchip/rk3588-counter.dtb
    fragments: [cppux-appliance.config]
  drivers: [mesa-panfrost, gt911, mbim, alsa-ucm-conf]
```

### 13.1 Field reference

| Field | Type | Effect |
|---|---|---|
| `id`, `soc` | string | recorded in `component.json` and the image manifest |
| `arch`, `cpu_flags` | string, list | compile and link flags |
| `gpu` | map | selects `--gpu` default and the Mesa driver package |
| `display` | map | DPI, refresh, rotation, safe areas; drives icon buckets and layout tokens |
| `touch` | map | controller driver and maximum touch points |
| `modem` | map | ModemManager stack and QMI/MBIM protocol |
| `audio` | map | ALSA card, UCM profile, rate, block size |
| `sensors` | list | enabled sensor backends |
| `power` | map | battery driver and thermal zones |
| `kernel` | map | defconfig, DTB, config fragments |
| `drivers` | list | packages extracted into the image rootfs |

### 13.2 Usage

```bash
gen-desktop build phone.yaml --board boards/pocket-sm8550.yaml --out out/pocket
gen-desktop build phone.yaml --board boards/pocket-rk3588.yaml --out out/pocket-rk
gen-desktop image phone.yaml --board boards/pocket-sm8550.yaml --media usb --out out/pocket
```

The same definition builds for two boards by swapping the board file. Scripts never change. Unsupported board/platform combinations are **E222**; a missing DTB or defconfig is **E913**.

---

<a name="14"></a>
## 14. Interaction profiles

The interaction block is how ten devices feel different while sharing one codebase.

```yaml
interaction:
  pointer: true          # mouse or trackpad
  keyboard: true
  keypad: false          # numeric keypad only, no pointer
  touch: false
  gamepad: false
  voice: false
  midi: false
  focus_ring: standard   # standard | high_contrast | ten_foot | none
  target_min: 44px       # minimum hit target
  timeout_s: 0           # inactivity lock; 0 disables
```

### 14.1 Field reference

| Field | Default | Meaning |
|---|---|---|
| `pointer` | true | pointer input and cursor visibility |
| `keyboard` | true | key events delivered |
| `keypad` | false | numeric entry device present |
| `touch` | false | touch and gesture events |
| `gamepad` | false | pad navigation events |
| `voice` | false | speech capture and prompts |
| `midi` | false | MIDI event delivery |
| `focus_ring` | standard | visual focus treatment |
| `target_min` | 44px | validator warns on smaller interactive targets (**W140**) |
| `timeout_s` | 0 | inactivity lock; appliances usually 30–90 |

### 14.2 Recommended profiles

| Device | pointer | touch | keypad | gamepad | focus_ring | target_min |
|---|---|---|---|---|---|---|
| Workstation | yes | no | no | no | standard | 44px |
| Bank terminal | no | optional | yes | no | high_contrast | 72px |
| Game console | no | no | no | yes | ten_foot | 120px |
| Factory panel | no | yes | no | no | high_contrast | 88px |
| Patient intake | no | yes | no | no | high_contrast | 88px |
| Signage | no | no | no | no | none | — |
| Phone | no | yes | no | no | none | 56px |
| Field tablet | no | yes | no | no | high_contrast | 72px |

Disabling `pointer` also disables the cursor and turns on focus navigation; `ui.focus_next()`, `ui.focus_prev()`, `ui.focus_row(n)`, and `ui.activate_focused()` become the primary navigation API.

---

<a name="15"></a>
## 15. State, connectors, and durability

### 15.1 Persistence models

| Model | Authority | Local data | Use |
|---|---|---|---|
| `local` | device | full | offline tools,单机 appliances |
| `server` | server | none or cache only | banking, health, managed labs |
| `hybrid` | server, local queue | cache plus queue | field work, roaming profiles |

### 15.2 Definition

```yaml
state:
  persistence: server
  durability: revisioned          # simple | revisioned | append_only
  retention_years: 25
  connector:
    endpoint: "wss://ledger.example/state"
    cache: ~/.cache/ledger        # or 'none' to forbid local retention
    sync: on_change               # on_change | on_reconnect | interval | manual
    interval: 60s
    conflict: manual              # manual | last_write | server_wins
    offline: read_write_queue     # deny | read_only | read_write_queue
    resume: true                  # long editing sessions survive disconnects
```

### 15.3 Semantics

- **`cache: none`** forbids any local retention. The device becomes unusable offline by design; `offline: deny` matches.
- **`offline: read_write_queue`** accepts edits without connectivity and replays them on reconnect.
- **`durability: revisioned`** keeps an append-only revision history; commits carry a base revision and are rejected on concurrent movement, surfaced as a conflict dialog.
- **`conflict: manual`** never silently overwrites. The application must present a choice.
- **`resume: true`** preserves an editing session across disconnect, suspend, and restart.

### 15.4 Events

| Event | Fires when |
|---|---|
| `connector.offline` | link lost |
| `connector.online` | link restored |
| `connector.synced(n)` | n records replayed |
| `connector.conflict(c)` | base revision moved or divergent edit |

### 15.5 Security block

For sensitive records:

```yaml
security:
  at_rest: aes-256-gcm
  key_derivation: pbkdf2-sha256
  iterations: 600000
  envelope: true            # per-record data key wrapped by a master key
  rotation_days: 90
  audit: append_only
```

Envelope encryption means each commit uses a fresh data key wrapped by the master key; rotation re-wraps data keys without re-encrypting payloads.

---

<a name="16"></a>
## 16. Component kinds

| Kind | Role | Purpose |
|---|---|---|
| `full_desktop` | shell / application | taskbar, launcher, window management, widgets |
| `kiosk` | appliance | one locked application, idle return, pinned exit |
| `touch_grid` | appliance | paginated tile grid, swipe or pad navigation |
| `embedded` | appliance | sensors, relays, bounded numeric control |
| `signage` | appliance | zones, schedule, watchdog |
| `industrial_hmi` | appliance | tags, trends, alarms over Modbus/CAN/OPC-UA |
| `greeter` | shell-adjacent | login and lock; PAM or PIN |
| `dashboard` | application | data-dense tiles, live sources |
| `eink_panel` | appliance | partial refresh, 1-bit, no animation |
| `widget` | application | chromeless, anchored, persistent gadget |
| `ai_desktop` | shell | AI-supplied layout with a static fallback |
| `mobile` | shell | phone shell: status bar, gestures, drawer, quick settings |

### 16.1 Kind sections

| Kind | Keys |
|---|---|
| `kiosk` | primary_app, home_url, hide_taskbar, hide_cursor, idle_return_seconds, pin_exit |
| `grid` | columns, rows, tile_gap_px, paging, swipe, tile_shape |
| `embedded` | device_model, min_temp_c, max_temp_c, step_c, sensors[], relays[], refresh_ms, has_touch |
| `signage` | zones[], playlist, schedule[], watchdog |
| `hmi` | protocol, endpoint, tags[], trends[], alarms[] |
| `eink` | controller, resolution, refresh, full_refresh_every, dither |
| `widget` | id, title, size, min_size, max_size, anchor, margin, layer, click_through, show_in_taskbar, resizable, snap_grid, frame_ms, persist, instances, theme_follow, config |
| `mobile` | status_bar, navigation, drawer, quick_settings, reach, haptics, always_on_display, rotation |

### 16.2 Roles

| Role | Linux | Windows / macOS |
|---|---|---|
| `application` | client window | native window plus desktop services |
| `shell` | real desktop (WM, layer-shell, DRM) | rejected (**E210**) |
| `appliance` | locked fullscreen | locked fullscreen |

### 16.3 Render backends

`auto, x11, wayland, win32, cocoa, qt, gtk, drm, headless, remote, eink`.

Linux-only backends on Windows or macOS are **E201**. Qt and GTK are hosts *beneath* the cppux UI library; application code never includes their headers.

---

<a name="17"></a>
## 17. Script backends and the embedded VM

| Mode | Scripts become | VM linked | Use |
|---|---|---|---|
| `aot` | C++20, compiled in | no | production desktops, appliances, widgets |
| `vm` | bytecode arrays inside the binary | yes | hot reload, user scripts, sandboxed extension |
| `hybrid` | main to C++; marked scripts to bytecode | yes | fast core, extensible periphery |

```yaml
scripts:
  - { source: main.cx, mode: aot }
  - { source: student.cx, mode: vm, sandbox: strict, fuel: 300000 }
```

### 17.1 The VM is inside the program

`vmgen` emits `gen/vm/<name>_bc.cpp` holding the bytecode as a `const uint8_t[]`, and `gen/vm_boot.cpp` which constructs a `cppux::vm::VM`, adds modules, binds the host registry, registers events, and attaches it to the application before `app.run()`. There is **no external interpreter**.

### 17.2 Bytecode

Container `CXB1`: constant pool, name pool, import table, function table, event table, visitor table, code. Stack machine with indexed locals, closure cells for `nonlocal`, and `AWAIT` suspending a frame that the host trampoline resumes on the UI loop. Inspect with `gen-desktop dis`.

### 17.3 Safety

Fuel budget, call-depth cap, heap ceiling, and sandbox level bound every handler. Exceeding a limit raises a catchable VM error (E801–E806), never a hang. `--vm-allow-source` requires a sandbox (**E331**); dynamic import requires the capability (**E332**).

---

<a name="18"></a>
## 18. CXScript essentials

Python-like surface, one dynamic type, compiled ahead of time.

```python
from "lib::ui" import ui
from "lib:cppux-netinfo" import netinfo:
    def networks() -> array
    def connect(ssid: str, key: str) -> bool callback done(ok, err)

def signal(p):
    if p > 66:
        return "full"
    elif p > 33:
        return "medium"
    else:
        return "low"

visit netinfo.networks() as net:
    ui.menu.item(net.ssid)
    on update: ui.menu.refresh(net.ssid)
    on remove: ui.menu.remove(net.ssid)

on create:
    try:
        ok, err = await netinfo.connect("Cafe", key)
        ui.toast("Connected" if ok else err)
    except as e:
        ui.toast(f"Network error: {e}")
    finally:
        ui.set("#busy", value=False)
```

**Statements:** `def`, `on`, `visit`, `if/elif/else`, `while`, `for`, `match/case`, `try/except/finally`, `return`, `pass`, `break`, `continue`, `global`, `nonlocal`, assignment including tuple unpack and augmented forms.

**Operators:** `+ - * / % ** //`, chained comparisons, `and or not`, `in / not in`, `??`, `?.`, ternary `a if c else b`, f-strings.

**Events:** desktop lifecycle (`boot, shutdown, restart, login, logout, lock, unlock`) is Linux shell only; application events (`create, close, resize, activate, deactivate, suspend, resume, key, drop, show, hide, theme.change`) and ambient events (`idle, tick, net.change, device.add/remove, power.low, connector.*`) work everywhere; device events (`gesture, gamepad, midi.*`, `sensors.*`, `telephony.*`) require the matching interaction flag and capability.

---

<a name="19"></a>
## 19. Imports and the asset pipeline

### 19.1 Schemes

| Scheme | Kind | Loading |
|---|---|---|
| `lib::name` | system library plugin | verified load, static or shared |
| `lib:name` | external C ABI plugin | verified dynamic load |
| `https://...` | URL acquisition | download, verify, extract, classify |
| `material:style` | icon library | fetch, style, rasterize |
| `image:path` | picture | decode and convert |
| `wav:path` | sound | validate PCM |
| `application:path.ps` | application | compile and link |

### 19.2 Resolution and tree shaking

The compiler walks every script and markup file and collects references. The shipped icon set is the union of explicit `names:` and every `icons.*` or `material/*` reference. A 300-icon library with 12 references produces a 12-entry atlas; the name map still covers the declared set so typos fail at build time.

| Format | 16 px | 24 px | 32 px | 60 icons at 3 sizes |
|---|---|---|---|---|
| A8 coverage, tintable | 256 B | 576 B | 1 KiB | about 110 KiB |
| BGRA, baked color | 1 KiB | 2.3 KiB | 4 KiB | about 440 KiB |

Ship A8 and tint from tokens. Bake BGRA only for a fixed brand color that never themes.

### 19.3 URL acquisition

```
resolve -> lockfile -> cache hit? -> download (HTTPS, timeout, size cap)
        -> SHA-256 verify -> traversal-guarded extract -> classify
        -> operate -> materialize -> update cppux.lock.json
```

Rules: `http://` needs `--allow-insecure` (E431); URL `lib` imports must pin `sha256` (E430); offline cache miss is E432; archive traversal is E433; oversize is E434.

A `.cxpkg` bundle is a zip with `cxmanifest.json` describing contents, so one URL can supply images, sounds, icons, and plugins together.

### 19.4 Transformation

| Kind | Transformation |
|---|---|
| icons | SVG path parse, flatten, 4x supersampled scanline fill, A8 or BGRA atlas per style and size, `map.json` |
| images | decode or convert to BGRA with header; mip chain when GPU is enabled |
| sounds | validate 16-bit PCM mono or stereo, copy |
| fonts | `fontgen` bitmap families at declared sizes with the chosen filter |

### 19.5 Materialization and manifest

```json
{
  "name": "icons", "kind": "icons", "style": "rounded",
  "sizes": [16, 24, 32], "source": "material:rounded",
  "material_tag": "v1.0.0", "license": "Apache-2.0",
  "sha256": "9f2c...", "bytes": 112640
}
```

The manifest is the audit trail: origin, license, hash, and byte cost for every asset. Material icons emit a NOTICE file.

### 19.6 Three routes into the image

| Route | Location | Use |
|---|---|---|
| package | `/usr/share/<name>/` | desktop applications, package-manager updates |
| root filesystem | squashfs in the ISO or device image | appliances, kiosks, phones |
| initramfs | inside the initial ramdisk | assets needed before root mounts (boot splash, early UI) |

### 19.7 Budgets

| Device class | Asset budget | Technique |
|---|---|---|
| Phone | 2–6 MB | two icon sizes, A8 only, zstd squashfs |
| Kiosk | 5–20 MB | larger hero art, one sound, fewer sizes |
| Embedded HMI | under 1 MB | bitmap fonts, `nearest`, 8–12 icons |
| Desktop | 10–40 MB | full icon set, multiple themes |

Trim sizes first, then icon count, then switch BGRA to A8, then compress harder.

---

<a name="20"></a>
## 20. System libraries

Twenty-eight libraries in six groups. **Every one is a plugin** (§21). Every library implements `available()`, `caps()`, `backend()`, and `version()`.

### 20.1 Foundation (L0) — required everywhere

| Library | API |
|---|---|
| **system** | `os_info()`, `computer()`, `hostname()`, `uptime()`, `env(name)`, `cpu_percent()`, `memory()`, `tasks()`, `spawn(exe,args,cwd,env,track)`, `run(...)` *async*, `detach(exe,args)` |
| **time** | `now(fmt)`, `parts()`, `date()`, `monotonic()`, `timezone()`, `format(ts,fmt)`, `parse(s,fmt)`, `sleep(ms)` *async*, `timer(interval,fn)` |
| **math** | `sqrt pow abs floor ceil round trunc sign sin cos tan asin acos atan atan2 log log10 exp hypot fmod min max clamp lerp random seed is_nan`; constants `pi e tau inf nan` |
| **fs** | `volumes()`, `usage(p)`, `list(p)`, `stat(p)`, `exists(p)`, `read_text(p)`, `write_text(p,d)`, `read_bytes(p)`, `write_bytes(p,h)`, `mkdir remove rename copy`, `watch(p)`, `home()`, `temp_dir()` |
| **ui** | constructors: window, column, row, grid, stack, flow, scroll, spacer, label, button, textfield, toggle, checkbox, radio_group, slider, image, panel, menu, popover, canvas, copilot, gauge, trend_chart, sparkline, table, tree_view, tabs, toast_host, on_screen_keyboard, pin_pad. Operations: `add remove set get show hide toggle focus tween safe_area semantics render cite toast confirm prompt dialog config instance ai reduce_motion on`, `menu.*`, `launcher.*`, `focus_next focus_prev focus_row activate_focused` |
| **apps** | `list()`, `launch(id)`, `recent()`, `categories()`, `running()`, `terminate(id)`, `info(id)`, `back()` |
| **audio** | `play(sound,volume,loop)`, `stop(h)`, `volume()`, `set_volume(v)`, `devices()`, `output_device(id)` |
| **net** | `status()`, `online()`, `metered()`, `interfaces()`, `wireless_state()`, `networks()`, `connect(ssid,key)` *async*, `disconnect()` |

### 20.2 Desktop integration (L1)

| Library | API |
|---|---|
| **session** | `current_user()`, `start(user)`, `lock()`, `logout()`, `tray(icon,on_click)`, `autostart(bool)`, `single_instance(id)`, `idle()` |
| **display** | `monitors()`, `primary()`, `set_rotation(deg)`, `brightness()`, `set_brightness(v)` |
| **input** | `devices()`, `gestures(bool)`, `pointer_enable(bool)`, `keyboard_layout()`, `pointer_warp(x,y)` |
| **clipboard** | `read_text()`, `write_text(s)`, `read_image()`, `write_image(h)`, `formats()` |
| **notify** | `send(title,body,icon,actions)`, `close(h)`, `on action` |
| **installer** | `search(q)`, `info(name)`, `install(name)`, `remove(name)`, `update(name)`, `download(name)`, `list()`, `channels()` — all async where networked |
| **auth** | `pam(service)` *async*, `verify_pin(pin)` *async*, `biometric(prompt)` *async*, `session_valid()`, `enroll(template)` |

### 20.3 Data and intelligence (L1/L3)

| Library | API |
|---|---|
| **vault** | `search(q)`, `read(p)`, `write(p,d)`, `stat(p)`, `list(prefix)`, `hydrate(p)`, `evict(p)`, `pin(p)`, `unpin(p)`, `sync()`, `index_status()` |
| **ai** | `send(prompt)`, `edit(kind,text,scope)`, `confirm(id,verb,args)`, `cancel()`, `enable(bool)`, `enabled()`; events `on_text on_ui on_citation on_tool` |
| **speech** | `wake_word(phrase)`, `listen()`, `stop_listening()`, `speak(text,voice)`, `stop_speaking()`, `barge_in(bool)`, `voices()` |
| **crypto** | `derive(pass,salt,iters)`, `encrypt(key,data)`, `decrypt(key,nonce,ct,tag)`, `hash(alg,data)`, `random_bytes(n)`, `sign(key,data)`, `verify(key,data,sig)` |

### 20.4 Device (L2)

| Library | API |
|---|---|
| **power** | `percent()`, `state()`, `time_remaining()`, `profile()`, `set_profile(p)`, `thermal()`, `suspend_allowed()` |
| **sensors** | `list()`, `read(name)`, `watch(name,interval)` |
| **haptics** | `tap()`, `impact(strength)`, `pattern(array)`, `cancel()`, `available()` |
| **telephony** | `signal()`, `state()`, `dial(number)`, `answer()`, `hangup()`, `dtmf(d)`, `sms_send(to,text)`, `data_state()` |

### 20.5 Media and instruments (L2/L3)

| Library | API |
|---|---|
| **camera** | `devices()`, `open(id,opts)`, `frame()`, `close()`, `available()` |
| **vision** | `count(frame)`, `enroll(template)`, `match(frame)`, `detect(frame,model)` |
| **midi** | `ports()`, `open(port)`, `send(bytes)`, `note_on note_off cc pitch_bend clock`, `learn(target)` |
| **gfx** | `path_new()`, `move_to line_to cubic_to arc close`, `bounds(p)`, `to_svg(p)`, `contains(p,x,y)`, `area(p)`, `rasterize(p,size,ss,rgb)`, `render_async(...)`, `save_png(bmp,path)` |

### 20.6 Industrial (L3)

| Library | API |
|---|---|
| **serial** | `ports()`, `open(port,baud)`, `write(h,bytes)`, `read(h,n)`, `close(h)`, `modbus_tcp(endpoint)`, `read_registers(h,addr,n)`, `write_register(h,addr,v)`, `can_open(iface)`, `can_send(h,id,data)` |

### 20.7 Backend matrix (summary)

| Library | Linux | Windows | macOS | Mobile |
|---|---|---|---|---|
| system | posix/procfs | Win32/WMI | posix/sysctl | posix |
| fs | inotify | RDCW | FSEvents | inotify |
| ui | Wayland/X11/DRM/Qt/GTK | Win32 | Cocoa | DRM/Wayland |
| audio | PipeWire/ALSA | WASAPI | CoreAudio | ALSA/UCM |
| net | NetworkManager | WlanAPI | CoreWLAN | ModemManager/NM |
| notify | D-Bus | WinRT | UserNotifications | D-Bus |
| auth | PAM | Hello | LocalAuthentication | PAM |
| power | upower | GetSystemPowerStatus | IOPowerSources | sysfs/PMIC |
| telephony | ModemManager | MB API | unsupported | ModemManager |
| camera | V4L2/libcamera | Media Foundation | AVFoundation | libcamera |
| midi | ALSA seq | Windows MIDI | CoreMIDI | ALSA seq |
| serial | termios/SocketCAN | COM/vendor | IOKit | termios/SocketCAN |

`gen-desktop libs show <name>` prints the full API and matrix for one library.

---

<a name="21"></a>
## 21. The plugin mandate and component ABI

### 21.1 The five rules

| Rule | Requirement |
|---|---|
| **R1 Signature identity** | The script-facing API is identical on every platform. No platform branches in scripts. |
| **R2 Facade plus backends** | An OS-independent facade over per-OS backends chosen at load time by the registry. |
| **R3 Semantic identity** | Same units, ordering, error taxonomy, and async semantics wherever the OS permits. |
| **R4 Explicit degradation** | Unsupported operations return a typed failure. Silent no-ops and false success are defects. |
| **R5 Negotiable capability** | `available()` and `caps()` let scripts adapt; definitions may require a library and fail at build time. |

### 21.2 Conformance levels

| Level | Name | Requirement |
|---|---|---|
| L0 | Foundation | fully implemented everywhere; build fails without it |
| L1 | Desktop | implemented on all three desktop OSes; mobile may degrade |
| L2 | Device | implemented on the owning device class; explicit unsupported elsewhere |
| L3 | Optional | may be absent; `available()` false; definition may require it |

```yaml
requires:
  libraries:
    - { name: telephony, level: L2, on: mobile }
    - { name: midi, level: L3, optional: true }
```

### 21.3 C++ abstract template

`cppux::abi::component<Derived>` (CRTP) with `plugin_component`, `service_component`, `widget_component`, `source_component`. A component supplies `kind_name`, `name`, `version`, a `methods` table, `invoke`, and `invoke_async`; lifecycle hooks default to no-ops.

### 21.4 C ABI shim

```c
cx_pod cx_NAME(const cx_pod* args, size_t nargs);                        /* sync  */
void   cx_NAME(const cx_pod* args, size_t nargs, cx_callback cb, void*); /* async */
cx_plugin_info cppux_plugin_abi(void);
int  cx_component_load(void);
int  cx_component_init(void);
void cx_component_start(void);
void cx_component_stop(void);
```

Exported with `CPPUX_EXPORT_COMPONENT`, `CPPUX_EXPORT_SYNC`, `CPPUX_EXPORT_ASYNC`.

### 21.5 Load sequence

Locate in baked plugin dirs, `dlopen`/`LoadLibrary`, `cppux_plugin_abi()`, ABI check (E403), signature check against the manifest (E404), bind each `cx_*` (E402), `cx_component_init`, register host bindings for both AOT and VM callers.

Marshalling is automatic: `value` to `cx_pod` and back; callbacks post to the UI loop and resume an AOT coroutine or a VM frame. Returned composite data is freed by the bridge; async plugins must copy arguments before threading.

### 21.6 Conformance suite

| Test | Assertion |
|---|---|
| Signature | manifest entry points match `describe_json` exactly |
| Availability | `available()` agrees with `probe()` |
| Degradation | every unsupported call returns a typed failure |
| Async | callback resumes on the UI loop; arguments copied before threading |
| Handles | destructors run; no leak across 10,000 cycles |
| Capability | gated calls fail without the grant, succeed with it |
| Threads | no blocking on the UI loop; no allocation in RT callbacks |
| Parity | identical golden outputs across platforms |
| Offline | network libraries degrade cleanly |
| Backend swap | replacing a backend changes nothing above the facade |

```bash
gen-desktop conform --target linux
gen-desktop conform --lib telephony --target mobile
```

### 21.7 Versioning

ABI is an integer, currently 1; a mismatch refuses to load. Library versions are semantic and additive within a major. Deprecation is marked in `caps()`, warned for one minor cycle, removed only at a major. Signatures never change in place.

---

<a name="22"></a>
## 22. Graphics: canvas and draw

| Route | Use for |
|---|---|
| **Canvas** (`ui.canvas`) | live, resolution-independent interface art: gauges, meters, playheads, charts |
| **Draw library** (`lib::gfx`) | geometry math, hit testing, offscreen rasterization, SVG and PNG export |

Canvas API: `path, rect, circle, rounded_rect, fill, stroke, text, image, icon, solid, linear, radial, conic, save, restore, translate, rotate, scale, clip, opacity, blend, shadow, static, drop_static, hit, invalidate, semantics`, plus `on_pointer` and `on_click`.

Interop between the two routes is explicit: `gfx.to_svg(path)` feeds a canvas path, and a `gfx` bitmap handle can be drawn with `canvas.image(...)`.

Three habits: **cache static art** with `static(key, fn)`, **invalidate narrowly**, **stop the frame clock when hidden**. Drop static layers on resize and theme change.

---

<a name="23"></a>
## 23. Real-time and audio

| Layer | Thread | Allowed |
|---|---|---|
| Interface and script | main loop | layout, state, messages |
| Control | worker | file I/O, network, AI requests, preset loading |
| Audio | real-time callback | lock-free DSP only |

The audio callback allocates nothing, locks nothing, logs nothing, and performs no I/O. Parameters arrive through a lock-free queue; graphs swap between blocks.

| Metric | Target |
|---|---|
| MIDI to sound | under 10 ms |
| Audio block | 64–256 frames at 48 kHz |
| Interface frame | 16 ms |
| Meters and playhead | 30–60 Hz, local canvas |
| AI round trip | 100 ms to 3 s, never in the audio path |

```yaml
audio: { backend: pipewire, rate: 48000, block: 128, rt_priority: 80 }
```

`lib::audio` is playback. A real-time engine is a separate component (`lib:cppux-audio`) exposing transport, tracks, clips, DSP handles, meter snapshots, and an xrun counter.

---

<a name="24"></a>
## 24. The AI plane

The server is a **client of the device, not its owner**. It proposes; the device disposes.

| May supply | May never supply |
|---|---|
| Declarative UI (CXUI-B): trees, text, images, canvas paths, dialogs, citations | Executable code — the format has no script opcode |
| Gated verbs: `ui.patch`, `app.launch`, `preset.apply` | Anything reaching a real-time thread |
| Suggestions returned as data | Anything from a window where AI is off |

```yaml
copilot:
  endpoints: { session: "wss://ai.example/session" }
  capabilities: [ui.stream]
  policy: { default: enabled, confirm_actions: true, egress_allow: ["ai.example"], offline_fallback: static }
windows:
  rules:
    - match: { class: "daw-mixer" }
      set: { ai: false }
```

`ui.ai(target, False)` disables a window at runtime: no context leaves, no frames arrive, microphone capture stops, and a visible badge appears. An `ai_desktop` must declare `shell.fallback` (**E710**) and a `copilot` section (**E711**).

Every generated frame is validated before commit: node budget, depth, table indices, asset hashes, opcode arity (E701–E708). Rejected frames render an error card, never a partial UI.

---

<a name="25"></a>
## 25. Context, consent, and biometrics

### 25.1 Context tiers

| Tier | Signal | Consent |
|---|---|---|
| 0 | Neutral default | none; always available |
| 1 | Explicit choice | by tapping |
| 2 | Ambient: daypart, queue length, anonymous party count | none; non-personal |
| 3 | Loyalty tap (QR or NFC) | explicit action |
| 4 | Enrolled member match | written enrollment plus on-screen notice |

```yaml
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
```

### 25.2 Non-negotiable controls for tier 4

Enrollment-only matching, never identification of strangers. On-device inference; frames never leave the device. Frames discarded immediately; only revocable templates with expiry retained. Visible notice and equal-prominence opt-out. No inference of race, religion, health, disability, or emotional state. Session-scoped, no cross-visit tracking without separate consent. Jurisdiction gate: biometrics ship **disabled**; enabling requires explicit policy and legal review (BIPA, CUBI, GDPR Art. 9).

The neutral experience must be **complete**, not degraded. If opting out produces a worse product, consent is not free.

---

<a name="26"></a>
## 26. Toolchains and architectures

### 26.1 Recommendation

**C++20 source is the universal intermediate.** Driving mature compilers preserves the standard library, coroutines, RAII, `<filesystem>`, and the existing library ecosystem, while inheriting multi-architecture codegen, LTO, PGO, sanitizers, and debug info. Direct LLVM-IR emission is deliberately **not** the shipping path.

| Driver | Best for |
|---|---|
| `g++` | distro-native Linux builds |
| `clang++` | cross-compilation (`--target=`), sanitizers |
| `cl` / `clang-cl` | Windows |
| `<triple>-g++` | selected automatically when cross-compiling and present |

### 26.2 Architectures

| Arch | Linux triple | CPU flags |
|---|---|---|
| x86_64 | x86_64-linux-gnu | `-march=x86-64-v2` |
| i686 | i686-linux-gnu | `-march=i686 -msse2` |
| aarch64 | aarch64-linux-gnu | `-march=armv8-a` |
| armv7 | armv7l-linux-gnueabihf | `-march=armv7-a -mfpu=neon -mfloat-abi=hard` |
| riscv64 | riscv64-linux-gnu | `-march=rv64gc -mabi=lp64d` |
| ppc64le | powerpc64le-linux-gnu | `-mcpu=power8` |
| s390x | s390x-linux-gnu | `-march=z13` |

Unsupported arch is **E220**; a missing triple is **E221**; a board/platform mismatch is **E222**. Cross builds emit `toolchain.cmake`.

---

<a name="27"></a>
## 27. Font generation

The `fontgen` stage runs **only** when `fonts.fontgen` is present. `--font-system bitmap` alone selects the runtime font path.

```yaml
fonts:
  system: bitmap
  fontgen:
    work_directory: ./fonts
    output_format: bitmap
    point_sizes: [16, 24, 36]
    font_names: [system, monospace]
    bitmap_filter: lanczos3
```

```
fontgen --work-directory <out>/resources/fonts --font-name <family> \
        --point-sizes <p1,p2,...> --output <...> --filter <filter> --format <format>
```

Dependency-gated: missing is **E920** (or `--download fontgen`). Non-zero exit is **E500**. Filters: `lanczos3` sharpest, `bilinear` balanced, `nearest` pixel-exact for e-ink and very small sizes.

---

<a name="28"></a>
## 28. Boot artifacts and deployment

| `--boot` | Artifact | Environment |
|---|---|---|
| `autostart` | `~/.config/autostart/<name>.desktop` | normal session |
| `systemd` | unit after `graphical.target`, `Restart=` per `--restart` | session |
| `systemd` + `--qpa eglfs/linuxfb` | unit on a bare TTY, getty suppressed | appliance, no display server |
| `kiosk` | `launch.sh` running under `cage` | Wayland kiosk |
| `boot2qt` | unit plus Yocto fragment, `QT_QPA_PLATFORM=eglfs` | boot straight into the UI |

Runtime dependencies: `libcppux` (plus `libcppux-vm` for VM modes), the renderer's platform libraries, font backends when `ttf`, and the `resources/` tree at the baked path.

Use `--app-mode module` for third-party widgets and applications so a crash cannot take down the shell.

---

<a name="29"></a>
## 29. Logs and troubleshooting

The log is timestamped text with `# ===== section =====` markers. Each child invocation writes a `CMD` line before and after, with combined stdout and stderr between.

| Symptom | Code | Cause | Fix |
|---|---|---|---|
| missing required dependencies | 10 | tool absent | install it, or `--download` |
| missing python packages | 10 | PyYAML/jsonschema | `pip install`, or `--download` |
| tab character is not allowed | 1 | tab indentation | use spaces |
| renderer not available on platform | 1 | mismatch | use `native`, `qt`, or `win32` |
| shell role is Linux-only | 1 | role/platform | use `application` plus services |
| kiosk requires primary_app or home_url | 1 | empty kiosk | supply one |
| interactive target below minimum | 1 (W140) | small control | raise size or `target_min` |
| board/platform mismatch | 1 | wrong board file | correct `board.arch` |
| component not found | 7 | plugin path | fix `paths.plugins` or `--download X=URL` |
| sha256 mismatch | 7 | corrupted or wrong pin | correct the pin |
| offline and not cached | 7 | no cache | run `fetch` first |
| fontgen failed | 5 | bad args | read the `fontgen` section |
| compile/link failed | 4 | headers or libs | read `compile`; reproduce the `CMD` line |
| no build output | 8 | package/image before build | run `build` first |
| kernel or DTB unavailable | 8 | board kernel config | `--kernel-source` or fix `board.kernel` |
| no UEFI boot image produced | 8 | grub/systemd-boot missing | install or `--download` |
| library unsupported on platform | runtime | L2/L3 gap | check `available()`; adapt or require it |

---

<a name="30"></a>
## 30. Diagnostic reference

| Range | Domain | Examples |
|---|---|---|
| E001–E099 | schema, lexical, tokens | E001 schema, E002 tab, E003 profile/indent, E010/E011 parse, E030 token |
| E100–E199 | interaction and layout | W140 target below minimum |
| E200–E299 | target validity | E201 render/platform, E210 shell role, E220 arch, E221 triple, E222 board mismatch |
| E300–E399 | script semantics | E300 lifecycle gate, E310–E312 capabilities, E320–E323 scope/control, E331/E332 VM options |
| E401–E419 | plugin and asset loading | E401 not found, E402 symbol, E403 ABI, E404 signature, E410 asset |
| E420–E429 | path control | E420 outside search, E421 runtime path |
| E430–E439 | URL acquisition | E430 checksum, E431 insecure, E432 offline, E433 traversal, E434 size |
| E500–E599 | fontgen | E500 generator failure |
| E600–E699 | compilation | E600 link failure, E601 no sources |
| E700–E799 | AI plane | E701–E708 CXUI-B validation, E710/E711 AI desktop, E712–E714 capabilities |
| E801–E899 | VM runtime | stack, pc, fuel, opcode faults |
| E900–E919 | packaging and images | E900 no build, E901 format, E902–E90B tools, E912–E919 image stages |
| E920–E929 | dependencies | E920 missing, E921 python, E924 index, E925 no source |
| W1xx/W2xx/W3xx | warnings | W101 grid paging, W110 bitmap fonts, W140 small target, W211 shell-only key, W301 unimported module |

---

<a name="31"></a>
## 31. Normative rules

These govern every subsystem. They are not advice.

1. **Paint handlers are pure.** No I/O, no network, no allocation, no AI. Do work in `async def`; then invalidate.
2. **The audio callback is a desert.** Nothing that can block may enter it.
3. **AI never reaches a real-time thread.** It supplies declarative UI and gated verbs.
4. **The neutral experience must be complete, not degraded.** Otherwise consent is not free.
5. **Biometrics ship disabled.** Enabling requires enrollment-only matching, on-device inference, no frame retention, revocable templates with expiry, visible notice, equal-prominence opt-out, no sensitive-attribute inference, and legal review.
6. **Tailor at the latest moment that is still cheap.** Palette at build time, density in a profile, content at runtime. Never recompile to change a headline.
7. **Missing dependencies are fatal.** `--download` is the explicit authorization.
8. **Every library is a plugin.** There is no privileged built-in code path.
9. **Silent no-ops and false success are defects.** Unsupported calls return a typed failure.
10. **One source, many operating systems.** Generated `app.cpp` and the application header never change per OS.
11. **Nothing is discovered at runtime.** Every asset and capability is declared, verified, and baked.
12. **Conflicts are surfaced, never silently resolved.** Revisioned state requires an explicit choice.

---

<a name="32"></a>
## 32. Appendices

### A. Enumerations

| Name | Values |
|---|---|
| kind | full_desktop, kiosk, touch_grid, embedded, signage, industrial_hmi, greeter, dashboard, eink_panel, widget, ai_desktop, mobile |
| role | application, shell, appliance |
| render | auto, x11, wayland, win32, cocoa, qt, gtk, drm, headless, remote, eink |
| controls | painted, native, hybrid |
| gpu | none, gl, vulkan |
| script_mode | aot, vm, hybrid |
| arch | x86_64, i686, aarch64, armv7, riscv64, ppc64le, s390x |
| focus_ring | standard, high_contrast, ten_foot, none |
| persistence | local, server, hybrid |
| durability | simple, revisioned, append_only |
| conflict | manual, last_write, server_wins |
| offline | deny, read_only, read_write_queue |
| package formats | cxpkg, tar, zip, deb, rpm, appimage, flatpak, snap, nsis, msi, macapp, dmg, pkg, oci |
| bootloaders | grub, systemd-boot, limine |
| icon styles | filled, outlined, rounded, sharp |
| launcher styles | classic, flyout, grid, tiles, search, rail |
| library levels | L0, L1, L2, L3 |

### B. Typical invocations

```bash
# CI validation
gen-desktop lint device.yaml --strict --report json

# production desktop
gen-desktop build device.yaml --script-mode aot --target linux --render wayland \
    --role shell --gpu gl --boot systemd --out out/desktop

# extensible lab machine with sandboxed student scripts
gen-desktop build device.yaml --script-mode hybrid --vm-sandbox strict --vm-hot-reload --out out/lab

# board-tailored phone
gen-desktop build phone.yaml --board boards/pocket-sm8550.yaml --compiler clang++ --download --out out/pocket
gen-desktop image phone.yaml --board boards/pocket-sm8550.yaml --media usb --boot-mode uefi --out out/pocket

# cross-compile
gen-desktop build device.yaml --arch aarch64 --compiler clang++ --sysroot /opt/sysroots/arm64 --out out/arm64

# reproducible offline build
gen-desktop fetch device.yaml
gen-desktop build device.yaml --offline --out out/repro

# deliver
gen-desktop package device.yaml --format deb --format appimage --format flatpak --out out/desktop

# bootable appliance
gen-desktop image device.yaml --boot-mode both --media iso --image-mode appliance \
    --kernel-source /usr/src/linux --download --out out/iso

# library inspection and conformance
gen-desktop libs show telephony
gen-desktop conform --target linux
```

### C. The invariant

Generated `app.cpp` and the application header never change per operating system. All platform logic lives in `libcppux` and its library plugins, selected by compile flags and board files. Every subsystem in this manual exists to preserve that contract.
