# lib::ui - L0 foundation system library

Declarative window and widget construction for the host shell.

Scripts import it with `from "lib::ui" import ui`. The facade is
identical on every platform; only the backend selected at load time differs.
This directory is generated from `cppux_build/libs.py` by
`tools/gen_syslibs.py`, so the API cannot drift from the catalog.

## Platform support

| Platform | Backend |
|---|---|
| linux | Wayland xdg-shell client / X11 Xlib client / headless test backend |
| windows | Win32 client |
| macos | Cocoa client |
| mobile | unsupported (typed failure) |

On a platform with no backend, `available()` is false and every call returns a
typed `unsupported:` failure rather than silently doing nothing.

## Functions

Signatures are shown in catalog form. The ABI is dynamic: `(...)->any` accepts
positional arguments and returns a value; asynchronous methods also take a
callback `(any, string)` and may return a task handle.

| Function | Signature | Async | Meaning |
|---|---|---|---|
| `window` | `(...)->any` | no | Creates or addresses a top-level window. |
| `column` | `(...)->any` | no | Lays out children vertically. |
| `row` | `(...)->any` | no | Lays out children horizontally. |
| `grid` | `(...)->any` | no | Lays out children in a grid. |
| `stack` | `(...)->any` | no | Layers children on top of each other. |
| `flow` | `(...)->any` | no | Lays out children in a wrapping flow. |
| `scroll` | `(...)->any` | no | Creates a scrollable viewport. |
| `spacer` | `(...)->any` | no | Inserts flexible empty space in a layout. |
| `label` | `(...)->any` | no | Creates static text. |
| `button` | `(...)->any` | no | Creates a push button. |
| `textfield` | `(...)->any` | no | Creates a single-line text input. |
| `toggle` | `(...)->any` | no | Creates a two-state switch. |
| `checkbox` | `(...)->any` | no | Creates an independent check control. |
| `radio_group` | `(...)->any` | no | Creates a mutually exclusive choice group. |
| `slider` | `(...)->any` | no | Creates a continuous value control. |
| `image` | `(...)->any` | no | Displays an image asset. |
| `panel` | `(...)->any` | no | Creates a surface container. |
| `menu` | `(...)->any` | no | Creates a menu of actions. |
| `popover` | `(...)->any` | no | Creates floating anchored content. |
| `canvas` | `(...)->any` | no | Invokes the `canvas` operation on the library facade. |
| `copilot` | `(...)->any` | no | Invokes the `copilot` operation on the library facade. |
| `gauge` | `(...)->any` | no | Invokes the `gauge` operation on the library facade. |
| `trend_chart` | `(...)->any` | no | Invokes the `trend_chart` operation on the library facade. |
| `sparkline` | `(...)->any` | no | Invokes the `sparkline` operation on the library facade. |
| `table` | `(...)->any` | no | Creates a tabular data view. |
| `tree_view` | `(...)->any` | no | Invokes the `tree_view` operation on the library facade. |
| `tabs` | `(...)->any` | no | Creates a tabbed container. |
| `toast_host` | `(...)->any` | no | Invokes the `toast_host` operation on the library facade. |
| `on_screen_keyboard` | `(...)->any` | no | Invokes the `on_screen_keyboard` operation on the library facade. |
| `pin_pad` | `(...)->any` | no | Invokes the `pin_pad` operation on the library facade. |
| `add` | `(...)->any` | no | Adds an item to a container, model, or registry. |
| `remove` | `(...)->any` | no | Removes a file or directory, or unregisters an object. |
| `set` | `(...)->any` | no | Sets a property or value. |
| `get` | `(...)->any` | no | Reads a property or value. |
| `show` | `(...)->any` | no | Makes an element visible. |
| `hide` | `(...)->any` | no | Hides an element. |
| `focus` | `(...)->any` | no | Moves keyboard focus to an element. |
| `focus_next` | `(...)->any` | no | Advances focus to the next focusable element. |
| `focus_prev` | `(...)->any` | no | Moves focus to the previous focusable element. |
| `focus_row` | `(...)->any` | no | Invokes the `focus_row` operation on the library facade. |
| `activate_focused` | `(...)->any` | no | Invokes the `activate_focused` operation on the library facade. |
| `close_window` | `(...)->any` | no | Invokes the `close_window` operation on the library facade. |
| `minimize_window` | `(...)->any` | no | Invokes the `minimize_window` operation on the library facade. |
| `restore_window` | `(...)->any` | no | Invokes the `restore_window` operation on the library facade. |
| `maximize_window` | `(...)->any` | no | Invokes the `maximize_window` operation on the library facade. |
| `focus_window` | `(...)->any` | no | Invokes the `focus_window` operation on the library facade. |
| `tween` | `(...)->any` | no | Invokes the `tween` operation on the library facade. |
| `safe_area` | `(...)->any` | no | Invokes the `safe_area` operation on the library facade. |
| `semantics` | `(...)->any` | no | Invokes the `semantics` operation on the library facade. |
| `render` | `(...)->any` | no | Renders the current scene and returns a frame description. |
| `cite` | `(...)->any` | no | Invokes the `cite` operation on the library facade. |
| `toast` | `(...)->any` | no | Invokes the `toast` operation on the library facade. |
| `confirm` | `(...)->any cb(any,string)` | yes | Asks the user to confirm an action (asynchronous). |
| `prompt` | `(...)->any cb(any,string)` | yes | Requests a value from the user (asynchronous). |
| `dialog` | `(...)->any` | no | Opens a modal dialog. |
| `config` | `(...)->any` | no | Invokes the `config` operation on the library facade. |
| `instance` | `(...)->any` | no | Invokes the `instance` operation on the library facade. |
| `ai` | `(...)->any` | no | Invokes the `ai` operation on the library facade. |
| `reduce_motion` | `(...)->any` | no | Invokes the `reduce_motion` operation on the library facade. |
| `on` | `(...)->any` | no | Invokes the `on` operation on the library facade. |
| `screen_off` | `(...)->any` | no | Invokes the `screen_off` operation on the library facade. |
| `frame_ms` | `(...)->any` | no | Invokes the `frame_ms` operation on the library facade. |
| `method` | `(...)->any` | no | Invokes the `method` operation on the library facade. |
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


## Build

This component is a shared library built from `ui.cpp` (generated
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
