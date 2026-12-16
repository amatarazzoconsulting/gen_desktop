# Drawing in CPPUX 1.0 — Plugin Format & `.ps` Graphics Usage

Two complementary routes exist for graphics. This document covers both: a complete **C drawing plugin** using the CPPUX plugin ABI, and **graphics usage from `.ps` scripts** — including how the two interoperate.

---

## 1. The two routes

| Route | What it is | Use for |
|---|---|---|
| **Built-in canvas** (`ui.canvas`) | Native `cppux::canvas` surface; resolution-independent, damage-driven, GPU-accelerated | live UI: widgets, gauges, charts, anything animating |
| **Draw plugin** (`lib:cppux-draw`) | Self-contained C plugin: path construction, geometry, rasterization, export | offscreen rendering, geometry math, hit testing, SVG/PNG export, heavy tessellation |

**Interop bridges** (two, both explicit):

1. **SVG path data** — plugin `to_svg(p)` → canvas `c.path_from_svg(d)`.
2. **Bitmap handles** — plugin `rasterize(...)` returns a handle whose payload begins with the fourCC `CPXBM01`; the host adopts it, so `c.image(bmp, …)` accepts it directly.

---

## 2. The drawing plugin

### 2.1 API

| Entry | Signature | Notes |
|---|---|---|
| `path_new` | `() -> handle` | empty path |
| `move_to` / `line_to` | `(handle, number, number) -> handle` | returns same handle (chainable) |
| `cubic_to` | `(handle, n,n,n,n,n,n) -> handle` | c1x,c1y,c2x,c2y,x,y |
| `arc` | `(handle, n,n,n,n,n) -> handle` | cx,cy,r,a0,a1 (radians) |
| `close` | `(handle) -> handle` | close subpath |
| `bounds` | `(handle) -> object` | `{x,y,w,h}` |
| `to_svg` | `(handle) -> string` | path data (arcs sampled) |
| `contains` | `(handle, n, n) -> bool` | even-odd hit test |
| `area` | `(handle) -> number` | shoelace, absolute |
| `rasterize` | `(handle, size, ss, rgb) -> handle` | RGBA bitmap, supersampled |
| `save_png` | `(handle, string) -> object` | `{ok, err}` |
| `render_async` | `(handle, size, ss, rgb) -> handle cb(handle, string)` | worker thread |

### 2.2 Source — `cppux-draw.c`

