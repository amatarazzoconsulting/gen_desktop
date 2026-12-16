# CPPUX System Libraries
## Complete API Reference and the Cross-Platform Plugin Mandate

**Version 1.0 | ABI 1**

---

## 1. The mandate (normative)

**Every system library is a plugin.** There is no privileged built-in code path. Each library ships as a component conforming to the CPPUX ABI, is loaded through the same verified loader as third-party plugins, and is replaceable by a conforming alternative.

**Cross-platform support is not optional polish; it is the definition of done.** A library is not complete until it satisfies all five rules below.

| Rule | Requirement |
|---|---|
| **R1. Signature identity** | The script-facing API is byte-identical on Linux, Windows, macOS, and mobile Linux. No platform branches in scripts, no `#ifdef` in application code. |
| **R2. Facade plus backends** | Each library is an OS-independent facade over per-OS backends selected at load time through the backend registry. |
| **R3. Semantic identity** | Where the OS permits, behavior is identical: same units, same ordering, same error taxonomy, same async semantics. |
| **R4. Explicit degradation** | Where the OS does not permit an operation, the call returns a typed failure. **Silent no-ops and false success are defects.** |
| **R5. Negotiable capability** | Every library exposes `available()` and `caps()`. Definitions may require a library and fail at build time rather than at runtime. |

### 1.1 What "unsupported" must look like

```python
ok, err = await telephony.dial("5551234")
# Desktop without a modem:
# ok = False, err = "unsupported: no telephony backend on this platform"
```

Never `ok = True` when nothing happened. Never a crash. Never a hang.

### 1.2 The three-layer contract

```
script  ->  identical API  ->  facade  ->  registry  ->  backend (per OS)
                                              |
                                       probe() decides availability
                                       priority decides preference
```

A backend is one class plus one registration line. Adding an OS means adding backends, never changing the facade or the scripts.

---

## 2. Conformance levels

| Level | Name | Requirement | Platforms |
|---|---|---|---|
| **L0** | Foundation | Must be fully implemented everywhere. Build fails without it. | Linux, Windows, macOS, mobile |
| **L1** | Desktop integration | Must be implemented on all three desktop OSes; mobile may degrade. | Linux, Windows, macOS |
| **L2** | Device | Must implement on the device class that owns the hardware; explicit `unsupported` elsewhere. | mobile, embedded |
| **L3** | Optional domain | May be absent; `available()` returns false; definition may require it. | any |

A library declares its level in its manifest. The validator enforces it:

```yaml
requires:
  libraries:
    - { name: telephony, level: L2, on: mobile }   # build error if missing on target
    - { name: midi,      level: L3, optional: true }
```

---

## 3. The plugin format

### 3.1 C++ abstract template (producer side)

```cpp
#include <cppux/abi/component.hpp>

struct TimeLibrary : cppux::abi::service_component<TimeLibrary> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name      = "time";
  static constexpr std::string_view version   = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, N> methods = {{
    {"now",       "(string)->string",              false},
    {"parts",     "()->object",                    false},
    {"monotonic", "()->number",                    false},
    {"sleep",     "(number)->bool cb(bool,string)", true},
  }};

  int on_load() { return backends_.probe_all(); }

  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) {
    if (m == "now")  return backend().now(a[0].as_string());
    if (m == "parts") return backend().parts();
    return unsupported(m);
  }
  void invoke_async(std::string_view m, const cppux::value* a, size_t n, cppux::resume_fn r);
};

CPPUX_EXPORT_COMPONENT(TimeLibrary)
CPPUX_EXPORT_SYNC(now)
CPPUX_EXPORT_SYNC(parts)
CPPUX_EXPORT_ASYNC(sleep)
```

### 3.2 C ABI (binary boundary)

