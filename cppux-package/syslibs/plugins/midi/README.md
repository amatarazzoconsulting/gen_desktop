# lib::midi - L3 media system library

MIDI port access and message sending.

Scripts import it with `from "lib::midi" import midi`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | optional ALSA sequencer output (requires ALSA development headers and a running sequencer) |
| windows | unsupported (typed failure) |
| macos | unsupported (typed failure) |
| mobile | unsupported (typed failure) |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `ports` | `(...)->any` | no | Lists MIDI ports. |
| `open` | `(...)->any` | no | Opens a device or resource. |
| `send` | `(...)->any` | no | Sends a notification or message (asynchronous). |
| `note_on` | `(...)->any` | no | Starts a MIDI note. |
| `note_off` | `(...)->any` | no | Stops a MIDI note. |
| `cc` | `(...)->any` | no | Sends a MIDI control-change message. |
| `pitch_bend` | `(...)->any` | no | Sends a MIDI pitch-bend message. |
| `clock` | `(...)->any` | no | Sends or reads MIDI clock. |
| `learn` | `(...)->any` | no | Enters MIDI learn mode. |
| `available` | `()->bool` | no | Reports whether a backend for this library is usable on the current platform. |
| `caps` | `()->record` | no | Returns the capability record negotiated with the host (grants and limits). |
| `backend` | `()->string` | no | Returns the identifier of the selected backend implementation. |
| `version` | `()->string` | no | Returns the component version string. |

## Universal methods

Every library exposes `available()`, `caps()`, `backend()`, and `version()`.
`available()` reports an honest probe of the selected backend, `caps()` returns
the negotiated capability record, `backend()` names the implementation in use,
and `version()` returns the component version.

## Failure model

Failures are values, never exceptions: `{ok: false, err: "<class>: <detail>"}`
with class `unsupported`, `denied`, `invalid`, `notfound`, `io`, or `timeout`.
A missing backend, missing device, or denied grant is reported this way.
Methods that need a capability (for example `midi`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.


## Adapter contract and limits

The current Linux adapter uses the ALSA sequencer when built with ALSA
development headers and when a sequencer is available at runtime. It enumerates
ALSA ports and sends note-on/off, control-change, pitch-bend, and clock events.
`open` accepts an ALSA `client:port` destination. MIDI input subscriptions and
`learn` callbacks are not implemented in this output-only adapter. Builds
without ALSA support report unavailable rather than pretending to send MIDI.


## Build

This component is a shared library built from `midi.cpp` (generated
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
