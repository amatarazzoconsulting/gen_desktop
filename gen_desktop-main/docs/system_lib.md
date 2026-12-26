<!-- docs/system_lib.md -->
# CPPUX System Libraries — Catalog & Cross-Platform Plugin Mandate

The 28 system libraries are the script-facing surface of the OS. Every one is a plugin (mandate R1–R5, [plugin_build.md](plugin_build.md)): identical API on every platform, an OS-independent facade over registered backends, explicit typed degradation, and negotiable capability. This catalog matches `cppux_build/libs.py` exactly — `gen-desktop libs list` / `libs show NAME` print the same data at runtime.

## 1. Conventions

**Import:** `from "lib::name" import name` (built-in scheme; the generated bridge binds to `cppux::builtin::<name>` and the host registry).

**Universal methods** on every library: `available() → bool` (a backend probed successfully here), `caps() → record` (active backend features), `backend() → string` (diagnostics), `version() → string`.

**Errors:** no exceptions cross the boundary. Fallible calls return `{ok, err}` records or `(ok, err)` tuples; error strings are class-prefixed: `unsupported:`, `denied:`, `notfound:`, `io:`, `timeout:`, `invalid:`. A desktop without a modem returns `ok=false, err="unsupported: no telephony backend on this platform"` — never silence.

**Async:** methods marked ⚡ are declared with `callback` and must be `await`ed; work runs on plugin threads and resumes on the UI loop. No library may block the UI loop or allocate/lock/do I/O inside real-time audio callbacks.

**Levels:** L0 foundation (must exist on **all** platforms incl. mobile), L1 desktop/data integration, L2 device hardware, L3 specialized/optional. `requires.libraries` can demand a library (and level) at build time (`E160/E161/W160`).

## 2. Foundation — L0

| Library · capability | API (⚡ = async) | Backends |
|---|---|---|
| **system** · `system.run` | `os_info computer hostname uptime env cpu_percent memory tasks spawn run⚡ detach` | linux posix/procfs · windows Win32/WMI · macos posix/sysctl · mobile posix |
| **time** | `now parts date monotonic timezone format parse sleep⚡ timer` | chrono/tzdb · QPC · mach time · chrono |
| **math** | `sqrt pow abs floor ceil round trunc sign sin cos tan asin acos atan atan2 log log10 exp hypot fmod min max clamp lerp random seed is_nan` | libm everywhere |
| **fs** · `fs.write` | `volumes usage list stat exists read_text write_text read_bytes write_bytes mkdir remove rename copy watch home temp_dir` | inotify · RDCW · FSEvents · inotify |
| **ui** | `window column row grid stack flow scroll spacer label button textfield toggle checkbox radio_group slider image panel menu popover canvas copilot gauge trend_chart sparkline table tree_view tabs toast_host on_screen_keyboard pin_pad add remove set get show hide toggle focus focus_next focus_prev focus_row activate_focused tween safe_area semantics render cite toast confirm⚡ prompt⚡ dialog config instance ai reduce_motion on screen_off frame_ms method` | Wayland/X11/DRM/Qt/GTK · Win32 · Cocoa · DRM/Wayland |
| **apps** | `list launch recent categories running terminate info back` | .desktop · StartMenu/AppX · LaunchServices · .desktop |
| **audio** | `play stop volume set_volume devices output_device` | PipeWire/ALSA · WASAPI · CoreAudio · ALSA/UCM |
| **net** · `net.connect` | `status online metered interfaces wireless_state networks connect⚡ disconnect` | NetworkManager · WlanAPI · CoreWLAN · ModemManager/NM |

`ui` is also reachable as a host root without import in shell scripts; `confirm/prompt` are the only async UI calls. `system.run/spawn/detach` obey the capability allow-list and `shell=True` grant (cxscript §6).

## 3. Desktop integration — L1

