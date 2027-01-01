#!/usr/bin/env python3
'''gen_syslibs.py — emit the 28 CPPUX system-library plugins from cppux_build/libs.py.
The catalog is the single source of truth (R2: byte-identical API on every platform).
Hand-written backends are never overwritten; missing ones become honest stubs
(probe=false -> typed `unsupported:` per R4/R5).
Usage: python3 tools/gen_syslibs.py --libs <libs.py> --out . [--build]
       [--target linux|windows|macos|mobile] [--compiler g++|clang|msvc]
'''
from __future__ import annotations
import argparse, importlib.util, json, os, subprocess, sys
from pathlib import Path
UNIVERSAL_SIGS={"available":"()->bool","caps":"()->record","backend":"()->string","version":"()->string"}
def load_catalog(p):
    spec=importlib.util.spec_from_file_location("cppux_libs",p); m=importlib.util.module_from_spec(spec)
    sys.modules["cppux_libs"]=m  # dataclasses resolves annotations via sys.modules
    spec.loader.exec_module(m); return m
def sig_for(fn,asy):
    if fn in UNIVERSAL_SIGS: return UNIVERSAL_SIGS[fn]
    return "(...)->any cb(any,string)" if asy else "(...)->any"
def facade_source(lib,mod):
    cls="Sys_"+lib.name
    # A catalog func that is also a universal method must not be re-exported:
    # CPPUX_EXPORT_COMPONENT already emits cx_available from probe().
    funcs=list(dict.fromkeys(f for f in lib.funcs if f not in mod.UNIVERSAL))
    entries=['    {{"{fn}", "{sig}", {a}}},'.format(fn=fn,sig=sig_for(fn,fn in lib.asyncs),a="true" if fn in lib.asyncs else "false") for fn in funcs+list(mod.UNIVERSAL)]
    plats=", ".join('"{}"'.format(p) for p in lib.platforms)
    asy=", ".join('"{}"'.format(x) for x in sorted(lib.asyncs))
    exports="\n".join(("CPPUX_EXPORT_ASYNC({})" if fn in lib.asyncs else "CPPUX_EXPORT_SYNC({})").format(fn) for fn in funcs)
    return f'''// AUTO-GENERATED facade for lib::{lib.name} ({lib.level} {lib.group}) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_{lib.name}(cppux::sys::facade& fx);
struct {cls} : cppux::abi::library_component<{cls}> {{
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "{lib.name}";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, {len(entries)}> methods = {{{{
{chr(10).join(entries)}
  }}}};
  cppux::sys::facade fx{{"{lib.name}","{lib.level}","{lib.group}","{lib.capability or ""}",{{{plats}}},{{{asy}}}}};
  int on_load() {{ cppux_sys_register_{lib.name}(fx); fx.select(); return 0; }}
  bool probe() {{ return fx.available(); }}
  std::string backend_name() {{ return fx.backend_id(); }}
  cppux::abi::value capabilities() {{ return fx.caps(); }}
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) {{ return fx.call(m,a,n); }}
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) {{ fx.call_async(m,a,n,std::move(r)); }}
}};
CPPUX_EXPORT_COMPONENT({cls})
{exports}
'''
def stub_backend(lib):
    labels=", ".join("{}={}".format(p,b) for p,b in lib.backends.items())
    return f'''// {lib.name} backends. Catalog: {labels}.
// Backend pending: nothing registered -> available()=false, every call is a typed
// `unsupported:` failure (R4/R5 honest status). Wire the OS API here and
// fx.add({{id,probe,call,...}}); keep the script API byte-identical.
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_{lib.name}(cppux::sys::facade& fx) {{ (void)fx; }}
'''
def manifest(lib,mod):
    funcs=list(dict.fromkeys(f for f in lib.funcs if f not in mod.UNIVERSAL))
    return {"name":lib.name,"abi":1,"kind":"library","level":lib.level,"group":lib.group,
            "capability":lib.capability,"platforms":list(lib.platforms),"backends":lib.backends,
            "async":sorted(lib.asyncs),"universal":list(mod.UNIVERSAL),
            "entry_points":{fn:sig_for(fn,fn in lib.asyncs) for fn in funcs+list(mod.UNIVERSAL)}}
WIN_LIBS={"system":["advapi32"],"apps":["shell32","ole32"],"net":["iphlpapi","wlanapi","ws2_32"],
 "session":["user32","advapi32"],"display":["user32"],"input":["user32"],"clipboard":["user32","ole32"],
 "audio":["winmm"],"midi":["winmm"],"serial":["ws2_32"],"crypto":["bcrypt"],"ai":["ws2_32"]}
