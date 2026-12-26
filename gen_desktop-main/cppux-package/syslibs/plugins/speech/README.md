# lib::speech - L3 data system library

Speech recognition and synthesis.

Scripts import it with `from "lib::speech" import speech`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | POSIX espeak/espeak-ng or spd-say process adapter (TTS only) |
| windows | unsupported (typed failure) |
| macos | POSIX espeak/espeak-ng or spd-say process adapter (TTS only) |
| mobile | unsupported (typed failure) |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `wake_word` | `(...)->any` | no | Enables or reports wake-word detection. |
| `listen` | `(...)->any` | no | Starts listening for speech. |
| `stop_listening` | `(...)->any` | no | Stops listening for speech. |
| `speak` | `(...)->any cb(any,string)` | yes | Synthesises speech (asynchronous). |
| `stop_speaking` | `(...)->any` | no | Stops speech synthesis. |
| `barge_in` | `(...)->any` | no | Interrupts current speech with new input. |
| `voices` | `(...)->any` | no | Lists available voices. |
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
Methods that need a capability (for example `speech`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.


## Adapter contract and limits

The current POSIX adapter provides text-to-speech only. It selects `spd-say`,
`espeak-ng`, or `espeak` from `PATH`; `speak`, `stop_speaking`, `barge_in`, and
`voices` operate through that process adapter. Microphone capture, speech
recognition, wake-word detection, and continuous listening are not implemented
and return typed unsupported failures. `available()` is true only when one of
the supported speech executables is found.


## Build

This component is a shared library built from `speech.cpp` (generated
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