```c
cx_pod cx_NAME(const cx_pod* args, size_t nargs);                          /* sync  */
void   cx_NAME(const cx_pod* args, size_t nargs, cx_callback cb, void*);   /* async */
cx_plugin_info cppux_plugin_abi(void);   /* {abi=1, name, version, describe_json} */
int  cx_component_load(void);
int  cx_component_init(void);
void cx_component_start(void);
void cx_component_stop(void);
```

### 3.3 Manifest

```json
{
  "name": "time",
  "abi": 1,
  "kind": "library",
  "level": "L0",
  "version": "1.0.0",
  "platforms": ["linux", "windows", "macos", "mobile"],
  "capability": null,
  "entry_points": {
    "now": "(string)->string",
    "parts": "()->object",
    "sleep": "(number)->bool cb(bool,string)"
  },
  "backends": ["posix", "win32", "darwin"]
}
```

### 3.4 Load sequence (identical for every library)

```
locate in baked plugin dirs
  -> dlopen / LoadLibrary
  -> cppux_plugin_abi()
  -> ABI check            (E403 on mismatch)
  -> signature check      (E404 against manifest)
  -> bind each cx_*       (E402 on missing symbol)
  -> cx_component_init()
  -> register host bindings for both AOT and VM callers
```

---

## 4. Common conventions

### 4.1 Universal methods

Every library implements these:

| Method | Returns | Meaning |
|---|---|---|
| `available()` | bool | a backend probed successfully on this platform |
| `caps()` | object | feature flags supported by the active backend |
| `backend()` | string | active backend name, for diagnostics |
| `version()` | string | library semantic version |

### 4.2 Result and error convention

No exceptions cross the boundary. Fallible operations return a record or a tuple:

```python
r = fs.write_text(path, data)         # {ok: bool, err: string}
ok, err = await net.connect(ssid, key) # tuple form for async
```

Error strings are prefixed by class: `unsupported:`, `denied:`, `notfound:`, `io:`, `timeout:`, `invalid:`.

### 4.3 Async

Any method declared with `callback` is awaited. The plugin does work on its own thread, copies arguments before threading, and completes through the trampoline, which posts the result to the UI loop and resumes the AOT coroutine or the VM frame.

### 4.4 Handles and threads

Opaque native resources are handles with destructors. The bridge releases them when the script value dies. **No library may block the UI loop**; no library may perform allocation, locking, or I/O inside a real-time audio callback.

### 4.5 Capability gating

| Capability | Gates |
|---|---|
| `system.run` | process launch, with executable allow-list |
| `fs.write` | all filesystem mutation |
| `net.connect` | network association changes |
| `telephony` | dial, SMS, subscriber identifiers |
| `camera` | capture; always shows an indicator |
| `biometrics` | enrollment and matching; disabled by default |
| `ai` | AI plane requests |
| `speech` | microphone capture and TTS |
| `vault.write` | cloud-backed mutation |

---

## 5. Library catalog

Twenty-eight libraries in six groups.

| Group | Libraries |
|---|---|
| Foundation (L0) | system, time, math, fs, ui, apps, audio, net |
| Desktop integration (L1) | session, display, input, clipboard, notify, installer, auth |
| Data and intelligence (L1/L3) | vault, ai, speech, crypto |
| Device (L2) | power, sensors, haptics, telephony |
| Media and instruments (L2/L3) | camera, vision, midi, gfx |
| Industrial (L3) | serial |

---

### 5.1 `lib::system` — L0

Process control and machine identity. Capability: `system.run` for launch.

| API | Kind | Returns |
|---|---|---|
| `os_info()` | sync | `{name, version, build, kernel, arch}` |
| `computer()` | sync | `{hostname, model, cpu, cores, memory_mb, gpu}` |
| `hostname()` | sync | string |
| `uptime()` | sync | seconds |
| `env(name)` | sync | string |
| `cpu_percent()` | sync | number |
| `memory()` | sync | `{total_mb, free_mb, used_percent}` |
| `tasks()` | sync | array of task records |
| `spawn(exe, args=[], cwd="", env={}, track=false)` | sync | handle `{pid, wait(), kill(), on_exit}` |
| `run(exe, args=[], cwd="", env={}, timeout=0)` | **async** | `{code, stdout, stderr, timed_out}` |
| `detach(exe, args=[])` | sync | bool |

