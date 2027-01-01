# gen_desktop — continuation status (P0/P1)

Audit and implementation basis: the uploaded `gen_desktop-main.zip` source
snapshot and the changes made in this continuation. The archive is not a Git
working tree: it has no `.git` metadata or branch identity. No Git branch was
checked out, no remote was modified, and no commits were created.

## Executive status

The native desktop workspace API now exposes explicit Wayland and X-server
backend selection, and the Linux native implementation contains an optional
Wayland `xdg-shell` client and an X11 client backend. The retained desktop
manager composes multiple managed app windows, title bars, controls, and a
taskbar inside one native client window. The `lib::ui` system plugin is now
linked to the native CPPUX library and implements a documented subset of UI
controls and managed-window operations.

All 28 system-library plugin targets built successfully in this Linux
environment and all 28 shared libraries loaded through the ABI smoke test.
The generator and adapter tests pass. The native CTest suite passes with a
live Xvfb display (50 test cases, 0 failures). **Wayland was not compiled or run locally** because this
container does not have Wayland development headers, wayland-protocols,
`wayland-scanner`, or xkbcommon. The CI workflow installs those dependencies,
starts headless Weston and Xvfb, and now sets `CPPUX_REQUIRE_WAYLAND=1` and
`CPPUX_REQUIRE_XSERVER=1` so the native test fails if either backend is not
compiled and reachable. That hosted CI workflow has not yet run in this
environment. Windows/macOS builds also remain unverified here.

This is an implementation continuation, not a claim that the whole project is
production complete. In particular, the complete production CXScript VM
runtime and a full system compositor/window manager are not supplied by these
changes.

## P0 — native desktop manager and platform display API

### Implemented

- `cppux::desktop::backend_kind` now contains `automatic`, `wayland`,
  `xserver` (`x11` is an enum alias), `win32`, `cocoa`, and `headless`.
- `manager::init(width, height, backend_kind)` and the retained string overload
  accept `wayland`, `xserver`, `x11`, `win32`, `cocoa`, `headless`, and `auto`.
- Explicit backend selection is strict: when the requested display backend is
  unavailable, initialization fails rather than silently switching to
  headless. Linux automatic selection prefers Wayland, then X11, then headless.
- The X-server selection maps to the existing Xlib client backend (`x11` is the
  registered device name). It creates a native X window and handles resize,
  close, mouse, wheel, keyboard, focus, and UTF-8 input through XIM/Xutf8 when
  available.
- The optional Wayland client creates an `xdg-shell` toplevel, negotiates a
  compositor-provided size, renders through shared-memory buffers, dispatches
  pointer/keyboard events, maintains xkb modifier state, and handles close and
  resize notifications. It is a **Wayland client**, not a Wayland compositor.
- The desktop manager supplies multiple in-process app windows, painted title
  bars, close/minimize/maximize/restore controls, taskbar activation, focus and
  z-order, dragging/resizing, show/hide, window lifecycle methods, and app paint
  and event callbacks.
- `pump_once()` dispatches final queued events before returning a closed backend
  state. Rendering safely tolerates a paint callback that mutates/closes a
  window while a frame is being drawn.
- The native desktop manager is exposed to the `lib::ui` plugin, and the system
  library build links `cx_ui` against the native `cppux` target.
- The plugin's dynamic script value was moved to `cppux::abi::value` to avoid a
  C++ namespace collision with the native UI CSS scalar `cppux::value`; the
  exported C plugin ABI remains version 1.

### Not claimed / remaining P0

- No Wayland compositor or replacement for GNOME/KWin/Weston is implemented.
  The manager is an in-process app workspace hosted in one native toplevel.
- Wayland source compilation and runtime integration need a successful CI run
  with Wayland development packages and headless Weston. Local verification was
  blocked by missing dependencies.
- The full production CXScript VM runtime (`cppux/vm/vm.hpp`) is not supplied by
  the upload. Existing ABI/VM tests use the available adapter and mocks; a real
  generated script-to-native-window end-to-end application remains unverified.
- The runtime event/callback bridge is not a complete asynchronous script
  scheduler. The native C++ callback API is usable, but not every script event
  can yet yield/resume a production VM frame.
- Windows and macOS desktop backends are present in the native source tree but
  are not built/tested on their native operating systems in this run.