```c
/* cppux-draw.c — vector drawing plugin, CPPUX ABI 1. Deps: libc, libm, pthread. */
#include "cppux_plugin_sdk.h"
#include <math.h>
#include <stdio.h>
#include <pthread.h>

#define PI 3.14159265358979323846
#define H(p) ((p).tag == CX_HANDLE ? (p).as.h->ptr : NULL)

CX_PLUGIN("cppux-draw", "1.0.0",
 "{\"path_new\":\"()->handle\",\"move_to\":\"(handle,number,number)->handle\","
 "\"line_to\":\"(handle,number,number)->handle\","
 "\"cubic_to\":\"(handle,number,number,number,number,number,number)->handle\","
 "\"arc\":\"(handle,number,number,number,number,number)->handle\","
 "\"close\":\"(handle)->handle\",\"bounds\":\"(handle)->object\","
 "\"to_svg\":\"(handle)->string\",\"contains\":\"(handle,number,number)->bool\","
 "\"area\":\"(handle)->number\",\"rasterize\":\"(handle,number,number,number)->handle\","
 "\"save_png\":\"(handle,string)->object\","
 "\"render_async\":\"(handle,number,number,number)->handle cb(handle,string)\"}")

/* ---------- data ---------- */
typedef struct { double x, y; } pt;
typedef struct { int op; double a[6]; } cmd;      /* 0=M 1=L 2=C 3=ARC 4=Z */
typedef struct { cmd *c; size_t n, cap; } dpath;
typedef struct { pt *p; size_t n, cap; } poly;
typedef struct { poly *v; size_t n, cap; } polys;
typedef struct { char magic[8]; int w, h; unsigned char *px; } cpx_bitmap;

static void path_dtor(void *p) { free(((dpath*)p)->c); free(p); }
static void bmp_dtor(void *p) { free(((cpx_bitmap*)p)->px); free(p); }

static void push_cmd(dpath *d, int op, const double *a) {
  if (d->n == d->cap) { d->cap = d->cap ? d->cap * 2 : 16; d->c = realloc(d->c, d->cap * sizeof(cmd)); }
  d->c[d->n].op = op; for (int i = 0; i < 6; i++) d->c[d->n].a[i] = a ? a[i] : 0; d->n++;
}
static void push_pt(poly *p, double x, double y) {
  if (p->n == p->cap) { p->cap = p->cap ? p->cap * 2 : 32; p->p = realloc(p->p, p->cap * sizeof(pt)); }
  p->p[p->n].x = x; p->p[p->n].y = y; p->n++;
}
static poly *new_poly(polys *ps) {
  if (ps->n == ps->cap) { ps->cap = ps->cap ? ps->cap * 2 : 8; ps->v = realloc(ps->v, ps->cap * sizeof(poly)); }
  poly *p = &ps->v[ps->n++]; p->p = NULL; p->n = p->cap = 0; return p;
}
static void free_polys(polys *ps) { for (size_t i = 0; i < ps->n; i++) free(ps->v[i].p); free(ps->v); }

/* ---------- flattening ---------- */
static polys flatten(const dpath *d) {
  polys ps = {0}; poly *cur = NULL; double x = 0, y = 0, sx = 0, sy = 0;
  for (size_t i = 0; i < d->n; i++) {
    const cmd *c = &d->c[i]; const double *a = c->a;
    switch (c->op) {
      case 0: cur = new_poly(&ps); x = sx = a[0]; y = sy = a[1]; push_pt(cur, x, y); break;
      case 1: if (!cur) cur = new_poly(&ps); x = a[0]; y = a[1]; push_pt(cur, x, y); break;
      case 2: {
        if (!cur) cur = new_poly(&ps);
        double x0 = x, y0 = y;
        for (int s = 1; s <= 24; s++) {
          double t = s / 24.0, u = 1 - t;
          push_pt(cur, u*u*u*x0 + 3*u*u*t*a[0] + 3*u*t*t*a[2] + t*t*t*a[4],
                       u*u*u*y0 + 3*u*u*t*a[1] + 3*u*t*t*a[3] + t*t*t*a[5]);
        }
        x = a[4]; y = a[5]; break; }
      case 3: {
        if (!cur) cur = new_poly(&ps);
        double cx = a[0], cy = a[1], r = a[2], a0 = a[3], a1 = a[4];
        int steps = (int)(fabs(a1 - a0) / (PI / 64)) + 8;
        for (int s = 0; s <= steps; s++) {
          double t = a0 + (a1 - a0) * s / steps;
          push_pt(cur, cx + cos(t) * r, cy + sin(t) * r);
        }
        x = cx + cos(a1) * r; y = cy + sin(a1) * r; break; }
      case 4: if (cur) push_pt(cur, sx, sy); x = sx; y = sy; break;
    }
  }
  return ps;
}

/* ---------- path entry points ---------- */
cx_pod cx_path_new(const cx_pod *a, size_t n) {
  dpath *d = cx_alloc(sizeof *d); d->c = NULL; d->n = d->cap = 0;
  return cx_handle(d, path_dtor);
}
static cx_pod add2(const cx_pod *a, int op) {
  dpath *d = H(a[0]); if (!d) return cx_null();
  double v[6] = { cx_as_num(a[1]), cx_as_num(a[2]), 0,0,0,0 };
  push_cmd(d, op, v); return a[0];
}
cx_pod cx_move_to(const cx_pod *a, size_t n) { return add2(a, 0); }
cx_pod cx_line_to(const cx_pod *a, size_t n) { return add2(a, 1); }
cx_pod cx_cubic_to(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); if (!d) return cx_null();
  double v[6]; for (int i = 0; i < 6; i++) v[i] = cx_as_num(a[i+1]);
  push_cmd(d, 2, v); return a[0];
}
cx_pod cx_arc(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); if (!d) return cx_null();
  double v[6] = { cx_as_num(a[1]), cx_as_num(a[2]), cx_as_num(a[3]),
                  cx_as_num(a[4]), cx_as_num(a[5]), 0 };
  push_cmd(d, 3, v); return a[0];
}
cx_pod cx_close(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); if (d) push_cmd(d, 4, NULL); return a[0];
}

cx_pod cx_bounds(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); polys ps = flatten(d);
  double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
  for (size_t i = 0; i < ps.n; i++) for (size_t j = 0; j < ps.v[i].n; j++) {
    pt p = ps.v[i].p[j];
    if (p.x < x0) x0 = p.x; if (p.y < y0) y0 = p.y;
    if (p.x > x1) x1 = p.x; if (p.y > y1) y1 = p.y;
  }
  free_polys(&ps);
  if (x0 > x1) { x0 = y0 = x1 = y1 = 0; }
  const char *k[] = {"x","y","w","h"};
  cx_pod v[] = { cx_num(x0), cx_num(y0), cx_num(x1-x0), cx_num(y1-y0) };
  return cx_obj(k, v, 4);
}

cx_pod cx_to_svg(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); polys ps = flatten(d);
  size_t cap = 4096; char *buf = cx_alloc(cap); size_t len = 0;
  for (size_t i = 0; i < ps.n; i++) {
    for (size_t j = 0; j < ps.v[i].n; j++) {
      if (len + 64 > cap) { cap *= 2; buf = realloc(buf, cap); }
      len += snprintf(buf + len, cap - len, "%s%.3f %.3f ",
                      j ? "L" : "M", ps.v[i].p[j].x, ps.v[i].p[j].y);
    }
    if (len + 4 > cap) { cap *= 2; buf = realloc(buf, cap); }
    len += snprintf(buf + len, cap - len, "Z ");
  }
  free_polys(&ps);
  cx_pod r = cx_str(buf); cx_free(buf); return r;
}

cx_pod cx_contains(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); double px = cx_as_num(a[1]), py = cx_as_num(a[2]);
  polys ps = flatten(d); int inside = 0;
  for (size_t i = 0; i < ps.n; i++) {
    poly *P = &ps.v[i];
    for (size_t j = 0, k = P->n ? P->n - 1 : 0; j < P->n; k = j++) {
      double x0 = P->p[k].x, y0 = P->p[k].y, x1 = P->p[j].x, y1 = P->p[j].y;
      if ((y0 > py) != (y1 > py) && px < (x1 - x0) * (py - y0) / (y1 - y0) + x0) inside = !inside;
    }
  }
  free_polys(&ps); return cx_bool(inside);
}

cx_pod cx_area(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); polys ps = flatten(d); double total = 0;
  for (size_t i = 0; i < ps.n; i++) {
    poly *P = &ps.v[i]; double s = 0;
    for (size_t j = 0, k = P->n ? P->n - 1 : 0; j < P->n; k = j++)
      s += (P->p[k].x + P->p[j].x) * (P->p[k].y - P->p[j].y);
    total += fabs(s) / 2.0;
  }
  free_polys(&ps); return cx_num(total);
}

/* ---------- rasterization ---------- */
static cpx_bitmap *raster(const dpath *d, int size, int ss, unsigned rgb) {
  if (size < 1) size = 1; if (ss < 1) ss = 1; if (ss > 8) ss = 8;
  polys ps = flatten(d);
  double minx = 1e30, miny = 1e30, maxx = -1e30, maxy = -1e30;
  for (size_t i = 0; i < ps.n; i++) for (size_t j = 0; j < ps.v[i].n; j++) {
    pt p = ps.v[i].p[j];
    if (p.x < minx) minx = p.x; if (p.y < miny) miny = p.y;
    if (p.x > maxx) maxx = p.x; if (p.y > maxy) maxy = p.y;
  }
  double span = fmax(maxx - minx, maxy - miny); if (span <= 0) span = 1;
  double sc = (size * ss) / span;
  cpx_bitmap *b = cx_alloc(sizeof *b);
  memcpy(b->magic, "CPXBM01", 8); b->w = b->h = size;
  b->px = cx_alloc((size_t)size * size * 4); memset(b->px, 0, (size_t)size * size * 4);
  unsigned char R = (rgb >> 16) & 255, G = (rgb >> 8) & 255, B = rgb & 255;
  for (int py = 0; py < size; py++) for (int px = 0; px < size; px++) {
    int hits = 0;
    for (int sy = 0; sy < ss; sy++) {
      double yy = (py * ss + sy + 0.5 - 0) / sc + miny;
      double xx = (px * ss + ss / 2.0) / sc + minx;
      int in = 0;
      for (size_t i = 0; i < ps.n; i++) {
        poly *P = &ps.v[i];
        for (size_t j = 0, k = P->n ? P->n - 1 : 0; j < P->n; k = j++) {
          double y0 = P->p[k].y, y1 = P->p[j].y, x0 = P->p[k].x, x1 = P->p[j].x;
          if ((y0 > yy) != (y1 > yy) && xx < (x1 - x0) * (yy - y0) / (y1 - y0) + x0) in = !in;
        }
      }
      hits += in;
    }
    unsigned char *o = b->px + ((size_t)py * size + px) * 4;
    o[0] = R; o[1] = G; o[2] = B; o[3] = (unsigned char)(255 * hits / ss);
  }
  free_polys(&ps); return b;
}

cx_pod cx_rasterize(const cx_pod *a, size_t n) {
  dpath *d = H(a[0]); if (!d) return cx_null();
  return cx_handle(raster(d, (int)cx_as_num(a[1]), (int)cx_as_num(a[2]),
                          (unsigned)cx_as_num(a[3])), bmp_dtor);
}

/* ---------- PNG (stored deflate) ---------- */
static unsigned crc_tab[256]; static int crc_ready = 0;
static void crc_init(void) {
  for (unsigned i = 0; i < 256; i++) { unsigned c = i;
    for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_tab[i] = c; }
  crc_ready = 1;
}
static unsigned crc32_buf(const unsigned char *p, size_t n) {
  if (!crc_ready) crc_init(); unsigned c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 255] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}
static void be32(unsigned char *p, unsigned v) { p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
static void chunk(FILE *f, const char *type, const unsigned char *data, size_t n) {
  unsigned char hdr[8]; be32(hdr, (unsigned)n); memcpy(hdr + 4, type, 4);
  fwrite(hdr, 1, 8, f); if (n) fwrite(data, 1, n, f);
  unsigned char *tmp = malloc(n + 4); memcpy(tmp, type, 4); if (n) memcpy(tmp + 4, data, n);
  unsigned char crc[4]; be32(crc, crc32_buf(tmp, n + 4)); fwrite(crc, 1, 4, f); free(tmp);
}
static int write_png(const cpx_bitmap *b, const char *path) {
  FILE *f = fopen(path, "wb"); if (!f) return 0;
  static const unsigned char sig[8] = {137,80,78,71,13,10,26,10};
  fwrite(sig, 1, 8, f);
  unsigned char ihdr[13]; be32(ihdr, b->w); be32(ihdr + 4, b->h);
  ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;
  chunk(f, "IHDR", ihdr, 13);
  size_t raw_n = (size_t)b->h * ((size_t)b->w * 4 + 1);
  unsigned char *raw = malloc(raw_n);
  for (int y = 0; y < b->h; y++) {
    raw[(size_t)y * (b->w * 4 + 1)] = 0;
    memcpy(raw + (size_t)y * (b->w * 4 + 1) + 1, b->px + (size_t)y * b->w * 4, (size_t)b->w * 4);
  }
  size_t blocks = (raw_n + 65534) / 65535;
  size_t z_n = 2 + raw_n + blocks * 5 + 4;
  unsigned char *z = malloc(z_n); size_t zp = 0;
  z[zp++] = 0x78; z[zp++] = 0x01;
  size_t off = 0;
  while (off < raw_n) {
    size_t n = raw_n - off; if (n > 65535) n = 65535;
    int last = (off + n >= raw_n);
    z[zp++] = last ? 1 : 0;
    z[zp++] = n & 255; z[zp++] = (n >> 8) & 255;
    z[zp++] = (~n) & 255; z[zp++] = ((~n) >> 8) & 255;
    memcpy(z + zp, raw + off, n); zp += n; off += n;
  }
  unsigned a = 1, bb = 0;
  for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; bb = (bb + a) % 65521; }
  be32(z + zp, (bb << 16) | a); zp += 4;
  chunk(f, "IDAT", z, zp); chunk(f, "IEND", NULL, 0);
  free(z); free(raw); fclose(f); return 1;
}

cx_pod cx_save_png(const cx_pod *a, size_t n) {
  cpx_bitmap *b = H(a[0]);
  int ok = b && write_png(b, cx_as_str(a[1]));
  const char *k[] = {"ok","err"};
  cx_pod v[] = { cx_bool(ok), cx_str(ok ? "" : "cannot write file") };
  return cx_obj(k, v, 2);
}

/* ---------- async render ---------- */
typedef struct { dpath *d; int size, ss; unsigned rgb; cx_callback done; void *ctx; } job;
static dpath *path_copy(const dpath *s) {
  dpath *d = cx_alloc(sizeof *d); d->n = d->cap = s->n;
  d->c = cx_alloc(s->n * sizeof(cmd)); memcpy(d->c, s->c, s->n * sizeof(cmd)); return d;
}
static void *work(void *arg) {
  job *j = arg;
  cpx_bitmap *b = raster(j->d, j->size, j->ss, j->rgb);
  j->done(j->ctx, cx_handle(b, bmp_dtor), NULL);
  path_dtor(j->d); free(j); return NULL;
}
void cx_render_async(const cx_pod *a, size_t n, cx_callback done, void *ctx) {
  dpath *d = H(a[0]);
  if (!d) { done(ctx, cx_null(), "invalid path handle"); return; }
  job *j = cx_alloc(sizeof *j);
  j->d = path_copy(d);                       /* args valid only during the call */
  j->size = (int)cx_as_num(a[1]); j->ss = (int)cx_as_num(a[2]);
  j->rgb = (unsigned)cx_as_num(a[3]); j->done = done; j->ctx = ctx;
  pthread_t th; pthread_create(&th, NULL, work, j); pthread_detach(th);
}
```