Arguments are an argv array; there is no shell interpretation unless `shell=True` is explicitly granted.

| OS | Backend |
|---|---|
| Linux | `posix_spawn`, pidfd, `/proc`, `/etc/os-release` |
| Windows | `CreateProcessW`, Job Objects, `RtlGetVersion`, WMI |
| macOS | `posix_spawn`, `sysctl`, `NSProcessInfo` |

---

### 5.2 `lib::time` — L0

| API | Kind | Returns |
|---|---|---|
| `now(fmt="")` | sync | formatted string |
| `parts()` | sync | `{h, m, s, ms, dow, day, month, month_name, year, iso}` |
| `date()` | sync | ISO date |
| `monotonic()` | sync | milliseconds, monotonic |
| `timezone()` | sync | IANA name |
| `format(ts, fmt)` | sync | string |
| `parse(s, fmt)` | sync | timestamp |
| `sleep(ms)` | **async** | bool |
| `timer(interval, fn)` | sync | handle |

Backends: `std::chrono` plus tzdb on all platforms; `QueryPerformanceCounter` on Windows, `mach_absolute_time` on macOS for monotonic precision.

---

### 5.3 `lib::math` — L0

Pure, no backend variance.

`sqrt, pow, abs, floor, ceil, round, trunc, sign, sin, cos, tan, asin, acos, atan, atan2, log, log10, exp, hypot, fmod, min, max, clamp, lerp, random(), seed(n), is_nan`

Constants: `pi, e, tau, inf, nan`.

---

### 5.4 `lib::fs` — L0

Capability: `fs.write` for all mutation.

| API | Kind | Returns |
|---|---|---|
| `volumes()` | sync | array `{mount, total, free, fs}` |
| `usage(path)` | sync | `{total, free, used}` |
| `list(path)` | sync | array of entries |
| `stat(path)` | sync | `{size, mtime, is_dir, is_file}` |
| `exists(path)` | sync | bool |
| `read_text(path)` | sync | string |
| `write_text(path, data)` | sync | `{ok, err}` |
| `read_bytes(path)` | sync | handle |
| `write_bytes(path, handle)` | sync | `{ok, err}` |
| `mkdir / remove / rename / copy` | sync | `{ok, err}` |
| `watch(path)` | sync | handle with `on change` |
| `home() / temp_dir()` | sync | string |

| OS | Watch backend |
|---|---|
| Linux | inotify |
| Windows | `ReadDirectoryChangesW` |
| macOS | FSEvents |

---

### 5.5 `lib::ui` — L0

The interface library. This is the only surface application code touches for presentation.

**Constructors:** `window, column, row, grid, stack, flow, scroll, spacer, label, button, textfield, toggle, checkbox, radio_group, slider, image, panel, menu, popover, canvas, copilot, gauge, trend_chart, sparkline, table, tree_view, tabs, toast_host, on_screen_keyboard, pin_pad`

**Operations:**

| API | Meaning |
|---|---|
| `add(child)` / `remove(id)` | tree composition |
| `set(id, **props)` / `get(id)` | property access |
| `show(id)` / `hide(id)` / `toggle(id)` | visibility |
| `focus(id)` | focus manager |
| `tween(target, field, to, ms, easing)` | timeline animation |
| `safe_area(rect)` | notch and gesture insets |
| `semantics(label, role, value, actions)` | accessibility node |
| `render(frame)` | commit a validated CXUI-B frame |
| `cite(source)` | attach provenance |
| `toast(msg, icon)` / `confirm(msg)` / `prompt(msg)` | user interaction |
| `dialog(spec)` | modal |
| `config(key, default)` / `instance()` | per-instance configuration |
| `ai(target, enabled)` | per-window AI control |
| `reduce_motion()` | accessibility preference |
| `on(id, event, fn)` | event binding |
| `menu.item / refresh / remove` | menu model |
| `launcher.present / item / toggle / load_profile` | launcher |
| `canvas(id, size, frame_ms)` | drawing surface |

