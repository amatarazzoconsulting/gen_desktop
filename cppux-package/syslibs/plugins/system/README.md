# lib::system - L0 foundation system library

Process, environment, and machine information.

Scripts import it with `from "lib::system" import system`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | posix/procfs |
| windows | Win32/WMI |
| macos | posix/sysctl |
| mobile | posix |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `os_info` | `(...)->any` | no | Returns operating-system identification. |
| `computer` | `(...)->any` | no | Returns the computer or device description. |
| `hostname` | `(...)->any` | no | Returns the network host name. |
| `uptime` | `(...)->any` | no | Returns system uptime. |
| `env` | `(...)->any` | no | Reads one environment variable, or the whole environment when no name is given. |
| `cpu_percent` | `(...)->any` | no | Reports CPU utilisation as a percentage. |
| `memory` | `(...)->any` | no | Reports physical and available memory. |
| `tasks` | `(...)->any` | no | Lists running tasks or processes. |
| `spawn` | `(...)->any` | no | Starts a child process and returns its handle or identifier. |
| `run` | `(...)->any cb(any,string)` | yes | Runs a command to completion and captures its output (asynchronous). |
| `detach` | `(...)->any` | no | Starts a process without waiting for it. |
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
Methods that need a capability (for example `system.run`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.



## Build

This component is a shared library built from `system.cpp` (generated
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