## P1 — UI and service plugin functionality

### `lib::ui` implemented subset

- Layout: `column`, `row`, `grid`, `stack`, `flow` (wrapping), `scroll` (clipped
  vertical viewport), and `spacer`.
- Controls: `label`, `button`, `textfield`, `toggle`, `checkbox`, `radio_group`,
  `slider`, and `panel`.
- Radio options accept strings or `{label, value}` records. Selection is
  accessible through the `value`/`selected` properties and invalid choices are
  rejected without mutating the previous selection.
- Scroll viewports expose `scroll_y` and `scroll_max`; wheel scrolling and
  viewport clipping are applied to hit-testing and child painting.
- Keyboard Tab/Shift+Tab focus traversal, radio arrow-key selection, and
  Enter/Space activation of buttons and checkable controls are implemented.
- `close_window`, `minimize_window`, `restore_window`, `maximize_window`, and
  `focus_window` delegate to `cppux::desktop::manager`; `show`/`hide` manage
  window visibility.
- Unsupported catalog operations return typed `unsupported:` failures rather
  than handles that appear functional.

### Service adapters implemented, with limits

- `lib::ai`: local Unix-domain JSONL request/response bridge configured with
  `CPPUX_AI_SOCKET`; bounded nonblocking connect (5 seconds), bounded response
  wait (15 seconds), 1 MiB frame cap, close-on-exec and no-SIGPIPE handling.
  The host service/model is external; no remote model provider is bundled.
  Streaming subscriptions (`on_text`, `on_ui`, `on_citation`, `on_tool`) remain
  unsupported.
- `lib::audio`: POSIX `ffplay` process adapter for local file playback, stop,
  default output and per-stream software gain. It is not system master volume,
  does not select named PipeWire/PulseAudio devices, and does not capture audio.
  Stateful audio operations are serialized to protect child-process handles.
- `lib::speech`: POSIX text-to-speech adapter using `spd-say`, `espeak-ng`, or
  `espeak`. Recognition, listening, microphone input, and wake-word support
  remain unsupported.
- `lib::midi`: conditional Linux ALSA sequencer output when built with ALSA
  headers and when the sequencer is available at runtime. It supports port
  enumeration, named destination connection, note on/off, CC, pitch bend and
  clock. Input/learn callbacks remain unsupported.
- Audio, speech and MIDI state-changing calls serialize access to their shared
  process/sequencer state; the AI transport has bounded nonblocking connect,
  send and response deadlines.
- Generated per-library README files now document those real adapter contracts
  and their explicit unsupported behavior.

### Not claimed / remaining P1

- The UI catalog still includes unsupported features such as image widgets,
  arbitrary canvas script widgets, menus, popovers, charts, tables/trees, tabs,
  modal prompts, clipboard integration, accessibility semantics, full IME
  composition, and speech-driven Copilot controls.
- Audio lacks a native PipeWire/PulseAudio control backend and Windows/macOS
  native device support. Speech remains output-only. AI remains request/response
  only. MIDI remains ALSA output-only.
- Other system libraries have platform-specific operations that remain
  unavailable or typed unsupported when the relevant system capability is not
  present.
- Platform display controls, gesture integrations, and several session,
  notification, clipboard, input and device operations need native adapters
  and platform testing.
- `gen_font` requires FreeType development dependencies for full converter
  validation; those dependencies are absent in the local build used here.

## Validation performed in this continuation

| Check | Result | Details |
|---|---|---|
| Native CPPUX build | PASS | Linux, X11 development files present; Wayland optional dependencies absent. |
| Native CTest under Xvfb | PASS | 5/5 CTest targets and 50/50 native test cases passed with `xvfb-run` and `CPPUX_REQUIRE_XSERVER=1`. The test also verifies automatic backend selection order. |
| Complete system-library CMake build | PASS | All 28 plugin targets completed successfully (100%). |
| System-library ABI smoke test | PASS | 28/28 shared libraries loaded and answered ABI/lifecycle/capability calls. Availability varies by runtime dependency and device. |
| Priority service/UI integration | PASS | 7/7 tests: AI JSONL request/response plus send/response deadlines, ffplay argv/volume/stop, MIDI capability reporting, TTS argv, UI layout/control/window lifecycle. |
| Linux backend suite | PASS | 24 passed, 1 skipped (no `vcan` interface; live SocketCAN transmission not exercised). |
| Platform evidence tests | PASS | 4/4 tests. |
| gen-desktop Python tests | PASS | 32/32 tests. |
| Wayland compile/runtime | NOT RUN LOCALLY | Required Wayland development packages are missing. CI installs wayland-client, wayland-protocols, wayland-scanner, xkbcommon and Weston; headless Weston execution remains to be confirmed by CI. |
| FreeType/gen_font full build | NOT VERIFIED | FreeType development files are not installed in this environment. |
| Windows/macOS native builds | NOT VERIFIED | No native Windows/macOS runner available in this run. |
| Full generated CXScript application runtime | NOT VERIFIED | Concrete production VM runtime is absent from the uploaded source snapshot. |