### 2.3 Build, scaffold, import

```bash
cppux-build imports --scaffold lib:cppux-draw     # producer header + manifest + CMake
gcc -shared -fPIC cppux-draw.c -o libcppux-draw.so -lm -lpthread
```

```python
from "lib:cppux-draw" import draw:
    def path_new() -> handle
    def move_to(p: handle, x: number, y: number) -> handle
    def line_to(p: handle, x: number, y: number) -> handle
    def cubic_to(p: handle, a: number, b: number, c: number, d: number, e: number, f: number) -> handle
    def arc(p: handle, cx: number, cy: number, r: number, a0: number, a1: number) -> handle
    def close(p: handle) -> handle
    def bounds(p: handle) -> object
    def to_svg(p: handle) -> string
    def contains(p: handle, x: number, y: number) -> bool
    def area(p: handle) -> number
    def rasterize(p: handle, size: number, ss: number, rgb: number) -> handle
    def save_png(b: handle, file: string) -> object
    def render_async(p: handle, size: number, ss: number, rgb: number) -> handle callback done(b: handle, err: string)
```

```yaml
paths: { plugins: [./vendor/plugins], runtime: { plugin_dirs: ["@exe/plugins"] } }
capabilities:
  fs.write: true          # only needed for save_png
```

---

## 3. Marshalling rules for graphics

