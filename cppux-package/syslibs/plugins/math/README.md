# lib::math - L0 foundation system library

Scalar mathematics, interpolation, clamping, and pseudo-random numbers.

Scripts import it with `from "lib::math" import math`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | libm |
| windows | libm |
| macos | libm |
| mobile | libm |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `sqrt` | `(...)->any` | no | Invokes the `sqrt` operation on the library facade. |
| `pow` | `(...)->any` | no | Invokes the `pow` operation on the library facade. |
| `abs` | `(...)->any` | no | Returns the absolute value of a number. |
| `floor` | `(...)->any` | no | Rounds a number down to the nearest integer. |
| `ceil` | `(...)->any` | no | Rounds a number up to the nearest integer. |
| `round` | `(...)->any` | no | Rounds a number to the nearest integer. |
| `trunc` | `(...)->any` | no | Discards the fractional part of a number. |
| `sign` | `(...)->any` | no | Returns the sign of a number (-1, 0, or 1). |
| `sin` | `(...)->any` | no | Invokes the `sin` operation on the library facade. |
| `cos` | `(...)->any` | no | Invokes the `cos` operation on the library facade. |
| `tan` | `(...)->any` | no | Invokes the `tan` operation on the library facade. |
| `asin` | `(...)->any` | no | Invokes the `asin` operation on the library facade. |
| `acos` | `(...)->any` | no | Invokes the `acos` operation on the library facade. |
| `atan` | `(...)->any` | no | Invokes the `atan` operation on the library facade. |
| `atan2` | `(...)->any` | no | Invokes the `atan2` operation on the library facade. |
| `log` | `(...)->any` | no | Invokes the `log` operation on the library facade. |
| `log10` | `(...)->any` | no | Invokes the `log10` operation on the library facade. |
| `exp` | `(...)->any` | no | Invokes the `exp` operation on the library facade. |
| `hypot` | `(...)->any` | no | Invokes the `hypot` operation on the library facade. |
| `fmod` | `(...)->any` | no | Invokes the `fmod` operation on the library facade. |
| `min` | `(...)->any` | no | Returns the smaller of two or more numbers. |
| `max` | `(...)->any` | no | Returns the larger of two or more numbers. |
| `clamp` | `(...)->any` | no | Constrains a number to an inclusive range. |
| `lerp` | `(...)->any` | no | Linearly interpolates between two values. |
| `random` | `(...)->any` | no | Returns a pseudo-random number in the requested range. |
| `seed` | `(...)->any` | no | Seeds the pseudo-random number generator. |
| `is_nan` | `(...)->any` | no | Reports whether a value is not a number (NaN). |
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
Methods that need a capability (for example `none`) return `denied:` when the
host has not granted it.

## Asynchronous methods

Methods marked async run on the library's worker pool and resume the caller on
the UI loop; their callback fires exactly once. Synchronous methods may still
block briefly on I/O and should not be called from the UI thread for large
workloads.



## Build

This component is a shared library built from `math.cpp` (generated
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