MAC_FRAMEWORKS={"power":["IOKit","CoreFoundation"],"display":["CoreGraphics","CoreFoundation"],
 "input":["IOKit","CoreGraphics","Carbon","CoreFoundation"],"clipboard":["AppKit"],
 "notify":["UserNotifications","Foundation"],"audio":["CoreAudio","AudioToolbox","AVFoundation","Foundation"],
 "midi":["CoreMIDI","CoreFoundation"],"crypto":["Security"],"auth":["LocalAuthentication","Foundation"],
 "speech":["AVFoundation","Foundation"],"haptics":["CoreHaptics","Foundation"],"fs":["CoreServices"],
 "net":["CoreWLAN","Foundation"],"session":["CoreGraphics"]}
LINUX_LIBS={"midi":["asound"],"audio":["asound"],"clipboard":["X11"],"notify":["dbus-1"],
 "auth":["pam","ssl","crypto"],"speech":["speechd"],"crypto":["ssl","crypto"],
 "input":["X11"],"vision":["dl"]}
WIN_LIBS.update({"notify":["windowsapp"],"auth":["windowsapp"],"haptics":["xinput"],
 "camera":["mf","mfplat","mfreadwrite","mfuuid","ole32"],
 "sensors":["sensorsapi", "portabledeviceguids", "ole32", "propsys"]})
MAC_FRAMEWORKS["display"]=["CoreGraphics","CoreFoundation","IOKit"]
MAC_FRAMEWORKS["camera"]=["AVFoundation","Foundation","CoreMedia","CoreVideo"]