| Concern | Rule |
|---|---|
| **Handles** | `path`/`bitmap` are `CX_HANDLE` with destructors. The bridge releases them when the script value dies — no manual `free`. |
| **Args lifetime** | Valid only for the call. `render_async` **deep-copies** the path before spawning its thread. |
| **Returned data** | `bounds`/`save_png` records and `to_svg` strings are `cx_alloc`'d; the bridge frees via `cx_free_pod` after conversion. |
| **Async result** | Delivered on the plugin thread → trampoline → UI loop → AOT coroutine resume **or** VM frame resume. Identical in both modes. |
| **Bitmap interop** | Payload starts with `CPXBM01`; `c.image()` adopts it as an image reference. |

---

## 4. Graphics in `.ps` scripts

### 4.1 Minimal: build a path, rasterize, display

```python
from "lib::ui" import ui
from "lib:cppux-draw" import draw:
    def path_new() -> handle
    def move_to(p: handle, x: number, y: number) -> handle
    def line_to(p: handle, x: number, y: number) -> handle
    def close(p: handle) -> handle
    def rasterize(p: handle, size: number, ss: number, rgb: number) -> handle

on create:
    p = draw.path_new()
    draw.move_to(p, 10, 90)
    draw.line_to(p, 50, 10)
    draw.line_to(p, 90, 90)
    draw.close(p)
    bmp = draw.rasterize(p, 128, 4, 0x4FC3F7)
    c = ui.canvas(id="tri", size=(128, 128), frame_ms=0)
    c.image(bmp, 0, 0, 128, 128)
    ui.add(c)
```

