# lib::gfx - L3 media system library

Portable vector paths, rasterisation, and PNG export.

Scripts import it with `from "lib::gfx" import gfx`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | portable |
| windows | portable |
| macos | portable |
| mobile | portable |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `path_new` | `(...)->any` | no | Creates a vector path handle. |
| `move_to` | `(...)->any` | no | Starts a subpath at a point. |
| `line_to` | `(...)->any` | no | Adds a straight segment. |
| `cubic_to` | `(...)->any` | no | Adds a cubic Bezier segment. |
| `arc` | `(...)->any` | no | Adds an elliptical arc segment. |
| `close` | `(...)->any` | no | Closes a handle, window, or notification. |
| `bounds` | `(...)->any` | no | Returns the bounding box of a path. |
| `to_svg` | `(...)->any` | no | Serialises a path as SVG. |
| `contains` | `(...)->any` | no | Tests whether a point lies inside a path. |
| `area` | `(...)->any` | no | Returns the enclosed area of a path. |
| `rasterize` | `(...)->any` | no | Rasterises a path into pixels. |
| `render_async` | `(...)->any cb(any,string)` | yes | Renders a scene asynchronously. |
| `save_png` | `(...)->any` | no | Encodes and writes a PNG. |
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



## Build

This component is a shared library built from `gfx.cpp` (generated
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