VERB_DOCS = {
 "available":"Reports whether a backend for this library is usable on the current platform.",
 "caps":"Returns the capability record negotiated with the host (grants and limits).",
 "backend":"Returns the identifier of the selected backend implementation.",
 "version":"Returns the component version string.",
 "now":"Returns the current wall-clock time.",
 "parts":"Breaks a timestamp into calendar fields.",
 "date":"Returns the current or requested calendar date.",
 "monotonic":"Returns a monotonic clock value suitable for measuring elapsed time.",
 "timezone":"Reports the active time zone.",
 "format":"Formats a value using the requested pattern.",
 "parse":"Parses text into a structured value, reporting invalid input as a typed failure.",
 "sleep":"Suspends the calling task for the requested duration (asynchronous).",
 "timer":"Creates a one-shot or repeating timer that fires an event sink.",
 "os_info":"Returns operating-system identification.",
 "computer":"Returns the computer or device description.",
 "hostname":"Returns the network host name.",
 "uptime":"Returns system uptime.",
 "env":"Reads one environment variable, or the whole environment when no name is given.",
 "cpu_percent":"Reports CPU utilisation as a percentage.",
 "memory":"Reports physical and available memory.",
 "tasks":"Lists running tasks or processes.",
 "spawn":"Starts a child process and returns its handle or identifier.",
 "run":"Runs a command to completion and captures its output (asynchronous).",
 "detach":"Starts a process without waiting for it.",
 "volumes":"Lists mounted volumes with capacity information.",
 "usage":"Reports space usage for a path or volume.",
 "list":"Enumerates entries in a container, directory, or registry.",
 "stat":"Returns metadata for a path or object.",
 "exists":"Tests whether a path or object exists.",
 "read_text":"Reads UTF-8 text from a path or source.",
 "write_text":"Writes UTF-8 text to a path or sink.",
 "read_bytes":"Reads binary data from a path or source.",
 "write_bytes":"Writes binary data to a path or sink.",
 "mkdir":"Creates a directory, including parents when requested.",
 "remove":"Removes a file or directory, or unregisters an object.",
 "rename":"Renames or moves a path.",
 "copy":"Copies a file or tree.",
 "watch":"Subscribes to change events, delivering them through an event sink.",
 "home":"Returns the current user's home directory.",
 "temp_dir":"Returns a writable temporary directory.",
 "window":"Creates or addresses a top-level window.",
 "column":"Lays out children vertically.",
 "row":"Lays out children horizontally.",
 "grid":"Lays out children in a grid.",
 "stack":"Layers children on top of each other.",
 "flow":"Lays out children in a wrapping flow.",
 "scroll":"Creates a scrollable viewport.",
 "spacer":"Inserts flexible empty space in a layout.",
 "label":"Creates static text.",
 "button":"Creates a push button.",
 "textfield":"Creates a single-line text input.",
 "toggle":"Creates a two-state switch.",
 "checkbox":"Creates an independent check control.",
 "radio_group":"Creates a mutually exclusive choice group.",
 "slider":"Creates a continuous value control.",
 "image":"Displays an image asset.",
 "panel":"Creates a surface container.",
 "menu":"Creates a menu of actions.",
 "popover":"Creates floating anchored content.",
 "table":"Creates a tabular data view.",
 "tabs":"Creates a tabbed container.",
 "add":"Adds an item to a container, model, or registry.",
 "set":"Sets a property or value.",
 "get":"Reads a property or value.",
 "show":"Makes an element visible.",
 "hide":"Hides an element.",
 "focus":"Moves keyboard focus to an element.",
 "focus_next":"Advances focus to the next focusable element.",
 "focus_prev":"Moves focus to the previous focusable element.",
 "render":"Renders the current scene and returns a frame description.",
 "confirm":"Asks the user to confirm an action (asynchronous).",
 "prompt":"Requests a value from the user (asynchronous).",
 "dialog":"Opens a modal dialog.",
 "launch":"Launches an application.",
 "terminate":"Stops a running application or task.",
 "info":"Returns descriptive metadata for an object.",
 "recent":"Lists recently used items.",
 "categories":"Lists available categories.",
 "running":"Lists running applications or tasks.",
 "back":"Navigates back in the host shell.",
 "play":"Starts media playback.",
 "stop":"Stops playback or a running operation.",
 "volume":"Reads or sets the output volume.",
 "set_volume":"Sets the output volume.",
 "devices":"Enumerates available devices.",
 "output_device":"Reports or selects the output device.",
 "status":"Reports current status for a subsystem.",
 "online":"Reports whether the network is online.",
 "metered":"Reports whether the connection is metered.",
 "interfaces":"Lists network interfaces.",
 "wireless_state":"Reports wireless radio and association state.",
 "networks":"Lists visible networks.",
 "connect":"Establishes a connection (asynchronous).",
 "disconnect":"Closes a connection.",
 "current_user":"Returns the signed-in user.",
 "start":"Starts a session or service.",
 "lock":"Locks the session.",
 "logout":"Ends the session.",
 "tray":"Adds or updates a tray indicator.",
 "autostart":"Registers or removes an autostart entry.",
 "single_instance":"Enforces a single running instance.",
 "idle":"Reports user idle time.",
 "monitors":"Lists connected displays and their modes.",
 "primary":"Reports or selects the primary display.",
 "set_rotation":"Sets display rotation where supported.",
 "brightness":"Reads the current display brightness.",
 "set_brightness":"Adjusts display brightness where supported.",
 "gestures":"Enables or reports gesture input.",
 "pointer_enable":"Enables or disables pointer input.",
 "keyboard_layout":"Reads or selects the keyboard layout.",
 "pointer_warp":"Moves the pointer to a position.",
 "read_image":"Reads an image from the clipboard.",
 "write_image":"Writes an image to the clipboard.",
 "formats":"Lists the formats available on the clipboard.",
 "send":"Sends a notification or message (asynchronous).",
 "close":"Closes a handle, window, or notification.",
 "search":"Searches a catalog or index (asynchronous).",
 "install":"Installs a package (asynchronous).",
 "update":"Updates a package (asynchronous).",
 "download":"Downloads a package payload (asynchronous).",
 "channels":"Lists update channels.",
 "pam":"Authenticates through PAM (asynchronous).",
 "verify_pin":"Verifies a PIN (asynchronous).",
 "biometric":"Performs biometric authentication (asynchronous).",
 "session_valid":"Checks whether the current session is still valid.",
 "enroll":"Enrols a credential or biometric template.",
 "write":"Writes or stores a value (asynchronous where noted).",
 "hydrate":"Materialises a remote or cold object locally (asynchronous).",
 "evict":"Drops a cached object from local storage.",
 "pin":"Pins an object so it is not evicted.",
 "unpin":"Removes a pin from an object.",
 "sync":"Synchronises local state with a remote store (asynchronous).",
 "index_status":"Reports the state of the search index.",
 "edit":"Edits a proposed value (asynchronous).",
 "cancel":"Cancels an in-flight operation.",
 "enable":"Enables a feature.",
 "enabled":"Reports whether a feature is enabled.",
 "on_text":"Registers a text-event sink.",
 "on_ui":"Registers a UI-event sink.",
 "on_citation":"Registers a citation-event sink.",
 "on_tool":"Registers a tool-call event sink.",
 "wake_word":"Enables or reports wake-word detection.",
 "listen":"Starts listening for speech.",
 "stop_listening":"Stops listening for speech.",
 "speak":"Synthesises speech (asynchronous).",
 "stop_speaking":"Stops speech synthesis.",
 "barge_in":"Interrupts current speech with new input.",
 "voices":"Lists available voices.",
 "derive":"Derives a key from a secret and salt.",
 "encrypt":"Encrypts data (asynchronous).",
 "decrypt":"Decrypts data (asynchronous).",
 "hash":"Computes a cryptographic digest.",
 "random_bytes":"Returns cryptographically secure random bytes.",
 "sign":"Signs data with a key.",
 "verify":"Verifies a signature or credential.",
 "percent":"Reports battery charge percentage.",
 "state":"Reports the current state of a device or subsystem.",
 "time_remaining":"Estimates remaining battery time.",
 "profile":"Reads or selects a power profile.",
 "set_profile":"Selects a power profile.",
 "thermal":"Reports thermal state.",
 "suspend_allowed":"Reports whether suspend is currently permitted.",
 "tap":"Plays a short haptic tap.",
 "impact":"Plays a haptic impact.",
 "pattern":"Plays a named haptic pattern.",
 "signal":"Reports radio signal strength.",
 "dial":"Places a call (asynchronous).",
 "answer":"Answers an incoming call.",
 "hangup":"Ends a call.",
 "dtmf":"Sends DTMF tones.",
 "sms_send":"Sends an SMS (asynchronous).",
 "data_state":"Reports mobile data state.",
 "open":"Opens a device or resource.",
 "frame":"Captures a frame from a camera.",
 "count":"Counts matching items or detections.",
 "match":"Matches a biometric or vision template (asynchronous).",
 "detect":"Detects objects or features in an image.",
 "ports":"Lists MIDI ports.",
 "note_on":"Starts a MIDI note.",
 "note_off":"Stops a MIDI note.",
 "cc":"Sends a MIDI control-change message.",
 "pitch_bend":"Sends a MIDI pitch-bend message.",
 "clock":"Sends or reads MIDI clock.",
 "learn":"Enters MIDI learn mode.",
 "path_new":"Creates a vector path handle.",
 "move_to":"Starts a subpath at a point.",
 "line_to":"Adds a straight segment.",
 "cubic_to":"Adds a cubic Bezier segment.",
 "arc":"Adds an elliptical arc segment.",
 "bounds":"Returns the bounding box of a path.",
 "to_svg":"Serialises a path as SVG.",
 "contains":"Tests whether a point lies inside a path.",
 "area":"Returns the enclosed area of a path.",
 "rasterize":"Rasterises a path into pixels.",
 "render_async":"Renders a scene asynchronously.",
 "save_png":"Encodes and writes a PNG.",
 "modbus_tcp":"Opens a Modbus-TCP connection.",
 "read_registers":"Reads Modbus registers (asynchronous).",
 "write_register":"Writes a Modbus register (asynchronous).",
 "can_open":"Opens a CAN interface.",
 "can_send":"Sends a CAN frame.",
}
LIB_DOCS = {
 ("math","abs"):"Returns the absolute value of a number.",
 ("math","floor"):"Rounds a number down to the nearest integer.",
 ("math","ceil"):"Rounds a number up to the nearest integer.",
 ("math","round"):"Rounds a number to the nearest integer.",
 ("math","trunc"):"Discards the fractional part of a number.",
 ("math","sign"):"Returns the sign of a number (-1, 0, or 1).",
 ("math","min"):"Returns the smaller of two or more numbers.",
 ("math","max"):"Returns the larger of two or more numbers.",
 ("math","clamp"):"Constrains a number to an inclusive range.",
 ("math","lerp"):"Linearly interpolates between two values.",
 ("math","random"):"Returns a pseudo-random number in the requested range.",
 ("math","seed"):"Seeds the pseudo-random number generator.",
 ("math","is_nan"):"Reports whether a value is not a number (NaN).",
}
SUMMARY = {
 "system":"Process, environment, and machine information.",
 "time":"Wall-clock, monotonic time, formatting, timers, and sleep.",
 "math":"Scalar mathematics, interpolation, clamping, and pseudo-random numbers.",
 "fs":"Filesystem access, metadata, and change watching.",
 "ui":"Declarative window and widget construction for the host shell.",
 "apps":"Application discovery and lifecycle.",
 "audio":"Playback control and audio device selection.",
 "net":"Network status, interfaces, and connection management.",
 "session":"Desktop session, lock/logout, tray, autostart, and idle state.",
 "display":"Monitor enumeration, rotation, and brightness.",
 "input":"Input devices, gestures, keyboard layout, and pointer control.",
 "clipboard":"Text and image clipboard exchange.",
 "notify":"Desktop notifications.",
 "installer":"Package discovery, installation, update, and removal policy.",
 "auth":"PAM, PIN, and biometric authentication.",
 "vault":"Local-first object store with pinning, eviction, and sync.",
 "ai":"AI copilot session, proposals, and event streams.",
 "speech":"Speech recognition and synthesis.",
 "crypto":"Key derivation, encryption, hashing, signatures, and random bytes.",
 "power":"Battery, power profiles, thermal state, and suspend policy.",
 "sensors":"Sensor enumeration and streaming.",
 "haptics":"Haptic feedback patterns.",
 "telephony":"Modem, voice call, SMS, and mobile data control.",
 "camera":"Camera enumeration and frame capture.",
 "vision":"On-device vision and biometric inference.",
 "midi":"MIDI port access and message sending.",
 "gfx":"Portable vector paths, rasterisation, and PNG export.",
 "serial":"Serial ports, Modbus-TCP, and CAN buses.",
}