### 4.2 Built-in canvas primer (preferred for live UI)

```python
c = ui.canvas(id="dial", size=(260, 260), frame_ms=16)

p = c.path()                     # native canvas path
p.move_to(20, 130)
p.cubic_to(60, 20, 200, 20, 240, 130)
p.close()

brush = c.linear(0, 0, 0, 260, [[0.0, "#1f2b3a"], [1.0, "#0e1621"]])
c.fill(p, brush)
c.stroke(p, c.solid(token.color.accent), width=2, cap="round")

c.save()
c.translate(130, 130)
c.rotate(0.6)
c.fill(c.rounded_rect(-4, -80, 8, 80, 4), c.solid(token.color.ink))
c.restore()

c.text("12", 130, 40, size=15, align="center", color=token.color.ink)
c.icon(icons.check, 220, 12, 18, 18, token.color.dim)
```

### 4.3 Static layers and damage

```python
def draw_face():
    c.fill(c.circle(130, 130, 120), c.solid(token.color.card))

def draw():
    c.clear(0, 0, c.width, c.height)
    c.static("face", lambda: draw_face())      # recorded once
    draw_hands()
    c.invalidate(30, 30, 200, 200)             # only the moving region

on resize(w, h):
    c.drop_static("face")
    draw()

on theme.change:
    c.drop_static("face")
    draw()
```