## Reproduction commands

Native build and tests:

```sh
cmake -S cppux-package/cppux -B build-cppux \
  -DCPPUX_BUILD_TESTS=ON \
  -DCPPUX_USE_FREETYPE=OFF \
  -DCPPUX_USE_FONTCONFIG=OFF \
  -DCPPUX_USE_HARFBUZZ=OFF
cmake --build build-cppux --parallel 2
ctest --test-dir build-cppux --output-on-failure
```

All 28 system libraries:

```sh
cmake -S cppux-package/syslibs -B build-syslibs
cmake --build build-syslibs --parallel 4
python3 cppux-package/syslibs/tests/smoke.py build-syslibs
python3 cppux-package/syslibs/tests/test_priority_backends.py build-syslibs
python3 cppux-package/syslibs/tests/test_linux_backends.py build-syslibs
```

Python generator:

```sh
cd cppux-package/gen-desktop
PYTHONPATH=src python3 -m unittest discover -s tests -v
```

On a Wayland-enabled Linux host, configure CPPUX with wayland-client,
wayland-protocols, wayland-scanner and xkbcommon installed, then run the same
native tests with `WAYLAND_DISPLAY` set. Explicit `backend_kind::wayland` must
fail when Wayland is unavailable; it must not fall back to X11 or headless.

## Files changed in the P0/P1 continuation

- `.github/workflows/ci.yml`
- `COMPLETION_STATUS.md`
- `cppux-package/cppux/CMakeLists.txt`
- `cppux-package/cppux/include/cppux/desktop.h`
- `cppux-package/cppux/include/cppux.h`
- `cppux-package/cppux/src/desktop.cpp`
- `cppux-package/cppux/src/backends/backends.cpp`
- `cppux-package/cppux/src/backends/device_wayland.cpp`
- `cppux-package/cppux/src/backends/device_x11.cpp`
- `cppux-package/cppux/tests/test_all.cpp`
- `cppux-package/cppux/examples/desktop_shell.cpp`
- `cppux-package/cppux/docs/desktop-host.md`
- `cppux-package/cppux/README.md`
- `cppux-package/cppux/BUILD_AND_TEST_REPORT.md`
- `cppux-package/syslibs/tools/gen_syslibs.py`
- `cppux-package/syslibs/plugins/CMakeLists.txt`
- `cppux-package/syslibs/plugins/ui/backend.cpp`
- `cppux-package/syslibs/plugins/ai/backend.cpp`
- `cppux-package/syslibs/plugins/audio/backend.cpp`
- `cppux-package/syslibs/plugins/speech/backend.cpp`
- `cppux-package/syslibs/plugins/midi/backend.cpp`
- `cppux-package/syslibs/plugins/ui/CMakeLists.txt`
- generated system-library facades, manifests and README files
- `cppux-package/syslibs/tests/test_priority_backends.py`
- `cppux-package/syslibs/tests/test_linux_backends.py`
- `cppux-package/gen-desktop/src/cppux_build/libs.py`




The sandbox has network access — I'll pull the full repo down and analyze it properly (static checks, tests, and code review) rather than just skimming pages.
# gen_desktop — Full Audit (completeness, bugs, cross‑platform, feature inventory)