Canvas methods: `path, rect, circle, rounded_rect, fill, stroke, text, image, icon, solid, linear, radial, conic, save, restore, translate, rotate, scale, clip, opacity, blend, shadow, static, drop_static, hit, invalidate, semantics`.

Backends: the cppux device backends (X11, Wayland, DRM, Win32, Cocoa, Qt, GTK, headless, e-ink) plus native peer factories in hybrid mode.

---

### 5.6 `lib::apps` — L0

| API | Returns |
|---|---|
| `list()` | array `{id, name, icon, category, exec}` |
| `launch(id)` | `{ok, err}` |
| `recent()` | array |
| `categories()` | array |
| `running()` | array of tasks |
| `terminate(id)` | `{ok, err}` |
| `info(id)` | object |

| OS | Discovery |
|---|---|
| Linux | freedesktop `.desktop` scan |
| Windows | Start Menu, AppX enumeration |
| macOS | `/Applications`, LaunchServices |

---

### 5.7 `lib::audio` — L0

Playback only. The real-time engine is a separate plugin.

| API | Kind | Returns |
|---|---|---|
| `play(sound, volume=1.0, loop=false)` | sync | handle |
| `stop(handle)` | sync | bool |
| `volume()` / `set_volume(v)` | sync | number / bool |
| `devices()` | sync | array |
| `output_device(id)` | sync | `{ok, err}` |

| OS | Backend |
|---|---|
| Linux | PipeWire, PulseAudio, ALSA fallback |
| Windows | WASAPI |
| macOS | CoreAudio |

---

### 5.8 `lib::net` — L0

Capability: `net.connect` for association changes.

| API | Kind | Returns |
|---|---|---|
| `status()` | sync | `online / offline / limited` |
| `online()` | sync | bool |
| `metered()` | sync | bool |
| `interfaces()` | sync | array |
| `wireless_state()` | sync | `{enabled, connected, ssid, signal}` |
| `networks()` | sync | array `{ssid, signal, security}` |
| `connect(ssid, key)` | **async** | `(ok, err)` |
| `disconnect()` | sync | `{ok, err}` |
| `on change` | event | — |

| OS | Backend |
|---|---|
| Linux | NetworkManager D-Bus, nl80211 fallback |
| Windows | WlanAPI |
| macOS | CoreWLAN |

---

### 5.9 `lib::session` — L1

| API | Kind | Returns |
|---|---|---|
| `current_user()` | sync | string |
| `start(user)` | sync | bool |
| `lock()` / `logout()` | sync | `{ok, err}` |
| `tray(icon, on_click)` | sync | handle |
| `autostart(bool)` | sync | `{ok, err}` |
| `single_instance(id)` | sync | lock handle |
| `idle()` | sync | `{idle_ms, locked}` |

Shell-only operations (`start`, `logout`) return `unsupported` in application role on Windows and macOS; the desktop-service equivalents (tray, autostart, single instance) work everywhere.

---

### 5.10 `lib::display` — L1

| API | Returns |
|---|---|
| `monitors()` | array `{id, w, h, dpi, refresh_hz, primary, safe_area}` |
| `primary()` | object |
| `set_rotation(deg)` | `{ok, err}` |
| `brightness()` / `set_brightness(v)` | number / `{ok, err}` |
| `on change` | event |

Backends: DRM/KMS and Wayland output protocols; `EnumDisplayMonitors` and `SetDisplayConfig`; CoreGraphics display services.

---

### 5.11 `lib::input` — L1

| API | Returns |
|---|---|
| `devices()` | array `{id, kind, name}` |
| `gestures(enable)` | bool |
| `keyboard_layout()` | string |
| `pointer_warp(x, y)` | `{ok, err}` |
| `on gesture` / `on raw` | events |