### 4.4 Hit testing — plugin geometry + canvas regions

```python
dial = draw.path_new()
draw.arc(dial, 130, 130, 120, 0, 6.28318)
draw.close(dial)

def pointer(e):
    if e.kind == "down":
        if draw.contains(dial, e.x, e.y):
            ui.toast("dial clicked")
        elif e.hit == "export":
            export()
    c.invalidate()

on create:
    c.on_pointer = lambda e: pointer(e)
    btn = c.rounded_rect(c.width - 40, 8, 32, 24, 6)
    c.hit("export", btn)
```

### 4.5 Async rendering

```python
async def render_big():
    bmp, err = await draw.render_async(p, 1024, 4, 0xF2AA4C)
    if err == "":
        c.image(bmp, 0, 0, c.width, c.height)
        c.invalidate()
    else:
        ui.toast(f"render failed: {err}")
```

### 4.6 Export

```python
def export():
    svg = draw.to_svg(p)                 # vector path data
    bmp = draw.rasterize(p, 512, 4, 0x4FC3F7)
    r = draw.save_png(bmp, "~/picture.png")
    ui.toast("Saved" if r.ok else r.err)
```

---

## 5. Worked example A — `gauge.ps` (canvas + plugin interop)

```python
from "lib::ui" import ui
from "lib::math" import math
from "lib::time" import time
from "lib:cppux-draw" import draw:
    def path_new() -> handle
    def arc(p: handle, cx: number, cy: number, r: number, a0: number, a1: number) -> handle
    def to_svg(p: handle) -> string
    def contains(p: handle, x: number, y: number) -> bool
    def rasterize(p: handle, size: number, ss: number, rgb: number) -> handle
    def save_png(b: handle, file: string) -> object
from "material:rounded" import icons:
    names = ["refresh", "check"]

c = None
value = 0.0
target = 62.0
hit_path = None

def draw_chrome():
    w = c.width
    h = c.height
    cx = w / 2
    cy = h / 2
    r = math.min(w, h) / 2 - 10
    c.fill(c.circle(cx, cy, r), c.solid(token.color.card))
    i = 0
    while i <= 10:
        a = math.pi * 0.75 + (i / 10.0) * math.pi * 1.5
        p = c.path()
        p.move_to(cx + math.cos(a) * (r - 14), cy + math.sin(a) * (r - 14))
        p.line_to(cx + math.cos(a) * (r - 4), cy + math.sin(a) * (r - 4))
        c.stroke(p, c.solid(token.color.dim), width=2, cap="round")
        i = i + 1
    btn = c.rounded_rect(w - 40, 8, 32, 24, 6)
    c.fill(btn, c.solid("#ffffff14"))
    c.icon(icons.refresh, w - 34, 12, 20, 20, token.color.dim)
    c.hit("export", btn)

def draw_value():
    w = c.width
    h = c.height
    cx = w / 2
    cy = h / 2
    r = math.min(w, h) / 2 - 22
    a0 = math.pi * 0.75
    a1 = a0 + (value / 100.0) * math.pi * 1.5

    # plugin builds the arc geometry; canvas renders it via SVG interop
    global hit_path
    hit_path = draw.path_new()
    draw.arc(hit_path, cx, cy, r, a0, a1)
    arc = c.path_from_svg(draw.to_svg(hit_path))
    c.stroke(arc, c.solid(token.color.accent), width=8, cap="round")

    needle = c.path()
    needle.move_to(cx, cy)
    needle.line_to(cx + math.cos(a1) * (r - 16), cy + math.sin(a1) * (r - 16))
    c.shadow(0, 2, 6, "#00000066")
    c.stroke(needle, c.solid(token.color.ink), width=4, cap="round")
    c.shadow(0, 0, 0, "#00000000")
    c.fill(c.circle(cx, cy, 6), c.solid(token.color.accent))
    c.text(f"{int(value)}%", cx, cy + 46, size=22, align="center", color=token.color.ink)

def draw():
    c.clear(0, 0, c.width, c.height)
    c.static("chrome", lambda: draw_chrome())
    draw_value()
    c.semantics(label="Level gauge", role="img", value=f"{int(value)} percent",
                actions=[{"name": "Export", "on": "export"}])

def pointer(e):
    if e.kind == "down":
        if e.hit == "export":
            bmp = draw.rasterize(hit_path, 512, 4, 0x4FC3F7)
            r = draw.save_png(bmp, "~/gauge.png")
            ui.toast("Exported" if r.ok else r.err, icon=icons.check)
        elif hit_path is not None and draw.contains(hit_path, e.x, e.y):
            ui.toast("arc selected")
    c.invalidate()

on create:
    c = ui.canvas(id="gauge", size=(260, 260), frame_ms=16)
    c.on_pointer = lambda e: pointer(e)
    ui.add(c)
    draw()

on tick(16ms):
    global value
    value = value + (target - value) * 0.12
    draw()

on resize(w, h):
    c.drop_static("chrome")
    draw()

on theme.change:
    c.drop_static("chrome")
    draw()

on hide:
    c.frame_ms = 0

on show:
    c.frame_ms = 16
    draw()

on close:
    return False
```

