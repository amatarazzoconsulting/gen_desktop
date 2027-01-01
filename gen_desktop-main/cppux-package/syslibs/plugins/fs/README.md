# lib::fs - L0 foundation system library

Filesystem access, metadata, and change watching.

Scripts import it with `from "lib::fs" import fs`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | inotify |
| windows | RDCW |
| macos | FSEvents |
| mobile | inotify |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `volumes` | `(...)->any` | no | Lists mounted volumes with capacity information. |
| `usage` | `(...)->any` | no | Reports space usage for a path or volume. |
| `list` | `(...)->any` | no | Enumerates entries in a container, directory, or registry. |
| `stat` | `(...)->any` | no | Returns metadata for a path or object. |
| `exists` | `(...)->any` | no | Tests whether a path or object exists. |
| `read_text` | `(...)->any` | no | Reads UTF-8 text from a path or source. |
| `write_text` | `(...)->any` | no | Writes UTF-8 text to a path or sink. |
| `read_bytes` | `(...)->any` | no | Reads binary data from a path or source. |
| `write_bytes` | `(...)->any` | no | Writes binary data to a path or sink. |
| `mkdir` | `(...)->any` | no | Creates a directory, including parents when requested. |
| `remove` | `(...)->any` | no | Removes a file or directory, or unregisters an object. |
| `rename` | `(...)->any` | no | Renames or moves a path. |
| `copy` | `(...)->any` | no | Copies a file or tree. |
| `watch` | `(...)->any` | no | Subscribes to change events, delivering them through an event sink. |
| `home` | `(...)->any` | no | Returns the current user's home directory. |
| `temp_dir` | `(...)->any` | no | Returns a writable temporary directory. |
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
Methods that need a capability (for example `fs.write`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.


## Filesystem watcher lifecycle

`watch(path, callback_handle)` returns a handle that keeps the subscription
active. Releasing that handle stops the native watcher and joins its worker.
Callbacks contain an `event` and `path`; event names are native-backend
notifications, so consumers should re-enumerate the watched directory when
they need a complete current view. Windows reports `rescan` if its native
notification buffer overflows.


## Build

This component is a shared library built from `fs.cpp` (generated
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