Backends: libinput/evdev, XI2, Wayland seat; Raw Input; IOKit HID.

---

### 5.12 `lib::clipboard` — L1

`read_text()`, `write_text(s)`, `read_image()`, `write_image(h)`, `formats()`.

Backends: Wayland data-device and X11 selections; OLE clipboard; NSPasteboard.

---

### 5.13 `lib::notify` — L1

| API | Kind | Returns |
|---|---|---|
| `send(title, body, icon="", actions=[])` | sync | handle |
| `close(handle)` | sync | bool |
| `on action` | event | — |

Backends: freedesktop notifications D-Bus; WinRT toast; UserNotifications framework.

---

### 5.14 `lib::installer` — L1

All operations async and policy-gated.

| API | Returns |
|---|---|
| `search(q)` | array of packages |
| `info(name)` | object |
| `install(name)` | `(ok, err)` |
| `remove(name)` | `(ok, err)` |
| `update(name)` | `(ok, err)` |
| `download(name)` | `(ok, err)` |
| `list()` | array installed |
| `channels()` | array |

Enforcement: source lock (E501), quota (E502), kind allow-list (E503), signature (E504), script origin (E505).

---

### 5.15 `lib::auth` — L1

| API | Kind | Returns | Availability |
|---|---|---|---|
| `pam(service)` | **async** | `(user, err)` | Linux shell |
| `verify_pin(pin)` | **async** | `(ok, user)` | all |
| `biometric(prompt)` | **async** | `(ok, user)` | Windows Hello, Touch ID |
| `session_valid()` | sync | bool | all |
| `enroll(template)` | sync | `{ok, err}` | capability `biometrics`, disabled by default |

`pam()` returns `unsupported` outside Linux shell; scripts fall back to `verify_pin` or the greeter.

---

### 5.16 `lib::vault` — L1

Hybrid local and cloud storage with an AI-managed index. Capability: `vault.write`.

| API | Kind | Returns |
|---|---|---|
| `search(q)` | **async** | array `{path, score, snippet}` |
| `read(path)` | **async** | contents |
| `write(path, data)` | **async** | `(ok, err)` |
| `stat(path)` | sync | `{size, tier, pinned, mtime}` |
| `list(prefix)` | sync | array |
| `hydrate(path)` | **async** | `(ok, err)` |
| `evict(path)` | sync | `{ok, err}` |
| `pin(path)` / `unpin(path)` | sync | `{ok, err}` |
| `sync()` | **async** | `{ok, pending, conflicts}` |
| `index_status()` | sync | `{epoch, coverage, pending}` |

Offline behavior is identical everywhere: local tier readable, writes queued, conflicts surfaced as a dialog.

---

### 5.17 `lib::ai` — L3

Capability: `ai`. Never reaches a real-time thread.

| API | Kind | Returns |
|---|---|---|
| `send(prompt)` | **async** | `(frame_or_text, err)` |
| `edit(kind, text, scope)` | **async** | `(proposal, err)` |
| `confirm(id, verb, args)` | **async** | `(ok, err)` |
| `cancel()` | sync | bool |
| `enable(bool)` / `enabled()` | sync | bool |
| `on_text / on_ui / on_citation / on_tool` | events | — |

The returned frame is declarative CXUI-B. It is validated before commit. There is no code path from this library to execution.

---

### 5.18 `lib::speech` — L3

Capability: `speech`. Hardware mute is absolute.

| API | Kind | Returns |
|---|---|---|
| `wake_word(phrase)` | sync | bool (local detector) |
| `listen()` / `stop_listening()` | sync | bool |
| `speak(text, voice="")` | **async** | `(ok, err)` |
| `stop_speaking()` | sync | bool |
| `barge_in(bool)` | sync | bool |
| `voices()` | sync | array |
| `on wake / partial / final` | events | — |

