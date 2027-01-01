# gen-desktop

**Declarative definitions and scripts in. Native desktop components, packages, and bootable images out.**

`gen-desktop` is the compiler front end and build system for **CPPUX 1.0** — a cross-platform framework for building device interfaces: desktops, kiosks, dashboards, widgets, industrial panels, and appliances.

You describe *what the device is* in YAML and *what it does* in a small Python-like language called CXScript. The compiler validates the definition, resolves imports, processes assets, and emits portable C++20. It can compile scripts ahead of time, embed bytecode in the resulting application, or combine both approaches.

The native CPPUX library supplies the user-interface components and vector-rendering engine. The new native build integration allows `gen-desktop` to build CPPUX from a source checkout, link it into the generated application, and optionally build and attach its VM canvas plugin.

The resulting project can be compiled, packaged, deployed, or assembled into a bootable device image.

![python](https://img.shields.io/badge/python-3.11%2B-blue)
![cxx](https://img.shields.io/badge/C%2B%2B-20-blue)
![abi](https://img.shields.io/badge/plugin%20ABI-2-green)
![license](https://img.shields.io/badge/license-MIT-lightgrey)

---

## Why

Building a device UI usually means selecting a toolkit, writing platform-specific glue, and then discovering that your kiosk, desktop, and embedded panel share very little code.

CPPUX takes the opposite approach:

- **One definition, many devices.** Profiles and overlays produce variants. The same scripts can target Linux, Windows, and macOS.
- **One generated application source, flags only.** Generated `app.cpp` does not change per operating system. Platform-specific behavior belongs to the runtime and is selected through compile flags.
- **Nothing discovered at runtime.** Every tool, asset, and component is declared, verified, and incorporated at build time.
- **Missing dependencies are fatal.** There are no silent skips or half-built artifacts unless you explicitly authorize acquisition.
- **Native components, not just generated descriptions.** CPPUX can be built as a real C++ library and linked into the generated application.
- **A shared rendering implementation.** Native C++ applications and VM scripts use the same CPPUX canvas implementation rather than maintaining separate rendering engines.

The goal is to make a device definition portable without making the actual device implementation dependent on a browser or a heavyweight external interpreter.

---

## Highlights

| Capability | Description |
|---|---|
| **Dual script backend** | Compile scripts to C++20 (`aot`), bytecode for a VM embedded in the produced program (`vm`), or both (`hybrid`). |
| **Dependency contract** | Every external tool is checked before use. `--download` is the explicit authorization to acquire missing dependencies. |
| **11 component kinds** | desktop, kiosk, touch grid, embedded, signage, industrial HMI, greeter, dashboard, e-ink, widget, AI desktop. |
| **7 architectures** | x86_64, i686, aarch64, armv7, riscv64, ppc64le, s390x. |
| **Standard component ABI** | Abstract C++ template family plus a stable C ABI, generated in both directions. |
| **Native CPPUX build** | Build the CPPUX C++ library directly from a source checkout and link it into the generated application. |
| **Vector graphics canvas** | Paths, curves, arcs, ellipses, rounded rectangles, gradients, clipping, transforms, opacity, shadows, layers, and hit testing. |
| **VM canvas plugin** | A native plugin exposes 46 `cppux.canvas` operations through the plugin ABI. |
| **Image and icon drawing** | RGBA image buffers and tinted RGBA icon buffers can be passed to the native canvas through validated VM bindings. |
| **Font and text system** | Native text layout, font management, UTF-8 handling, fallback fonts, and text rendering. |
| **14 package formats** | cxpkg, tar, zip, deb, rpm, AppImage, Flatpak, Snap, NSIS, MSI, `.app`, dmg, pkg, OCI. |
| **Bootable images** | Kernel, initramfs, drivers, session, and bootloader; hybrid UEFI + legacy ISO or direct USB. |
| **Reproducible assets** | Tree-shaken Material icons, verified URL bundles, SHA-256 manifest, lockfile, and offline builds. |

---

## Quick start

Install the compiler in editable mode and inspect the build environment:

```bash
pip install -e .
gen-desktop doctor
```

Example environment report:

```text
host: linux/x86_64   download: disabled
  OK   g++                  /usr/bin/g++
  OK   cmake                /usr/bin/cmake
  MISS fontgen              cppux-fontgen
  OK   py:yaml
  OK   py:jsonschema
```

The dependency report identifies what is installed and what is missing. It does not silently download tools.

### A first device definition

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

Validate, build, and preview:

```bash
gen-desktop lint device.yaml --strict

gen-desktop build \
    --input device.yaml \
    --out build \
    --verbose

gen-desktop preview device.yaml build/preview.png
```

The preview stage uses the headless rendering path. It can also be given a time and state through `--at` and `--state`.

---

## The dependency contract

Every external tool, library, and component is verified **before** the stage that needs it. If something is missing, the build stops with an actionable diagnostic.

```text
$ gen-desktop build --input device.yaml --out build

error E920: missing required dependencies for C++ compilation:
  - g++                  install: g++   |   or: --download g++

re-run with --download to fetch automatically, or install the items above.

$ echo $?
10
```

Authorize acquisition explicitly:

```bash
# Everything downloadable that the build requires
gen-desktop build --input device.yaml --download

# Only the specified image tools
gen-desktop image device.yaml --download xorriso,mksquashfs

# Acquire a named tool from a specified archive
gen-desktop build --input device.yaml \
    --download fontgen=https://example.com/fontgen.tar.gz

# Use a configured tool repository
gen-desktop image device.yaml \
    --download \
    --download-from https://tools.example.com/cppux
```

Downloads are cached, SHA-256 verified, and recorded. Exit code **10** is reserved for dependency failures.

The dependency contract applies to the native CPPUX build as well. If CMake or the selected C++ compiler is missing, the build reports the failure rather than pretending the native component was built.

---

## Two script backends, one contract

CXScript can be lowered into native C++20, bytecode, or a combination of both.

| Mode | Scripts become | VM linked | Typical use |
|---|---|---|---|
| `aot` | C++20 compiled into the application | No | Production desktops, appliances, and widgets |
| `vm` | Bytecode arrays embedded in the binary | Yes | Hot reload, user scripts, and sandboxed extensions |
| `hybrid` | Core scripts become C++; marked scripts become bytecode | Yes | Fast native core with an extensible periphery |

A definition can select the backend per script:

```yaml
scripts:
  - source: main.cx
    mode: aot

  - source: user.ps
    mode: vm
    sandbox: strict
    fuel: 300000
```

### The embedded VM

The VM is **instantiated inside the produced program**.

For VM and hybrid builds:

1. CXScript is compiled into bytecode.
2. The bytecode is emitted as `const uint8_t[]` data.
3. The VM runtime is linked into the application.
4. Generated `vm_boot.cpp` attaches the VM and its native plugins.
5. The application starts through `app.run()`.

There is no requirement to launch an external interpreter.

Both backends resolve imported calls through the same host registry. A plugin can therefore expose the same native operations to AOT-generated code and VM bytecode, provided the corresponding host binding is available.

Compile and inspect bytecode independently:

```bash
gen-desktop bytecode main.cx -o main.cxb
gen-desktop dis main.cxb
```

---

## Native CPPUX build integration

The native build integration is a major addition to `gen-desktop`.

Previously, the generated project could target the documented CPPUX runtime contracts, but the native library itself had to be supplied separately. The new integration allows the compiler to build CPPUX from a source checkout as part of the application build.

This makes the native library, public headers, and optional VM plugin part of the same build process.

### Build CPPUX from source

```bash
gen-desktop build app.yaml \
    --script-mode aot \
    --cppux-source /path/to/cppux-native \
    --out build/app
```

The build process:

- Locates the CPPUX source tree.
- Configures it through CMake.
- Builds the native `cppux` target.
- Adds the public CPPUX include directory.
- Resolves the actual static or platform library output.
- Adds the library search directory.
- Links the generated application against CPPUX.

The library lookup handles multi-configuration build layouts, including configurations that place libraries under directories such as `Release/`.

### Build the VM canvas plugin too

For VM or hybrid applications, request the plugin:

```bash
gen-desktop build app.yaml \
    --script-mode vm \
    --cppux-source /path/to/cppux-native \
    --build-cppux-plugin \
    --out build/app
```

This builds both:

- `cppux` — the native user-interface and rendering library.
- `cppux_vm_plugin` — the shared library exposing native canvas operations to the VM.

The plugin is built from the same CPPUX source tree. It is not a second renderer and does not implement a separate graphics pipeline.

### Use an existing plugin

If the plugin has already been built, it can be supplied directly:

```bash
gen-desktop build app.yaml \
    --script-mode vm \
    --cppux-source /path/to/cppux-native \
    --cppux-vm-plugin /path/to/cppux_vm_plugin.so \
    --out build/app
```

Use the platform's appropriate shared-library filename on Windows or macOS.

The plugin option requires VM or hybrid mode. The AOT-only path does not need a VM canvas plugin.

### What happens during VM startup

When a CPPUX VM plugin is selected, generated VM bootstrap code emits the attachment call:

```cpp
cppux::vm_plugin::attach(vm);
```

The VM host must implement the documented registration and surface-publication methods. The plugin then registers its native operations under the `cppux.canvas` module.

This separates the responsibilities:

- `gen-desktop` generates and builds the application.
- `cppux` supplies native UI and rendering functionality.
- `cppux_vm_plugin` exposes selected native functionality to the VM.
- The concrete VM host supplies the native registration and surface-publication interface.

The plugin ABI is documented in `cppux/VM_PLUGIN.md` in the native integration package.

---

## Native vector graphics canvas

CPPUX now includes a native vector canvas built around `cppux::canvas::context`.

It is designed for interfaces that need more than fixed rectangles and text labels: dashboards, animated panels, diagrams, device controls, touch interfaces, and custom visualization components.

The canvas records drawing commands and renders them to a native surface.

### Supported drawing operations

The native canvas supports:

- Paths using move, line, quadratic curve, and cubic curve operations.
- Circular arcs and ellipses, including rotated ellipses.
- Rounded rectangles and arbitrary path composition.
- Solid, linear, radial, conic, and image-pattern brushes.
- Fill rules and stroke styles.
- Line caps, joins, dash patterns, and dash offsets.
- Save/restore state and coordinate transforms.
- Translation, scaling, rotation, and transform reset.
- Clipping paths and rectangular regions.
- Opacity, blend modes, and shadows.
- Layer composition.
- Static-layer caching in the native C++ API.
- Image and icon drawing.
- Text drawing.
- Hit regions and hit testing.
- Damage tracking and invalidation.

### C++ example: draw a native vector control

```cpp
#include <cppux.h>
#include <cppux/canvas.h>

int main() {
    cppux::canvas::context canvas(640, 360);

    cppux::canvas::path panel;
    panel.rounded_rect({40, 40, 560, 280}, 18);

    auto background = cppux::canvas::brush::linear(
        {40, 40},
        {600, 320},
        {
            {0.0, cppux::color{0.05f, 0.20f, 0.40f, 1.0f}},
            {1.0, cppux::color{0.10f, 0.55f, 0.75f, 1.0f}}
        }
    );

    canvas.fill(panel, background);

    cppux::canvas::path indicator;
    indicator.ellipse(320, 180, 70, 70);

    canvas.fill(
        indicator,
        cppux::canvas::brush::solid(
            cppux::color{0.95f, 0.98f, 1.0f, 1.0f}
        )
    );

    canvas.hit_region("status-indicator", indicator);
    canvas.invalidate();

    return 0;
}
```

This example creates a rounded panel with a linear gradient, draws a circular indicator, and associates a hit-test identifier with the indicator.

The same native canvas implementation is used by the VM plugin. The VM does not need a separate graphics implementation.

---

## VM canvas plugin: 46 native operations

The CPPUX VM plugin registers **46 native functions** under the `cppux.canvas` module.

These operations expose the central drawing and presentation capabilities to bytecode.

| Function group | Operations |
|---|---|
| Canvas lifecycle | `create`, `destroy`, `begin`, `present` |
| Basic geometry | `rect`, `circle`, `line`, `rounded_rect`, `stroke_rect` |
| Path construction | `path_begin`, `move_to`, `line_to`, `quad_to`, `cubic_to`, `arc`, `path_ellipse`, `path_rounded_rect`, `close` |
| Painting | `fill`, `stroke`, `solid_brush`, `fill_brush`, `stroke_brush` |
| Gradients | `linear_gradient`, `radial_gradient`, `conic_gradient` |
| State and transforms | `save`, `restore`, `reset_transform`, `translate`, `scale`, `rotate`, `opacity`, `blend` |
| Effects and clipping | `shadow`, `clear_shadow`, `clear`, `clip` |
| Interaction | `hit`, `hit_test`, `invalidate` |
| Layers | `push_layer`, `pop_layer` |
| Text and assets | `text`, `image_rgba`, `icon_rgba` |

### Example: construct and paint a path

The following illustrates the native operations exposed to VM code. The canvas handle is supplied to operations after it has been created.

```text
canvas = cppux.canvas.create(640, 360)

cppux.canvas.begin(canvas)

cppux.canvas.path_begin(canvas)
cppux.canvas.move_to(canvas, 80, 80)
cppux.canvas.line_to(canvas, 560, 80)
cppux.canvas.line_to(canvas, 520, 280)
cppux.canvas.line_to(canvas, 120, 280)
cppux.canvas.close(canvas)

cppux.canvas.solid_brush(canvas, 0.05, 0.35, 0.65, 1.0)
cppux.canvas.fill_brush(canvas)

cppux.canvas.present(canvas)
```

This is an illustration of the registered native call sequence. The exact CXScript import declaration and value-marshalling syntax must match the VM host's module-import contract.

### Example: gradient painting

A gradient operation configures the active brush. It does not automatically paint a rectangle over the entire canvas.

The path is constructed first, the gradient is selected, and then `fill_brush` or `stroke_brush` applies it:

```text
cppux.canvas.path_begin(canvas)
cppux.canvas.rounded_rect(canvas, 40, 40, 560, 280, 20)

cppux.canvas.linear_gradient(
    canvas,
    40, 40, 600, 320,
    0.05, 0.20, 0.40,
    0.10, 0.55, 0.75
)

cppux.canvas.fill_brush(canvas)
cppux.canvas.present(canvas)
```

This brush-then-paint model is consistent with the native C++ canvas API.

### Example: transforms and opacity

```text
cppux.canvas.save(canvas)

cppux.canvas.translate(canvas, 320, 180)
cppux.canvas.rotate(canvas, 0.25)
cppux.canvas.scale(canvas, 1.5, 1.5)
cppux.canvas.opacity(canvas, 0.75)

cppux.canvas.rect(canvas, -50, -30, 100, 60, 0.1, 0.6, 0.9, 1.0)

cppux.canvas.restore(canvas)
cppux.canvas.present(canvas)
```

Transforms are applied to subsequent drawing operations until restored or reset.

### Example: interaction through hit regions

```text
cppux.canvas.path_begin(canvas)
cppux.canvas.circle(canvas, 320, 180, 50, 0, 0, 0, 0)
cppux.canvas.hit(canvas, "main-control")

result = cppux.canvas.hit_test(canvas, pointer_x, pointer_y)
```

The native canvas associates a string identifier with the current path. Hit testing returns the matching identifier when a point intersects a registered region.

---

## RGBA image and icon support

The VM plugin now includes two explicit asset-drawing operations:

- `image_rgba`
- `icon_rgba`

Both accept base64-encoded RGBA pixel data, source dimensions, and destination geometry.

`image_rgba` draws an image with optional opacity.

`icon_rgba` draws an image using a supplied tint color. This is useful for monochrome or mask-style interface icons that need to adapt to a theme.

### Example: draw an image

```text
cppux.canvas.image_rgba(
    canvas,
    image_base64,
    source_width,
    source_height,
    destination_x,
    destination_y,
    destination_width,
    destination_height,
    1.0
)
```

### Example: draw a tinted icon

```text
cppux.canvas.icon_rgba(
    canvas,
    icon_base64,
    source_width,
    source_height,
    destination_x,
    destination_y,
    destination_width,
    destination_height,
    0.0, 0.47, 0.83, 1.0
)
```

The plugin validates the encoded payload and image dimensions before drawing. The current implementation enforces a 64 MB decoded-payload limit, dimensions no larger than 4096 per axis, and a maximum of 16 million pixels.

This gives VM scripts a direct path for rendering image and icon assets without requiring the VM itself to implement a rasterizer.

The native C++ canvas also supports image and icon drawing through `draw_image` and `draw_icon`.

---

## Writing components

Capabilities enter a program only through `import`. System libraries are plugins; application components are plugins as well.

```python
from "lib:cppux-netinfo" import netinfo:
    def networks() -> array
    def connect(ssid: str, key: str) -> bool callback done(ok, err)
```

Scaffold the producer from that declaration:

```bash
gen-desktop component netinfo \
    --kind service \
    --from-import main.cx \
    --out ./scaffold
```

Implement against the C ABI or the abstract C++ template, build a shared library, and place it in `paths.plugins`.

Both sides are verified against the same `.cxmanifest` at load time:

- ABI version.
- Function signatures.
- Symbol presence.
- Declared component contract.

Marshalling is generated rather than hand-written.

The CPPUX canvas plugin follows this same general model: the VM sees registered native functions through the host registry, while the implementation remains in a separately compiled native library.

---

## Commands

| Command | Purpose |
|---|---|
| `build --input FILE` | Full pipeline to a native component or application |
| `lint FILE` | Validate only; suitable as a CI gate |
| `fetch FILE` | Prefetch URL imports for offline builds |
| `preview FILE OUT.png` | Headless render; supports `--at` and `--state` |
| `schema` | Emit JSON Schema for editor integration |
| `migrate FILE` | Upgrade an older definition to `cppux/v1` |
| `bytecode SCRIPT -o OUT` | Compile one script to `.cxb` |
| `dis FILE.cxb` | Disassemble bytecode |
| `component NAME` | Scaffold a component from the abstract template |
| `plugin new NAME` | Scaffold a plugin project |
| `package FILE --format F` | Produce delivery packages |
| `image FILE` | Produce a bootable OS image |
| `repo add/list/verify` | Manage package repositories |
| `icons list/add` | List fallback icons, or import a Material SVG into `assets/` |
| `doctor` | Probe the build environment |

### Native CPPUX build options

The `build` command also supports these CPPUX-specific options:

| Option | Purpose |
|---|---|
| `--cppux-source DIR` | Build CPPUX from the specified CMake source tree and link it into the generated application |
| `--build-cppux-plugin` | Build the CPPUX VM canvas plugin along with the native library |
| `--cppux-vm-plugin LIBRARY` | Use an already-built CPPUX VM plugin |
| `--script-mode vm` | Select VM script mode |
| `--script-mode hybrid` | Select hybrid script mode |

The plugin options are intended for VM or hybrid builds.

Global options: `--version`, `--help`. Most commands accept the `--download` family.

---

## What a build produces

```text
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

When the native CPPUX source integration is enabled, the build also configures and builds the native library and, if requested, the VM plugin. The resolved native library and plugin are incorporated into the generated application's build and link configuration.

The generated tree is intended to rebuild with CMake alone — no Python compiler installation and no network access are needed for a normal rebuild once the required source, assets, and dependencies have been acquired.

---

## Reproducible builds

```bash
# Populate the cache and generate cppux.lock.json
gen-desktop fetch device.yaml

# Build using only previously acquired dependencies and assets
gen-desktop build \
    --input device.yaml \
    --offline \
    --out out/repro
```

Icons are tree-shaken to referenced names, fetched from a pinned Material release, rasterized to tintable A8 atlases, and recorded with license and byte cost.

URL bundles are checksum-pinned and traversal-guarded.

The resource manifest records asset origins and SHA-256 values. This allows the build to verify that the assets used by a device definition have not silently changed.

---

## Delivering

### Desktop applications

```bash
gen-desktop package device.yaml \
    --format deb \
    --format appimage \
    --format flatpak \
    --out out
```

### Cross-platform packages

```bash
gen-desktop package device.yaml \
    --format msi \
    --format dmg \
    --out out
```

### Appliances and bootable images

```bash
gen-desktop image device.yaml \
    --boot-mode both \
    --media iso \
    --image-mode appliance \
    --out out/iso
```

Direct USB image creation:

```bash
gen-desktop image device.yaml \
    --media usb \
    --usb-device /dev/sdX \
    --out out/iso
```

**Warning:** Direct USB image creation writes to the selected device. Verify the device path before running the command.

---

## Repository layout

```text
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

The native CPPUX source tree is a separate C++ project. Its important areas include:

```text
cppux/
├── CMakeLists.txt
├── include/
│   ├── cppux.h
│   └── cppux/
│       ├── canvas.h
│       ├── element.h
│       ├── plugin.h
│       ├── vm_adapter.hpp
│       ├── backend/
│       └── text/
├── src/
│   ├── canvas.cpp
│   ├── element.cpp
│   ├── vm_plugin.cpp
│   ├── render/
│   ├── text/
│   └── backends/
├── examples/
└── tests/
```

The compiler and native library have separate source trees and build responsibilities. The `--cppux-source` option connects them during application compilation.

---

## Requirements

| Requirement | Minimum | Notes |
|---|---|---|
| Python | 3.11 | Compiler front end |
| PyYAML | 6.0 | Definition parsing |
| jsonschema | 4.0 | Schema validation |
| C++ compiler | GCC 12 / Clang 16 / MSVC 19.30 | C++20; coroutines for `await` |
| CMake | 3.16 | Emitted project files and native CPPUX build |
| CPPUX runtime | 1.0 | `libcppux`; `libcppux-vm` for VM modes |

Additional tools are required only by the stages that use them, such as packaging, image assembly, and `fontgen`.

`doctor` reports exactly what is present and what is missing.

When `--cppux-source` is used, the source tree must contain `CMakeLists.txt` and `include/cppux.h`. CMake and the selected C++ compiler are required.

The concrete VM runtime must provide the host interface required by the CPPUX plugin if the VM plugin is enabled.

---

## Testing and validation

The native CPPUX integration includes separate native-library, VM-plugin, and adapter tests.

The validated test coverage includes:

| Test group | Coverage |
|---|---|
| Native library tests | Values, colors, UTF-8, built-in elements, backend registry, fonts, text layout, DOM ownership, event routing, headless rendering, vector geometry, brushes, clipping, transforms, damage, hit regions, and canvas element bounds |
| VM plugin tests | All 46 registered native functions, argument validation, handle ownership, duplicate initialization, registration rollback, shutdown, image/icon payloads, and surface publication |
| VM adapter tests | Mock C++20 VM attachment, native registration/unregistration, and surface publication |
| Generator regression tests | CPPUX source-build integration, multi-configuration library resolution, CLI behavior, and build-path regression coverage |

The Linux validation run included:

- Native CMake builds.
- CTest execution.
- AddressSanitizer and UndefinedBehaviorSanitizer builds.
- CMake installation checks.
- Headless font-lab rendering.
- Generator regression tests.
- A real `gen-desktop` invocation of the CPPUX CMake source-build helper.
- Verification that the native static library and VM plugin were produced.
- Patch dry-run and archive-integrity checks.

The tested Linux build passed all three native CTest targets in the regular, built-in-only, and sanitizer configurations. The generator regression suite passed all 11 tests. The VM plugin test invokes all 46 registered operations.

These results validate the native library and plugin against the supplied test hosts. They do not establish a completed end-to-end integration with a separate production VM runtime that was not included in the source package.

---

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | Parse or validation error |
| 2 | Command-line error |
| 4 | Compile or link failure |
| 5 | fontgen failure |
| 6 | Asset processing failure |
| 7 | Acquisition failure |
| 8 | Package or image failure |
| 9 | VM runtime fault |
| 10 | **Missing dependency** |

Diagnostics carry stable codes:

- `E0xx` — schema.
- `E2xx` — target.
- `E3xx` — script.
- `E4xx` — imports, paths, and URLs.
- `E9xx` — packaging, images, and dependencies.

Use `--report json` for CI integration.

---

## Project status

### Compiler front end

The compiler front end is implemented across the following areas:

- Definition loading and validation.
- The CXScript lexer, parser, and semantic pass.
- AOT and VM lowering backends.
- Import resolution and URL acquisition.
- Asset materialization.
- CMake emission.
- Toolchain selection.
- Packaging recipes.
- Image assembly orchestration.
- Native CPPUX source-build integration.
- Optional CPPUX VM plugin build and link integration.

### Native CPPUX library

The native CPPUX library includes:

- Native C++ UI and element infrastructure.
- Backend registry and headless rendering.
- Font management and text layout.
- Native vector canvas.
- In-process desktop workspace host with managed panes, painted title bars/taskbar, focus/z-order and window controls.
- Paths, curves, gradients, clipping, transforms, layers, shadows, and hit testing.
- Image and icon drawing.
- A separately built VM canvas plugin.

### Runtime boundary

The runtime is a separate deliverable.

Generated code targets the documented `libcppux` contracts, including:

- `cppux_app.hpp`
- `value`
- `plugin.h`
- `host.hpp`
- `assets.h`
- `icons.h`
- The `lib::` modules
- Device and font backends

Those headers must be present at the include and link paths supplied to the generated build.

The CPPUX VM plugin uses an ABI 2 host contract. A host must implement:

- `register_native`
- `unregister_native`
- `publish_surface`

An optional logging callback is also supported.

The plugin's unregister operation must prevent future invocations and wait for in-flight calls to finish before returning. This allows the plugin to release canvas state safely. Initialization rolls back earlier registrations if a later registration fails.

**Important integration boundary:** The separate concrete `cppux/vm/vm.hpp` runtime was not included in the supplied source package. The C ABI plugin and C++20 adapter have been tested against mock hosts, but the final generated application still needs to be compiled and run against the actual VM implementation.

### Compact implementation areas

A few pieces remain intentionally compact and are marked as such in the source:

- The pure-Python SVG scanline rasterizer.
- The pinned Material fetch with offline fallback.
- The C++ symbol-binding helpers that live in the runtime contracts.

These are natural places to harden as the project moves toward production use.

### Current VM canvas limitations

The 46-operation VM canvas interface covers the primary drawing and presentation workflow, but not every native C++ canvas capability is exposed to VM scripts yet.

The following are not currently bound through the VM host ABI:

- Callback-based `static_layer` and `drop_static`.
- Accessibility `semantics`.
- VM-managed image/icon byte assets with a separate asset-lifetime contract.

The native C++ canvas does provide static-layer support and image/icon drawing. Exposing the remaining features to VM scripts requires additional host callback, asset-lifetime, and semantics contracts.

### Platform validation

Linux x86_64 was built and tested. Windows and macOS source implementations are included, but have not yet been cross-compiled and validated as part of this test run.

---

## Desktop host boundary

The native package now includes an in-process retained desktop workspace host
for multiple panes, title bars, taskbar activation, focus/z-order, and basic
window controls. Its Linux API explicitly selects a Wayland `xdg-shell` client
or the X11/X-server client (`backend_kind::wayland` and `backend_kind::xserver`),
with automatic selection preferring Wayland, then X11, then headless. The
`lib::ui` system plugin is linked to this native host and provides a tested
subset of layout, controls, focus, scrolling and window lifecycle operations.
This is a client-side application workspace, not a Wayland compositor, an
OS-level window manager, or a process supervisor. The Wayland build requires
its optional development packages and must be certified in a live compositor
CI run; the local container used for this update lacked those packages.

## Roadmap

- [ ] Integrate the concrete `libcppux` runtime headers and a minimal headless backend into the reference application.
- [ ] Add a golden-image test suite for `preview`.
- [ ] Add a runtime conformance suite for the plugin ABI against the production VM.
- [ ] Add VM host bindings for callback-based static layers.
- [ ] Add VM host bindings for accessibility semantics.
- [ ] Define VM-managed image and icon asset-lifetime handling.
- [ ] Add a production SVG rasterizer, with an optional Cairo path.
- [ ] Add signed package publishing and repository verification.
- [ ] Cross-compile and validate the Windows and macOS native builds.

---

## Design rules

These rules are enforced, not aspirational:

1. Paint handlers are pure — no I/O, no network, and no allocation.
2. Missing dependencies are fatal; `--download` is the authorization to acquire them.
3. Every library is a plugin; there is no privileged code path.
4. Unsupported operations return a typed failure — never a silent no-op.
5. Generated `app.cpp` and the application header never change per operating system.
6. Nothing is discovered at runtime; every asset and capability is declared and baked.

---

## Contributing

Issues and pull requests are welcome.

Please:

- Run `gen-desktop lint` on any definition you add.
- Keep the CLI surface and diagnostic codes stable within a major version.
- Add a fixture under `examples/` for new component kinds or import schemes.
- Add native tests for new canvas or plugin operations.
- Keep the C ABI and C++ adapter contracts synchronized.
- Never introduce a silent fallback for a missing dependency.
- Document platform-specific requirements and identify which platforms have actually been tested.

---

## License

MIT.

Material Design Icons are fetched from Google's pinned release under Apache-2.0. The compiler emits the required NOTICE into the resource tree.
