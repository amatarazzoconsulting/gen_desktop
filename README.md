# gen-desktop

**Declarative definitions and scripts in. Native desktop components, packages, and bootable images out.**

`gen-desktop` is the compiler front end for **CPPUX 1.0** — a cross-platform framework for building device interfaces: desktops, kiosks, dashboards, widgets, industrial panels, and appliances. You describe *what the device is* in YAML and *what it does* in a small Python-like language; the compiler emits portable C++20, gathers every asset into a hashed tree, and can package or image the result.

![python](https://img.shields.io/badge/python-3.11%2B-blue)
![cxx](https://img.shields.io/badge/C%2B%2B-20-blue)
![abi](https://img.shields.io/badge/plugin%20ABI-1-green)
![license](https://img.shields.io/badge/license-MIT-lightgrey)

---

## Why

Building a device UI usually means picking a toolkit, writing platform-specific glue, and then discovering that your kiosk, your desktop, and your embedded panel share nothing.

CPPUX inverts that:

- **One definition, many devices.** Profiles and overlays produce variants; the same scripts build for Linux, Windows, and macOS.
- **One header, flags only.** Generated `app.cpp` never changes per OS. Platform logic lives in the runtime, selected by compile flags.
- **Nothing discovered at runtime.** Every tool, asset, and component is declared, verified, and baked at build time.
- **Missing dependencies are fatal.** No silent skips, no half-built artifacts — unless you explicitly authorize acquisition.

---

## Highlights

| | |
|---|---|
| **Dual script backend** | Compile scripts to C++20 (`aot`), to bytecode on a VM **embedded in the produced program** (`vm`), or both (`hybrid`) |
| **Dependency contract** | Every external tool checked before use; `--download` is the explicit authorization to fetch |
| **11 component kinds** | desktop, kiosk, touch grid, embedded, signage, industrial HMI, greeter, dashboard, e-ink, widget, AI desktop |
| **7 architectures** | x86_64, i686, aarch64, armv7, riscv64, ppc64le, s390x |
| **Standard component ABI** | Abstract C++ template family plus a stable C ABI, generated in both directions |
| **14 package formats** | cxpkg, tar, zip, deb, rpm, AppImage, Flatpak, Snap, NSIS, MSI, .app, dmg, pkg, OCI |
| **Bootable images** | Kernel, initramfs, drivers, session, bootloader; hybrid UEFI + legacy ISO or direct USB |
| **Reproducible assets** | Tree-shaken Material icons, verified URL bundles, SHA-256 manifest, lockfile, offline builds |

---

## Quick start

```bash
pip install -e .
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

**`device.yaml`**

```yaml
apiVersion: cppux/v1
kind: full_desktop
metadata: { name: hello, version: 1.0.0 }
scripts: [main.cx]
target: { platform: linux, render: wayland, role: shell }
tokens:
  color: { primary: "#0078D4", surface: "#F5F5F5" }
shell:
  taskbar:
    position: bottom
    height: 48px
    items: [{type: app_launcher}, {type: taskbar_buttons}, {type: clock}]
```

**`main.cx`**

```python
from "lib::ui" import ui
from "material:rounded" import icons:
    sizes = [16, 24, 32]

on boot:
    ui.toast("Desktop ready", icon=icons.check)
```

```bash
gen-desktop lint device.yaml --strict
gen-desktop build --input device.yaml --out build --verbose
gen-desktop preview device.yaml build/preview.png
```

---

## The dependency contract

Every external tool, library, and component is verified **before** the stage that needs it. If something is missing, the build stops with an actionable diagnostic.

```
$ gen-desktop build --input device.yaml --out build
error E920: missing required dependencies for C++ compilation:
  - g++                  install: g++   |   or: --download g++
re-run with --download to fetch automatically, or install the items above.
$ echo $?
10
```

Authorize acquisition explicitly:

```bash
gen-desktop build --input device.yaml --download              # everything downloadable
gen-desktop image device.yaml --download xorriso,mksquashfs   # only these
gen-desktop build --input device.yaml --download fontgen=https://example.com/fontgen.tar.gz
gen-desktop image device.yaml --download --download-from https://tools.example.com/cppux
```

Downloads are cached, SHA-256 verified, and recorded. Exit code **10** is reserved for dependency failures.

---

## Two backends, one contract

| Mode | Scripts become | VM linked | Use for |
|---|---|---|---|
| `aot` | C++20, compiled in | no | production desktops, appliances, widgets |
| `vm` | bytecode arrays inside the binary | yes | hot reload, user scripts, sandboxed extension |
| `hybrid` | core to C++, marked scripts to bytecode | yes | fast core, extensible periphery |

```yaml
scripts:
  - { source: main.cx, mode: aot }
  - { source: user.ps, mode: vm, sandbox: strict, fuel: 300000 }
```

The VM is **instantiated inside the produced program** — bytecode becomes `const uint8_t[]`, `libcppux-vm` is linked, and `vm_boot.cpp` attaches it before `app.run()`. There is no external interpreter.

Both backends resolve calls through the same host registry, so a plugin behaves identically either way.

```bash
gen-desktop bytecode main.cx -o main.cxb
gen-desktop dis main.cxb
```

---

## Writing components

Capabilities enter a program only through `import`. System libraries are plugins; your components are plugins.

```python
from "lib:cppux-netinfo" import netinfo:
    def networks() -> array
    def connect(ssid: str, key: str) -> bool callback done(ok, err)
```

Scaffold the producer from that declaration:

```bash
gen-desktop component netinfo --kind service --from-import main.cx --out ./scaffold
```

Implement against the C ABI (or the abstract C++ template), build a shared library, place it in `paths.plugins`. Both sides are verified against the same `.cxmanifest` at load time — ABI, signatures, and symbol presence. Marshalling is never hand-written.

---

## Commands

| Command | Purpose |
|---|---|
| `build --input FILE` | full pipeline to a native component |
| `lint FILE` | validate only; CI gate |
| `fetch FILE` | prefetch URL imports for offline builds |
| `preview FILE OUT.png` | headless render (`--at`, `--state`) |
| `schema` | emit JSON Schema for editor integration |
| `migrate FILE` | upgrade an older definition to `cppux/v1` |
| `bytecode SCRIPT -o OUT` | compile one script to `.cxb` |
| `dis FILE.cxb` | disassemble bytecode |
| `component NAME` | scaffold a component from the abstract template |
| `plugin new NAME` | scaffold a plugin project |
| `package FILE --format F` | produce delivery packages |
| `image FILE` | produce a bootable OS image |
| `repo add\|list\|verify` | manage package repositories |
| `icons list\|add` | inspect icon assets |
| `doctor` | probe the environment |

Global: `--version`, `--help`. Most commands accept the `--download` family.

---

## What a build produces

```
out/
├── gen/                    emitted C++20, import bridges, host registry, ABI header
│   └── vm/                 embedded bytecode arrays (vm/hybrid)
├── resources/
│   ├── icons/ images/ sounds/ fonts/
│   ├── manifest.json       origin + sha256 per asset
│   └── component.json
├── bin/
│   ├── <name>
│   └── plugins/*.so|dll|dylib
├── deploy/                 systemd unit / .desktop / launch.sh
├── package/                delivery artifacts
├── image/                  kernel, initramfs, rootfs, ISO or USB
├── CMakeLists.txt          rebuildable without Python
└── cppux.log
```

The generated tree rebuilds with CMake alone — no Python, no network.

---

## Reproducible builds

```bash
gen-desktop fetch device.yaml            # populate cache + cppux.lock.json
gen-desktop build --input device.yaml --offline --out out/repro
```

Icons are tree-shaken to referenced names, fetched from a pinned Material release, rasterized to tintable A8 atlases, and recorded with license and byte cost. URL bundles are checksum-pinned and traversal-guarded.

---

## Delivering

```bash
# desktop applications
gen-desktop package device.yaml --format deb --format appimage --format flatpak --out out

# cross-platform
gen-desktop package device.yaml --format msi --format dmg --out out

# appliances
gen-desktop image device.yaml --boot-mode both --media iso --image-mode appliance --out out/iso
gen-desktop image device.yaml --media usb --usb-device /dev/sdX --out out/iso
```

---

## Repository layout

```
gen-desktop/
├── pyproject.toml
└── src/cppux_build/
    ├── cli.py commands.py errors.py log.py paths.py
    ├── deps.py                 dependency gate + --download
    ├── loader.py schema.py validate.py
    ├── toolchain.py abi.py
    ├── cx/                     lexer, ast, parser, semantic,
    │                           emitter (AOT), bytecode, compiler (VM), disasm
    ├── hostabi.py imports.py acquire.py assets.py material.py
    ├── codegen.py vmgen.py build.py boot.py
    └── package.py osimage.py ai.py
```

---

## Requirements

| | Minimum | Notes |
|---|---|---|
| Python | 3.11 | the compiler |
| PyYAML | 6.0 | definition parsing |
| jsonschema | 4.0 | schema validation |
| C++ compiler | GCC 12 / Clang 16 / MSVC 19.30 | C++20, coroutines for `await` |
| CMake | 3.16 | emitted project files |
| CPPUX runtime | 1.0 | `libcppux`; `libcppux-vm` for VM modes |

Additional tools are required only by the stages that use them (packaging, image assembly, `fontgen`). `doctor` reports exactly what is present.

---

## Exit codes

| Code | Meaning |
|---|---|
| 0 | success |
| 1 | parse or validation error |
| 2 | command-line error |
| 4 | compile or link failure |
| 5 | fontgen failure |
| 6 | asset processing failure |
| 7 | acquisition failure |
| 8 | package or image failure |
| 9 | VM runtime fault |
| 10 | **missing dependency** |

Diagnostics carry stable codes (`E0xx` schema, `E2xx` target, `E3xx` script, `E4xx` imports/paths/URL, `E9xx` packaging/images/deps). Use `--report json` for CI.

---

## Project status

**The compiler front end is implemented**: definition loading and validation, the full CXScript lexer/parser/semantic pass, both lowering backends, import resolution and URL acquisition, asset materialization, CMake emission, toolchain selection, packaging recipes, and image assembly orchestration.

**The runtime is a separate deliverable.** Generated code targets the documented `libcppux` contracts (`cppux_app.hpp`, `value`, `plugin.h`, `host.hpp`, `assets.h`, `icons.h`, the `lib::` modules, and the device/font backends). Those headers must be present at the include and link paths you supply.

A few pieces are intentionally compact and marked as such in the source: the pure-Python SVG scanline rasterizer, the pinned Material fetch with offline fallback, and the C++ symbol-binding helpers that live in the runtime contracts. These are the natural places to harden first.

### Roadmap

- [ ] Reference `libcppux` runtime headers and a minimal headless backend
- [ ] Golden-image test suite for `preview`
- [ ] Runtime conformance suite for the plugin ABI
- [ ] Production SVG rasterizer (optional Cairo path)
- [ ] Signed package publishing and repository verification

---

## Design rules

These are enforced, not aspirational:

1. Paint handlers are pure — no I/O, no network, no allocation.
2. Missing dependencies are fatal; `--download` is the authorization.
3. Every library is a plugin; there is no privileged code path.
4. Unsupported operations return a typed failure — never a silent no-op.
5. Generated `app.cpp` and the application header never change per OS.
6. Nothing is discovered at runtime; every asset and capability is declared and baked.

---

## Contributing

Issues and pull requests welcome. Please:

- run `gen-desktop lint` on any definition you add,
- keep the CLI surface and diagnostic codes stable within a major,
- add a fixture under `examples/` for new kinds or import schemes,
- never introduce a silent fallback for a missing dependency.

---

## License

MIT. Material Design Icons are fetched from Google's pinned release under Apache-2.0; the compiler emits the required NOTICE into the resource tree.