Backends: local wake-word engine everywhere; ASR/TTS via Speech Dispatcher, Windows Media Speech, AVSpeechSynthesizer, or the server.

---

### 5.19 `lib::crypto` — L1

| API | Kind | Returns |
|---|---|---|
| `derive(pass, salt, iters=200000)` | sync | key handle |
| `encrypt(key, data)` | **async** | `{nonce, ciphertext, tag}` |
| `decrypt(key, nonce, ct, tag)` | **async** | `(plaintext, err)` |
| `hash(alg, data)` | sync | hex string |
| `random_bytes(n)` | sync | handle |
| `sign(key, data)` / `verify(key, data, sig)` | sync | signature / bool |

Backends: OpenSSL or platform CNG / CommonCrypto. Key handles cleanse memory on destruction. Never implement primitives by hand.

---

### 5.20 `lib::power` — L2

| API | Returns |
|---|---|
| `percent()` | number |
| `state()` | `charging / discharging / full / ac` |
| `time_remaining()` | minutes or -1 |
| `profile()` / `set_profile(p)` | string / `{ok, err}` |
| `thermal()` | `{zones, throttled}` |
| `suspend_allowed()` | bool |
| `on low / critical / ac / battery / throttle` | events |

Backends: upower and sysfs; `GetSystemPowerStatus`; IOPowerSources.

---

### 5.21 `lib::sensors` — L2

| API | Returns |
|---|---|
| `list()` | array of sensor descriptors |
| `read(name)` | object |
| `watch(name, interval)` | handle |
| `on change` | event |

Backends: IIO and input subsystems; Windows Sensor API; CoreMotion.

---

### 5.22 `lib::haptics` — L2

`tap()`, `impact(strength)`, `pattern(array)`, `cancel()`, `available()`.

Backends: evdev force feedback; Windows haptics; CoreHaptics. Returns `unsupported` on desktops without an actuator.

---

### 5.23 `lib::telephony` — L2

Capability: `telephony`.

| API | Kind | Returns |
|---|---|---|
| `signal()` | sync | 0..100 |
| `state()` | sync | `{registered, operator, roaming, data}` |
| `dial(number)` | **async** | `(ok, err)` |
| `answer()` / `hangup()` | sync | `{ok, err}` |
| `dtmf(d)` | sync | bool |
| `sms_send(to, text)` | **async** | `(ok, err)` |
| `data_state()` | sync | object |
| `on incoming / state / sms` | events | — |

Backends: ModemManager over QMI or MBIM; Windows Mobile Broadband; CoreTelephony where permitted. On a desktop without a modem, every call returns `unsupported`.

---

### 5.24 `lib::camera` — L2

Capability: `camera`. Indicator is mandatory; frames never leave the device by policy.

| API | Returns |
|---|---|
| `devices()` | array |
| `open(id, opts)` | handle |
| `frame()` | handle (on-device buffer) |
| `close()` | bool |
| `available()` | bool |

Backends: V4L2 and libcamera; Media Foundation; AVFoundation.

---

### 5.25 `lib::vision` — L2

Capability: `biometrics` for matching. **Disabled by default.**

| API | Returns | Policy |
|---|---|---|
| `count(frame)` | number | anonymous, no identity |
| `enroll(template)` | `{ok, err}` | written consent required |
| `match(frame)` | `{matched, member_id, score}` | enrolled gallery only |
| `detect(frame, model)` | array | non-sensitive classes only |

Hard rules enforced in the facade, not left to the backend: no sensitive-attribute inference, no frame retention, on-device processing, revocable templates with expiry, jurisdiction gate.

---

### 5.26 `lib::midi` — L3

| API | Kind | Returns |
|---|---|---|
| `ports()` | sync | array |
| `open(port)` | sync | `{ok, err}` |
| `send(bytes)` | sync | bool |
| `note_on / note_off / cc / pitch_bend / clock` | sync | bool |
| `learn(target)` | sync | handle |
| `on note_on / note_off / cc / clock` | events | — |