def manual(lib, mod):
    funcs=list(dict.fromkeys(f for f in lib.funcs if f not in mod.UNIVERSAL))
    rows=[]
    for fn in funcs + list(mod.UNIVERSAL):
        async_mark="yes" if fn in lib.asyncs else "no"
        doc=LIB_DOCS.get((lib.name,fn)) or VERB_DOCS.get(fn, "Invokes the `{}` operation on the library facade.".format(fn))
        rows.append("| `{}` | `{}` | {} | {} |".format(fn, sig_for(fn, fn in lib.asyncs), async_mark, doc))
    plat="\n".join("| {} | {} |".format(p, lib.backends.get(p, "unsupported (typed failure)")) for p in mod.PLATFORMS)
    cap=lib.capability or "none"
    extra = ""
    if lib.name == "ui":
        extra = """
## Implemented UI controls and host operations

The current native in-process desktop workspace implements `column`, `row`,
`grid`, `stack`, `flow` (wrapping layout), `scroll` (clipped viewport with
wheel scrolling), `spacer`, `label`, `button`, `textfield`, `toggle`,
`checkbox`, `radio_group`, `slider`, and `panel`. Radio groups accept an
`options` array of strings or `{label, value}` records; `value` and `selected`
are string-valued properties. The `scroll` node exposes `scroll_y` and
`scroll_max` after layout. Keyboard Tab traverses focusable controls, arrow
keys change a focused radio selection, Enter/Space activates buttons and
checkable controls, and scroll wheel events move the nearest scroll viewport.

`close_window`, `minimize_window`, `restore_window`, `maximize_window`, and
`focus_window` delegate to `cppux::desktop::manager`. `show` and `hide` map to
the managed-window visibility operation. The host composes app windows inside
a native client window; it is not an operating-system compositor or a
replacement for GNOME/KWin/Weston.

## Explicitly not implemented

`image`, arbitrary `canvas` script widgets, menus, popovers, charts, table/tree,
tabs, modal prompt/confirm, clipboard integration, accessibility semantics,
full IME composition, and speech-driven Copilot controls still return typed
`unsupported:` failures or are not wired to a runtime. Windows and macOS
backend source is present in CPPUX, but this Linux test run does not verify
those operating systems. A Wayland/X11 client connection is not itself a
compositor/window-manager implementation.
"""
    elif lib.name == "audio":
        extra = """
## Adapter contract and limits

Linux launches `ffplay` as a child process for local file playback; `available()`
is true only when `ffplay` is discoverable in `PATH`. macOS uses
`AVAudioPlayer` for local-file playback and CoreAudio to enumerate output
devices. `set_volume` applies per-stream software gain, not system master
volume. Both adapters accept only the `default` output device. Neither adapter
selects a named output, captures microphone input, or provides a native Windows
backend; Windows and mobile are unsupported.
"""
    elif lib.name == "ai":
        extra = """
## Adapter contract and limits

The current adapter is a local request/response transport to the service named
by `CPPUX_AI_SOCKET`. It sends one newline-delimited JSON object per call and
returns the service response as a raw JSON string. The contract uses
configurable 5-second connection and send timeouts, a configurable 15-second
response timeout, and a 1 MiB frame limit. Override the
limits with `CPPUX_AI_CONNECT_TIMEOUT_MS`, `CPPUX_AI_SEND_TIMEOUT_MS`, and
`CPPUX_AI_RESPONSE_TIMEOUT_MS` (bounded positive millisecond values). The host
service owns the request schema and inference implementation; this plugin does
not bundle a model or connect to a remote provider. `on_text`, `on_ui`,
`on_citation`, and `on_tool` streaming subscriptions are not implemented in
this transport version. `available()` probes the local socket.
"""
    elif lib.name == "speech":
        extra = """
## Adapter contract and limits

The current POSIX adapter provides text-to-speech only. It selects `spd-say`,
`espeak-ng`, or `espeak` from `PATH`; `speak`, `stop_speaking`, `barge_in`, and
`voices` operate through that process adapter. Microphone capture, speech
recognition, wake-word detection, and continuous listening are not implemented
and return typed unsupported failures. `available()` is true only when one of
the supported speech executables is found.
"""
    elif lib.name == "midi":
        extra = """
## Adapter contract and limits

The current Linux adapter uses the ALSA sequencer when built with ALSA
development headers and when a sequencer is available at runtime. It enumerates
ALSA ports and sends note-on/off, control-change, pitch-bend, and clock events.
`open` accepts an ALSA `client:port` destination. MIDI input subscriptions and
`learn` callbacks are not implemented in this output-only adapter. Builds
without ALSA support report unavailable rather than pretending to send MIDI.
"""
    if lib.name == "fs":
        extra = """
## Filesystem watcher lifecycle

`watch(path, callback_handle)` returns a handle that keeps the subscription
active. Releasing that handle stops the native watcher and joins its worker.
Callbacks contain an `event` and `path`; event names are native-backend
notifications, so consumers should re-enumerate the watched directory when
they need a complete current view. Windows reports `rescan` if its native
notification buffer overflows.
"""
    if lib.name == "camera":
        extra = """
## Capture contract

`open(device_id[, width, height])` returns a handle and the negotiated capture
dimensions. `frame(handle)` returns `{width, height, data}`, where `data` is a
row-major RGBA byte array. `close(handle)` stops capture; releasing the handle
also closes the session. On macOS, first use may prompt for camera access and
the host app must include `NSCameraUsageDescription` in its Info.plist.
"""
    return f'''# lib::{lib.name} - {lib.level} {lib.group} system library

{SUMMARY.get(lib.name, "System library.")}

Scripts import it with `from "lib::{lib.name}" import {lib.name}`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
{plat}

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
{chr(10).join(rows)}

## Universal methods

Every library exposes `available()`, `caps()`, `backend()`, and `version()`.
`available()` reports an honest probe of the selected backend, `caps()` returns
the negotiated capability record, `backend()` names the implementation in use,
and `version()` returns the component version.

## Failure model

Failures are values, never exceptions: `{{ok: false, err: "<class>: <detail>"}}`
with class `unsupported`, `denied`, `invalid`, `notfound`, `io`, or `timeout`.
A missing backend, missing device, or denied grant is reported this way.
Methods that need a capability (for example `{cap}`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.

{extra}

## Build

This component is a shared library built from `{lib.name}.cpp` (generated
facade) and `backend.cpp` (platform backend), with an optional
`backend_mac.mm` on Apple platforms:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Or build all 28 components from `plugins/` with the generated top-level
`CMakeLists.txt`. Set `CXSYS_INCLUDE` to the SDK include directory if it is not
at `../include`. The CMake file selects Win32 libraries, Apple frameworks, or
Linux libraries conditionally; optional dependencies (OpenSSL, ALSA, D-Bus,
PAM, Speech Dispatcher, X11) are only linked when their headers are present.
'''

