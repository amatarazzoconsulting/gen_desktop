# Native desktop workspace host

The `cppux::desktop::manager` API provides an in-process desktop workspace on
one native device window. It is a retained host for multiple application panes;
it is not an operating-system compositor and does not replace the X11/Win32/
Cocoa window manager or implement the Wayland compositor protocol.

## Build

The desktop host is part of `libcppux`:

```sh
cmake -S . -B build -DCPPUX_BUILD_TESTS=ON -DCPPUX_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The `cppux-desktop_shell` example opens a workspace with two sample windows.
It uses the same device registry as normal CPPUX applications. Select
`headless` for deterministic offscreen runs:

```cpp
#include <cppux.h>

cppux::desktop::manager desktop;
if (!desktop.init(1280, 800, "headless")) return 1;

cppux::desktop::window_desc app;
app.title = "Inspector";
app.bounds = {80, 60, 560, 360};
app.paint = [](cppux::canvas::context& c, const cppux::rect& content) {
  cppux::canvas::text_style style;
  style.size = 18;
  c.draw_text("Inspector", {content.x + 20, content.y + 35}, style,
              cppux::canvas::brush::solid(cppux::color::black()));
};
auto id = desktop.create_window(std::move(app));
desktop.run();
```

## Window model

Each managed window has a stable `window_id`, title, bounds, and optional paint
and event callbacks. Callbacks are host-owned `std::function` values and remain
valid until the window is closed or the manager is destroyed. The paint callback
receives the shared frame context and the window's content rectangle in desktop
coordinates. The event callback receives the native event with pointer
coordinates translated into the content's local coordinate system.

The manager provides:

- Z-order and focus selection when a window is clicked or focused explicitly.
- Title-bar dragging and lower-right resize handling, with minimum sizes and
  workspace clamping.
- Minimize, restore, maximize, and restore-to-previous-bounds behavior.
- Close, show/hide, and taskbar activation.
- A painted title bar, control glyphs, taskbar, active-window marker, and
  content clipping.
- A software-rendered headless path for tests and CI.

The title bar is 32 device-independent units high; the taskbar is 44 units.
The manager uses the selected device's DPI scale when constructing the canvas
frame. The initial implementation uses simple rectangular hit regions and does
not yet implement snapping, virtual workspaces, menus, accessibility roles,
window animations, or process isolation.

## Platform boundary

The manager runs on any device backend registered with `cppux::open_device`.
Linux builds can include two distinct display-server clients:

- `wayland`: an `xdg-shell` toplevel client with a shared-memory ARGB framebuffer
  and `xkbcommon` keyboard translation. It is selected first by automatic Linux
  selection when the client can connect to the active Wayland compositor.
- `xserver` / `x11`: the X11 client backend. `xserver` is the desktop API alias;
  both names select the same Xlib implementation.

The public API supports explicit selection and reports the selected backend:

```cpp
cppux::desktop::manager desktop;
if (!desktop.init(1440, 900, cppux::desktop::backend_kind::wayland)) {
  // Explicit requests fail rather than silently falling back to X11/headless.
  return 1;
}
std::string active = desktop.selected_backend(); // "wayland"

// Or request the X server explicitly:
// desktop.init(1440, 900, cppux::desktop::backend_kind::xserver);
```

The string API remains source-compatible: `init(w,h,"wayland")`,
`init(w,h,"xserver")`, and `init(w,h,"x11")` are accepted. Call
`registered_backends()` to inspect compiled backend names and
`available_backends()` to inspect runtime-probed backends.

Wayland support is optional at configure time and requires `wayland-client`,
`wayland-protocols`, `wayland-scanner`, and `xkbcommon`. If those packages are
missing, the `wayland` backend remains discoverable as an unavailable backend;
an explicit Wayland request returns false. The manager is an in-process shell
inside one xdg-shell toplevel; it cannot position/stack arbitrary global
Wayland toplevels or replace the compositor. The manager's application panes
are composited internally. A live Wayland compositor test is still required
for production certification.

Other native backends are Win32, Cocoa, and headless. This remains an
application workspace, not an operating-system compositor or a system-wide
process/window manager.