Backends: ALSA sequencer and PipeWire MIDI; Windows MIDI; CoreMIDI. Input is timestamped and forwarded to the real-time engine without processing on the UI loop.

---

### 5.27 `lib::gfx` — L3

Vector geometry, rasterization, and export.

| API | Kind | Returns |
|---|---|---|
| `path_new()` | sync | handle |
| `move_to / line_to / cubic_to / arc / close` | sync | handle |
| `bounds(p)` | sync | `{x, y, w, h}` |
| `to_svg(p)` | sync | string |
| `contains(p, x, y)` | sync | bool |
| `area(p)` | sync | number |
| `rasterize(p, size, ss, rgb)` | sync | bitmap handle |
| `render_async(p, size, ss, rgb)` | **async** | `(bitmap, err)` |
| `save_png(bmp, path)` | sync | `{ok, err}` |

Pure computation plus file output; identical on every platform.

---

### 5.28 `lib::serial` — L3

Industrial protocols.

| API | Kind | Returns |
|---|---|---|
| `ports()` | sync | array |
| `open(port, baud)` | sync | handle |
| `write(h, bytes)` | sync | bool |
| `read(h, n)` | **async** | handle |
| `close(h)` | sync | bool |
| `modbus_tcp(endpoint)` | sync | handle |
| `read_registers(h, addr, n)` | **async** | array |
| `write_register(h, addr, v)` | **async** | `(ok, err)` |
| `can_open(iface)` | sync | handle |
| `can_send(h, id, data)` | sync | bool |
| `on frame` | event | — |

Backends: termios and SocketCAN; Windows COM and vendor CAN; IOKit serial.

---

## 6. Consolidated backend matrix

| Library | Linux | Windows | macOS | Mobile Linux |
|---|---|---|---|---|
| system | posix/procfs | Win32/WMI | posix/sysctl | posix |
| time | chrono/tzdb | QPC | mach time | chrono |
| math | libm | libm | libm | libm |
| fs | inotify | RDCW | FSEvents | inotify |
| ui | Wayland/X11/DRM/Qt/GTK | Win32 | Cocoa | DRM/Wayland |
| apps | .desktop | Start Menu/AppX | LaunchServices | .desktop |
| audio | PipeWire/ALSA | WASAPI | CoreAudio | ALSA/UCM |
| net | NetworkManager | WlanAPI | CoreWLAN | ModemManager/NM |
| session | logind | Win32 | launchd | logind |
| display | DRM/wl-output | EnumDisplay | CoreGraphics | DRM |
| input | libinput | Raw Input | IOKit HID | libinput |
| clipboard | wl-data-device | OLE | NSPasteboard | wl-data-device |
| notify | D-Bus | WinRT | UserNotifications | D-Bus |
| installer | policy engine | policy engine | policy engine | policy engine |
| auth | PAM | Hello | LocalAuthentication | PAM |
| vault | portable | portable | portable | portable |
| ai | socket client | socket client | socket client | socket client |
| speech | Speech Dispatcher | Media Speech | AVSpeech | local engine |
| crypto | OpenSSL | CNG/OpenSSL | CommonCrypto | OpenSSL |
| power | upower | GetSystemPowerStatus | IOPowerSources | sysfs/PMIC |
| sensors | IIO | Sensor API | CoreMotion | IIO |
| haptics | evdev ff | haptics | CoreHaptics | evdev ff |
| telephony | ModemManager | MB API | unsupported | ModemManager |
| camera | V4L2/libcamera | Media Foundation | AVFoundation | libcamera |
| vision | on-device runtime | on-device runtime | on-device runtime | NPU runtime |
| midi | ALSA seq | Windows MIDI | CoreMIDI | ALSA seq |
| gfx | portable | portable | portable | portable |
| serial | termios/SocketCAN | COM/vendor | IOKit | termios/SocketCAN |

---

## 7. Adding a library or a backend

