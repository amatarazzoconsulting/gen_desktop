<!-- docs/gen_desktop_manual.md -->
# gen-desktop 1.0 — Production Manual

This manual is the authoritative guide to building devices with `gen-desktop`, the compiler front end for the CPPUX contract. It covers installation, the dependency contract, the definition language, both script backends, the native CPPUX build integration, packaging, bootable images, and operations. Language details live in [cxscript.md](cxscript.md); the native C++ library is documented in [cppux.md](cppux.md).

## Contents

1. [Purpose and scope](#1-purpose-and-scope)
2. [Installation and verification](#2-installation-and-verification)
3. [The dependency contract](#3-the-dependency-contract)
4. [Quick start](#4-quick-start)
5. [Command overview](#5-command-overview)
6. [`build` — complete option reference](#6-build--complete-option-reference)
7. [Utility commands](#7-utility-commands)
8. [`package` — delivery formats](#8-package--delivery-formats)
9. [`image` — bootable OS images](#9-image--bootable-os-images)
10. [Build pipeline, output layout, exit codes](#10-build-pipeline-output-layout-exit-codes)
11. [Boot artifacts and deployment](#11-boot-artifacts-and-deployment)
12. [The definition language](#12-the-definition-language)
13. [Component kinds](#13-component-kinds)
14. [Board files](#14-board-files)
15. [Interaction profiles](#15-interaction-profiles)
16. [State, connectors, durability, security](#16-state-connectors-durability-security)
17. [Context and biometrics](#17-context-and-biometrics)
18. [Script backends and the embedded VM](#18-script-backends-and-the-embedded-vm)
19. [Imports and the asset pipeline](#19-imports-and-the-asset-pipeline)
20. [Native CPPUX build integration](#20-native-cppux-build-integration)
21. [Reproducible and offline builds](#21-reproducible-and-offline-builds)
22. [Logs and troubleshooting](#22-logs-and-troubleshooting)

---

## 1. Purpose and scope

### 1.1 What it does

`gen-desktop` turns a declarative device definition (YAML, `apiVersion: cppux/v1`) plus CXScript sources into a native deliverable:

- validates the definition against a JSON Schema and cross-field semantic rules;
- compiles each script **ahead of time to C++20** (`aot`), to **bytecode executed by a VM embedded inside the produced program** (`vm`), or a **hybrid** of both;
- resolves every `import` (system libraries, native plugins, URL bundles, Material icons, images, sounds, application scripts) and materializes assets with a SHA-256 manifest;
- emits a rebuildable CMake project, compiles and links it with a selected toolchain (7 architectures, 3 OS families);
- optionally builds the **native CPPUX library from a source checkout** and links it (and its VM canvas plugin) into the application;
- produces 14 package formats and bootable Linux OS images (kernel, drivers, initramfs, session, bootloader, ISO/USB).

### 1.2 What it does not do

- It does not discover anything at runtime. Every tool, asset, and capability is declared, verified, and baked at build time.
- It does not silently skip missing dependencies. Missing tools are **fatal** (exit code 10) unless `--download` explicitly authorizes acquisition.
- It does not ship the concrete `libcppux` runtime headers or the production VM (`cppux/vm/vm.hpp`). Generated code targets those documented contracts; the bundled native library (`cppux-package/cppux/`) can be built and linked with `--cppux-source`. See the status table in [README.md](README.md).

### 1.3 Design rules (enforced)

1. Paint handlers are pure — no I/O, no network, no allocation.
2. Missing dependencies are fatal; `--download` is the authorization to acquire them.
3. Every library is a plugin; there is no privileged code path.
4. Unsupported operations return a typed failure — never a silent no-op.
5. Generated `app.cpp` and the application header never change per operating system; platform behavior is selected through compile flags.
6. Nothing is discovered at runtime; every asset and capability is declared and baked.

## 2. Installation and verification

### 2.1 Requirements

| Requirement | Minimum | Notes |
|---|---|---|
| Python | 3.11 | Compiler front end (`requires-python >= 3.11`). |
| PyYAML | 6.0 | Definition parsing. |
| jsonschema | 4.0 | Draft 2020-12 schema validation. |
| C++ compiler | GCC 12 / Clang 16 / MSVC 19.30 | Generated code is C++20 (coroutines for `await`). The bundled native library itself builds as C++17; its adapter test uses C++20. |
| CMake | 3.16 | Emitted project files; required for `--cppux-source`. |
| CPPUX runtime | contract 1.0 | `libcppux` (+ `libcppux-vm` for VM modes) at the include/link paths you supply, or the bundled native tree via `--cppux-source`. |

Stage-specific tools (packaging, image assembly, `fontgen`) are required only by the stages that use them; `doctor` reports exactly what is present.

### 2.2 Install

```sh
cd cppux-package/gen-desktop
python -m pip install -e .
gen-desktop --version        # gen-desktop 1.0.0
```

Both `gen-desktop` and `cppux-build` are installed as console scripts pointing at `cppux_build.cli:main`.

### 2.3 Verify

```sh
gen-desktop doctor
```

```
host: linux/x86_64   download: disabled
  OK   g++                  /usr/bin/g++
  OK   cmake                /usr/bin/cmake
  MISS fontgen              cppux-fontgen
  OK   py:yaml
  OK   py:jsonschema
```

`doctor` probes every registered tool for the host platform (optional tools show `opt`), plus the two Python packages. It never downloads anything.

Run the compiler's regression suite after installation:

```sh
python -m unittest discover -s tests -v
```

## 3. The dependency contract

Every external tool is verified **before** the stage that needs it. If something is missing, the build stops with an actionable diagnostic and exit code **10**:

```
$ gen-desktop build --input device.yaml --out build
error E920: missing required dependencies for C++ compilation:
  - g++                  install: g++   |   or: --download g++
re-run with --download to fetch automatically, or install the items above.
$ echo $?
10
```

### 3.1 Authorizing acquisition

`--download` accepts three forms:

| Form | Meaning |
|---|---|
| `--download` | Everything downloadable that the build requires. |
| `--download xorriso,mksquashfs` | Only the named items. |
| `--download fontgen=https://example.com/fontgen.tar.gz` | A named item from an explicit archive URL. |

Related options: `--download-from URL` (a tool repository serving `tools.json` with `url`/`sha256` per tool), `--download-dir DIR` (cache root; default `~/.cache/cppux/tools`), `--download-timeout S` (default 60), `--allow-insecure` (permit `http://`), `--no-verify` (explicitly skip checksum verification — discouraged).

Acquisition rules (implemented in `deps.py`):

- Downloads stream with a **512 MB cap** per tool.
- A **trusted SHA-256 is required by default**: from the tool registry, the `tools.json` index, or `--no-verify` as an explicit opt-out (`E430` otherwise).
- Archives are inspected traversal-safely; only a **regular file named like the expected executable** is extracted into `<cache>/bin`, made executable, and recorded in `<cache>/<name>.json` with URL, digest, and path.
- `http://` URLs require `--allow-insecure` (`E431`).

### 3.2 Python packages

If `yaml` or `jsonschema` is missing, the CLI fails with `E921` before any work — unless `--download` (or `--download python`) authorizes `pip install PyYAML>=6.0 jsonschema>=4.0` into the current interpreter.

### 3.3 Registered tools

The registry (`deps.REG`) covers: `g++`, `clang++`, `cl`, `cmake`, `pkg-config`, `make`, `fontgen`, `dpkg-deb`, `rpmbuild`, `appimagetool`, `flatpak-builder`, `snapcraft`, `makensis`, `wix`, `hdiutil`, `pkgbuild`, `podman`, `xorriso`, `mksquashfs`, `grub-mkimage`, `grub-mkstandalone`, `isohybrid` (optional), `mkfs.vfat`, `mmd`, `mcopy`, `cpio`, `gzip`, `busybox`, `dracut` (optional), `dd`, `cage` (optional), `dtc` (optional). Each entry carries per-platform install hints (apt/dnf/brew/choco) and, where available, a pinned download URL template.

## 4. Quick start

**`device.yaml`**

```yaml
apiVersion: cppux/v1
kind: full_desktop

metadata:
  name: hello
  version: 1.0.0

scripts:
  - main.cx

target:
  platform: linux
  render: wayland
  role: shell

tokens:
  color:
    primary: "#0078D4"
    surface: "#F5F5F5"

shell:
  taskbar:
    position: bottom
    height: 48px
    items:
      - type: app_launcher
      - type: taskbar_buttons
      - type: clock
```

**`main.cx`**

```python
from "lib::ui" import ui
from "material:rounded" import icons:
    sizes = [16, 24, 32]

on boot:
    ui.toast("Desktop ready", icon=icons.check)
```

Validate, build, inspect:

```sh
gen-desktop lint device.yaml --strict
gen-desktop build --input device.yaml --out build --verbose
gen-desktop preview device.yaml build/preview.png --at 12:00
```

> Status: `preview` currently reports the planned headless render (with `--at`, `--state`, `--widget-size`) rather than executing it; see [README.md](README.md).

The build prints the binary path on success and writes `gen-desktop.log` (override with `--log`).

## 5. Command overview

| Command | Purpose |
|---|---|
| `build --input FILE` | Full pipeline to a native component/application. |
| `lint FILE` | Validate only (schema + semantics + script analysis); CI gate. |
| `fetch FILE` | Prefetch URL imports into the cache and lockfile for offline builds. |
| `preview FILE OUT.png` | Headless render plan; `--at`, `--state`, `--widget-size`. |
| `schema` | Print the JSON Schema (Draft 2020-12) for editor integration. |
| `migrate FILE` | Upgrade an older definition in place to `cppux/v1`. |
| `bytecode SCRIPT -o OUT.cxb` | Compile one script to a `.cxb` container (`--strip` removes names/debug). |
| `dis FILE.cxb` | Disassemble bytecode. |
| `component NAME` | Scaffold a producer from the abstract C++ template (`--kind`, `--level`, `--from-import`). |
| `plugin new NAME` | Scaffold a plugin project into `./scaffold`. |
| `package FILE --format F` | Produce delivery packages (repeat `--format`). |
| `image FILE` | Produce a bootable OS image. |
| `repo add/list/verify [URL]` | Manage `cppux-repos.json` package repositories. |
| `icons list/add [NAME]` | Inspect the built-in fallback icon set / import a Material SVG into `assets/`. |
| `libs list/show [NAME]` | Inspect the 28-system-library catalog. |
| `conform [--target P] [--lib N]` | Catalog conformance check (metadata level). |
| `doctor` | Probe the build environment. |

Global: `--version`, `--help`. Most commands accept the `--download` family. Default log file: `gen-desktop.log` in the working directory.

## 6. `build` — complete option reference

### 6.1 Input and validation

| Option | Default | Meaning |
|---|---|---|
| `--input FILE` | required | The device definition. |
| `--board FILE` | — | Board file merged over the definition (§14). |
| `--profile NAME` | — | Named profile from `profiles:` merged last. |
| `--strict` | off | Warnings become failures. |
| `--app` | — | Accepted; reserved (not yet wired). |

### 6.2 Target and backend

| Option | Values | Meaning |
|---|---|---|
| `--target` | `auto linux windows macos` | Overrides `target.platform`; `auto` = host. |
| `--arch` | `x86_64 i686 aarch64 armv7 riscv64 ppc64le s390x` | Overrides `target.arch`. |
| `--triple` | e.g. `aarch64-linux-gnu` | Explicit target triple (else derived per arch/platform). |
| `--role` | `application shell appliance` | `shell` is Linux-only (`E210`). |
| `--render` | `auto x11 wayland win32 cocoa qt gtk drm headless remote eink` | Selects render backend and link libraries. |
| `--controls` | `painted native hybrid` | Control rendering strategy → `CPPUX_CONTROLS`. |
| `--gpu` | `none gl vulkan` | GPU acceleration → `CPPUX_GPU` + link libs. |
| `--host` | `qt gtk native` (default `native`) | Host integration for boot environment (`QT_QPA_PLATFORM`, `GDK_BACKEND`). |
| `--qpa` | e.g. `eglfs`, `linuxfb` | Qt platform plugin; affects systemd unit (§11). |

### 6.3 Script backend and VM

| Option | Default | Meaning |
|---|---|---|
| `--script-mode` | `aot` | `aot`, `vm`, or `hybrid`. |
| `--vm-heap-mb` | 16 | VM heap budget. |
| `--vm-fuel` | 2000000 | Instruction budget per activation. |
| `--vm-stack-depth` | 256 | Call-stack limit. |
| `--vm-sandbox` | `standard` | `strict`, `standard`, `off`. |
| `--vm-allow-source` | off | Permit source loading; requires a sandbox (`E331`). |
| `--vm-allow-dynamic-import` | off | Requires the `dynamic_import` capability (`E332`). |
| `--vm-hot-reload` | off | Hot reload; warned on appliances (`W330`). |
| `--vm-trace` | off | Instruction tracing. |
| `--vm-jit` | `off` | `off` or `baseline`. |
| `--strip-bytecode` | off | Strip names/debug from embedded bytecode. |

Definition-level `vm:` values override CLI values in the emitted `vm_config.json`/`vm_boot.cpp`; per-script `mode`, `sandbox`, `fuel` override both (§18).

### 6.4 Native CPPUX

| Option | Meaning |
|---|---|
| `--cppux-source DIR` | Build the native CPPUX library from this CMake source tree and link it (§20). Tree must contain `CMakeLists.txt` and `include/cppux.h` (`E604`). |
| `--build-cppux-plugin` | Also build `cppux_vm_plugin` from that tree; requires `--cppux-source` and VM/hybrid mode. |
| `--cppux-vm-plugin LIBRARY` | Link an existing plugin shared/import library; requires VM/hybrid mode; file must exist. |

### 6.5 Toolchain

| Option | Default | Meaning |
|---|---|---|
| `--compiler` | `g++` (or `build.compiler`) | Driver; `cl`/`clang-cl` select MSVC-style flags. |
| `--std` | `c++20` | Language standard. |
| `--opt` | `O2` | Optimization (`O0`…`O3`, `Os`, MSVC `/O2`…). |
| `--lto` | off | Link-time optimization. |
| `--sanitize` | — | Repeatable: `address`, `undefined`, … |
| `--toolchain FILE` | — | CMake toolchain file (cross builds). |
| `--sysroot DIR` | — | Cross sysroot. |
| `--include-path DIR` | — | Repeatable extra include dirs. |
| `--lib-path DIR` | — | Repeatable extra library dirs. |
| `--jobs N` | 0 | Parallelism for the native CPPUX build (not direct compilation). |
| `--linker` | — | Select the linker for GCC/Clang drivers (`-fuse-ld=`, e.g. `lld`, `gold`, a path); `E606` with the MSVC driver, which always uses `link.exe`. |

Cross-compilation is detected automatically when arch/platform differ from the host or a sysroot/toolchain is given; the driver switches to `<triple>-g++` if present, else `clang++ --target=<triple>`. Per-arch CPU flags are applied (e.g. `-march=x86-64-v2`, `-march=armv8-a`, `-mcpu=power8`, `-march=z13`) unless the board supplies `cpu_flags`.

### 6.6 Output, paths, downloads

| Option | Default | Meaning |
|---|---|---|
| `--out DIR` | `./build` | Build root. |
| `--bin-dir DIR` | `<out>/bin` | Binary directory. |
| `--plugin-path DIR` | — | Repeatable; plugin search path (else `paths.plugins`). |
| `--cache-dir DIR` | `~/.cache/cppux` | Asset/download cache. |
| `--offline` | off | Use only cached acquisitions (`E432` on miss). |
| `--max-download SIZE` | `64M` | Per-asset download cap (`K`/`M` suffixes). |
| `--lockfile FILE` | `cppux.lock.json` | Acquisition lockfile. |
| `--asset-mode` | `copy` | `copy` or `move` assets into the output. |
| `--resources-dir`, `--plugins-dir`, `--asset-path`, `--app-mode` | — | Accepted; reserved / not fully wired. |
| `--runtime-root DIR` | — | Path to a `libcppux` runtime distribution. Adds `<DIR>/include` and `<DIR>/lib` to the include/library search paths (flat layouts accepted). Missing contract headers fail fast with `E602`; a non-directory is `E605`. |

### 6.7 Icons and fonts

| Option | Meaning |
|---|---|
| `--icon-style` | `filled outlined rounded sharp` (else the `material:` suffix). |
| `--icon-sizes` | Comma list, e.g. `16,24,32` (else import `sizes`, else board-derived defaults). |
| `--icon-fill` | Hex tint; additionally emits BGRA atlases beside the A8 atlases. |
| `--material-offline` | Never fetch; use cache or the 12-icon built-in fallback set. |
| `--material-tag` | Pin a different Material release tag (default `v1.0.0`). |
| `--font-system`, `--fontgen` | Accepted; font generation is driven by `fonts.fontgen` in the definition and the registered `fontgen` tool. |

### 6.8 Widget placement

`--widget-layer {desktop,normal,overlay}`, `--widget-anchor ANCHOR`, `--widget-size WxH` override the `widget:` block. `--widget-instance` is accepted but reserved.

### 6.9 Boot and diagnostics

`--boot {autostart,systemd,kiosk,boot2qt,none}` (default `none`), `--restart {on-failure,always,no}` (default `on-failure`), `--verbose`, `--report {text,json}`, `--log FILE`.

### 6.10 Precedence

CLI > profile > board > `extends` chain > the definition itself > built-in defaults. Tokens (`$section.key`) resolve after merging. Path resolution: CLI > config > defaults; relative paths resolve against the definition's directory; only a **leading** `~` expands to the home directory.

## 7. Utility commands

- **`fetch FILE`** — parses the definition's `scripts:` and prefetches every `url` import into the cache, writing `cppux.lock.json`. (Application scripts under `applications:` are acquired during `build`, not `fetch`.)
- **`lint FILE`** — schema + semantic validation + full script analysis with the same gates as `build`; `--report json` emits machine-readable diagnostics; exit 1 on errors (or warnings with `--strict`).
- **`schema`** — prints the JSON Schema; wire it into editors for completion/validation.
- **`migrate FILE`** — rewrites in place: sets `apiVersion: cppux/v1`, infers `kind` from legacy keys (`kiosk`, `grid`, `embedded`, else `full_desktop`), renames `targets`→`target`, `desktop_shell`→`shell`.
- **`bytecode SCRIPT -o OUT`** — standalone compilation. The script is analyzed as an *application* in VM mode with **no capabilities granted**, so capability-gated calls are rejected here by design.
- **`dis FILE`** — human-readable dump: constants, functions (arity/locals/upvals/async), decoded instructions, event registrations.
- **`component NAME`** — scaffolds `<out>/<name>/` with `<name>.cpp` (abstract C++ template), `<name>.cxmanifest`, and a CMake project. `--kind {plugin,service,widget,source,library}`, `--level {L0..L3}` (default L3), `--from-import FILE` derives method signatures from a script's import declaration. See [plugin_build.md](plugin_build.md).
- **`libs list` / `libs show NAME`** — the system-library catalog with levels, capabilities, function counts, platforms, per-OS backends, and async markers. See [system_lib.md](system_lib.md).
- **`conform --target linux [--lib NAME]`** — verifies catalog invariants (L0 platform coverage, backend presence, async/API consistency) and prints the ten-test conformance matrix. Runtime conformance must be run on the target separately.
- **`repo add URL` / `repo list`** — maintains `cppux-repos.json` (entries pinned). `repo verify` reports intent; signature/reachability verification is not automated yet.
- **`icons list`** — prints the built-in fallback icon names: `wifi apps search check warning refresh clock calendar phone battery signal mic`. **`icons add NAME`** imports the Material SVG into `<assets-dir>/<name>.svg` (default `assets/`), reusing the pinned-tag fetch and cache that asset materialisation uses. `--style {filled,outlined,rounded,sharp}` selects the icon style, `--tag` pins a tag, `--cache-dir` sets the cache, and `--offline` resolves from the cache or the built-in fallback so the import stays deterministic (unknown icons fail with `E432`).

## 8. `package` — delivery formats

```sh
gen-desktop package device.yaml --format deb --format appimage --out build
```

Requires a prior successful `build` into the same `--out` (`E900` otherwise). Default format when none is given: `cxpkg`. Fourteen formats:

| Format | Tool required | Artifact |
|---|---|---|
| `cxpkg` | — | `<name>-<ver>.cxpkg` — zip of `bin/` + `resources/` + `cxmanifest.json` (name, version, kind, abi 1, board id). |
| `tar` | — | `<name>-<ver>-<arch>.tar.gz` incl. `deploy/` when present. |
| `zip` | — | `<name>-<ver>-<arch>.zip`. |
| `deb` | `dpkg-deb` | `<name>_<ver>_<debarch>.deb`; installs `/usr/bin/<name>`, `/usr/share/<name>/`, optional systemd unit; depends `libfreetype6, libfontconfig1`. |
| `rpm` | `rpmbuild` | Generates and builds `<name>.spec` (binary RPM lands in rpmbuild's output tree). |
| `appimage` | `appimagetool` | AppDir with `.desktop` + `AppRun` → `<name>-<ver>-<arch>.AppImage`. |
| `flatpak` | `flatpak-builder` | Manifest `org.cppux.<name>` (override via `package.app_id`), freedesktop 23.08 runtime, Wayland/X11/DRI sockets. |
| `snap` | `snapcraft` | `snapcraft.yaml`, strict confinement, core22. |
| `nsis` | `makensis` | `<name>.nsi` → `<name>-<ver>-setup.exe` with uninstaller and Start-Menu shortcut. |
| `msi` | `wix` | `<name>.wxs` → `<name>-<ver>.msi`. |
| `macapp` | — | `<name>.app` bundle with `Info.plist` (`org.cppux.<name>`, high-resolution capable). |
| `dmg` | `hdiutil` | Compressed UDZO disk image containing the `.app`. |
| `pkg` | `pkgbuild` | Installer package targeting `/Applications/<name>.app`. |
| `oci` | `podman` | Container image `<name>:<ver>` from a generated Debian-slim Dockerfile. |

Architecture mapping for distro packages: `x86_64→amd64`, `i686→i386`, `aarch64→arm64`, `armv7→armhf`, `ppc64le→ppc64el`, etc. `--maintainer` sets the deb maintainer. `--sign`/`--repo` are accepted; signing/publishing is on the roadmap. Tool failures raise `E902`–`E90B` with exit code 8.

## 9. `image` — bootable OS images

```sh
gen-desktop image device.yaml --boot-mode both --media iso --image-mode appliance --out build
```

Requires a prior build (`E900`) and `target.platform: linux` (`E914`). Options: `--boot-mode {uefi,legacy,both}`, `--media {iso,usb}`, `--image-mode {live,installer,appliance}`, `--bootloader {grub,systemd-boot,limine}`, `--kernel-source DIR`, `--kernel-config FILE`, `--kernel-package NAME`, `--usb-device DEV`, `--arch`, `--jobs`. CLI overrides the definition's `image:` block; defaults are `both / iso / live / grub`.

Pipeline (each stage gated on its tools):

1. **Kernel** — from `--kernel-source`: applies `.config`/defconfig, force-enables `CONFIG_DRM`, `CONFIG_DRM_KMS_HELPER`, `CONFIG_INPUT_EVDEV`, `CONFIG_USB_SUPPORT`, `CONFIG_BLK_DEV_INITRD`, `CONFIG_EFI_STUB`, `CONFIG_DEVTMPFS(_MOUNT)`, merges `kernel_fragments`, builds `bzImage`/`Image` + modules, installs modules into the rootfs, and builds/copies the device tree (`kernel_dtb`) for ARM. Otherwise downloads a distro kernel package (`kernel_package`, default `linux-image-amd64`) and extracts it. Failures: `E913`/`E915`.
2. **Drivers** — package groups `mesa`, `drm`, `input`, `firmware`, `wifi`, `audio`, plus `board` (the board file's `drivers:` list). Downloaded and extracted into the rootfs.
3. **Payload** — the built binary into `/usr/bin`, resources into `/usr/share/<name>`, a Wayland session entry, and `/etc/cppux/session.sh` (direct DRM exec for `role: shell` + `render: drm`; otherwise `compositor` — default `cage` — wrapping the app).
4. **Initramfs** — `dracut` when available; otherwise a BusyBox-based initramfs assembled with `cpio | gzip` that mounts proc/sys/dev and either execs the appliance directly or `switch_root`s for installer mode (`E916`).
5. **Install tailoring** — `/etc/cppux/install.json` (hostname, locale, timezone, keyboard, user + groups, disk/filesystem/partitioning/encryption, ESP size, board id, DTB, extra packages, post-install hooks, confirmation) and a `cppux-install` entry script that detects UEFI vs. legacy firmware.
6. **Bootloader** — GRUB `grub.cfg` with live + install entries; or systemd-boot `loader.conf`/entries; or `limine.cfg`. Kernel cmdline carries `cppux.session=<name> cppux.mode=<mode>`.
7. **ISO** — rootfs → zstd SquashFS; for UEFI a 64 MB FAT32 `efi.img` with `BOOTX64.EFI`/`BOOTAA64.EFI` (GRUB standalone or systemd-boot); for legacy a GRUB `core.img` + `cdboot.img` El Torito image; `xorriso` assembles a hybrid ISO (`E917`–`E919`); optional `isohybrid --uefi`.
8. **USB** — with `--usb-device`, writes the ISO with `dd` (**destructive — verify the device path**); without it, emits `image/write-usb.sh` for a controlled later write (`E91A`/`E91B`).

## 10. Build pipeline, output layout, exit codes

Stages, in order (each appears as a section in the log): `deps → load → validate → parse → acquire → materialize → emit → fontgen → compile → boot → done`. The native CPPUX source build runs inside `compile` when enabled.

```
out/
├── gen/                      emitted C++20
│   ├── app.cpp               single entry point — identical across OSes
│   ├── <module>.cpp          AOT modules (app_<name>.cpp for applications)
│   ├── imports/…hpp          per-import consumer bridges; imports.inc; imports_load.cpp
│   ├── host_registry.cpp     bindings shared by AOT and VM
│   ├── abi/component.hpp     abstract component template
│   ├── vm/<module>_bc.cpp    embedded bytecode arrays (vm/hybrid)
│   ├── vm_boot.cpp           VM instantiation + plugin attach (vm/hybrid)
│   └── vm_config.json        effective VM configuration
├── resources/
│   ├── icons/ images/ sounds/ fonts/
│   ├── manifest.json         origin + sha256 + byte cost per asset
│   ├── component.json        kind, mode, arch, platform, driver, board, interaction, state
│   ├── board.json interaction.json state.json   (when configured)
│   └── NOTICE                Material icons license (when used)
├── bin/<name>[.exe]  bin/plugins/*.so|dll|dylib
├── cppux-native-build/       native CPPUX CMake build (with --cppux-source)
├── deploy/                   systemd unit / .desktop / launch.sh (with --boot)
├── package/  image/          delivery artifacts
├── CMakeLists.txt            rebuildable without Python
├── toolchain.cmake           (cross builds)
└── gen-desktop.log           (default; in the working directory unless --log)
```

The generated tree rebuilds with CMake alone once sources/assets/dependencies are present. Platform behavior is selected by compile definitions: `CPPUX_ROLE`, `CPPUX_RENDER`, `CPPUX_GPU`, `CPPUX_CONTROLS`, `CPPUX_SCRIPT_MODE`, `CPPUX_KIND`, `CPPUX_INPUT_*`, `CPPUX_FOCUS_RING`, `CPPUX_TARGET_MIN`, `CPPUX_TIMEOUT_S`, `CPPUX_STATE_*`, and `CPPUX_VM_*` (see [gen_desktop.md](gen_desktop.md) for the numeric encodings).

**Exit codes:** 0 success · 1 parse/validation · 2 CLI · 4 compile/link · 5 fontgen · 6 asset processing · 7 acquisition · 8 package/image/policy · 9 VM runtime fault · **10 missing dependency**. The complete diagnostic-code reference is in [gen_desktop.md §6](gen_desktop.md).

## 11. Boot artifacts and deployment

`--boot` selects the deployment artifacts written to `deploy/` (executable path assumption: `/opt/cppux/bin/<name>`):

| Mode | Artifacts |
|---|---|
| `autostart` | `<name>.desktop` XDG autostart entry + `launch.sh`. |
| `systemd` | `<name>.service` — `Restart=<--restart>`, `RestartSec=2`, `User=cppux`, `SupplementaryGroups=input video render`, ordered after `graphical.target` (or user sessions when a QPA is set). |
| `kiosk` | systemd unit + `launch.sh` that execs `cage -- <exe>` (single-app Wayland compositor). |
| `boot2qt` | systemd unit + `boot2qt.inc` Yocto recipe fragment (`QT_QPA_PLATFORM=eglfs`). |

Environment baked into units/launchers: `QT_QPA_PLATFORM`/`QT_QPA_EGLFS_INTEGRATION` (Qt host), `GDK_BACKEND=wayland` (GTK host), `CPPUX_ROTATION` (board display rotation), `CPPUX_DRM_CONNECTOR` (DRM render + board connector). With `--qpa eglfs|linuxfb` the unit conflicts with `getty@tty1.service`.

## 12. The definition language

YAML, spaces only (**tabs are errors**, `E002`), top level must be a mapping (`E001`). The schema is closed (`additionalProperties: false`); unknown top-level keys are errors. Required: `apiVersion: cppux/v1`, `kind`, `metadata.name`.

### 12.1 Top-level sections

| Section | Purpose |
|---|---|
| `metadata` | `name` (required), `version`, `description` — nothing else. |
| `extends` | List of base definitions, deep-merged in order before this file. |
| `profiles` | Named overlays; `--profile NAME` merges one (`E003` if unknown). |
| `tokens` | Design tokens; any string `$a.b.c` anywhere resolves through this tree (`E030` if unresolvable). |
| `board_file` / `board` | Hardware description (§14). |
| `scripts` | Strings or `{source, mode, sandbox, fuel}` objects. First script names the main module. |
| `applications` | App entries `{name, source, mode, …}`; `.ps` scripts. Hybrid default: apps → VM. |
| `target` | `platform, arch, render, role, controls, gpu, font_system, script_mode` (§6.2). |
| `vm` | VM configuration (§6.3 keys in snake_case). |
| `interaction` | Input profile (§15). |
| `state`, `security` | Persistence and record protection (§16). |
| `context` | Ambient context incl. `biometrics` (§17). |
| `requires` | Build-time library requirements: `libraries: [{name, on, level, optional}]` (`E160/E161/W160`). |
| `capabilities` | Grants consulted by script analysis (§19.4 and cxscript §6). |
| `paths` | `plugins` search list; `runtime.resource_root` / `runtime.plugin_dirs` must be `@exe`-relative or absolute (`E421`). |
| `shell`, `windows` | Shell composition and window policy (runtime contract; shell-only window keys `focus_policy, workspaces, workspace, tiling, snap` warn when role ≠ shell, `W211`). |
| `mobile`, `audio`, `accessibility` | Kind/runtime configuration blocks. |
| `fonts` | `system` (`auto ttf bitmap native builtin`), `fontgen: {font_names, point_sizes, bitmap_filter, output_format}`. |
| `icons` | `sizes` defaults (board-derived when absent). |
| `sources`, `widgets`, `installer`, `copilot` | Data sources, hosted widgets, installer policy, AI copilot (§ ai doc). |
| `repositories` | `[{name, url}]` component repositories for `--download name`. |
| `policy` | Installation/execution policy (runtime contract). |
| `package` | `formats`, `app_id`, `maintainer`. |
| `image` | Boot/media/mode/bootloader, kernel keys, `compositor`, `drivers`, `install` (§9). |
| Kind blocks | `kiosk grid embedded signage hmi greeter dashboard eink widget` (§13). |
| `build` | `compiler`, `standard`, `optimization`, `arch` defaults. |

### 12.2 Merge semantics

`deep_merge` supports `replace` (default), `append`, and `by_name` list strategies; `by_name` merges entries with matching `name`/`id` in place and **retains new entries**. Loader-private `__base__`/`__file__`/`__board_file__` keys are excluded from schema validation.

## 13. Component kinds

Twelve kinds (`schema.KINDS`), each with a stable numeric id baked as `CPPUX_KIND`:

| Id | Kind | Notes |
|---|---|---|
| 0 | `full_desktop` | Complete desktop; typically `role: shell` on Linux. |
| 1 | `kiosk` | Requires `kiosk.primary_app` or `kiosk.home_url` (`E010`); `hide_cursor` disables the pointer channel. |
| 2 | `touch_grid` | Tile grid; >64 tiles warns (`W101`, consider paging). |
| 3 | `embedded` | Industrial/embedded; `min_temp_c < max_temp_c` (`E011`). |
| 4 | `signage` | Display-only: all input channels forced off, focus ring `none`. |
| 5 | `industrial_hmi` | Gloved operation; pair with large `target_min`. |
| 6 | `greeter` | Login/greeter surface. |
| 7 | `dashboard` | Data-dense panels. |
| 8 | `eink_panel` | e-Ink; `render: eink`; display-only allowed. |
| 9 | `widget` | Desktop widget (§ vector_graphics §7); requires `widget.id` (`E012`). |
| 10 | `ai_desktop` | Requires `copilot:` (`E711`); `shell.presentation: ai` requires `shell.fallback` (`E710`). |
| 11 | `mobile` | Requires `role: shell` (`E170`); `mobile.navigation` ∈ `gestures, three_button` (`E171`); board display geometry required (`E224`); warns without a board (`W170`). |

Roles: `application` (default), `shell` (Linux-only desktop shell; unlocks desktop lifecycle events), `appliance` (single-purpose boot target). Render backends `x11 wayland drm qt gtk eink` are rejected on Windows/macOS (`E201`).

## 14. Board files

The motherboard is part of the definition. A board file contains a `board:` mapping (or the mapping directly) with exactly these fields: `id` (required), `soc`, `arch`, `cpu_flags`, `gpu`, `display`, `touch`, `modem`, `audio`, `sensors`, `power`, `kernel`, `drivers`. Unknown keys, missing id, or non-Linux targets are `E222`.

```yaml
# boards/pocket-sm8550.yaml
board:
  id: pocket-sm8550
  soc: qcom-sm8550
  arch: aarch64
  gpu: { driver: adreno740, api: vulkan }
  display: { width: 1440, height: 3120, dpi: 515, refresh_hz: 120,
             rotation: 0, safe_area: { top: 44, bottom: 34 } }
  touch: { controller: goodix, points: 10 }
  modem: { type: cellular, sim: 2 }
  audio: { rate: 48000, block: 256 }
  kernel: { defconfig: sm8550_defconfig, dtb: qcom/sm8550-pocket.dtb,
            fragments: [fragments/cppux.cfg] }
  drivers: [firmware-qcom-adreno, firmware-qcom-wcn]
```

`apply_board` supplies defaults (never overrides explicit values): `target.platform=linux`, `target.arch`, `target.gpu` from `gpu.api`; icon sizes from DPI (**≥300 → [24,32]; ≥160 → [16,24,32]; else [16,24]**); `tokens.display.{width,height,dpi,refresh_hz,rotation}`; `mobile.safe_area`; `audio.rate/block`; `image.drivers += board`; `image.kernel_defconfig/dtb/fragments` from `kernel`. Validation: display width/height positive integers, DPI positive (`E223`); board/target arch conflict (`E222`); GPU override warns (`W220`); modem without the `telephony` capability warns (`W221`). The board summary is logged and written to `resources/board.json`.

## 15. Interaction profiles

`interaction:` declares how a human operates the device. Defaults: `pointer: true, keyboard: true, keypad/touch/gamepad/voice/midi: false, focus_ring: standard, target_min: 44px, timeout_s: 0`.

Kind normalization: `mobile` defaults to touch-only with no focus ring (unless explicitly set); `kiosk.hide_cursor` disables the pointer; `signage` forces every channel off. Validation: unknown ring (`E140`); `target_min` parse (`E141`); <24px unusable (`W140`); touch should use ≥44px (88px for gloves) (`W140`); gamepad requires a visible ring (`E141`); no channels on an interactive kind warns display-only (`W141`); `voice` requires the `speech` capability (`E142`), `midi` the `midi` capability (`E143`); `timeout_s` is appliance-oriented (`W142`).

Emitted: `resources/interaction.json` + defines `CPPUX_INPUT_POINTER/TOUCH/KEYPAD/GAMEPAD`, `CPPUX_FOCUS_RING` (standard=0, high_contrast=1, ten_foot=2, none=3), `CPPUX_TARGET_MIN`, `CPPUX_TIMEOUT_S`. Script events are gated against this profile (`E144` gamepad, `E145` gesture, `E146` midi — see [cxscript.md](cxscript.md)).

## 16. State, connectors, durability, security

```yaml
state:
  persistence: hybrid        # local | server | hybrid
  durability: revisioned     # simple | revisioned | append_only
  retention_years: 10
  connector:
    endpoint: wss://sync.example.com/v1
    cache: ~/.cache/cppux/state
    sync: on_change          # on_change | on_reconnect | interval | manual
    interval: 60s
    conflict: manual         # manual | last_write | server_wins
    offline: read_write_queue # deny | read_only | read_write_queue
    resume: true
security:
  at_rest: aes-256-gcm       # or chacha20-poly1305
  iterations: 600000
  envelope: true             # requires the crypto capability
```

Normalization: `persistence` defaults `local`, `durability` `simple`; server/hybrid get the default connector (endpoint required, `E152`); pure `server` without an explicit connector defaults `offline: deny`. Rules: unknown enums `E150/E151/E153`; `cache: none` cannot queue offline writes (`E154`); offline write queue requires `vault.write` (`E155`); automatic conflict resolution on revisioned/append-only state warns about lost edits (`W150`); kiosk + server state should use `cache: none` (`W152`). Security: unsupported cipher or non-integer iterations `E156`; iterations <100000 warns (`W151`); envelope requires `crypto` (`E157`). Security is validated even without a state block. Emitted: `resources/state.json` + `CPPUX_STATE_PERSIST/DURABILITY/OFFLINE`.

## 17. Context and biometrics

`context:` carries ambient signals (locale, presence, environment — runtime contract). Tier-4 biometrics are legal-grade gated; enabling `context.biometrics` requires **all** of: the `biometrics` capability (`E180`), `processing: on_device` (`E181`), `retain_frames: false` (`E182`), `infer_sensitive: false` (`E183`), `enrollment: required` (`E184`), `opt_out: always_visible` (`E185`), a visible `notice` (`E186`); a recorded `legal_review` is strongly recommended (`W180`). Script calls into `vision.*` additionally require an explicit `biometrics: true` grant. See [ai_copilot_desktop.md §11](ai_copilot_desktop.md).

## 18. Script backends and the embedded VM

| Mode | Scripts become | VM linked | Typical use |
|---|---|---|---|
| `aot` | C++20 compiled into the application | no | Production desktops, appliances, widgets. |
| `vm` | `const uint8_t[]` bytecode arrays | yes | Hot reload, user scripts, sandboxed extensions. |
| `hybrid` | `scripts:` → AOT, `applications:` → VM (per-entry `mode` overrides) | yes | Native core, extensible periphery. |

Per-script entries: `{source: user.ps, mode: vm, sandbox: strict, fuel: 300000}`.

For VM/hybrid builds the generator emits `gen/vm/<module>_bc.cpp` (bytecode arrays), `gen/vm_boot.cpp`, and `gen/vm_config.json`. **The VM is instantiated inside the produced program** — `attach_vm(app)` constructs a static `cppux::vm::VM` with the effective config, loads each module, optionally attaches the CPPUX canvas plugin, binds the shared host registry, registers events, and attaches to the app. There is no external interpreter. Both backends resolve imported calls through the same host registry, so a plugin behaves identically under AOT and VM.

When a canvas plugin is selected, the bootstrap emits:

```cpp
if (!cppux::vm_plugin::attach(vm))
  throw std::runtime_error("CPPUX VM plugin: VM must implement register_native(...), "
                           "unregister_native(...), and publish_surface(...)");
```

The concrete VM runtime must satisfy that contract ([cppux.md §10](cppux.md)). Safety knobs: heap/fuel/stack limits, sandbox levels, `allow_source` (requires a sandbox), `allow_dynamic_import` (requires the capability), hot reload (warned on appliances). Bytecode internals: [cxscript.md §9](cxscript.md).

## 19. Imports and the asset pipeline

Schemes: `lib::name` (built-in system library), `lib:name` or a bare/`.so|.dll|.dylib` path (native plugin), `https://…` (URL bundle, checksum-pinned), `material:style` (icon set), `image:path`, `wav:path`, `application:path` / `.ps`. Resolution order: plugin search paths (CLI `--plugin-path` > `paths.plugins`), then repositories/`--download name=URL` for missing components (`E401`/`E925` are fatal otherwise). URL imports must declare `sha256` for libraries (`E430`); acquisitions are size-capped (`--max-download`, default 64M), traversal/symlink/hardlink-guarded (`E433`), cached under `~/.cache/cppux/downloads/<digest>/`, and recorded in `cppux.lock.json`.

Materialization: icons are tree-shaken to referenced names, rasterized by the pure-Python scanline rasterizer (4× supersampled, curves flattened) into tintable **A8 atlases** (`<style>_a8_<size>.atlas`, `map.json`), with optional pre-tinted BGRA copies; images are wrapped into `CPXIMG01` containers; WAVs must be 16-bit PCM mono/stereo (`E410`); bundles expand per their `cxmanifest.json`. Every asset lands in `resources/manifest.json` with origin, SHA-256, and byte cost; the Apache-2.0 `NOTICE` is emitted when Material icons are used. Full walkthrough: [gen_desktop_usage.md §4](gen_desktop_usage.md).

## 20. Native CPPUX build integration

```sh
gen-desktop build app.yaml --script-mode aot \
    --cppux-source /path/to/cppux --out build/app
```

What happens inside the `compile` stage:

1. The source tree is validated (`CMakeLists.txt` + `include/cppux.h`, else `E604`).
2. CMake configures `<out>/cppux-native-build` with `CPPUX_BUILD_EXAMPLES=OFF`, `CPPUX_BUILD_TESTS=OFF`, `CPPUX_BUILD_VM_PLUGIN=ON|OFF`, the selected compiler, and the cross toolchain file when present. CMake itself is a hard requirement (`E604`).
3. `cmake --build … --config Release --parallel [--jobs N] --target cppux [cppux_vm_plugin]`.
4. The public `include/` dir is added to the include path; the **actual** library artifact is located by searching the build tree (`libcppux.a|.so|.dylib`, `cppux.lib`) — multi-config generators that place outputs under `Release/` are handled — and its directory is added to the library path.
5. The generated application links against it. The emitted `CMakeLists.txt` also carries `add_subdirectory(<source> cppux-native)` + `target_link_libraries(<app> PRIVATE cppux::cppux [cppux_vm_plugin])` so a CMake-only rebuild reproduces the integration.

Plugin variants:

```sh
# build the plugin from source (VM or hybrid required)
gen-desktop build app.yaml --script-mode vm \
    --cppux-source /path/to/cppux --build-cppux-plugin --out build/app

# or use an already-built plugin (.so / .dylib / .dll; Windows links the .lib)
gen-desktop build app.yaml --script-mode vm \
    --cppux-source /path/to/cppux \
    --cppux-vm-plugin /path/to/cppux_vm_plugin.so --out build/app
```

All plugin paths require `--script-mode vm|hybrid` (`E604` in AOT). The plugin is built from the *same* canvas implementation as the native library — it is not a second renderer. Host contract and the 46 bindings: [vector_graphics_usage.md §3](vector_graphics_usage.md) and `cppux-package/cppux/VM_PLUGIN.md`.

## 21. Reproducible and offline builds

```sh
gen-desktop fetch device.yaml                 # populate cache + cppux.lock.json
gen-desktop build --input device.yaml --offline --out out/repro
```

With `--offline`, any uncached acquisition fails (`E432`) rather than touching the network. Icons resolve from the cache or the built-in fallback set (`--material-offline`); the pinned Material tag, lockfile digests, and the resource manifest together make asset drift detectable. Commit `cppux.lock.json` alongside the definition.

## 22. Logs and troubleshooting

The log (default `gen-desktop.log`, override `--log`) is sectioned per stage; every external command is recorded as `CMD cwd=… exit=… :: …` with full output. `--verbose` mirrors sections and command output to stderr. `--report json` emits diagnostics as JSON for CI.

| Symptom | Likely cause | Remedy |
|---|---|---|
| Exit 10, `E920` | Missing tool | Install per the hint, or `--download`. |
| `E401 component not found` | Plugin not on the search path | `--plugin-path`, `paths.plugins`, or `--download name=URL`. |
| `E430 sha256 mismatch / required` | Unpinned or changed download | Pin `sha256` in the import or tool index; never `--no-verify` casually. |
| `E432 offline … not cached` | Offline without prior `fetch` | Run `fetch` online once. |
| `E600 compile/link failed` | See the compile section of the log | Fix the first compiler error; check include/lib paths and runtime contracts. |
| `E602 missing runtime contract header` | `cppux_app.hpp`/`cppux/host.hpp`(/`cppux/vm/vm.hpp`) not found | Supply the `libcppux` runtime via `--runtime-root DIR` (or `--cppux-source`). |
| `E604` | Bad `--cppux-source`, missing CMake, plugin in AOT mode | Point at the native tree root; use VM/hybrid for plugins. |
| `E605 bad --runtime-root` | Runtime root is not a directory | Point `--runtime-root` at the extracted runtime distribution. |
| `E606 --linker with MSVC` | cl.exe cannot select a linker | Drop `--linker`, or build with a GNU/Clang driver. |
| `E210 shell role is Linux-only` | `role: shell` on Windows/macOS | Use `role: application` there. |
| `E310 capability` | Script calls a gated API | Grant it under `capabilities:` (see cxscript §6). |
| `E900 no build output` | `package`/`image` before `build` | Build into the same `--out` first. |

The full diagnostic catalog lives in [gen_desktop.md §6](gen_desktop.md).
