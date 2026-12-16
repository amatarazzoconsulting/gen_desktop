# gen-desktop 1.0 — Production Manual

**The CPPUX desktop compiler: definitions and scripts in, native components, packages, and bootable images out.**

This manual supersedes the earlier `cppux-build` production manual. It documents every command, every option, every definition key, both script backends, the dependency contract, all delivery formats, and the OS-image pipeline.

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
13. [Component kinds](#13)
14. [Script backends and the embedded VM](#14)
15. [CXScript essentials](#15)
16. [Imports and assets](#16)
17. [The component ABI](#17)
18. [Toolchains and architectures](#18)
19. [Font generation](#19)
20. [Boot artifacts and deployment](#20)
21. [Logs and troubleshooting](#21)
22. [Diagnostic reference](#22)
23. [Appendices](#23)

---

<a name="1"></a>
## 1. Purpose and scope

`gen-desktop` (also installed as `cppux-build`) is a **Python compiler front end**. It reads:

- a **desktop definition** (YAML, `apiVersion: cppux/v1`),
- **CXScript** sources — `.cx` for desktops, `.ps` for applications, widgets, and services,
- optional **CXM markup**,

and produces a **native C++20 component** plus a self-contained, hash-manifested asset tree. From that build it can also produce **delivery packages** and **bootable OS images**.

### What it does

| Capability | Summary |
|---|---|
| **Dual script backend** | Scripts compile to C++20 (`aot`), to bytecode executed by a VM **embedded in the produced program** (`vm`), or both (`hybrid`) |
| **Eleven component kinds** | desktop, kiosk, touch grid, embedded, signage, industrial HMI, greeter, dashboard, e-ink, widget, AI desktop |
| **Seven architectures** | x86_64, i686, aarch64, armv7, riscv64, ppc64le, s390x |
| **Standard component ABI** | abstract C++ template family plus a stable C ABI, generated in both directions |
| **Fourteen package formats** | native, distro, sandboxed, OS installers, container |
| **Bootable images** | kernel, initramfs, drivers, Wayland shell, bootloader, hybrid UEFI+legacy ISO, direct USB |
| **Dependency gating** | missing tools/components are fatal unless `--download` authorizes acquisition |

### What it does not do

It does **not** implement the CPPUX runtime. `libcppux` (and `libcppux-vm` for VM modes) must be available at build time and on the target. It does not fetch the runtime automatically; it reports precisely what is missing.

---

<a name="2"></a>
## 2. Installation and verification

### 2.1 Requirements

| Requirement | Minimum | Notes |
|---|---|---|
| Python | 3.11 | the compiler itself |
| PyYAML | 6.0 | definition parsing |
| jsonschema | 4.0 | schema validation |
| C++ compiler | GCC 12 / Clang 16 / MSVC 19.30 | C++20; coroutines required for `await` |
| CMake | 3.16 | emitted project files |
| CPPUX runtime | 1.0 | `libcppux`, headers; `libcppux-vm` for `vm`/`hybrid` |
| `fontgen` | any | only when `fonts.fontgen` is present |

### 2.2 Install

```bash
pip install gen-desktop
# or from source
pip install -e ./gen-desktop
```

Two console scripts are installed: `gen-desktop` and `cppux-build`. They are identical.

### 2.3 Verify

```bash
gen-desktop --version
gen-desktop --help
gen-desktop doctor
```

`doctor` prints every registered tool with its resolution status and install hint, plus the Python package status:

```
host: linux/x86_64   download: disabled
  OK   g++                  /usr/bin/g++
  OK   cmake                /usr/bin/cmake
  MISS fontgen              cppux-fontgen
  MISS xorriso              xorriso
  OK   py:yaml
  OK   py:jsonschema
```

`gen-desktop doctor --download` additionally reports what *would* be fetched.

---

<a name="3"></a>
## 3. The dependency contract

**Rule:** every external tool, library, and component is verified before the stage that needs it. If something is missing the program **stops** with a diagnostic naming the item, an install hint, and the exact remedy. It never silently skips a stage or produces a partial artifact.

### 3.1 The failure

```
$ gen-desktop build desktop.yaml --out build
error E920: missing required dependencies for C++ compilation:
  - g++                  install: g++   |   or: --download g++
re-run with --download to fetch automatically, or install the items above.
$ echo $?
10
```

### 3.2 Authorizing acquisition

| Form | Meaning |
|---|---|
| *(omitted)* | downloads disabled — missing items are fatal |
| `--download` | allow every downloadable item |
| `--download a,b,c` | allow only the named items |
| `--download name=URL` | allow `name` and fetch it from an explicit URL |
| `--download-from BASE` | fetch `BASE/tools.json` as an index of `{name: {url, sha256}}` |
| `--download-dir DIR` | tool cache root (default `~/.cache/cppux/tools`) |
| `--download-timeout N` | per-request timeout, seconds (default 60) |
| `--allow-insecure` | permit `http://` sources (otherwise E431) |
| `--no-verify` | skip checksum verification (warned) |

Downloads are cached under `<download-dir>/bin`, verified against a pinned or index-supplied SHA-256, made executable, and recorded in `<name>.json` with URL, hash, and path.

### 3.3 Python packages

PyYAML and jsonschema are checked **before parsing**. If absent:

- with `--download` (or `--download python`), they are pip-installed automatically;
- otherwise **E921** is raised with the exact `pip install` line.

### 3.4 Components

A `lib:` import that cannot be found in the declared plugin paths raises **E401**. If `--download name=URL` supplies a source, the import is promoted to a URL acquisition and flows through the verified download pipeline (§16.2). Without a source, **E925** explains what to supply.

### 3.5 Registered tools

| Group | Tools |
|---|---|
| Toolchain | `g++`, `clang++`, `cl`, `cmake`, `pkg-config`, `make` |
| Components | `fontgen` |
| Packaging | `dpkg-deb`, `rpmbuild`, `appimagetool`, `flatpak-builder`, `snapcraft`, `makensis`, `wix`, `hdiutil`, `pkgbuild`, `podman` |
| OS image | `xorriso`, `mksquashfs`, `grub-mkimage`, `grub-mkstandalone`, `isohybrid`†, `mkfs.vfat`, `mmd`, `mcopy`, `cpio`, `gzip`, `busybox`, `dracut`†, `dd`, `cage`† |

† optional — used when present, never fatal when absent.

---

<a name="4"></a>
## 4. Quick start

```yaml
# desktop.yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: my_desktop, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: shell }
tokens:
  color: { primary: "#0078D4", surface: "#F5F5F5" }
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
gen-desktop lint desktop.yaml --strict
gen-desktop build desktop.yaml --out build --verbose
```

On success the binary path is printed and logged. On failure the exit code identifies the stage (§10.2) and `build/cppux.log` contains the full child-process output.

---

<a name="5"></a>
## 5. Command overview

| Command | Purpose |
|---|---|
| `build` | full pipeline → native component |
| `fetch` | prefetch URL imports for offline builds |
| `lint` | validate only; CI gate |
| `schema` | emit the JSON Schema for editor integration |
| `migrate` | upgrade an older definition to `cppux/v1` |
| `preview` | headless render to an image |
| `dis` | disassemble a `.cxb` bytecode file |
| `bytecode` | compile a script to `.cxb` only |
| `package` | produce delivery packages |
| `image` | produce a bootable OS image |
| `component` | scaffold a C++ component from the abstract template |
| `plugin` | scaffold a plugin project |
| `repo` | manage package repositories |
| `icons` | list/add icon assets |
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
| `--profile` | name | — | apply a named profile from `profiles:` |
| `--strict` | flag | off | warnings become errors |
| `--report` | `text` \| `json` | `text` | diagnostic format |

### 6.2 Target and backend

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--target` | `auto/linux/windows/macos` | host | target OS |
| `--arch` | see §18.2 | `x86_64` | target CPU |
| `--triple` | string | derived | explicit target triple |
| `--role` | `application/shell/appliance` | `application` | desktop vs app vs locked device |
| `--render` | see §13.3 | `auto` | device backend |
| `--controls` | `painted/native/hybrid` | per-OS | native peer policy |
| `--gpu` | `none/gl/vulkan` | `none` | effects pipeline |
| `--host` | `qt/gtk/native` | `native` | host toolkit for boot artifacts |
| `--qpa` | `xcb/wayland/eglfs/linuxfb/offscreen` | — | Qt platform plugin |

### 6.3 Script backend and VM

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--script-mode` | `aot/vm/hybrid` | `aot` | lowering backend |
| `--vm-heap-mb` | int | 16 | VM heap ceiling per instance |
| `--vm-fuel` | int | 2000000 | opcode budget per handler; 0 = unlimited |
| `--vm-stack-depth` | int | 256 | maximum call depth |
| `--vm-sandbox` | `strict/standard/off` | `standard` | capability surface for VM scripts |
| `--vm-allow-source` | flag | off | embed the runtime source parser |
| `--vm-allow-dynamic-import` | flag | off | permit runtime DLL import (capability-gated) |
| `--vm-hot-reload` | flag | off | watch and reload VM scripts (development) |
| `--vm-trace` | flag | off | instruction tracing |
| `--vm-jit` | `off/baseline` | `off` | baseline JIT hook |
| `--strip-bytecode` | flag | off | drop debug/name tables from embedded bytecode |

### 6.4 Toolchain

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--compiler` | binary | `g++` | driver: `g++`, `clang++`, `cl`, `clang-cl`, or a cross driver |
| `--linker` | binary | driver | linker override |
| `--std` | string | `c++20` | language standard |
| `--opt` | `O0/O1/O2/O3/Os` | `O2` | optimization |
| `--lto` | flag | off | link-time optimization |
| `--sanitize` | name (repeatable) | — | `-fsanitize=…` |
| `--toolchain` | path | — | CMake toolchain file |
| `--sysroot` | path | — | cross sysroot |
| `--include-path` | dir (repeatable) | — | header search (**additive** to `build.include`) |
| `--lib-path` | dir (repeatable) | — | library search (**additive** to `build.lib`) |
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
| `--app-mode` | `inprocess/module` | `inprocess` | application linking (use `module` for third-party isolation) |

### 6.6 Paths, downloads, offline

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--plugin-path` | dir (repeatable) | — | binary import search |
| `--asset-path` | dir (repeatable) | — | image/wav search |
| `--cache-dir` | dir | `~/.cache/cppux` | download + Material cache |
| `--offline` | flag | off | no network; cache only |
| `--max-download` | size | `64M` | per-download cap |
| `--lockfile` | path | `cppux.lock.json` | reproducibility lock |
| `--download*` | see §3.2 | disabled | dependency acquisition |

### 6.7 Icons and fonts

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--icon-style` | `filled/outlined/rounded/sharp` | `filled` | Material style |
| `--icon-fill` | `#RRGGBB` | tintable | bake a fixed fill (BGRA) instead of A8 |
| `--icon-sizes` | `16,24,32` | `16,24,32` | raster sizes |
| `--material-offline` | flag | off | cache/vendored icons only |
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

**CLI > configuration > defaults.** Two exceptions are additive: `--include-path` and `--lib-path` append to the definition's lists. `--plugin-path` and `--asset-path` *replace* the corresponding search lists when supplied.

---

<a name="7"></a>
## 7. Utility commands

### 7.1 `fetch`

```bash
gen-desktop fetch desktop.yaml [--cache-dir DIR] [--offline] [--lockfile FILE] [--download…]
```

Parses every script, collects URL imports, and populates the cache. A subsequent `build --offline` then needs no network.

### 7.2 `lint`

```bash
gen-desktop lint desktop.yaml [--strict] [--report text|json]
```

Runs schema and semantic validation only. Exit 0 or 1. `--report json` emits machine-readable diagnostics for CI.

### 7.3 `schema`

```bash
gen-desktop schema > cppux-v1.schema.json
```

Emits the JSON Schema (2020-12). Wire it into a YAML language server for editor completion and inline errors.

### 7.4 `migrate`

```bash
gen-desktop migrate old_desktop.yml
```

Inserts `apiVersion: cppux/v1`, infers `kind` from section presence, renames `targets`→`target` and `desktop_shell`→`shell`.

### 7.5 `preview`

```bash
gen-desktop preview desktop.yaml out.png [--at ISO8601] [--state NAME] [--offline]
```

Renders through the headless backend. `--at` freezes time for deterministic golden images; `--state` selects a declared state variant (loading/error/etc.).

### 7.6 `dis`

```bash
gen-desktop dis module.cxb
```

Disassembles bytecode: constant pool, per-function instruction listing with offsets, and the event registration table.

### 7.7 `bytecode`

```bash
gen-desktop bytecode apps/notes.ps -o notes.cxb [--strip]
```

Compiles a single script to `.cxb` without a full build. Useful for inspecting lowering and for shipping hot-reloadable modules.

### 7.8 `component`

```bash
gen-desktop component netinfo --kind service --from-import lib:cppux-netinfo --out ./scaffold
```

Scaffolds a C++ component using the **standard abstract template** (§17). `--from-import` accepts a file containing the import declaration or the declaration text itself; signatures become the method table.

Kinds: `plugin`, `service`, `widget`, `source`.

### 7.9 `plugin`, `repo`, `icons`

```bash
gen-desktop plugin new myplugin
gen-desktop repo add https://apps.example.com/repo
gen-desktop repo list | verify
gen-desktop icons list
gen-desktop icons add brand.svg
```

### 7.10 `doctor`

See §2.3. Accepts the `--download` family to report acquisition feasibility.

---

<a name="8"></a>
## 8. `package` — delivery formats

```bash
gen-desktop package desktop.yaml --format deb --format appimage --arch x86_64 \
    --maintainer "You <you@example.com>" --out build
```

Requires a completed build (`build/bin` must exist, else **E900**). `--format` is repeatable; each format's tools are gated before use.

| Format | Output | Required tool | Notes |
|---|---|---|---|
| `cxpkg` | `.cxpkg` | — | native bundle: bin + resources + manifest |
| `tar` | `.tar.gz` | — | includes `deploy/` when present |
| `zip` | `.zip` | — | portable archive |
| `deb` | `.deb` | `dpkg-deb` | control file, `/usr/bin`, `/usr/share/<name>`, systemd unit |
| `rpm` | `.spec` + build | `rpmbuild` | spec generated, then built |
| `appimage` | `.AppImage` | `appimagetool` | AppDir + AppRun + `.desktop` |
| `flatpak` | manifest + build | `flatpak-builder` | Wayland/X11/OpenGL portals declared |
| `snap` | `snapcraft.yaml` + build | `snapcraft` | strict confinement, plugs declared |
| `nsis` | `-setup.exe` | `makensis` | install dir, shortcut, uninstaller |
| `msi` | `.wxs` + build | `wix` | WiX product definition |
| `macapp` | `.app` | — | Info.plist, MacOS/, Resources/ |
| `dmg` | `.dmg` | `hdiutil` | wraps the `.app` |
| `pkg` | `.pkg` | `pkgbuild` | installs to `/Applications` |
| `oci` | container image | `podman` | Dockerfile + build |

Other options: `--out`, `--arch`, `--maintainer`, `--sign`, `--repo`, plus the `--download` family.

Architecture names are mapped for distro formats (`x86_64`→`amd64`, `aarch64`→`arm64`, `armv7`→`armhf`, …).

---

<a name="9"></a>
## 9. `image` — bootable OS images

```bash
gen-desktop image desktop.yaml --arch x86_64 --boot-mode both --media iso \
    --image-mode installer --bootloader grub --kernel-source /usr/src/linux --out out/iso
```

### 9.1 Options

| Option | Value | Default | Meaning |
|---|---|---|---|
| `--boot-mode` | `uefi/legacy/both` | `both` | firmware support |
| `--media` | `iso/usb` | `iso` | output medium |
| `--image-mode` | `live/installer/appliance` | `live` | boot behavior |
| `--bootloader` | `grub/systemd-boot/limine` | `grub` | bootloader |
| `--kernel-source` | path | — | build the kernel from source |
| `--kernel-config` | path | defconfig | kernel `.config` |
| `--kernel-package` | name | `linux-image-amd64` | distro kernel instead of source |
| `--usb-device` | `/dev/sdX` | — | write directly (destructive) |
| `--jobs` | int | 4 | kernel build parallelism |
| `--arch`, `--out`, `--verbose`, `--download…` | | | as elsewhere |

### 9.2 Pipeline

| Stage | Action |
|---|---|
| **kernel** | build `bzImage`/`Image` + modules from source (DRM, KMS, evdev, USB, initrd, EFI stub, devtmpfs enabled), or extract a distro kernel package |
| **drivers** | fetch and extract selected groups: `mesa`, `drm`, `input`, `firmware`, `wifi`, `audio` |
| **payload** | copy the built binary and resources; write a Wayland session entry and `session.sh` |
| **initramfs** | dracut when available; otherwise a busybox initramfs with cpio+gzip |
| **install** | write `/etc/cppux/install.json` (hostname, locale, timezone, keyboard, user/groups, disk/filesystem/encryption, ESP size, packages, post-install, confirmation) and a firmware-detecting installer stub |
| **bootloader** | GRUB menu (live + install entries), systemd-boot loader entries, or limine config |
| **iso** | squashfs rootfs; FAT ESP with `BOOTX64.EFI`/`BOOTAA64.EFI`; GRUB BIOS `core.img` + `cdboot.img`; `xorriso` El Torito + UEFI; `isohybrid --uefi` when available |
| **usb** | `dd` the hybrid image, or emit `write-usb.sh` when no device is given |

### 9.3 Shell integration

The image makes the component the desktop:

- `role: shell` + `render: drm` → the component runs directly on KMS, no display server;
- otherwise → it runs under a compositor (`image.compositor`, default `cage`).

### 9.4 Firmware selection

`--boot-mode both` produces a hybrid image bootable on UEFI and legacy BIOS. The installer detects firmware at runtime via `/sys/firmware/efi` and installs the matching bootloader.

---

<a name="10"></a>
## 10. Build pipeline and exit codes

### 10.1 Stages

Each writes a `# ===== name =====` section to the log.

1. **deps** — Python packages, then stage-specific tools
2. **load** — YAML, overlays, profiles, tokens, CLI overrides
3. **validate** — schema + semantics
4. **parse** — lex/parse/analyze every `.cx` and `.ps`
5. **acquire** — resolve local imports; download/verify URL imports
6. **materialize** — icons, images, sounds, plugins into the tree
7. **emit** — ABI header, import bridges, host registry, C++ or embedded bytecode, CMake, manifests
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
| 10 | **missing dependency** | `deps` |

### 10.3 Partial output

Files written by earlier stages remain. After a compile failure the generated C++ is inspectable and the exact command line is in the log — copy the `CMD` line and run it in `--out` to reproduce.

---

<a name="11"></a>
## 11. Output layout

```
<out>/
  gen/
    app.cpp                 entry point (identical across OSes)
    host_registry.cpp       shared host bindings (AOT + VM)
    imports.inc             include list
    imports/<name>.hpp      generated bridges
    imports_load.cpp        loader
    abi/component.hpp       standard abstract template
    <name>.cpp / app_<n>.cpp   AOT-lowered scripts
    vm/<name>_bc.cpp        embedded bytecode arrays (vm/hybrid)
    vm_boot.cpp             VM instantiation inside main()
    vm_config.json
  resources/
    icons/    images/    sounds/    fonts/
    manifest.json           origin + sha256 per asset
    component.json          name, version, kind, mode, arch, driver
  bin/
    <name>(.exe)
    plugins/*.so|dll|dylib
  deploy/                   systemd unit / .desktop / launch.sh
  package/                  delivery artifacts
  image/                    kernel, initramfs, rootfs, ISO/USB
  CMakeLists.txt            rebuildable without Python
  toolchain.cmake           when cross-compiling
  cppux.log
```

The generated tree rebuilds with CMake alone — no Python, no network.

---

<a name="12"></a>
## 12. The definition language

YAML, `apiVersion: cppux/v1`. **Unknown keys are errors.** Tabs are errors. Scalars carry units (`48px`, `300ms`, `12pt`, `50%`). `$token.path` references resolve against `tokens:`.

### 12.1 Top-level sections

| Section | Required | Purpose |
|---|---|---|
| `apiVersion` | yes | `cppux/v1` |
| `metadata` | yes | `name`, `version`, `description` |
| `kind` | yes | one of eleven kinds |
| `extends` | no | overlay chain (deep merge) |
| `profiles` | no | named overrides; list strategies `replace/append/by_name` |
| `tokens` | no | `color`, `space`, `font` design tokens |
| `scripts` | no | `.cx` entries: string or `{source, mode, sandbox, fuel}` |
| `target` | no | platform, arch, render, role, controls, gpu, font_system, script_mode |
| `vm` | no | heap, fuel, stack, sandbox, allow_source, dynamic import, hot reload, trace, jit |
| `build` | no | compiler, standard, optimization, include, lib, link, arch, lto, sanitize |
| `paths` | no | compile-time search + baked runtime paths |
| `shell` | shell | taskbar, launcher, workspaces, keybindings, protocol, presentation, fallback |
| `windows` | no | `focus_policy`, `workspaces`, `defaults`, `rules` |
| `state` | no | typed observables |
| `sources` | no | data feeds (`plugin`, `method`, `interval`, `watch`, `detail`) |
| `widgets` | no | widget instances with `bind` / `on_*` |
| `applications` | no | bundled `.ps` apps (`name`, `source`, `category`, `mode`) + storage/launcher/menu |
| `icons` | no | set, style, extra |
| `fonts` | no | `system`, `fontgen` |
| `repositories` | no | package sources |
| `policy` | no | install limits |
| `capabilities` | no | capability grants and allow-lists |
| `installer` | no | auto_update, channel |
| `copilot` | AI | endpoints, transport, auth, TLS, policy, speech |
| `widget` | widget | id, size, anchor, layer, persistence, instances |
| `package` | no | formats, app_id, maintainer |
| `image` | no | boot, media, mode, bootloader, kernel, drivers, install |
| kind sections | per kind | `kiosk`, `grid`, `embedded`, `signage`, `hmi`, `greeter`, `dashboard`, `eink` |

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
```

Behavior keys: `decorated, resizable, size/min/max, always_on_top, fullscreen, placement, opacity, blur_behind, skip_taskbar, sticky, modal, close_action, start, click_through, dpi, workspace, tiling/snap, animations, ai`. Shell-only keys in application role produce **W211**.

### 12.4 `capabilities`

```yaml
capabilities:
  system.run: { allow: [git, /usr/bin/*], deny_shell: true }
  fs.write: true
  ai: true
  speech: true
  vault.write: false
  dynamic_import: true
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
## 13. Component kinds

| Kind | Role | Purpose |
|---|---|---|
| `full_desktop` | shell / application | taskbar, launcher, window management, widgets |
| `kiosk` | appliance | one locked application; idle return; pinned exit |
| `touch_grid` | appliance | paginated tile grid, swipe navigation |
| `embedded` | appliance | sensors, relays, bounded numeric control |
| `signage` | appliance | zones, scheduled playlist, watchdog |
| `industrial_hmi` | appliance | tags, trends, alarms over Modbus/CAN/OPC-UA |
| `greeter` | shell-adjacent | login/lock; PAM or PIN |
| `dashboard` | application | data-dense tiles, live sources |
| `eink_panel` | appliance | partial refresh, 1-bit, no animation |
| `widget` | application | chromeless, anchored, persistent desktop gadget |
| `ai_desktop` | shell | AI-supplied layout and content with a static fallback |

### 13.1 Kind sections

| Kind | Keys |
|---|---|
| `kiosk` | `primary_app`, `home_url`, `hide_taskbar`, `hide_cursor`, `idle_return_seconds`, `pin_exit` |
| `grid` | `columns`, `rows`, `tile_gap_px`, `paging`, `swipe`, `tile_shape` |
| `embedded` | `device_model`, `min_temp_c`, `max_temp_c`, `step_c`, `sensors[]`, `relays[]`, `refresh_ms`, `has_touch` |
| `signage` | `zones[]`, `playlist`, `watchdog` |
| `hmi` | `protocol`, `endpoint`, `tags[]`, `trends[]`, `alarms[]` |
| `eink` | `controller`, `resolution`, `refresh`, `full_refresh_every`, `dither` |
| `widget` | `id`, `title`, `size`, `min_size`, `max_size`, `anchor`, `margin`, `layer`, `click_through`, `show_in_taskbar`, `resizable`, `snap_grid`, `frame_ms`, `persist`, `instances`, `theme_follow`, `config` |

### 13.2 Roles

| Role | Linux | Windows / macOS |
|---|---|---|
| `application` | client window | native window + desktop services |
| `shell` | real desktop (WM / layer-shell / DRM) | rejected (**E210**) |
| `appliance` | locked fullscreen | locked fullscreen |

### 13.3 Render backends

`auto, x11, wayland, win32, cocoa, qt, gtk, drm, headless, remote, eink`.

Linux-only backends on Windows/macOS are **E201**. Qt and GTK are hosts *beneath* the cppux UI library; application code never includes their headers.

---

<a name="14"></a>
## 14. Script backends and the embedded VM

| Mode | Scripts become | VM linked | Use |
|---|---|---|---|
| `aot` | C++20, compiled in | no | production desktops, appliances, widgets |
| `vm` | bytecode arrays inside the binary | yes | hot reload, user scripts, sandboxed extension |
| `hybrid` | main → C++; marked scripts → bytecode | yes | fast core + extensible periphery |

Per-script override:

```yaml
scripts:
  - { source: main.cx, mode: aot }
  - { source: user.ps, mode: vm, sandbox: strict, fuel: 500000 }
```

### 14.1 The VM is inside the program

`vmgen` emits `gen/vm/<name>_bc.cpp` containing the bytecode as a `const uint8_t[]`, and `gen/vm_boot.cpp` which constructs a `cppux::vm::VM`, adds the modules, binds the host registry, registers events, and attaches it to the application — all before `app.run()`. There is **no external interpreter**.

### 14.2 Bytecode

Container `CXB1`: constant pool, name pool, import table, function table, event table, visitor table, code. Stack machine with indexed locals; closure cells for `nonlocal`; `AWAIT` suspends a frame and the host trampoline resumes it on the UI loop.

Inspect with `gen-desktop dis file.cxb`.

### 14.3 Safety

Fuel budget, call-depth cap, heap ceiling, and sandbox level bound every handler. Exceeding a limit raises a catchable VM error (E801–E806), never a hang. `--vm-allow-source` requires a sandbox (**E331**); dynamic import requires the capability (**E332**).

---

<a name="15"></a>
## 15. CXScript essentials

Python-like surface, one dynamic type, compiled ahead of time.

```python
from "lib::ui" import ui
from "lib:cppux-netinfo" import netinfo:
    def networks() -> array
    def connect(ssid: str, key: str) -> bool callback done(ok, err)

def signal(p):
    if p > 66: return "full"
    elif p > 33: return "medium"
    else: return "low"

visit netinfo.networks() as net:
    ui.menu.item(net.ssid)
    on update: ui.menu.refresh(net.ssid)
    on remove: ui.menu.remove(net.ssid)

on create:
    ok, err = await netinfo.connect("Cafe", key)
    ui.toast("Connected" if ok else err)
```

**Statements:** `def`, `on`, `visit`, `if/elif/else`, `while`, `for`, `match/case`, `try/except/finally`, `return`, `pass`, `break`, `continue`, `global`, `nonlocal`, assignment (incl. tuple unpack and augmented).

**Operators:** `+ - * / % ** //`, comparisons with chaining, `and or not`, `in / not in`, `?? `, `?.`, ternary `a if c else b`, f-strings.

**Events:** desktop lifecycle (`boot, shutdown, restart, login, logout, lock, unlock`) is **Linux shell only**; application events (`create, close, resize, activate, deactivate, suspend, resume, key, drop, show, hide, theme.change`) and common events (`idle, tick, net.change, device.add/remove`) work everywhere.

---

<a name="16"></a>
## 16. Imports and assets

### 16.1 Schemes

| Scheme | Kind | Loading |
|---|---|---|
| `lib::name` | built-in module | static, in libcppux |
| `lib:name` | external C ABI plugin | verified dynamic load |
| `https://…` | URL acquisition | download → verify → materialize |
| `material:style` | icon library | fetch → style → rasterize |
| `image:path` | picture | decode/convert |
| `wav:path` | sound | validate PCM |
| `application:path.ps` | application | compile and link |

### 16.2 URL acquisition

Resolve → check lockfile → cache hit? → download (HTTPS, timeout, size cap) → SHA-256 verify → traversal-guarded extract → classify → operate → materialize → update `cppux.lock.json`.

Rules: `http://` needs `--allow-insecure` (E431); URL `lib` imports must pin `sha256` (E430); offline cache miss is E432; archive traversal is E433; oversize is E434.

### 16.3 Material icons

Names are tree-shaken from script and markup references plus explicit `names:`. SVGs are fetched from a pinned release (Apache-2.0, NOTICE emitted), cached, styled, and rasterized with 4× supersampling into **A8 coverage** (tintable at runtime) or **BGRA** when `--icon-fill` bakes a color. A vendored fallback set keeps offline builds working.

### 16.4 Built-in modules

`lib::system`, `lib::time`, `lib::fs`, `lib::net`, `lib::ui`, `lib::session`, `lib::apps`, `lib::audio`, `lib::math`, `lib::installer`, `lib::auth`, `lib::ai`, `lib::speech`, `lib::vault`.

---

<a name="17"></a>
## 17. The component ABI

Two layers, generated in both directions.

**C++ abstract template** — `cppux::abi::component<Derived>` (CRTP) with `plugin_component`, `service_component`, `widget_component`, `source_component` specializations. A component supplies `kind_name`, `name`, `version`, a `methods` table, `invoke`, and `invoke_async`; lifecycle hooks default to no-ops.

**C ABI shim** — `CPPUX_EXPORT_COMPONENT`, `CPPUX_EXPORT_SYNC`, `CPPUX_EXPORT_ASYNC` expose any component through the stable binary contract:

```c
cx_pod cx_NAME(const cx_pod* args, size_t nargs);                        /* sync  */
void   cx_NAME(const cx_pod* args, size_t nargs, cx_callback cb, void*); /* async */
cx_plugin_info cppux_plugin_abi(void);
```

**Load sequence:** locate in baked plugin dirs → `dlopen`/`LoadLibrary` → `cppux_plugin_abi()` → ABI check (E403) → signature check against the manifest (E404) → bind each `cx_*` (E402) → `cx_component_init`.

**Marshalling** is automatic in both backends: `value ↔ cx_pod`, callbacks post to the UI loop and resume an AOT coroutine or a VM frame. Returned composite data is freed by the bridge; async plugins must copy arguments before threading.

---

<a name="18"></a>
## 18. Toolchains and architectures

### 18.1 Recommendation

**C++20 source is the universal intermediate.** Driving mature compilers preserves the standard library, coroutines, RAII, `<filesystem>`, and the entire existing library ecosystem, while inheriting their multi-architecture codegen, LTO, PGO, sanitizers, and debug info. Direct LLVM-IR emission is deliberately **not** the shipping path.

| Driver | Best for |
|---|---|
| `g++` | distro-native Linux builds |
| `clang++` | cross-compilation (`--target=`), sanitizers |
| `cl` / `clang-cl` | Windows |
| `<triple>-g++` | selected automatically when cross-compiling and present |

### 18.2 Architectures

| Arch | Linux triple | CPU flags |
|---|---|---|
| `x86_64` | `x86_64-linux-gnu` | `-march=x86-64-v2` |
| `i686` | `i686-linux-gnu` | `-march=i686 -msse2` |
| `aarch64` | `aarch64-linux-gnu` | `-march=armv8-a` |
| `armv7` | `armv7l-linux-gnueabihf` | `-march=armv7-a -mfpu=neon -mfloat-abi=hard` |
| `riscv64` | `riscv64-linux-gnu` | `-march=rv64gc -mabi=lp64d` |
| `ppc64le` | `powerpc64le-linux-gnu` | `-mcpu=power8` |
| `s390x` | `s390x-linux-gnu` | `-march=z13` |

Unsupported arch is **E220**; a missing triple for the platform is **E221**. Cross builds emit `toolchain.cmake`.

---

<a name="19"></a>
## 19. Font generation

The `fontgen` stage runs **only** when `fonts.fontgen` is present. `--font-system bitmap` alone selects the runtime font path; it does not invoke the generator.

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

Invocation per family:

```
fontgen --work-directory <out>/resources/fonts --font-name <family> \
        --point-sizes <p1,p2,…> --output <…> --filter <filter> --format <format>
```

`fontgen` is dependency-gated: missing → **E920** (or fetch with `--download fontgen`). Non-zero exit → **E500**. Filters: `lanczos3` (sharpest), `bilinear` (balanced), `nearest` (pixel-exact, best for e-ink and very small sizes).

---

<a name="20"></a>
## 20. Boot artifacts and deployment

| `--boot` | Artifact | Environment |
|---|---|---|
| `autostart` | `~/.config/autostart/<name>.desktop` | normal session |
| `systemd` | unit after `graphical.target`, `Restart=` per `--restart` | session |
| `systemd` + `--qpa eglfs/linuxfb` | unit on a bare TTY, getty suppressed | appliance, no display server |
| `kiosk` | `launch.sh` running the component under `cage` | GTK/Wayland kiosk |
| `boot2qt` | unit + Yocto fragment, `QT_QPA_PLATFORM=eglfs` | boot straight into the UI |

Runtime dependencies: `libcppux` (+ `libcppux-vm` for VM modes), the renderer's platform libraries, font backends when `ttf`, and the `resources/` tree at the baked path.

For third-party widgets and applications use `--app-mode module` so a crash cannot take down the shell.

---

<a name="21"></a>
## 21. Logs and troubleshooting

The log is timestamped text with `# ===== section =====` markers. Each child invocation writes a `CMD` line before (placeholder exit) and after (real exit), with combined stdout/stderr between.

| Symptom | Code | Cause | Fix |
|---|---|---|---|
| `missing required dependencies` | 10 | tool absent | install it, or `--download` |
| `missing python packages` | 10 | PyYAML/jsonschema | `pip install …` or `--download` |
| `tab character is not allowed` | 1 | tab indentation | use spaces |
| `renderer 'x11' not available on windows` | 1 | platform mismatch | `native`, `qt`, or `win32` |
| `shell role is Linux-only` | 1 | role/platform | use `application` + services |
| `kiosk requires primary_app or home_url` | 1 | empty kiosk | supply one |
| `component 'X' not found` | 7 | plugin path | fix `paths.plugins` or `--download X=URL` |
| `sha256 mismatch` | 7 | corrupted/pinned wrong | correct the pin |
| `offline and '…' not cached` | 7 | no cache | run `fetch` first |
| `fontgen failed` | 5 | bad args/missing | read the `fontgen` section |
| `compile/link failed` | 4 | headers/libs | read the `compile` section; reproduce the `CMD` line |
| `no build output` | 8 | package/image before build | run `build` first |
| `kernel package unavailable` | 8 | no kernel | `--kernel-source` |
| `no UEFI boot image produced` | 8 | grub/systemd-boot missing | install or `--download` |

---

<a name="22"></a>
## 22. Diagnostic reference

| Range | Domain | Examples |
|---|---|---|
| E001–E099 | schema, lexical, tokens | E001 schema, E002 tab, E003 profile/indent, E010/E011 parse, E030 token |
| E200–E299 | target validity | E201 render/platform, E210 shell role, E220 arch, E221 triple |
| E300–E399 | script semantics | E300 lifecycle gate, E310–E312 capabilities, E320–E323 scope/control, E331/E332 VM options |
| E401–E419 | plugin/asset loading | E401 not found, E402 symbol, E403 ABI, E404 signature, E410 asset |
| E420–E429 | path control | E420 outside search, E421 runtime path |
| E430–E439 | URL acquisition | E430 checksum, E431 insecure, E432 offline, E433 traversal, E434 size |
| E500–E599 | fontgen | E500 generator failure |
| E600–E699 | compilation | E600 link failure, E601 no sources |
| E700–E799 | AI plane | E701/E705 CXUI-B, E710/E711 AI desktop, E712–E714 capabilities |
| E801–E899 | VM runtime | stack, pc, fuel, opcode faults |
| E900–E919 | packaging & images | E900 no build, E901 format, E902–E90B tools, E912–E919 image stages |
| E920–E929 | dependencies | E920 missing, E921 python, E924 index, E925 no source |
| W1xx/W2xx/W3xx | warnings | W101 grid paging, W110 bitmap fonts, W211 shell-only key, W301 unimported module |

---

<a name="23"></a>
## 23. Appendices

### A. Enumerations

| Name | Values |
|---|---|
| `kind` | full_desktop, kiosk, touch_grid, embedded, signage, industrial_hmi, greeter, dashboard, eink_panel, widget, ai_desktop |
| `role` | application, shell, appliance |
| `render` | auto, x11, wayland, win32, cocoa, qt, gtk, drm, headless, remote, eink |
| `controls` | painted, native, hybrid |
| `gpu` | none, gl, vulkan |
| `script_mode` | aot, vm, hybrid |
| `arch` | x86_64, i686, aarch64, armv7, riscv64, ppc64le, s390x |
| package formats | cxpkg, tar, zip, deb, rpm, appimage, flatpak, snap, nsis, msi, macapp, dmg, pkg, oci |
| bootloaders | grub, systemd-boot, limine |
| icon styles | filled, outlined, rounded, sharp |
| launcher styles | classic, flyout, grid, tiles, search, rail |

### B. Typical invocations

```bash
# validate in CI
gen-desktop lint desktop.yaml --strict --report json

# production desktop, everything compiled in
gen-desktop build desktop.yaml --script-mode aot --target linux --render wayland \
    --role shell --gpu gl --boot systemd --out out/desktop

# extensible build, VM embedded, hot reload for development
gen-desktop build desktop.yaml --script-mode hybrid --vm-hot-reload --vm-sandbox strict --out out/dev

# cross-compile with clang and a sysroot
gen-desktop build desktop.yaml --arch aarch64 --compiler clang++ --sysroot /opt/sysroots/arm64 --out out/arm64

# acquire missing tools automatically
gen-desktop build desktop.yaml --download --out out/auto

# deliver
gen-desktop package desktop.yaml --format deb --format appimage --format flatpak --out out/desktop

# bootable installer, UEFI + legacy
gen-desktop image desktop.yaml --boot-mode both --media iso --image-mode installer \
    --kernel-source /usr/src/linux --download --out out/iso

# write to USB
gen-desktop image desktop.yaml --media usb --usb-device /dev/sdX --out out/iso
```

### C. The invariant

Generated `app.cpp` and the application header never change per operating system. All platform logic lives in `libcppux`, selected by compile flags. Every subsystem in this manual exists to preserve that contract.
