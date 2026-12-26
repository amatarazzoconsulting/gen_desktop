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