| Library · capability | API | Platforms / backends |
|---|---|---|
| **session** | `current_user start lock logout tray autostart single_instance idle` | linux/windows/macos · logind · Win32 · launchd |
| **display** | `monitors primary set_rotation brightness set_brightness` | linux/windows/macos · DRM/wl-output · EnumDisplay · CoreGraphics |
| **input** | `devices gestures pointer_enable keyboard_layout pointer_warp` | +mobile · libinput · RawInput · IOKit HID |
| **clipboard** | `read_text write_text read_image write_image formats` | linux/windows/macos · wl-data-device · OLE · NSPasteboard |
| **notify** | `send close` | +mobile · D-Bus · WinRT · UserNotifications |
| **installer** · `policy` | `search⚡ info install⚡ remove⚡ update⚡ download⚡ list channels` | policy engine on all platforms |
| **auth** · `biometrics` | `pam⚡ verify_pin⚡ biometric⚡ session_valid enroll` | PAM · Hello · LocalAuthentication · PAM |

## 4. Data and intelligence — L1/L3

| Library · level · capability | API | Backends |
|---|---|---|
| **vault** · L1 · `vault.write` | `search⚡ read⚡ write⚡ stat list hydrate⚡ evict pin unpin sync⚡ index_status` | portable everywhere (hybrid local/cloud files; [ai doc §9](ai_copilot_desktop.md)) |
| **ai** · L3 · `ai` | `send⚡ edit⚡ confirm⚡ cancel enable enabled on_text on_ui on_citation on_tool` | socket client everywhere (CXAI protocol) |
| **speech** · L3 · `speech` | `wake_word listen stop_listening speak⚡ stop_speaking barge_in voices` | Speech Dispatcher · Media Speech · AVSpeech · local engine |
| **crypto** · L1 · `crypto` | `derive encrypt⚡ decrypt⚡ hash random_bytes sign verify` | OpenSSL · CNG/OpenSSL · CommonCrypto · OpenSSL |

## 5. Device — L2

| Library · capability | API | Platforms / backends |
|---|---|---|
| **power** · `power` | `percent state time_remaining profile set_profile thermal suspend_allowed` | all · upower · GetSystemPowerStatus · IOPowerSources · sysfs/PMIC |
| **sensors** · `sensors` | `list read watch` | all · IIO · Sensor API · CoreMotion |
| **haptics** | `tap impact pattern cancel available` | all · evdev ff · haptics · CoreHaptics |
| **telephony** · `telephony` | `signal state dial⚡ answer hangup dtmf sms_send⚡ data_state` | **linux + mobile only** · ModemManager |

## 6. Media, instruments, industrial — L2/L3

| Library · level · capability | API | Platforms / backends |
|---|---|---|
| **camera** · L2 · `camera` | `devices open frame close available` | all · V4L2/libcamera · MediaFoundation · AVFoundation |
| **vision** · L2 · `biometrics` | `count enroll match⚡ detect` | all · on-device runtime (NPU on mobile); explicit biometrics grant required |
| **midi** · L3 · `midi` | `ports open send note_on note_off cc pitch_bend clock learn` | all · ALSA seq · Windows MIDI · CoreMIDI |
| **gfx** · L3 · `fs.write` | `path_new move_to line_to cubic_to arc close bounds to_svg contains area rasterize render_async⚡ save_png` | portable everywhere |
| **serial** · L3 · `serial` | `ports open write read⚡ close modbus_tcp read_registers⚡ write_register⚡ can_open can_send` | **linux/windows/mobile** · termios/SocketCAN · COM/vendor |

Every library additionally exposes the four universal methods, which is what `libs show` counts.

## 7. Conformance

Levels are checked by `gen-desktop conform --target <platform>`: L0 coverage of all four platforms, a recorded backend for the target, async/API consistency. The ten-test runtime matrix — `signature availability degradation async handles capability threads parity offline backend_swap` — must be run on the target against the real backends; the catalog check is necessary but not sufficient (honest status, [README.md](README.md)).

**Adding a backend**: implement the facade over the new OS API, register it, keep the script API byte-identical, return typed `unsupported:` for anything the backend cannot do, and pass the matrix. **Adding a library**: pick level/group/capability, add the catalog entry, emit bindings via the host registry, and ship the conformance tests with it. Versioning: APIs are additive within a major contract; deprecations are announced in `caps()` before removal.
