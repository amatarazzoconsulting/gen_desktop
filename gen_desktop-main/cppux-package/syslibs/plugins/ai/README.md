# lib::ai - L3 data system library

AI copilot session, proposals, and event streams.

Scripts import it with `from "lib::ai" import ai`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | configured local Unix-domain JSONL socket |
| windows | unsupported (typed failure) |
| macos | configured local Unix-domain JSONL socket |
| mobile | unsupported (typed failure) |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `send` | `(...)->any cb(any,string)` | yes | Sends a notification or message (asynchronous). |
| `edit` | `(...)->any cb(any,string)` | yes | Edits a proposed value (asynchronous). |
| `confirm` | `(...)->any cb(any,string)` | yes | Asks the user to confirm an action (asynchronous). |
| `cancel` | `(...)->any` | no | Cancels an in-flight operation. |
| `enable` | `(...)->any` | no | Enables a feature. |
| `enabled` | `(...)->any` | no | Reports whether a feature is enabled. |
| `on_text` | `(...)->any` | no | Registers a text-event sink. |
| `on_ui` | `(...)->any` | no | Registers a UI-event sink. |
| `on_citation` | `(...)->any` | no | Registers a citation-event sink. |
| `on_tool` | `(...)->any` | no | Registers a tool-call event sink. |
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
Methods that need a capability (for example `ai`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.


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


## Build

This component is a shared library built from `ai.cpp` (generated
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
