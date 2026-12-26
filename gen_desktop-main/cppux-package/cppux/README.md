# CPPUX 4.1.0 — native C++ UI and vector canvas

This source tree builds the native CPPUX library and its optional native VM
canvas plugin. It is based on the uploaded CPPUX native model and the separate
canvas/widget API sketch.

## Build and test

```sh
cmake -S . -B build \
  -DCPPUX_BUILD_VM_PLUGIN=ON \
  -DCPPUX_BUILD_TESTS=ON \
  -DCPPUX_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix ./install
```

For a dependency-free built-in font/headless build:

```sh
cmake -S . -B build-builtin \
  -DCPPUX_BUILD_TOOLS=OFF \
  -DCPPUX_USE_FREETYPE=OFF \
  -DCPPUX_USE_FONTCONFIG=OFF \
  -DCPPUX_USE_HARFBUZZ=OFF \
  -DCPPUX_BUILD_VM_PLUGIN=ON
cmake --build build-builtin --parallel
ctest --test-dir build-builtin --output-on-failure
```

See `BUILD_AND_TEST_REPORT.md` for the validation matrix and known integration
boundaries. See `VM_PLUGIN.md` for the plugin ABI and all 46 native bindings.
See `docs/desktop-host.md` for the retained desktop workspace manager and its
platform boundary.

## Native desktop workspace host

`cppux::desktop::manager` is the first retained desktop host layer in this
source tree. It composes multiple managed application panes into one native
window, paints title bars and a taskbar, tracks focus/z-order, and supports
dragging, resizing, minimize, restore, maximize, hide/show, and close. Each
managed window supplies a paint callback and an optional event callback. A
headless device makes the host deterministic in CI. Linux builds can select the
Wayland `xdg-shell` client or the X11/X-server client; Win32 and Cocoa source
backends remain available on their native platforms.

Build the `cppux-desktop_shell` example to see the title bars, window controls,
tool palette, and taskbar. Select a display backend explicitly with
`desktop.init(width, height, cppux::desktop::backend_kind::wayland)` or
`backend_kind::xserver`; explicit requests fail if that backend is unavailable.
Automatic Linux selection prefers Wayland, then X11, then headless. The public
string overload accepts `"wayland"`, `"xserver"`, and `"x11"`. This host is not
an OS compositor or process-level window manager. The script-facing `lib::ui`
integration exists, but only the controls and lifecycle methods listed in its
README are implemented; it is not a complete application runtime.


## Native fonts and `gen_font`

`gen_font` is a C++ command-line converter built by CMake (FreeType development
files required, e.g. `libfreetype-dev` on Debian). Conversion supports TTF/OTF
grayscale outlines, face index 0. No font files are bundled; check your source
font's redistribution license before distributing generated assets.

```sh
cmake -S . -B build -DCPPUX_BUILD_TOOLS=ON
cmake --build build --target gen_font
build/gen_font /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf \
  --sizes 12,16,24,32 --ranges U+0020-007E,U+00A0-00FF \
  --charset 'Ω→' --output desktop.cxf
build/gen_font --info desktop.cxf
```

Sizes are integer pixels, 1–512, sorted/deduplicated; default: 12,16,24,32.
Ranges are comma-separated inclusive hexadecimal Unicode scalar ranges;
default: U+0020-007E. `--charset` adds UTF-8 characters. Missing codepoints are
omitted (the runtime's other backends can supply them). Maximum selection:
4096 codepoints, since legacy pair-kerning extraction is quadratic.
`--help` lists switches; invalid input returns a nonzero exit status.

The Python package has an optional shell-free hook to the **same C++ program**:

```sh
gen-desktop fonts source.ttf -o desktop.cxf --sizes 14,18,28 \
  --converter /path/to/cppux/build/gen_font
gen-desktop fonts --info desktop.cxf --converter /path/to/gen_font
```

This hook does not change the older `fonts.fontgen` build recipe or its external
fontgen dependency. Generated `.cxf` resources are explicitly packaged/loaded by
the application today; automatic font discovery is not implemented.

```cpp
#include <cppux.h>
cppux::register_all_backends();
auto& fonts = cppux::text::font_manager::instance();
if (!fonts.load_font_file("desktop.cxf", "sans-serif"))
  throw std::runtime_error("cannot load desktop font");
// Existing element styles and canvas defaults select sans-serif. Other aliases
// work with font_request.families / element font_family as usual.
cppux::text::font_request request;
request.file = "desktop.cxf"; // Or request.families = {"my-font-alias"}.
request.size_px = 18;
auto resolved = fonts.resolve(request);
```

The `native` backend is registered ahead of OS/FreeType/builtin fonts but only
claims `.cxf` paths; it never steals system-family matches. Alias resolution
reopens files at the requested size. Missing coverage retains the existing
FreeType/OS/builtin fallback chain. `open_native_font` exposes strict validation
with an optional error string when a caller must reject rather than fall back.

V1 stores hinted A8 bitmap strikes plus metrics, cmap and pair kerning
([binary layout](docs/native-font-format.md)). Matching sizes use the exact
pre-rasterized coverage; other sizes pick the nearest strike (ties choose the
smaller) and bilinearly resample, including device scale. Include your actual
small UI and HiDPI pixel sizes for best quality. This avoids an outline engine
and runtime font dependency, and gives bounded predictable work for future
title bars/toolbars and framebuffer/Wayland backends. SDF was not chosen:
it would require extra edge reconstruction and quality tuning for small text.
Large zooms should use additional strikes rather than expect outline quality.

Native V1 supports simple cmap/pair-kerning layout, A8/thresholded mono and
gamma; it does **not** implement complex shaping (Arabic/Indic/ligatures),
GPOS kerning, color/variable fonts, LCD rasterization, synthetic emboldening or
alternate hinting. Such options do not regenerate the stored glyphs. Use an
OS/FreeType backend when those features are required. No runtime FreeType is
needed: configure `-DCPPUX_USE_FREETYPE=OFF -DCPPUX_USE_HARFBUZZ=OFF
-DCPPUX_USE_FONTCONFIG=OFF`; add `-DCPPUX_BUILD_TOOLS=OFF` on runtime-only systems
without FreeType development files (tools default to OFF when FreeType is not found).

CTest adds conversion, info, malformed-input, round-trip and software-painter
render checks when tools and a test font exist. Set
`-DCPPUX_TEST_FONT=/path/to/DejaVuSans.ttf` if DejaVu isn't in a standard Linux
font directory. With runtime FreeType enabled the same string is rendered
through both paths: advances differ by at most 1/64 px (format quantization)
and mean absolute offscreen channel error must remain ≤0.5/255. A
`native-font.ppm` proof image is emitted in the build directory. Without
runtime FreeType the comparison is explicitly skipped, while native rendering
and loader tests still run.