def plugin_cmake(lib):
    n=lib.name
    win=" ".join(WIN_LIBS.get(n,[]))
    mac=" ".join('"-framework {}"'.format(f) for f in MAC_FRAMEWORKS.get(n,[]))
    if n == "auth":
        mac += " pam"  # macOS ships PAM; CX_HAVE_PAM enables its backend.
    lin=set(LINUX_LIBS.get(n,[]))
    blocks=[]
    def guard(flag, body):
        blocks.append("  if({})\n{}\n  endif()".format(flag, body))
    if "X11" in lin:
        guard("CX_HAVE_X11", "    find_package(X11 REQUIRED)\n    target_link_libraries(cx_{n} PRIVATE X11::X11)")
    if "asound" in lin:
        guard("CX_HAVE_ALSA", "    target_link_libraries(cx_{n} PRIVATE asound)")
    if "dbus-1" in lin:
        guard("CX_HAVE_DBUS", "    target_link_libraries(cx_{n} PRIVATE ${DBUS_LIBRARIES})")
    if "pam" in lin:
        guard("CX_HAVE_PAM", "    target_link_libraries(cx_{n} PRIVATE pam)")
    if "speechd" in lin:
        guard("CX_HAVE_SPEECHD", "    target_link_libraries(cx_{n} PRIVATE speechd)")
    if {"ssl","crypto"} & lin:
        guard("CX_HAVE_OPENSSL", "    find_package(OpenSSL REQUIRED)\n    target_link_libraries(cx_{n} PRIVATE OpenSSL::SSL OpenSSL::Crypto)")
    if "dl" in lin:
        blocks.append("  target_link_libraries(cx_{n} PRIVATE ${CMAKE_DL_LIBS})")
    linux="\n".join(blocks).replace("{n}",n)
    native_cppux = ""
    if n == "ui":
        native_cppux = "\n".join([
            "if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)",
            "  set(CPPUX_BUILD_EXAMPLES OFF CACHE BOOL \"\" FORCE)",
            "  set(CPPUX_BUILD_TESTS OFF CACHE BOOL \"\" FORCE)",
            "  set(CPPUX_BUILD_TOOLS OFF CACHE BOOL \"\" FORCE)",
            "  set(CPPUX_BUILD_VM_PLUGIN OFF CACHE BOOL \"\" FORCE)",
            "  add_subdirectory(\"${CMAKE_CURRENT_SOURCE_DIR}/../../../cppux\" cppux-native)",
            "endif()",
            "target_link_libraries(cx_ui PRIVATE cppux)",
        ])
    native_windows = ""
    if n == "camera":
        native_windows = "\n"+"\n".join([
            'if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/backend_win.cpp")',
            "  target_sources(cx_camera PRIVATE backend_win.cpp)",
            "endif()",
        ])
    return f'''# AUTO-GENERATED — {n} ({lib.level})
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  cmake_minimum_required(VERSION 3.20)
  project(cx_{n} LANGUAGES CXX)
endif()
add_library(cx_{n} SHARED {n}.cpp backend.cpp)
if(APPLE AND EXISTS "${{CMAKE_CURRENT_SOURCE_DIR}}/backend_mac.mm")
  enable_language(OBJCXX)
  target_sources(cx_{n} PRIVATE backend_mac.mm)
  set_target_properties(cx_{n} PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
endif(){native_windows}
if(NOT CXSYS_INCLUDE)
  set(CXSYS_INCLUDE "${{CMAKE_CURRENT_SOURCE_DIR}}/../../include")
endif()
target_include_directories(cx_{n} PRIVATE ${{CXSYS_INCLUDE}})
set_target_properties(cx_{n} PROPERTIES OUTPUT_NAME "{n}" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
{native_cppux}
if(WIN32)
  target_compile_definitions(cx_{n} PRIVATE NOMINMAX)
  target_link_libraries(cx_{n} PRIVATE {win})
elseif(APPLE)
  target_link_libraries(cx_{n} PRIVATE {mac})
else()
  find_package(Threads REQUIRED)
  target_link_libraries(cx_{n} PRIVATE Threads::Threads)
{linux}
endif()
install(TARGETS cx_{n} LIBRARY DESTINATION plugins RUNTIME DESTINATION plugins)
install(FILES {n}.cxmanifest DESTINATION plugins)
'''