---

## 6. Worked example B — `plot.ps` (async plugin render + canvas axes)

```python
from "lib::ui" import ui
from "lib::math" import math
from "lib::system" import system
from "lib:cppux-draw" import draw:
    def path_new() -> handle
    def move_to(p: handle, x: number, y: number) -> handle
    def line_to(p: handle, x: number, y: number) -> handle
    def bounds(p: handle) -> object
    def render_async(p: handle, size: number, ss: number, rgb: number) -> handle callback done(b: handle, err: string)

c = None
series = []
busy = False

def axes():
    w = c.width
    h = c.height
    c.fill(c.rounded_rect(0, 0, w, h, 12), c.solid(token.color.card))
    i = 0
    while i <= 4:
        y = 20 + (h - 40) * i / 4
        p = c.path()
        p.move_to(36, y)
        p.line_to(w - 12, y)
        c.stroke(p, c.solid("#ffffff14"), width=1)
        i = i + 1

async def rebuild():
    global busy
    if busy:
        return
    busy = True
    p = draw.path_new()
    n = len(series)
    i = 0
    while i < n:
        x = 36 + (c.width - 48) * i / math.max(1, n - 1)
        y = 20 + (c.height - 40) * (1 - series[i] / 100.0)
        if i == 0:
            draw.move_to(p, x, y)
        else:
            draw.line_to(p, x, y)
        i = i + 1
    bmp, err = await draw.render_async(p, 512, 4, 0x4FC3F7)
    busy = False
    if err == "":
        c.clear(0, 0, c.width, c.height)
        c.static("axes", lambda: axes())
        c.image(bmp, 0, 0, c.width, c.height)
        c.semantics(label="CPU history", role="img", value=f"{n} samples")
        c.invalidate()
    else:
        ui.toast(f"plot failed: {err}")

on create:
    c = ui.canvas(id="plot", size=(360, 200), frame_ms=0)
    ui.add(c)
    axes()

on tick(1000ms):
    series.append(system.cpu_percent())
    if len(series) > 120:
        series.pop(0)
    rebuild()

on resize(w, h):
    c.drop_static("axes")
    rebuild()

on close:
    return False
```