**Method:** I pulled the full `main` tree (291 files, ~39.7k lines), read every Python module in `cppux_build`, the root `gen_desktop.py`, the CI workflows, `COMPLETION_STATUS.md`, and key docs; I **executed** the Python test suite (31/32 pass on py3.10; the 1 error is a sandbox `jsonschema` native-dep issue, not repo code), ran the `conform` command, generated code from the emitters to inspect output, disassembled VM bytecode, and ran the root tool against the repo's own first sample. I could **not** compile the C++20 tree here (sandbox has GCC 8.3, no coroutines), so native claims below are from source review + the repo's own test reports, marked as such.

---

## 1. What the repo actually is (structural finding #1)

There are **two divergent front ends** living in one repo:

| | Root `gen_desktop.py` | `cppux-package/gen-desktop` (`cppux_build`) |
|---|---|---|
| Version | **2.0.0**, single file, stdlib + PyYAML | **1.0.0**, modular package, py≥3.11, PyYAML + jsonschema |
| Focus | CSS-like styling engine (selectors, themes, tokens), SVG preview, LOWL/`gen_kernel` image chain | CXScript compiler (AOT/VM/hybrid), 18 commands, 14 package formats, OS images |
| Packaging | tar/zip/cxpkg only; others **honestly refuse** (`E820 recipe not implemented`) | 14 formats attempted, several broken (below) |
| Images | Consumes **signed kernel manifest** from `gen_kernel` (sha256 + fallback kernel + ISA CPU-guard init), `grub-mkrescue` ISO, qcow2/vmdk/vdi/vhdx via qemu-img; USB deliberately excluded → `gen_media` | Builds kernels itself, apt-get driver injection, grub/systemd-boot/limine, direct `dd` USB |
| YAML dialect | `themes/styles/tokens/runtime` | schema **rejects those keys** (`additionalProperties: false`) |

The README documents the *package*, but after the Jan 1 "flatten" commit there is **no `pyproject.toml` at the root**, so the advertised `pip install -e .` quick start fails at the repo root. `samples.md` targets the *root* tool's dialect. This split is the biggest organizational completeness problem: docs, samples, schema, and CI each describe a different subset.

---

## 2. Feature inventory (what exists)

**Compiler front end (`cppux_build`, 18 commands):** `build, fetch, lint, fonts, schema, migrate, preview, dis, bytecode, package, image, component, plugin, repo, icons, libs, conform, doctor`.
- YAML loader: `extends` merge (replace/append/by_name), profiles, board files, `$token` resolution, tab rejection.
- JSON-Schema (draft 2020-12) + semantic validation: 12 kinds (incl. `mobile`, `ai_desktop`), roles, renders, arch/board consistency, widget bounds, biometrics policy gates (on-device, no frame retention, opt-out, notice), capability gates (`system.run` allow-lists, `shell=True` grant), VM sandbox rules, shell-only-on-Linux, image-requires-Linux.
- **CXScript**: Python-like DSL — `def/on/visit/if/while/for/match/try/global/nonlocal/await/lambda`, f-strings, records, `??`, `?.`, chained comparisons, import contracts with signatures + callbacks. Dual backend: AOT C++20 (coroutines for `await`) and CXB1 bytecode (77 opcodes, container writer/reader, disassembler), hybrid mode.
- **Dependency contract**: tool registry with per-OS install hints, `--download` authorization, sha256 pinning, 512MB/64M caps, http refusal, archive traversal/symlink rejection, lockfile (`cppux.lock.json`), offline mode. This is genuinely well done.
- Toolchains: 7 arches (x86_64→s390x), GCC/Clang/MSVC/clang-cl, cross triples, sysroot, LTO, sanitizers, `--linker` → `-fuse-ld` (correctly rejected for MSVC), multi-config artifact discovery.
- Assets: SVG path parser (M/L/H/V/C/S/Q/T/A/Z, arcs, implicit repetition) + scanline rasterizer → A8 atlases; Material icon fetch/cache/offline fallback + Apache-2.0 NOTICE; WAV validation; manifest with sha256/bytes.
- Scaffolding: CRTP component template + C ABI shim (`CPPUX_EXPORT_SYNC/ASYNC`), consumer bridges with ABI/signature checks, `--from-import` scaffolding.
- Boot artifacts: systemd units, kiosk launch, boot2qt include, autostart `.desktop`, board rotation/DRM connector env.
- `libs` catalog: **28 libraries, 398 functions**, levels L0–L3, capability mapping, per-platform backend registry, `conform` harness.