def top_cmake(mod):
    subs="\n".join("add_subdirectory({})".format(n) for n in mod.CATALOG)
    return f'''# AUTO-GENERATED top-level build for the 28 CPPUX system-library plugins.
cmake_minimum_required(VERSION 3.16)
project(cppux_syslibs LANGUAGES CXX)
if(APPLE)
  enable_language(OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CXSYS_INCLUDE "${{CMAKE_CURRENT_SOURCE_DIR}}/../include" CACHE PATH "cppux SDK include dir")
include(CheckIncludeFileCXX)
check_include_file_cxx("openssl/evp.h" CX_HAVE_OPENSSL)
check_include_file_cxx("alsa/asoundlib.h" CX_HAVE_ALSA)
check_include_file_cxx("dbus-1.0/dbus/dbus.h" CX_HAVE_DBUS)
check_include_file_cxx("security/pam_appl.h" CX_HAVE_PAM)
check_include_file_cxx("libspeechd.h" CX_HAVE_SPEECHD)
check_include_file_cxx("X11/Xlib.h" CX_HAVE_X11)
check_include_file_cxx("winrt/Windows.UI.Notifications.h" CX_HAVE_WINRT)
check_include_file_cxx("sensorsapi.h" CX_HAVE_SENSORSAPI)
foreach(d CX_HAVE_OPENSSL CX_HAVE_ALSA CX_HAVE_DBUS CX_HAVE_PAM CX_HAVE_SPEECHD CX_HAVE_X11 CX_HAVE_WINRT CX_HAVE_SENSORSAPI)
  if(${{d}})
    add_compile_definitions(${{d}}=1)
  endif()
endforeach()
if(CX_HAVE_DBUS)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(DBUS REQUIRED dbus-1)
  include_directories(${{DBUS_INCLUDE_DIRS}})
endif()
set(CPPUX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CPPUX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CPPUX_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(CPPUX_BUILD_VM_PLUGIN OFF CACHE BOOL "" FORCE)
add_subdirectory("${{CMAKE_CURRENT_LIST_DIR}}/../../cppux" cppux-native)
{subs}
'''
def build(out,target,compiler,jobs):
    bdir=out/"build"/"{}-{}".format(target,compiler); cmd=["cmake","-S",str(out/"plugins"),"-B",str(bdir)]
    if target=="windows":
        if compiler=="msvc": cmd+=["-G","Visual Studio 17 2022","-A","x64"]
        else: cmd+=["-G","Ninja","-DCMAKE_CXX_COMPILER=clang++" if compiler=="clang" else "-DCMAKE_CXX_COMPILER=g++"]
    elif target=="macos":
        cmd+=["-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64","-DCMAKE_CXX_COMPILER=g++" if compiler=="g++" else "-DCMAKE_CXX_COMPILER=clang++"]
    elif target=="mobile":
        ndk=os.environ.get("ANDROID_NDK","")
        if not ndk: sys.exit("mobile: set ANDROID_NDK (iOS: -DCMAKE_SYSTEM_NAME=iOS -G Xcode)")
        cmd+=["-DCMAKE_TOOLCHAIN_FILE={}/build/cmake/android.toolchain.cmake".format(ndk),"-DANDROID_ABI=arm64-v8a","-DANDROID_PLATFORM=android-26","-G","Ninja"]
    else:
        hn=subprocess.run(["which","ninja"],capture_output=True).returncode==0
        cmd+=["-G","Ninja" if hn else "Unix Makefiles","-DCMAKE_CXX_COMPILER=clang++" if compiler=="clang" else "-DCMAKE_CXX_COMPILER=g++"]
    subprocess.check_call(cmd); subprocess.check_call(["cmake","--build",str(bdir),"--parallel",str(jobs)]); print("built ->",bdir)