### 7.1 New backend for an existing library

1. Implement the backend interface for the target OS.
2. Register it with a `probe()` and a priority.
3. Add the platform to the manifest.
4. Pass the conformance suite for that platform.
5. **Do not touch the facade or any script.**

### 7.2 New library

1. Write the manifest: name, level, capability, entry points, platforms.
2. Scaffold: `gen-desktop component mylib --kind service --from-import lib:mylib`.
3. Implement the abstract template and the C ABI shim.
4. Implement at least one backend per claimed platform.
5. Add the facade name to the host registry table.
6. Add conformance tests.
7. Document degradation behavior for every unsupported operation.

A library that claims L0 and lacks a backend on any platform is a build-breaking defect, not a runtime surprise.

---

## 8. Conformance suite

Every library must pass these on every claimed platform.

| Test | Assertion |
|---|---|
| Signature | manifest entry points match `describe_json` exactly |
| Availability | `available()` agrees with `probe()` |
| Degradation | every unsupported call returns a typed failure, never success |
| Async | callback resumes on the UI loop, arguments copied before threading |
| Handles | destructors run; no leak across 10,000 create/release cycles |
| Capability | gated calls fail without the grant, succeed with it |
| Threads | no blocking call on the UI loop; no allocation in RT callbacks |
| Parity | golden outputs identical across platforms for deterministic inputs |
| Offline | network libraries degrade cleanly with no connectivity |
| Backend swap | replacing a backend changes nothing above the facade |

Run it with:

```bash
gen-desktop lint device.yaml --strict
gen-desktop build device.yaml --target linux   --out ci/linux
gen-desktop build device.yaml --target windows --out ci/windows
gen-desktop build device.yaml --target macos   --out ci/macos
```

---

## 9. Versioning and deprecation

| Rule | Policy |
|---|---|
| ABI | integer, currently 1. A mismatch is E403 and refuses to load. |
| Library version | semantic. Additive within a major. |
| Deprecation | mark in `caps()`, warn for one minor cycle, remove only at a major. |
| Signature change | never in place. Add a new entry point; keep the old one until the major. |
| Backend removal | allowed if `available()` and degradation remain correct. |

---

## 10. Summary

| # | Library | Level | Capability | Async methods |
|---|---|---|---|---|
| 1 | system | L0 | system.run | run |
| 2 | time | L0 | — | sleep |
| 3 | math | L0 | — | — |
| 4 | fs | L0 | fs.write | — |
| 5 | ui | L0 | — | confirm, prompt |
| 6 | apps | L0 | — | — |
| 7 | audio | L0 | — | — |
| 8 | net | L0 | net.connect | connect |
| 9 | session | L1 | — | — |
| 10 | display | L1 | — | — |
| 11 | input | L1 | — | — |
| 12 | clipboard | L1 | — | — |
| 13 | notify | L1 | — | — |
| 14 | installer | L1 | policy | all |
| 15 | auth | L1 | biometrics | pam, verify_pin, biometric |
| 16 | vault | L1 | vault.write | search, read, write, hydrate, sync |
| 17 | ai | L3 | ai | send, edit, confirm |
| 18 | speech | L3 | speech | speak |
| 19 | crypto | L1 | — | encrypt, decrypt |
| 20 | power | L2 | power | — |
| 21 | sensors | L2 | sensors | — |
| 22 | haptics | L2 | — | — |
| 23 | telephony | L2 | telephony | dial, sms_send |
| 24 | camera | L2 | camera | — |
| 25 | vision | L2 | biometrics | match |
| 26 | midi | L3 | midi | — |
| 27 | gfx | L3 | fs.write | render_async |
| 28 | serial | L3 | serial | read, registers |

---

**The scope in one sentence:** every system library is a plugin with an identical script-facing API on every platform, an OS-independent facade over registered per-OS backends, explicit typed degradation where the OS cannot comply, negotiable capabilities, and a conformance suite that must pass before the library is considered complete.