**Native CPPUX (`cppux-package/cppux`, C++20):** vector canvas (paths, curves, arcs, gradients, clipping, transforms, opacity, shadows, layers, hit-testing, image/icon draw); element/CSS property system; font manager + layout with FreeType/CoreText/DirectWrite/GDI/builtin backends and a native `.cxf` format + `gen_font` converter; **in-process desktop manager** (multi-window, painted titlebars/taskbar, focus/z-order, drag/resize, min/max/close); backends: X11 (XIM/UTF-8), Wayland **client** (xdg-shell, shm, xkb), Win32, Cocoa, headless, remote (tiny); **46-op VM canvas plugin** with ABI-2 host contract (`register_native/unregister_native/publish_surface`, init rollback, in-flight drain on unregister); 50-case test suite (passes under Xvfb per repo report).

**Syslibs (28 C-ABI plugins):** generated facades/manifests/READMEs (`gen_syslibs.py`, CI enforces byte-identical regeneration), typed `unsupported:` failures, capability negotiation. Real Linux adapters: UI subset (7 layouts, 8 controls, keyboard nav, window ops), AI (Unix-socket JSONL with deadlines/1MiB cap), audio (ffplay), speech (espeak/spd-say), MIDI (ALSA out), fs/inotify, NM networking, PAM, D-Bus notify, procfs system, serial/SocketCAN, V4L2 camera. Mac `.mm` backends (audio, auth, camera, clipboard, haptics, net, notify) and Win backends (camera, clipboard) exist. Linux: 28/28 build + ABI smoke, 24 backend tests + 7 priority tests pass (repo report; CI runs them).

**Root v2 tool additionally:** full CSS-ish style engine (shorthand expansion, selector matching, theme chains, contrast checks), SVG preview renderer, `gen_kernel` manifest verification + CPU-guard initramfs + fallback boot entry + VM media + footprint budgets, component/icon/theme commands, migration.

**Docs/CI:** ~450KB of docs (manual, CXScript spec, plugin build, vector graphics, AI copilot design, 186KB system-components spec); 3-OS CI with Xvfb + headless Weston, `CPPUX_REQUIRE_WAYLAND/XSERVER`, platform evidence matrix, generated-file drift gate.

---

## 3. Bugs — verified by execution

These I reproduced, not speculated:

1. **Multi-module builds emit invalid C++ (P0).** `codegen.py:64,66` and `vmgen.py:39` join with a **literal `\n` two-character string** instead of a newline. Generated `app.cpp` for 2 AOT modules contains `...register_handlers(app);\n  cppux_gen::mod_b...` — a stray backslash. Any build with ≥2 AOT or ≥2 VM modules cannot compile. Single-module tests mask it.
2. **Every AOT comparison is uncompilable (P0).** `1 < 2` emits `cx::chain_step(value(1.0), value(2.0), "<", _c0)` — `_c0` is **never declared**. Since the parser routes *all* comparisons through `Chain`, no nontrivial AOT script compiles.
3. **AOT string literals are unescaped (P0).** `"say \"hello\" now"` emits `value("say "hello" now")`. Also the lexer drops escape semantics (`\n` becomes `n`).
4. **`visit` lambdas contain the entire header block (P0).** `lam_body()` joins `inner.out`, which still includes `HDR` — `#include <coroutine>` and `using cx::value;` land *inside* lambda bodies. Ill-formed C++.
5. **VM comparisons are semantically broken (P0, static-stack proof).** Disassembly of `x = 1 < 2`: `CONST 1; DUP; CONST 2; LT; JMP_IF_FALSE; POP; JMP; STORE_LOCAL`. With pop-on-jump semantics the true path stores **nothing** (underflow); with peek semantics it stores `1`, not `true`. Related: `JMP_IF_FALSE` is used with incompatible stack contracts across `if/while` vs `and/or/chain`; `match` success paths leak the subject; `for…break` skips the iterator `POP`. No VM exists to execute any of this, and tests only round-trip the container — so none of it is caught.
6. **The root tool rejects its own flagship sample (P0).** `gen_desktop.py lint samples.md#1 --strict` → dozens of `E601 literal secret forbidden` on **design tokens** (`tokens.color.bg: "#eef2f7"`, spacing, fonts — the secret scanner appears to treat the `tokens` map as credentials), plus `E311 bad shorthand 'border: 1px solid {color.line}'` (token interpolation not applied before shorthand expansion). `preview` exits 1 and produces no PNG. The documented happy path fails on the repo's own content.
7. **`conform` fails its own invariants:** `ui: L0 must cover mobile`, `audio: L0 must cover windows/mobile` — the catalog violates the mandate the command enforces.
8. **Material icon fetch is broken by default:** `PINNED_TAG="v1.0.0"` **does not exist** (GitHub API 404; real tags are v2.1.3/4.x…), and the URL omits the category directory (`src/<category>/<name>/...`). Online fetch always fails → only the 12 hardcoded fallback icons ever work.
9. **Python tests:** 31/32 pass; coverage is regression-shaped (merges, naming, runtime-root wiring, archive safety) — **zero tests compile generated C++ or execute bytecode**, which is exactly where bugs 1–5 live.

