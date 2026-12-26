<!-- docs/vector_graphics_usage.md -->
# Drawing in CPPUX — VM Canvas Bindings, Plugins, and Script Usage

This guide covers drawing from scripts and plugins: the two rendering routes, the complete 46-operation `cppux.canvas` VM module with exact signatures and validation limits, and production patterns. The native C++ API is documented in [vector_graphics.md](vector_graphics.md).

## 1. The two routes

| Route | What it is | When to use |
|---|---|---|
| **Native canvas** (`cppux::canvas` / script `canvas` host object / VM `cppux.canvas` plugin) | The built-in vector renderer: paths, brushes, state, layers, hit testing, text, images. | Live UI: gauges, clocks, charts, panels — anything repainted with the frame loop. |
| **`lib::gfx` plugin** | The portable geometry/raster system library (`path_new … rasterize render_async save_png`). | Heavy offline rasterization, SVG export, async rendering off the UI loop. Requires `fs.write` for `save_png`. |

They interoperate: a plugin can rasterize an image asynchronously, and the canvas displays it via `draw_image` / `image_rgba`.

## 2. Building and attaching the VM plugin

```sh
# from the native tree
cmake -S . -B build -DCPPUX_BUILD_VM_PLUGIN=ON
cmake --build build --target cppux cppux_vm_plugin

# through gen-desktop (VM or hybrid mode required)
gen-desktop build app.yaml --script-mode vm \
    --cppux-source /path/to/cppux --build-cppux-plugin --out build/app
# or attach an existing plugin
gen-desktop build app.yaml --script-mode vm \
    --cppux-source /path/to/cppux \
    --cppux-vm-plugin /path/to/cppux_vm_plugin.so --out build/app
```

The generated `vm_boot.cpp` calls `cppux::vm_plugin::attach(vm)`; the VM host must implement `register_native`, `unregister_native`, and `publish_surface` (ABI 2 — see [cppux.md §10](cppux.md)). On attachment the plugin registers all 46 natives under module **`cppux.canvas`**; on shutdown it unregisters everything before freeing canvases. `present` publishes the RGBA frame through the host callback outside the plugin lock, so host callbacks may re-enter safely.

## 3. The 46 `cppux.canvas` operations

All calls take the canvas handle first (from `create`). Colors are float components in 0..1. Optional arguments are bracketed. Every numeric argument must be finite; handles are ownership-checked; calls serialize per plugin state.

| Group | Operation | Arguments after handle |
|---|---|---|
| Lifecycle | `create` | `width, height → handle` (integers 1..4096 per axis, ≤ 16,777,216 px) |
| | `destroy` | — |
| | `begin` | — (start a frame) |
| | `present` | — (publish RGBA surface to host) |
| Geometry | `rect` | `x, y, w, h, r, g, b [, a]` (filled) |
| | `circle` | `cx, cy, radius, r, g, b [, a]` (filled) |
| | `line` | `x1, y1, x2, y2, width, r, g, b [, a]` |
| | `rounded_rect` | `x, y, w, h, radius, r, g, b, a` (filled) |
| | `stroke_rect` | `x, y, w, h, strokeWidth, r, g, b, a` |
| Path | `path_begin` | — (reset current path) |
| | `move_to` / `line_to` | `x, y` |
| | `quad_to` | `cx, cy, x, y` |
| | `cubic_to` | `c1x, c1y, c2x, c2y, x, y` |
| | `arc` | `cx, cy, radius, a0, a1 [, ccw 0/1]` (radians) |
| | `path_ellipse` | `cx, cy, rx, ry, rotation` |
| | `path_rounded_rect` | `x, y, w, h, radius` |
| | `close` | — |
| Painting | `fill` | `r, g, b, a [, evenodd 0/1]` — solid fill of current path |
| | `stroke` | `r, g, b, width [, a]` — solid stroke of current path |
| | `solid_brush` | `r, g, b [, a]` — set active brush |
| | `fill_brush` | `[evenodd 0/1]` — fill current path with active brush |
| | `stroke_brush` | `[width]` — stroke current path with active brush |
| Gradients | `linear_gradient` | `x0, y0, x1, y1, r0, g0, b0, r1, g1, b1` |
| | `radial_gradient` | `c0x, c0y, r0, c1x, c1y, r1, r0c, g0c, b0c, r1c, g1c, b1c` |
| | `conic_gradient` | `cx, cy, angle, r0, g0, b0, r1, g1, b1` |
| State | `save` / `restore` | — |
| | `translate` / `scale` | `x, y` / `sx, sy` |
| | `rotate` | `radians` |
| | `reset_transform` | — |
| | `opacity` | `0..1` |
| | `blend` | `normal=0 multiply=1 screen=2 overlay=3 add=4` |
| Effects | `shadow` | `dx, dy, blur, r, g, b, a` |
| | `clear_shadow` | — |
| | `clear` | `x, y, w, h` |
| | `clip` | `[evenodd 0/1]` — clips to the current path |
| Interaction | `hit` | `id` (UTF-8 string; registers current path) |
| | `hit_test` | `x, y → string` ("" when nothing hit) |
| | `invalidate` | — or `x, y, w, h` |
| Layers | `push_layer` | `x, y, w, h [, opacity]` |
| | `pop_layer` | — |
| Text | `text` | `string, x, y, size, r, g, b` (0 < size ≤ 512) |
| Assets | `image_rgba` | `base64, srcW, srcH, dstX, dstY, dstW, dstH [, opacity]` |
| | `icon_rgba` | `base64, srcW, srcH, dstX, dstY, dstW, dstH, tintR, tintG, tintB [, tintA]` |