def main():
    ap=argparse.ArgumentParser(); ap.add_argument("--libs",required=True,type=Path); ap.add_argument("--out",type=Path,default=Path("."))
    ap.add_argument("--build",action="store_true"); ap.add_argument("--target",default="windows" if os.name=="nt" else "linux")
    ap.add_argument("--compiler",default="g++",choices=["g++","clang","msvc"]); ap.add_argument("--jobs",type=int,default=os.cpu_count() or 4)
    a=ap.parse_args(); mod=load_catalog(a.libs); plugins=a.out/"plugins"; plugins.mkdir(parents=True,exist_ok=True)
    for name,lib in mod.CATALOG.items():
        d=plugins/name; d.mkdir(exist_ok=True)
        (d/(name+".cpp")).write_text(facade_source(lib,mod)); (d/(name+".cxmanifest")).write_text(json.dumps(manifest(lib,mod),indent=2))
        (d/"README.md").write_text(manual(lib,mod))
        (d/"CMakeLists.txt").write_text(plugin_cmake(lib)); be=d/"backend.cpp"
        if not be.exists(): be.write_text(stub_backend(lib))
    (plugins/"CMakeLists.txt").write_text(top_cmake(mod)); print("emitted",len(mod.CATALOG),"facades + manifests + CMake under",plugins)
    if a.build: build(a.out,a.target,a.compiler,a.jobs)
if __name__=="__main__": main()