## 4. Bugs — high-confidence static findings

**Packaging (`package.py`):**
- `_msi`: WiX **v3 schema** with the **v4 `wix build` CLI**, and `ComponentGroupRef Id="Files"` references a group that is never defined → guaranteed failure.
- `_rpm`: returns the **.spec file**, not the RPM; artifacts left in `~/rpmbuild`, never collected.
- `_flatpak`: returns the manifest, no bundle/repo export; `command:`/install use `name` while the binary is `cpp_identifier(name)` — mismatch for any name with dots/dashes (same class of bug in `_nsis` shortcuts, `_snap` organize, `_oci` COPY).
- `_nsis`: `WriteUninstaller` but **no uninstall section**; all recipes use unquoted `shell=True` f-strings → any path with spaces breaks (systemic across packaging/images).
- `--sign` is accepted and **ignored everywhere**; `repo verify` is a print-stub; package-side `preview` is a **print-only stub** despite the README showing PNG output.
- `deps.require` silently skips tools whose platform list excludes the host (e.g., `dpkg-deb` on Windows) → confusing downstream shell failures instead of clean diagnostics.

**Images (`osimage.py`):**
- **UEFI ISO bug:** `efi.img` is created in `img/` but `xorriso -e efi.img` resolves inside the `iso/` staging tree — it's never copied there → UEFI assembly fails.
- **Installer mode is a façade:** init does `switch_root /mnt /sbin/init`, but the ISO root has no `/sbin/init`; `cppux-install` execs `cppux-installer-bin`, which is **never produced**. Live mode never mounts `rootfs.squashfs` (the app runs entirely from initramfs; the squashfs is dead weight).
- Default session execs **`cage`, which is never installed into the rootfs**; `busybox` is optional and not in the required-deps list → an initramfs without it has no `/bin/sh` at all.
- `media: usb` never builds the ISO it references (`write-usb.sh` points at a nonexistent file; `--usb-device` → E91A), then `dd`s to a device with no confirmation — inconsistent with the root tool's deliberate `gen_media` separation.
- Dead code: `kernel_recipe(...) if False else {}` — board kernel recipes are never applied. Kernel/driver acquisition is **apt-get-only** (Debian-host dependency in a tool that advertises Fedora-friendly hints elsewhere). Limine emits a config but no boot binary; systemd-boot is x86-only and host-file-dependent.

**Toolchain/codegen:**
- MinGW cross to Windows emits **MSVC-style link inputs** (`cppux.lib`, `user32.lib`) to a g++ driver → link failure; default driver is `g++` even on Windows hosts.
- `--render gtk` injects literal `$(pkg-config --libs gtk4)` into argv (no shell) **and** into CMake → broken; `qt` needs a nonexistent `libcppux-qt`; `drm`/`eink` renders have **no backend** in the native tree.
- Generated CMake uses undefined `${CPPUX_INCLUDE}`/`${CPPUX_LIBS}`; `vm_config.json` records `jit` but the C++ `Config` never sets it.
- `--download` for registry tools has **no pinned sha256 in `REG`** → E430 unless you supply a checksummed index or `--no-verify`; the CMake URL template (`{platform}-{arch}`) doesn't match real release asset names (e.g., `macos-universal`).