---

## 7. Build and run (both backends)

```bash
# AOT — drawing calls compiled into the binary
cppux-build build gauge.yaml --script-mode aot --target linux --render wayland --gpu gl --out out/gauge

# VM — same script, bytecode execution, hot-reloadable
cppux-build build gauge.yaml --script-mode vm --vm-hot-reload --vm-sandbox standard --out out/gauge-vm

# preview image
cppux-build preview gauge.yaml out/gauge/preview.png --at "2026-12-14T10:09:36"
```

**Backend note:** method calls on canvas/path handles lower to `cppux::method(obj, name, args…)` in AOT and `CALL_METHOD` in the VM. Both resolve through the same host registry, so a `.ps` drawing script behaves identically in either mode.

---

## 8. Performance and troubleshooting

| Guidance | Value |
|---|---|
| Cache invariant art | `c.static(key, fn)`; drop on resize/theme only |
| Invalidate narrowly | moving region, not the whole surface |
| Supersampling | `ss=4` is the quality/cost sweet spot; `ss=8` for export only |
| Large raster jobs | use `render_async`, never block the UI loop |
| Idle widgets | `frame_ms: 0` + event-driven redraw |

| Symptom | Cause | Fix |
|---|---|---|
| `E401` plugin not found | not in `paths.plugins` / `bin/plugins` | check search paths |
| `E404` signature mismatch | manifest ≠ import declaration | re-scaffold or align signatures |
| Blank canvas | nothing invalidated | call `c.invalidate()` after drawing |
| Blurry on HiDPI | static layer not dropped | drop statics in `on resize` |
| Export fails | `fs.write` not declared | add the capability |
| Async result never arrives | plugin didn't copy args | deep-copy before threading (as shown) |

---

**Summary:** use the **built-in canvas** for anything live and resolution-independent; use the **draw plugin** for geometry, hit testing, offscreen rasterization, and export. They meet at two well-defined bridges — SVG path data and `CPXBM01` bitmap handles — and both work unchanged whether the script is compiled to C++ or executed on the VM.