**Brush-then-paint model.** Gradient calls *configure the active brush*; they do not paint. Construct the path, select the brush, then `fill_brush`/`stroke_brush` — mirroring the native API. (`rect/circle/line/rounded_rect/stroke_rect/fill/stroke` are one-shot solid conveniences.)

**Asset validation** (`image_rgba`/`icon_rgba`): base64 payload decodes to at most **64 MB**; source dimensions are integers in 1..4096 per axis with at most **16,777,216 pixels**; decoded byte count must match `srcW × srcH × 4`; destination width/height must be non-negative. Malformed payloads are rejected, never partially drawn. `icon_rgba` multiplies the tint through the source alpha — ideal for monochrome/mask icons that follow the theme.

**Not bound yet** (native C++ supports them; host ABI contracts pending): callback-based `static_layer`/`drop_static`, accessibility `semantics`, and VM-managed asset lifetimes.

## 4. Worked sequences

Path + solid brush:

```python
canvas = cppux.canvas.create(640, 360)
cppux.canvas.begin(canvas)
cppux.canvas.path_begin(canvas)
cppux.canvas.move_to(canvas, 80, 80)
cppux.canvas.line_to(canvas, 560, 80)
cppux.canvas.line_to(canvas, 520, 280)
cppux.canvas.line_to(canvas, 120, 280)
cppux.canvas.close(canvas)
cppux.canvas.solid_brush(canvas, 0.05, 0.35, 0.65, 1.0)
cppux.canvas.fill_brush(canvas)
cppux.canvas.present(canvas)
```

Gradient panel:

```python
cppux.canvas.path_begin(canvas)
cppux.canvas.path_rounded_rect(canvas, 40, 40, 560, 280, 20)
cppux.canvas.linear_gradient(canvas, 40, 40, 600, 320,
                             0.05, 0.20, 0.40, 0.10, 0.55, 0.75)
cppux.canvas.fill_brush(canvas)
```

Transforms, opacity, hit testing:

```python
cppux.canvas.save(canvas)
cppux.canvas.translate(canvas, 320, 180)
cppux.canvas.rotate(canvas, 0.25)
cppux.canvas.opacity(canvas, 0.75)
cppux.canvas.rect(canvas, -50, -30, 100, 60, 0.1, 0.6, 0.9, 1.0)
cppux.canvas.restore(canvas)

cppux.canvas.path_begin(canvas)
cppux.canvas.circle(canvas, 320, 180, 50, 0, 0, 0, 0)   # geometry for the region
cppux.canvas.hit(canvas, "main-control")
id = cppux.canvas.hit_test(canvas, pointer_x, pointer_y)
```

Tinted icon:

```python
cppux.canvas.icon_rgba(canvas, icon_b64, 24, 24, 12, 12, 24, 24,
                       0.0, 0.47, 0.83, 1.0)
```

> Import/marshalling syntax must match your VM host's module-import contract; the sequences above show the registered native calls. The C ABI and adapter are validated against mock hosts; end-to-end execution requires the concrete VM runtime ([README.md](README.md) status).

## 5. Script-level patterns (runtime contract)

- **Static art vs. dynamic content**: record invariant art once (native `static_layer`; script-side cache keyed by size/theme), repaint only complications per frame.
- **Damage discipline**: `invalidate(rect)` for the smallest changed region; full invalidate only on resize/theme.
- **Resolution independence**: draw in DIPs; the context DPI scale and text `device_scale` handle HiDPI.
- **Async heavy rendering**: `await gfx.render_async(path, w, h)` off the UI loop, then display via `image_rgba`/`draw_image`; `gfx.save_png` needs `fs.write`.
- **Hit regions + semantics**: every interactive region gets an id and an accessibility label at the UI layer.

## 6. Performance & troubleshooting

| Symptom | Cause / remedy |
|---|---|
| Call returns failure (0) | Argument count/type/range violation, unknown handle, or non-finite number — check §3 limits first. |
| `create` fails | Dimensions non-integer, <1, >4096, or >16.7 MP. |
| `image_rgba` fails | Bad base64, size mismatch with `srcW×srcH×4`, or caps exceeded. |
| Nothing appears | Missing `begin`/`present`, or painting before path construction; gradients need `fill_brush`. |
| Frame stutter | Too much per-frame recording — cache static art, shrink damage, move rasterization to `gfx.render_async`. |
| Deadlock fears on present | None by design: the surface is snapshotted under the lock; the host callback runs outside it (regression-tested). |