**CXScript language gaps:** no implicit line-joining (multi-line calls/lists fail), no exception types in `except`, no default params/`*args`, no tuple unpacking in `for`, kwargs **flattened to positionals with names dropped** (both backends), computed record keys stringified as dataclass reprs (VM) or embedded as code-in-string (AOT), top-level non-assignment statements dropped (AOT), globals emitted before defs (order-dependent init breaks), `finally` not honored on return/exception paths, nested `def` closures always parented to `__main__` (can't capture enclosing locals), alt-pattern bindings emitted unconditionally.

**Assets:** `_image()` wraps **raw PNG/JPEG bytes** in a `CPXIMG01` header and names it `.bgra` — there is no decoder; "RGBA image support" is contingent on a runtime that doesn't ship. `abi.consumer_bridge` does `info.abi` on what `require_symbol<cx_plugin_info()>` returns (a function pointer) — almost certainly wrong against any sane contract. `loader.extends` has no cycle guard.

---

## 5. What is NOT implemented (the honest gap list)

The repo is unusually candid (`COMPLETION_STATUS.md`, README "Project status"), and my review confirms its admissions:

1. **The runtime contract is absent.** Generated code includes `cppux_app.hpp`, `cppux/host.hpp`, `cppux/assets.h`, `cppux/icons.h`, `cppux/builtin/*.hpp`, `cppux/vm/vm.hpp` and links `libcppux`/`libcppux-vm`. **None exist in this repo** — the bundled native tree is the widget/canvas layer, not the app/host layer. `check_runtime` fails E602 even with `--cppux-source`. **No YAML→running-binary path closes from this repo alone.**
2. **The production CXScript VM does not exist** (interpreter, AWAIT/coroutines, fuel, sandbox, hot-reload, baseline JIT). The 46-op canvas plugin and adapter are tested against **mock hosts** only.
3. **No compositor/WM:** the desktop manager is an in-process workspace in one native toplevel; Wayland support is a *client*. `role: shell` + `render: drm` (the appliance story) has no DRM/KMS backend.
4. Qt/GTK host modes, eink render, remote backend (944 bytes), mobile kind — flags/schema/catalog only.
5. UI catalog: image widgets, canvas script widgets, menus, popovers, gauge/trend/sparkline charts, table/tree/tabs, modal prompts, accessibility semantics, IME, copilot controls → typed `unsupported`.
6. Services: audio capture/master volume/PipeWire, speech recognition/wake-word, AI streaming (`on_text/on_ui/on_citation/on_tool`), MIDI input/learn — unsupported; AI needs an external socket service.
7. Package signing, repo verification, golden-image preview tests, production SVG rasterizer (Cairo), VM bindings for `static_layer`/semantics/asset-lifetime — roadmap, unchecked.
8. Installer binary, USB writer (package side), Windows/macOS validation — absent or non-blocking.

---

## 6. Cross-platform evaluation

| Area | Linux | Windows | macOS |
|---|---|---|---|
| Native device backend | X11 tested (Xvfb, 50/50); Wayland client written, CI-gated, not yet run per status doc | Win32 present; **CI build `continue-on-error`**, unverified | Cocoa present; unverified |
| Fonts | FreeType/builtin (+fontconfig/HarfBuzz optional) | DWrite/GDI present | CoreText present |
| Syslibs | 28/28 build + smoke; 24+7 integration tests pass | Known failures: **auth (WinRT async), clipboard (`h` collision)**; non-blocking CI | Known failures: **fs (FSEvents callback), input (Carbon)**; non-blocking CI |
| Cross-compile from Linux | native | **broken link flags** (MSVC libs fed to mingw g++) | needs SDK; untested |
| Packaging | deb/appimage plausible; rpm/flatpak artifact bugs; snap partial | NSIS partial, **MSI broken** | macapp structurally OK; dmg/pkg untested, no codesign/notarization |
| Images | grub live ISO closest to working (UEFI bug, installer façade); Debian-host-bound | n/a (correctly rejected) | n/a |
| Arches | 7 triples + CPU flags + board checks; only x86_64 exercised | | |

Net: **Linux-first with real evidence; Windows/macOS are source-complete-ish but explicitly unvalidated and partially broken**, and CI is designed to keep those gaps visible rather than gate on them. That's a legitimate staging strategy, but "cross-platform" today means "portable architecture, one verified platform."

---

## 7. Component scorecard

| Component | Completeness | Confidence basis |
|---|---|---|
| Loader/schema/semantic validation (package) | **85%** | executed tests; minor gaps (applications unvalidated, extends cycles) |
| Deps/acquire/security/lockfile | **90%** | executed; strongest module; checksum-registry gap |
| CXScript lexer/parser/semantic | **70%** | executed; real grammar subset, escape/line-join bugs |
| AOT emitter | **35–40%** | executed probes: comparisons/strings/visit/multi-module all emit invalid C++ |
| VM bytecode compiler + container/disasm | **50%** | container solid; execution semantics demonstrably wrong; untestable without VM |
| **VM runtime + app/host contract headers** | **0% in repo** | acknowledged boundary; blocks everything end-to-end |
| Native canvas/element/text/desktop manager | **75–80%** | source + repo's 50/50 Xvfb report (not recompiled here) |
| Backends | X11 80 / Wayland-client 60 / headless 90 / Win32 50 / Cocoa 50 / remote 10 / **DRM,Qt,GTK,eink 0** | source + CI design |
| VM canvas plugin + adapter | **70% vs mocks; 0% vs production** | source + status doc |
| Syslibs — Linux | **70%** (UI ~40% of its 68-fn catalog) | repo test reports + backend source |
| Syslibs — Win/mac | **35–45%**, known compile failures | CI comments + source |
| Assets/icons | **55%** | executed: material 404; rasterizer good; image decode absent |
| Packaging | **45%** (3 formats solid, signing 0) | executed + static recipe analysis |
| OS images (package) | **35–40%** | static: UEFI bug, installer/USB façades |
| Root v2 tool (styles/preview/LOWL images) | **50%** | executed: own sample fails lint; image chain design is sound and `gen_kernel`-aligned |
| Docs/CI | **80%** content, **60%** consistency | layout/dialect mismatches; CI matrix strong |

**Whole-system verdict: ~55–60% of advertised scope, with the critical path open.** The front end, validation, security model, native Linux drawing/window layer, and plugin scaffolding are real and partially proven. But the product promise — *YAML + CXScript in → native app, package, bootable image out* — cannot complete today: the runtime/VM deliverable is missing, and even against a future runtime the AOT/VM codegen bugs (§3.1–5) would break most nontrivial scripts. The repo's own honesty about this is a genuine strength; the README's quick start and capability table nevertheless oversell what closes.

---

## 8. Prioritized recommendations

**P0 — close the loop:** unify or explicitly version the two front ends (and fix root `pip install -e .` / sample dialect); vendor the runtime contract headers + a minimal reference VM (even a slow interpreter) so generated code can compile and execute in CI; fix the literal-`\n` joins, comparison codegen (both backends), string escaping, and visit-lambda header injection; add **golden tests that actually compile generated C++** against a stub runtime and **execute bytecode** against the reference VM; fix the root tool's secret-scanner false positives on design tokens and token-aware shorthand expansion.

**P1 — make delivery real:** copy `efi.img` into the ISO tree; ship or generate `cppux-installer-bin`; require busybox and install `cage` into the rootfs (or document the compositor contract); collect RPM/Flatpak artifacts; rewrite WiX for v4 with a real component group; fix the Material tag/URL; correct mingw link flags and GTK pkg-config handling; wire `jit` into the C++ config; quote all shell recipes or move to argv lists.

**P2 — breadth with evidence:** make Windows/macOS CI blocking per-backend as they're fixed (auth/clipboard/fs/input first); implement package signing + repo verification — this is a natural fit for your **genetic_cipher** stack (ML-DSA-87/SHA-384 signatures over `cxpkg` manifests and `cppux.lock.json`); keep the root tool's `gen_kernel` manifest contract as the single kernel authority and drop the package's parallel kernel-build path (or delegate it to `gen_kernel`); keep USB writing in `gen_media` and remove the package's raw `dd` path. The missing VM is also the blocker for your `gen_webserver` CXScript-handler story, so the reference VM pays off across the whole conglomerate, not just here.

Happy to draft the concrete patches for any of the P0 items (the four codegen fixes are small, surgical diffs), or a stub `cppux_app.hpp`/`host.hpp` + mini-VM sufficient to make the golden-test loop real.
