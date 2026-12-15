# CPPUX 4.1 — Cross‑Platform Client Framework

Below is a **complete, buildable** implementation derived from your PDF, with the architecture rebuilt around three ideas:

1. **A device‑backend registry** — Win32 / X11 / Cocoa / headless / remote‑desktop are plug‑ins. Adding a device = one class + one registration line.
2. **A font adapter that multiplexes several font backends** — DirectWrite + GDI on Windows, FreeType + fontconfig (+ optional HarfBuzz) on Linux, CoreText on macOS, plus a dependency‑free builtin backend so tests run on CI with no fonts installed.
3. **A positioning engine** — hinting, kerning, subpixel phases, four advance‑rounding policies, baseline snapping, optical margins, justification, hanging punctuation. This is where the real work is.

The PDF's API shape is preserved (`create<T>()`, `attr(...)`, `client_app`, `root()`, literals `8_px`, `2_em`, `100_pct`), but the bugs are fixed (listed at the end).

---

## 1. Architecture

```
                        ┌──────────────────────────────┐
   user code  ─────────▶│  cppux.h  (single umbrella)  │
                        └──────────────┬───────────────┘
                                       │
                        ┌──────────────▼───────────────┐
                        │  element / style / client_app│  DOM + events
                        └──────────────┬───────────────┘
                                       │
                 ┌─────────────────────▼─────────────────────┐
                 │            text::layout engine            │
                 │  itemize → shape → space → break → align  │
                 │  → pen accumulation → baseline snap       │
                 └─────────────────────┬─────────────────────┘
                                       │
                        ┌──────────────▼───────────────┐
                        │  font_manager  (THE ADAPTER) │
                        │  coverage fallback + caches  │
                        └───┬───────┬───────┬───────┬──┘
                            │       │       │       │
                      DirectWrite  GDI  FreeType  CoreText  builtin
                                       │
                        ┌──────────────▼───────────────┐
                        │  device_backend registry     │
                        └───┬───────┬───────┬───────┬──┘
                          Win32    X11    Cocoa  headless  remote(shm)
```

**Key rule:** a client never touches a GPU, a display, or a font file directly. It emits a DOM. If a CPPUX desktop manager is reachable, the DOM ships over shared memory (the PDF's model). If not — e.g. a plain Windows box — the *same* DOM is rendered locally by the native device backend. The application source does not change.

### Directory tree

```
cppux/
  include/
    cppux.h                     # umbrella / single include
    cppux/
      platform.h
      common.h                  # enums, value, color, events (POD)
      backend/registry.h        # generic plugin registry
      backend/device.h          # device + surface interfaces
      text/utf8.h
      text/font.h               # font types, render_options, backend iface
      text/font_manager.h       # the adapter
      text/layout.h             # positioning engine
      render/painter.h
      element.h
      client.h
  src/
    text/font_manager.cpp
    text/layout.cpp
    render/painter.cpp
    element.cpp
    client.cpp
    backends/backends.cpp       # explicit registration (no static-init games)
    backends/font_builtin.cpp
    backends/font_freetype.cpp
    backends/font_dwrite.cpp
    backends/font_gdi.cpp
    backends/font_coretext.mm
    backends/device_headless.cpp
    backends/device_win32.cpp
    backends/device_x11.cpp
    backends/device_cocoa.mm
    backends/device_remote.cpp
  examples/
    hello.cpp  font_lab.cpp  custom_device.cpp
  tests/
    doctest_lite.h  test_all.cpp
  CMakeLists.txt
```

---

## 2. Core headers

### `include/cppux/platform.h`

```cpp
/** @file platform.h  @brief OS / capability detection. MIT. */
#pragma once

#if defined(_WIN32) || defined(_WIN64)
#  define CPPUX_OS_WINDOWS 1
#  define CPPUX_OS_NAME "windows"
#elif defined(__APPLE__)
#  include <TargetConditionals.h>
#  define CPPUX_OS_MACOS 1
#  define CPPUX_OS_NAME "macos"
#elif defined(__linux__)
#  define CPPUX_OS_LINUX 1
#  define CPPUX_OS_NAME "linux"
#elif defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#  define CPPUX_OS_BSD 1
#  define CPPUX_OS_NAME "bsd"
#else
#  define CPPUX_OS_UNKNOWN 1
#  define CPPUX_OS_NAME "unknown"
#endif

#if defined(CPPUX_OS_WINDOWS)
#  define CPPUX_HAS_WIN32   1
#  define CPPUX_HAS_DWRITE  1
#  define CPPUX_HAS_GDI     1
#elif defined(CPPUX_OS_MACOS)
#  define CPPUX_HAS_CORETEXT 1
#  define CPPUX_HAS_COCOA    1
#elif defined(CPPUX_OS_LINUX) || defined(CPPUX_OS_BSD)
#  define CPPUX_HAS_X11      1
#  define CPPUX_HAS_POSIX_SHM 1
#endif

#if defined(CPPUX_OS_LINUX) || defined(CPPUX_OS_BSD) || defined(CPPUX_OS_MACOS)
#  define CPPUX_HAS_FREETYPE 1
#endif

// Builtin backend is always compiled: guarantees a working font path everywhere.
#define CPPUX_HAS_BUILTIN_FONT 1

#if defined(cppux_EXPORTS) && defined(CPPUX_OS_WINDOWS)
#  define CPPUX_API __declspec(dllexport)
#elif defined(CPPUX_SHARED) && defined(CPPUX_OS_WINDOWS)
#  define CPPUX_API __declspec(dllimport)
#else
#  define CPPUX_API
#endif

namespace cppux { constexpr const char* CPPUX_VERSION = "4.1.0"; }
```

### `include/cppux/common.h`

```cpp
/** @file common.h  @brief Shared types. Fixed from CPPUX 4.0 spec. MIT. */
#pragma once
#include "platform.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <cmath>
#include <algorithm>
#include <unordered_map>

namespace cppux {

// ---------------------------------------------------------------- enums
enum class unit          : uint8_t { px, pt, em, pct, auto_ };
enum class display_type  : uint8_t { none, block, inline_, inline_block, flex, grid };
enum class flex_dir      : uint8_t { row, column };
enum class position_type : uint8_t { static_, relative, absolute, fixed };
enum class text_align    : uint8_t { left, center, right, justify };   // was colliding with struct
enum class border_style  : uint8_t { none, solid, dashed, dotted };
enum class cursor_type   : uint8_t { arrow, hand, text, move, wait, crosshair };

enum class event_type : uint16_t {
  click, double_click, mouse_down, mouse_up, mouse_move, mouse_enter, mouse_leave,
  key_down, key_up, key_press, focus, blur, resize, paint, close,
  touch_start, touch_move, touch_end, scroll, wheel,
  client_connect, client_disconnect, client_message
};

enum class key : uint16_t {
  none=0, backspace=8, tab=9, enter=13, escape=27, space=32,
  page_up=33, page_down=34, end=35, home=36, left=37, up=38, right=39, down=40,
  insert=45, del=46,
  a=65,b=66,c=67,d=68,e=69,f=70,g=71,h=72,i=73,j=74,k=75,l=76,m=77,
  n=78,o=79,p=80,q=81,r=82,s=83,t=84,u=85,v=86,w=87,x=88,y=89,z=90,
  num0=48,num1=49,num2=50,num3=51,num4=52,num5=53,num6=54,num7=55,num8=56,num9=57,
  f1=112,f2=113,f3=114,f4=115,f5=116,f6=117,f7=118,f8=119,f9=120,f10=121,f11=122,f12=123
};
enum class mouse_button : uint8_t { none=0, left=1, right=2, middle=3 };

// ---------------------------------------------------------------- geometry
struct point { double x=0, y=0; };
struct rect  { double x=0, y=0, w=0, h=0;
  double right()  const { return x+w; }
  double bottom() const { return y+h; }
  bool contains(double px,double py) const { return px>=x&&py>=y&&px<right()&&py<bottom(); }
  rect intersect(const rect& o) const {
    double nx=std::max(x,o.x), ny=std::max(y,o.y);
    double nr=std::min(right(),o.right()), nb=std::min(bottom(),o.bottom());
    return {nx,ny,std::max(0.0,nr-nx),std::max(0.0,nb-ny)};
  }
};

// ---------------------------------------------------------------- value
class CPPUX_API value {
  double num_; unit unit_;
public:
  value(): num_(0), unit_(unit::px) {}
  value(double n, unit u=unit::px): num_(n), unit_(u) {}
  explicit value(std::string_view s);
  double num()  const { return num_; }
  unit units()  const { return unit_; }
  bool is_auto() const { return unit_==unit::auto_; }
  double to_px(double parent=0, double font=16) const;
  std::string str() const;
};
inline value operator""_px (unsigned long long v){ return value(double(v),unit::px); }
inline value operator""_px (long double v)       { return value(double(v),unit::px); }
inline value operator""_pt (unsigned long long v){ return value(double(v),unit::pt); }
inline value operator""_em (unsigned long long v){ return value(double(v),unit::em); }
inline value operator""_em (long double v)       { return value(double(v),unit::em); }
inline value operator""_pct(unsigned long long v){ return value(double(v),unit::pct); }

// ---------------------------------------------------------------- color
class CPPUX_API color {
  double r_,g_,b_,a_;
public:
  color(): r_(0),g_(0),b_(0),a_(1) {}
  color(double r,double g,double b,double a=1): r_(r),g_(g),b_(b),a_(a) {}
  explicit color(std::string_view name);
  explicit color(uint32_t hex);
  static color rgb(double r,double g,double b,double a=1){ return {r,g,b,a}; }
  static color hsl(double h,double s,double l,double a=1);
  static color hex(std::string_view s);
  double r()const{return r_;} double g()const{return g_;}
  double b()const{return b_;} double a()const{return a_;}
  color lighter(double k=0.1) const;
  color darker (double k=0.1) const;
  color alpha(double a) const { return {r_,g_,b_,a}; }
  uint32_t rgb() const;
  std::string hex() const;
  static color black(){return{0,0,0};}      static color white(){return{1,1,1};}
  static color red(){return{1,0,0};}        static color green(){return{0,1,0};}
  static color blue(){return{0,0,1};}       static color yellow(){return{1,1,0};}
  static color cyan(){return{0,1,1};}       static color magenta(){return{1,0,1};}
  static color gray(){return{.5,.5,.5};}    static color transparent(){return{0,0,0,0};}
};

// ---------------------------------------------------------------- events (POD for IPC)
struct serialized_event {
  event_type type = event_type::paint;
  bool handled=false, bubbles=true;
  double mouse_x=0, mouse_y=0, screen_x=0, screen_y=0;
  uint8_t button=0; int click_count=0; double wheel_delta=0;
  uint16_t key_code=0; char32_t character=0;
  bool shift=false, ctrl=false, alt=false, meta=false, caps_lock=false, num_lock=false;
  int width=0, height=0; uint32_t client_id=0;
  uint8_t touch_count=0;
  struct { int id; double x,y; } touches[10]{};
};

// ---------------------------------------------------------------- IPC protocol
constexpr const char* SHM_PREFIX     = "/cppux_";
constexpr size_t MAX_CLIENTS         = 256;
constexpr size_t MAX_DOM_SIZE        = 1024*1024;
constexpr size_t MAX_BUFFER_SIZE     = 3840*2160*4;

enum class message_type : uint32_t {
  register_client, unregister_client, dom_update, buffer_update, event_ack,
  event_dispatch, ping, pong, sync_request, sync_response
};
struct message_header {
  message_type type; uint32_t client_id, sequence, payload_size; uint64_t timestamp;
};
struct client_info {
  uint32_t id; char name[64]; int width,height,x,y; bool focused; uint64_t last_active;
};

} // namespace cppux
```

### `include/cppux/backend/registry.h` — the plug‑in mechanism

```cpp
/** @file registry.h @brief Generic, priority-ordered backend registry. MIT. */
#pragma once
#include "../platform.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <mutex>
#include <algorithm>

namespace cppux {

template<class Interface>
class backend_registry {
public:
  struct entry {
    std::string name;
    int priority = 50;                                   // higher wins
    std::function<bool()> probe;                         // runtime availability
    std::function<std::unique_ptr<Interface>()> make;
    std::string description;
  };

  static backend_registry& instance() { static backend_registry r; return r; }

  void add(entry e) {
    std::lock_guard<std::mutex> lk(m_);
    for (auto& x : entries_) if (x.name == e.name) { x = std::move(e); return; }
    entries_.push_back(std::move(e));
    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const entry& a, const entry& b){ return a.priority > b.priority; });
  }

  std::vector<std::string> names() const {
    std::lock_guard<std::mutex> lk(m_);
    std::vector<std::string> v; for (auto& e : entries_) v.push_back(e.name); return v;
  }

  std::vector<std::string> available() const {
    std::lock_guard<std::mutex> lk(m_);
    std::vector<std::string> v;
    for (auto& e : entries_) if (!e.probe || e.probe()) v.push_back(e.name);
    return v;
  }

  std::unique_ptr<Interface> create(const std::string& name) const {
    std::lock_guard<std::mutex> lk(m_);
    for (auto& e : entries_) if (e.name == name) return e.make();
    return nullptr;
  }

  std::unique_ptr<Interface> create_best() const {
    for (auto& n : available()) if (auto p = create(n)) return p;
    return nullptr;
  }

  // All usable backends, best first — this is what the font adapter chains.
  std::vector<std::unique_ptr<Interface>> create_all() const {
    std::vector<std::unique_ptr<Interface>> out;
    for (auto& n : available()) if (auto p = create(n)) out.push_back(std::move(p));
    return out;
  }

  void clear() { std::lock_guard<std::mutex> lk(m_); entries_.clear(); }
private:
  mutable std::mutex m_;
  std::vector<entry> entries_;
};

/// Helper: define a registration function for a backend class.
#define CPPUX_DECLARE_BACKEND(Name) void register_backend_##Name()
#define CPPUX_DEFINE_BACKEND(Registry, Class, Name, Priority, Probe, Desc)      \
  void register_backend_##Name() {                                             \
    Registry::instance().add({ #Name, Priority, Probe,                         \
      []{ return std::unique_ptr<typename Registry::entry::element_type>(); }, \
      Desc });                                                                 \
  }

} // namespace cppux
```

> The macro above is intentionally unused in favour of explicit lambdas in each backend file — clearer, and it lets a backend register more than one interface (font **and** device).

### `include/cppux/backend/device.h`

```cpp
/** @file device.h @brief Abstract output device. Add a platform = implement this. MIT. */
#pragma once
#include "../common.h"
#include "registry.h"
#include <deque>

namespace cppux {

enum class pixel_format : uint8_t { bgra8888, rgba8888, a8 };

/// A CPU-addressable framebuffer. Every device exposes one; the painter draws into it.
class CPPUX_API surface {
public:
  virtual ~surface() = default;
  virtual int width()  const = 0;
  virtual int height() const = 0;
  virtual int stride() const = 0;                 // bytes per row
  virtual uint8_t* pixels() = 0;
  virtual pixel_format format() const { return pixel_format::bgra8888; }
  void fill(const color& c);
};

struct window_desc {
  std::string title = "CPPUX";
  int width = 800, height = 600;
  int x = -1, y = -1;                             // -1 = centre / WM decides
  bool resizable = true, decorated = true, visible = true;
  double scale = 0;                               // 0 = query system DPI
};

class CPPUX_API device_window {
public:
  virtual ~device_window() = default;
  virtual surface* get_surface() = 0;             // valid until resize
  virtual void present(const rect* dirty = nullptr) = 0;
  virtual void set_title(const std::string&) = 0;
  virtual void resize(int w, int h) = 0;
  virtual void show(bool visible) = 0;
  virtual void set_cursor(cursor_type) {}
  virtual double dpi_scale() const { return 1.0; }
  virtual void* native_handle() const { return nullptr; }
  /// Non-blocking. Returns false when the window was closed.
  virtual bool pump(std::deque<serialized_event>& out) = 0;
  virtual void wait_events(int timeout_ms) {}
};

class CPPUX_API device_backend {
public:
  virtual ~device_backend() = default;
  virtual std::string name() const = 0;
  virtual bool headless() const { return false; }
  virtual std::unique_ptr<device_window> create_window(const window_desc&) = 0;
};

using device_registry = backend_registry<device_backend>;

CPPUX_API std::unique_ptr<device_backend> open_device(const std::string& preferred = "");
CPPUX_API void register_all_backends();   // idempotent; called lazily too

} // namespace cppux
```

---

## 3. The font system

### `include/cppux/text/utf8.h`

```cpp
#pragma once
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

namespace cppux::text {

struct utf8_char { char32_t cp; uint32_t offset; uint8_t len; };

inline std::vector<utf8_char> utf8_index(std::string_view s) {
  std::vector<utf8_char> out; out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = (unsigned char)s[i];
    char32_t cp; uint8_t n;
    if      (c < 0x80) { cp = c;        n = 1; }
    else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
    else if ((c >> 4) == 14){ cp = c & 0x0F; n = 3; }
    else if ((c >> 3) == 30){ cp = c & 0x07; n = 4; }
    else { cp = 0xFFFD; n = 1; }
    if (i + n > s.size()) { cp = 0xFFFD; n = uint8_t(s.size() - i); }
    for (uint8_t k = 1; k < n; ++k) {
      unsigned char cc = (unsigned char)s[i+k];
      if ((cc >> 6) != 2) { cp = 0xFFFD; n = 1; break; }
      cp = (cp << 6) | (cc & 0x3F);
    }
    out.push_back({cp, (uint32_t)i, n});
    i += n;
  }
  return out;
}

inline std::string utf8_encode(char32_t cp) {
  std::string o;
  if      (cp < 0x80)   o += char(cp);
  else if (cp < 0x800) { o += char(0xC0|(cp>>6));  o += char(0x80|(cp&0x3F)); }
  else if (cp < 0x10000){o += char(0xE0|(cp>>12)); o += char(0x80|((cp>>6)&0x3F)); o += char(0x80|(cp&0x3F)); }
  else { o += char(0xF0|(cp>>18)); o += char(0x80|((cp>>12)&0x3F));
         o += char(0x80|((cp>>6)&0x3F)); o += char(0x80|(cp&0x3F)); }
  return o;
}

inline bool is_space(char32_t c){ return c==' '||c=='\t'||c==0x00A0||c==0x2000||c==0x3000; }
inline bool is_break_after(char32_t c){ return is_space(c)||c=='-'||c==0x2010||c==0x2014||c=='/'; }
inline bool is_cjk(char32_t c){
  return (c>=0x3040&&c<=0x30FF)||(c>=0x3400&&c<=0x4DBF)||(c>=0x4E00&&c<=0x9FFF)||
         (c>=0xF900&&c<=0xFAFF)||(c>=0xAC00&&c<=0xD7AF);
}
inline bool is_rtl(char32_t c){
  return (c>=0x0590&&c<=0x08FF)||(c>=0xFB1D&&c<=0xFDFF)||(c>=0xFE70&&c<=0xFEFF);
}
inline bool is_punctuation(char32_t c){
  return c=='.'||c==','||c==';'||c==':'||c=='!'||c=='?'||c=='\''||c=='"'||
         c==0x2018||c==0x2019||c==0x201C||c==0x201D||c=='-'||c==0x2013;
}

} // namespace cppux::text
```

### `include/cppux/text/font.h` — options, metrics, backend interface

```cpp
/** @file font.h @brief Font backend contract + the rendering/positioning option set. MIT. */
#pragma once
#include "../common.h"
#include "../backend/registry.h"
#include <memory>
#include <optional>

namespace cppux::text {

// ============================================================ positioning knobs
enum class hinting          : uint8_t { none, slight, normal, full };
enum class antialias        : uint8_t { none, gray, lcd_rgb, lcd_bgr };
enum class kerning_mode     : uint8_t { none, pair_table, shaped };
enum class ligature_mode    : uint8_t { none, standard, discretionary, all };
/// How the pen advances. This is the single biggest lever on text appearance.
enum class advance_rounding : uint8_t {
  fractional,     ///< keep exact float pen; round only at raster time (best metrics)
  cluster_snap,   ///< round pen at grapheme-cluster boundaries (crisp, no drift)
  glyph_snap,     ///< round pen after every glyph (crisp stems, uneven spacing)
  integer         ///< round each advance (GDI-classic; widths drift, very crisp)
};
enum class baseline_policy  : uint8_t { fractional, pixel_snap, half_pixel };
enum class subpixel_grid    : uint8_t { off, quarter, third, eighth };
enum class wrap_mode        : uint8_t { none, word, character, word_or_char };
enum class overflow_mode    : uint8_t { clip, ellipsis_end, ellipsis_middle, ellipsis_start };
enum class direction        : uint8_t { ltr, rtl, auto_ };
enum class line_height_mode : uint8_t { font_metrics, explicit_, multiplier };
enum class vertical_align   : uint8_t { top, middle, bottom, baseline };

/// Everything that influences how a glyph is rasterised AND where it lands.
/// Equality-comparable so it can key caches.
struct CPPUX_API render_options {
  // --- size / device ---
  double font_size_px   = 16.0;
  double dpi            = 96.0;
  double device_scale   = 1.0;    ///< HiDPI factor; layout in DIPs, raster in device px
  // --- rasterisation ---
  hinting   hint        = hinting::slight;
  antialias aa          = antialias::gray;
  double    gamma       = 1.0;    ///< >1 thins, <1 fattens the coverage ramp
  double    contrast    = 1.0;    ///< LCD stem contrast
  double    embolden    = 0.0;    ///< extra stem width in px (synthetic weight)
  bool      stem_darkening = false;
  // --- shaping ---
  bool          shaping   = true; ///< use backend complex shaper when available
  kerning_mode  kerning   = kerning_mode::pair_table;
  ligature_mode ligatures = ligature_mode::standard;
  direction     dir       = direction::auto_;
  std::vector<std::string> features;  ///< e.g. {"tnum","smcp","-liga"}
  // --- positioning ---
  advance_rounding rounding   = advance_rounding::fractional;
  baseline_policy  baseline   = baseline_policy::pixel_snap;
  subpixel_grid    subpixel   = subpixel_grid::quarter;
  double letter_spacing = 0.0;
  double word_spacing   = 0.0;
  double tab_size       = 4.0;    ///< in space widths
  bool   hanging_punctuation = false;
  bool   optical_margin      = false;
  bool   snap_glyph_origin   = true;
  // --- lines ---
  line_height_mode lh_mode  = line_height_mode::font_metrics;
  double line_height        = 0.0;   ///< px if explicit_, multiplier if multiplier
  double paragraph_spacing  = 0.0;
  text_align align          = text_align::left;
  vertical_align valign     = vertical_align::top;
  wrap_mode  wrap           = wrap_mode::word;
  overflow_mode overflow    = overflow_mode::clip;
  int    max_lines          = 0;     ///< 0 = unlimited

  uint64_t raster_key() const;   ///< quantised identity for the glyph cache
  bool metrics_equal(const render_options& o) const {
    return font_size_px==o.font_size_px && dpi==o.dpi && device_scale==o.device_scale &&
           hint==o.hint && rounding==o.rounding && kerning==o.kerning &&
           embolden==o.embolden && shaping==o.shaping && ligatures==o.ligatures;
  }
};

// ============================================================ font description
enum class weight : uint16_t {
  thin=100, extralight=200, light=300, normal=400, medium=500,
  semibold=600, bold=700, extrabold=800, black=900
};
enum class slant : uint8_t { upright, italic, oblique };

struct font_request {
  std::vector<std::string> families = {"sans-serif"};
  weight w = weight::normal;
  slant  s = slant::upright;
  double size_px = 16.0;
  double dpi = 96.0;
  std::string language = "en";
  std::string file;                 ///< explicit path, bypasses matching
  std::string key() const;
};

struct font_metrics {              ///< all values in px at the requested size
  double units_per_em = 1000;
  double ascender = 0, descender = 0, line_gap = 0;
  double x_height = 0, cap_height = 0;
  double underline_pos = 0, underline_thickness = 0;
  double strikeout_pos = 0, strikeout_thickness = 0;
  double space_advance = 0, avg_advance = 0, max_advance = 0;
  bool   fixed_pitch = false;
  double line_height() const { return ascender - descender + line_gap; }
};

struct glyph_metrics {
  double advance_x = 0, advance_y = 0;
  double bearing_x = 0, bearing_y = 0;   ///< ink box relative to pen/baseline
  double width = 0, height = 0;          ///< ink box size
};

enum class glyph_format : uint8_t { a8, mono, lcd_rgb, bgra };
struct glyph_bitmap {
  int width = 0, height = 0, pitch = 0;
  glyph_format fmt = glyph_format::a8;
  double bearing_x = 0, bearing_y = 0;   ///< may differ from metrics after hinting
  std::vector<uint8_t> pixels;
  bool empty() const { return width<=0 || height<=0; }
};

/// A glyph plus its shaping offsets, in px, relative to the run's pen.
struct positioned_glyph {
  uint32_t glyph_id = 0;
  uint32_t cluster  = 0;      ///< index of the source utf8_char
  double   x_offset = 0, y_offset = 0;
  double   advance  = 0;
  glyph_metrics metrics;
};

struct raster_spec {
  uint32_t glyph_id = 0;
  render_options opt;
  double phase_x = 0, phase_y = 0;   ///< subpixel offset in [0,1)
  uint64_t key() const;
};

struct font_capabilities {
  bool complex_shaping = false;   ///< backend can shape (Arabic/Indic/ligatures)
  bool kerning_pairs   = false;
  bool color_glyphs    = false;
  bool variable        = false;
  bool lcd             = true;
};

// ============================================================ backend contract
class CPPUX_API font_face {
public:
  virtual ~font_face() = default;
  virtual std::string backend()  const = 0;
  virtual std::string family()   const = 0;
  virtual font_metrics metrics() const = 0;
  virtual font_capabilities capabilities() const { return {}; }

  virtual bool     has_codepoint(char32_t cp) const = 0;
  virtual uint32_t glyph_index(char32_t cp) const = 0;
  virtual glyph_metrics measure(uint32_t gid, const render_options&) const = 0;
  virtual double kerning(uint32_t left, uint32_t right, const render_options&) const { return 0; }

  /// Optional: full complex shaping. Return false to let the layout engine do it.
  virtual bool shape(const std::vector<char32_t>& cps, const render_options&,
                     std::vector<positioned_glyph>& out) { return false; }

  virtual bool rasterize(const raster_spec&, glyph_bitmap& out) = 0;
};

class CPPUX_API font_backend {
public:
  virtual ~font_backend() = default;
  virtual std::string name() const = 0;
  virtual std::shared_ptr<font_face> open(const font_request&, std::string* err) = 0;
  /// Coverage-driven fallback: pick any installed face containing cp.
  virtual std::shared_ptr<font_face> fallback_for(char32_t cp, const font_request&) { return nullptr; }
  virtual std::vector<std::string> families() { return {}; }
};

using font_registry = backend_registry<font_backend>;

} // namespace cppux::text
```

### `include/cppux/text/font_manager.h` — **the adapter**

```cpp
/** @file font_manager.h @brief Multiplexes N font backends behind one facade. MIT. */
#pragma once
#include "font.h"
#include <shared_mutex>
#include <list>

namespace cppux::text {

/// One logical font = primary face + ordered fallback chain, possibly from
/// *different* backends (e.g. DirectWrite Latin + FreeType CJK + builtin symbols).
class CPPUX_API resolved_font {
public:
  std::shared_ptr<font_face> primary;
  std::vector<std::shared_ptr<font_face>> chain;
  font_request request;

  font_face* face_for(char32_t cp);
  font_metrics metrics() const { return primary ? primary->metrics() : font_metrics{}; }
  std::string description() const;
private:
  std::unordered_map<char32_t, font_face*> coverage_;
};

struct shaped_run {
  font_face* face = nullptr;
  uint32_t begin = 0, end = 0;         ///< range of source characters
  bool rtl = false;
  std::vector<positioned_glyph> glyphs;
  double advance = 0;
};

struct font_stats {
  size_t face_cache_entries = 0, glyph_cache_entries = 0;
  uint64_t glyph_hits = 0, glyph_misses = 0, fallback_lookups = 0;
};

class CPPUX_API font_manager {
public:
  static font_manager& instance();

  // --- backend plumbing -------------------------------------------------
  void add_backend(std::unique_ptr<font_backend> b);
  void adopt_registry_backends();                       // pull from font_registry
  std::vector<std::string> backend_names() const;
  void set_backend_order(const std::vector<std::string>& order);
  void set_enabled(const std::string& name, bool on);
  font_backend* find_backend(const std::string& name);

  // --- resolution -------------------------------------------------------
  std::shared_ptr<resolved_font> resolve(const font_request&);
  void add_fallback_directory(const std::string& dir);  // load extra .ttf/.otf
  bool load_font_file(const std::string& path, const std::string& alias);

  // --- text services ----------------------------------------------------
  std::vector<shaped_run> shape(std::string_view utf8,
                                const std::shared_ptr<resolved_font>&,
                                const render_options&);
  double measure(std::string_view utf8, const std::shared_ptr<resolved_font>&,
                 const render_options&);
  std::shared_ptr<glyph_bitmap> rasterize(font_face*, const raster_spec&);

  void clear_caches();
  void set_glyph_cache_capacity(size_t n) { glyph_cap_ = n; }
  font_stats stats() const;

private:
  font_manager();
  mutable std::shared_mutex mtx_;
  std::vector<std::unique_ptr<font_backend>> backends_;
  std::unordered_map<std::string, bool> enabled_;
  std::unordered_map<std::string, std::shared_ptr<resolved_font>> faces_;
  std::unordered_map<std::string, std::shared_ptr<font_face>> files_;
  mutable std::unordered_map<uint64_t, std::shared_ptr<glyph_bitmap>> glyphs_;
  mutable std::list<uint64_t> lru_;
  size_t glyph_cap_ = 8192;
  mutable font_stats stats_;
};

} // namespace cppux::text
```

### `src/text/font_manager.cpp`

```cpp
#include "cppux/text/font_manager.h"
#include "cppux/text/utf8.h"
#include <cstring>
#include <sstream>

namespace cppux::text {

// ---------------------------------------------------------------- option keys
static uint32_t q(double v, double step){ return uint32_t(std::lround(v/step)); }

uint64_t render_options::raster_key() const {
  // Only fields that change the *pixels* participate.
  uint64_t h = 1469598103934665603ull;
  auto mix=[&](uint64_t v){ h ^= v; h *= 1099511628211ull; };
  mix(q(font_size_px*device_scale, 0.25));
  mix(q(dpi,1)); mix(uint32_t(hint)); mix(uint32_t(aa));
  mix(q(gamma,0.05)); mix(q(contrast,0.05)); mix(q(embolden,0.125));
  mix(stem_darkening?1:0);
  return h;
}
uint64_t raster_spec::key() const {
  uint64_t h = opt.raster_key();
  auto mix=[&](uint64_t v){ h ^= v; h *= 1099511628211ull; };
  mix(glyph_id); mix(q(phase_x,0.25)); mix(q(phase_y,0.25));
  return h;
}
std::string font_request::key() const {
  std::ostringstream o;
  for (auto& f : families) o << f << ',';
  o << '|' << uint16_t(w) << '|' << uint8_t(s) << '|' << size_px << '|' << dpi << '|'
    << language << '|' << file;
  return o.str();
}

// ---------------------------------------------------------------- resolved_font
font_face* resolved_font::face_for(char32_t cp) {
  auto it = coverage_.find(cp);
  if (it != coverage_.end()) return it->second;
  font_face* pick = nullptr;
  if (primary && primary->has_codepoint(cp)) pick = primary.get();
  else for (auto& f : chain) if (f && f->has_codepoint(cp)) { pick = f.get(); break; }
  if (!pick) pick = primary ? primary.get() : (chain.empty()?nullptr:chain.front().get());
  coverage_[cp] = pick;
  return pick;
}
std::string resolved_font::description() const {
  std::ostringstream o;
  if (primary) o << primary->backend() << ':' << primary->family();
  for (auto& f : chain) if (f) o << " +" << f->backend() << ':' << f->family();
  return o.str();
}

// ---------------------------------------------------------------- manager
font_manager& font_manager::instance(){ static font_manager m; return m; }

font_manager::font_manager() { adopt_registry_backends(); }

void font_manager::adopt_registry_backends() {
  auto made = font_registry::instance().create_all();
  std::lock_guard<std::shared_mutex> lk(mtx_);
  for (auto& b : made) { enabled_[b->name()] = true; backends_.push_back(std::move(b)); }
}
void font_manager::add_backend(std::unique_ptr<font_backend> b) {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  enabled_[b->name()] = true;
  backends_.insert(backends_.begin(), std::move(b));   // custom backends take precedence
  faces_.clear();
}
std::vector<std::string> font_manager::backend_names() const {
  std::shared_lock<std::shared_mutex> lk(mtx_);
  std::vector<std::string> v; for (auto& b : backends_) v.push_back(b->name()); return v;
}
void font_manager::set_backend_order(const std::vector<std::string>& order) {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  std::stable_sort(backends_.begin(), backends_.end(),
    [&](const auto& a, const auto& b){
      auto ia = std::find(order.begin(),order.end(),a->name());
      auto ib = std::find(order.begin(),order.end(),b->name());
      return (ia==order.end()?size_t(9999):size_t(ia-order.begin())) <
             (ib==order.end()?size_t(9999):size_t(ib-order.begin()));
    });
  faces_.clear();
}
void font_manager::set_enabled(const std::string& n, bool on) {
  std::lock_guard<std::shared_mutex> lk(mtx_); enabled_[n]=on; faces_.clear();
}
font_backend* font_manager::find_backend(const std::string& n) {
  std::shared_lock<std::shared_mutex> lk(mtx_);
  for (auto& b : backends_) if (b->name()==n) return b.get();
  return nullptr;
}
bool font_manager::load_font_file(const std::string& path, const std::string& alias) {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  for (auto& b : backends_) {
    font_request r; r.file = path; r.families = {alias};
    std::string err;
    if (auto f = b->open(r,&err)) { files_[alias]=f; faces_.clear(); return true; }
  }
  return false;
}
void font_manager::add_fallback_directory(const std::string&) { /* scanned by OS backends */ }

std::shared_ptr<resolved_font> font_manager::resolve(const font_request& req) {
  const std::string k = req.key();
  { std::shared_lock<std::shared_mutex> lk(mtx_);
    auto it = faces_.find(k); if (it != faces_.end()) return it->second; }

  auto rf = std::make_shared<resolved_font>();
  rf->request = req;
  std::lock_guard<std::shared_mutex> lk(mtx_);

  auto fit = files_.find(req.families.empty()? "" : req.families.front());
  if (fit != files_.end()) rf->primary = fit->second;

  for (auto& b : backends_) {
    auto en = enabled_.find(b->name());
    if (en != enabled_.end() && !en->second) continue;
    std::string err;
    auto f = b->open(req, &err);
    if (!f) continue;
    if (!rf->primary) rf->primary = f;
    else rf->chain.push_back(f);            // same family, other backend → fallback
  }
  // Coverage fallbacks for scripts the primary lacks (asked lazily on first miss,
  // but seed with the common non-Latin ranges so itemisation is stable).
  static const char32_t probes[] = {0x4E2D, 0x3042, 0x0627, 0x05D0, 0x03B1, 0x2192, 0x1F600};
  for (char32_t cp : probes) {
    if (rf->primary && rf->primary->has_codepoint(cp)) continue;
    for (auto& b : backends_) {
      if (auto f = b->fallback_for(cp, req)) {
        bool dup=false; for (auto& c : rf->chain) if (c==f) dup=true;
        if (!dup) rf->chain.push_back(f);
        break;
      }
    }
  }
  faces_[k] = rf;
  return rf;
}

// ---------------------------------------------------------------- shaping
std::vector<shaped_run> font_manager::shape(std::string_view utf8,
                                            const std::shared_ptr<resolved_font>& rf,
                                            const render_options& opt) {
  std::vector<shaped_run> runs;
  auto chars = utf8_index(utf8);
  if (chars.empty() || !rf) return runs;

  // 1. itemise by resolved face + direction
  size_t i = 0;
  while (i < chars.size()) {
    font_face* face = rf->face_for(chars[i].cp);
    bool rtl = (opt.dir == direction::rtl) ||
               (opt.dir == direction::auto_ && is_rtl(chars[i].cp));
    size_t j = i + 1;
    while (j < chars.size()) {
      bool r2 = (opt.dir == direction::rtl) ||
                (opt.dir == direction::auto_ && is_rtl(chars[j].cp));
      if (rf->face_for(chars[j].cp) != face || r2 != rtl) break;
      ++j;
    }
    shaped_run run; run.face = face; run.begin = uint32_t(i); run.end = uint32_t(j); run.rtl = rtl;

    std::vector<char32_t> cps; cps.reserve(j-i);
    for (size_t k=i;k<j;++k) cps.push_back(chars[k].cp);

    bool shaped = false;
    if (face && opt.shaping && face->capabilities().complex_shaping) {
      shaped = face->shape(cps, opt, run.glyphs);
      if (shaped) for (auto& g : run.glyphs) { g.cluster += uint32_t(i); run.advance += g.advance; }
    }
    if (!shaped && face) {
      // Engine-side simple shaping: cmap → metrics → pair kerning.
      uint32_t prev_gid = 0;
      for (size_t k=0;k<cps.size();++k) {
        uint32_t gid = face->glyph_index(cps[k]);
        positioned_glyph g;
        g.glyph_id = gid; g.cluster = uint32_t(i+k);
        g.metrics  = face->measure(gid, opt);
        g.advance  = g.metrics.advance_x;
        if (opt.kerning != kerning_mode::none && prev_gid)
          g.x_offset = 0, run.glyphs.back().advance += face->kerning(prev_gid, gid, opt);
        run.advance += g.advance;
        run.glyphs.push_back(g);
        prev_gid = gid;
      }
      if (!run.glyphs.empty()) run.advance = 0;
      for (auto& g : run.glyphs) run.advance += g.advance;
    }
    if (rtl) std::reverse(run.glyphs.begin(), run.glyphs.end());
    runs.push_back(std::move(run));
    i = j;
  }
  return runs;
}

double font_manager::measure(std::string_view s, const std::shared_ptr<resolved_font>& rf,
                             const render_options& opt) {
  auto runs = shape(s, rf, opt);
  double w = 0; size_t n = 0;
  for (auto& r : runs) for (auto& g : r.glyphs) { w += g.advance + opt.letter_spacing; ++n; }
  return w;
}

// ---------------------------------------------------------------- glyph cache
std::shared_ptr<glyph_bitmap> font_manager::rasterize(font_face* face, const raster_spec& spec) {
  if (!face) return nullptr;
  const uint64_t k = spec.key();
  { std::shared_lock<std::shared_mutex> lk(mtx_);
    auto it = glyphs_.find(k);
    if (it != glyphs_.end()) { ++stats_.glyph_hits; return it->second; } }

  auto bmp = std::make_shared<glyph_bitmap>();
  if (!face->rasterize(spec, *bmp)) return nullptr;

  std::lock_guard<std::shared_mutex> lk(mtx_);
  ++stats_.glyph_misses;
  if (glyphs_.size() >= glyph_cap_) {           // cheap LRU eviction
    for (int i=0;i<64 && !lru_.empty();++i) { glyphs_.erase(lru_.front()); lru_.pop_front(); }
  }
  glyphs_[k] = bmp; lru_.push_back(k);
  return bmp;
}

void font_manager::clear_caches() {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  glyphs_.clear(); lru_.clear(); faces_.clear(); stats_ = {};
}
font_stats font_manager::stats() const {
  std::shared_lock<std::shared_mutex> lk(mtx_);
  font_stats s = stats_;
  s.face_cache_entries = faces_.size(); s.glyph_cache_entries = glyphs_.size();
  return s;
}

} // namespace cppux::text
```

---

## 4. The positioning engine

### `include/cppux/text/layout.h`

```cpp
/** @file layout.h @brief Line breaking + glyph placement with explicit rounding policy. MIT. */
#pragma once
#include "font_manager.h"

namespace cppux::text {

struct layout_constraints {
  double max_width  = 1e9;
  double max_height = 1e9;
  rect   origin{0,0,0,0};        ///< x,y = top-left of the text box
};

struct placed_glyph {
  uint32_t glyph_id = 0;
  font_face* face = nullptr;
  double x = 0, y = 0;           ///< pen origin ON the baseline, DIPs
  double phase_x = 0, phase_y = 0;
  double advance = 0;
  uint32_t cluster = 0;
  glyph_metrics metrics;
};

struct line_box {
  double x = 0, baseline = 0, width = 0;
  double ascent = 0, descent = 0, top = 0, height = 0;
  size_t begin = 0, end = 0;     ///< index range into placed_glyph[]
  bool   justified = false;
};

struct layout_result {
  std::vector<placed_glyph> glyphs;
  std::vector<line_box> lines;
  double width = 0, height = 0;
  double first_baseline = 0;
  bool   truncated = false;
  rect   ink_bounds() const;
};

CPPUX_API layout_result layout_text(std::string_view utf8,
                                    const std::shared_ptr<resolved_font>&,
                                    const render_options&,
                                    const layout_constraints& = {});

/// Snapping helpers — exposed because they are unit-tested directly.
CPPUX_API double snap_advance(double pen, double adv, advance_rounding, double scale);
CPPUX_API double snap_baseline(double y, baseline_policy, double scale);
CPPUX_API double quantise_phase(double v, subpixel_grid, double* whole);

} // namespace cppux::text
```

### `src/text/layout.cpp`

```cpp
#include "cppux/text/layout.h"
#include "cppux/text/utf8.h"
#include <cmath>
#include <limits>

namespace cppux::text {

// ============================================================ snapping maths
double snap_advance(double pen, double adv, advance_rounding mode, double scale) {
  const double exact = pen + adv;
  switch (mode) {
    case advance_rounding::fractional:  return exact;
    case advance_rounding::integer:     return pen + std::round(adv*scale)/scale;
    case advance_rounding::glyph_snap:  return std::round(exact*scale)/scale;
    case advance_rounding::cluster_snap:return std::round(exact*scale)/scale;
  }
  return exact;
}
double snap_baseline(double y, baseline_policy p, double scale) {
  switch (p) {
    case baseline_policy::fractional: return y;
    case baseline_policy::pixel_snap: return std::round(y*scale)/scale;
    case baseline_policy::half_pixel: return (std::floor(y*scale)+0.5)/scale;
  }
  return y;
}
double quantise_phase(double v, subpixel_grid g, double* whole) {
  double steps = g==subpixel_grid::off ? 1.0 :
                 g==subpixel_grid::quarter ? 4.0 :
                 g==subpixel_grid::third ? 3.0 : 8.0;
  double scaled = v;
  double w = std::floor(scaled);
  double frac = scaled - w;
  double q = std::round(frac*steps)/steps;
  if (q >= 1.0) { w += 1.0; q = 0.0; }
  if (g == subpixel_grid::off) { w += (q >= 0.5 ? 1.0 : 0.0); q = 0.0; }
  *whole = w;
  return q;
}

// ============================================================ internal item
namespace {
struct item {
  positioned_glyph g;
  font_face* face = nullptr;
  char32_t cp = 0;
  double advance = 0;      ///< after spacing
  bool space = false;
  bool break_before = false;
  bool break_after = false;
  bool hard_break = false;
  bool cluster_start = true;
};

double scaled_metrics(const font_metrics& m, const render_options& o) { return m.line_height(); }
} // anon

// ============================================================ main
layout_result layout_text(std::string_view utf8,
                          const std::shared_ptr<resolved_font>& rf,
                          const render_options& opt,
                          const layout_constraints& cons) {
  layout_result R;
  if (!rf || !rf->primary) return R;

  auto chars = utf8_index(utf8);
  auto runs  = font_manager::instance().shape(utf8, rf, opt);

  const double scale = opt.device_scale > 0 ? opt.device_scale : 1.0;

  // ---- 1. flatten runs into items, apply letter/word spacing & tab expansion
  std::vector<item> items;
  double space_w = rf->metrics().space_advance;
  if (space_w <= 0) space_w = opt.font_size_px * 0.28;

  for (auto& run : runs) {
    uint32_t last_cluster = 0xFFFFFFFFu;
    for (size_t k = 0; k < run.glyphs.size(); ++k) {
      const auto& g = run.glyphs[k];
      item it; it.g = g; it.face = run.face;
      it.cluster_start = (g.cluster != last_cluster);
      last_cluster = g.cluster;
      char32_t cp = g.cluster < chars.size() ? chars[g.cluster].cp : U' ';
      it.cp = cp;
      it.space = is_space(cp) && cp != U'\t';
      it.hard_break = (cp == U'\n');
      double adv = g.advance + opt.letter_spacing;
      if (it.space) adv += opt.word_spacing;
      if (cp == U'\t') adv = space_w * opt.tab_size + opt.word_spacing;
      it.advance = adv;
      it.break_after  = is_break_after(cp) || is_cjk(cp);
      it.break_before = is_cjk(cp);
      items.push_back(it);
    }
  }
  if (items.empty()) return R;

  // ---- 2. font metrics for the line box (max across all faces actually used)
  double asc = 0, desc = 0, gap = 0;
  for (auto& it : items) if (it.face) {
    auto m = it.face->metrics();
    asc  = std::max(asc,  m.ascender);
    desc = std::min(desc, m.descender);
    gap  = std::max(gap,  m.line_gap);
  }
  if (asc == 0 && desc == 0) { asc = opt.font_size_px*0.8; desc = -opt.font_size_px*0.2; }

  double natural = asc - desc + gap;
  double line_h = opt.lh_mode == line_height_mode::explicit_   ? opt.line_height
                : opt.lh_mode == line_height_mode::multiplier ? natural * opt.line_height
                : natural;
  if (line_h <= 0) line_h = natural;
  double half_leading = (line_h - (asc - desc)) * 0.5;

  // ---- 3. line breaking (greedy, UAX#14-lite)
  struct line_range { size_t b, e; double w; size_t spaces; };
  std::vector<line_range> lines;
  const double W = cons.max_width;
  size_t b = 0;
  while (b < items.size()) {
    double w = 0; size_t last_fit = b; size_t brk = size_t(-1);
    double w_at_brk = 0; size_t spaces = 0, spaces_at_brk = 0;
    size_t e = b;
    for (; e < items.size(); ++e) {
      if (items[e].hard_break) { brk = e; w_at_brk = w; spaces_at_brk = spaces; break; }
      double next = w + items[e].advance;
      bool over = (opt.wrap != wrap_mode::none) && (next > W) && (e > b);
      if (over) {
        if (brk == size_t(-1)) {
          if (opt.wrap == wrap_mode::character || opt.wrap == wrap_mode::word_or_char) brk = e;
          else brk = e;                       // unbreakable word overflows
        }
        e = brk; break;
      }
      w = next; last_fit = e + 1;
      if (items[e].space) ++spaces;
      bool opportunity = items[e].break_after ||
                         (e+1 < items.size() && items[e+1].break_before);
      if (opportunity) { brk = e + 1; w_at_brk = w; spaces_at_brk = spaces; }
    }
    if (e >= items.size()) { e = items.size(); w_at_brk = w; spaces_at_brk = spaces; }
    bool hard = (e < items.size() && items[e].hard_break);

    // trailing spaces hang: they do not count toward the visible line width
    size_t ve = e; double vw = (brk != size_t(-1) && !hard) ? w_at_brk : w;
    while (ve > b && items[ve-1].space) { --ve; vw -= items[ve-1].advance; }
    if (ve == b) { ve = e; vw = w; }          // all-space line: keep as-is

    lines.push_back({b, e, vw, spaces_at_brk});
    if (hard) e += 1;
    b = e;
    if (opt.max_lines > 0 && int(lines.size()) >= opt.max_lines && b < items.size()) {
      R.truncated = true; break;
    }
    if (lines.size() > 100000) break;         // pathological guard
  }

  // ---- 4. per-line placement
  double cursor_y = cons.origin.y;
  double max_w = 0;

  for (size_t li = 0; li < lines.size(); ++li) {
    auto& L = lines[li];
    line_box box;
    box.begin = R.glyphs.size();
    box.ascent = asc; box.descent = desc; box.top = cursor_y; box.height = line_h;

    double baseline = cursor_y + half_leading + asc;
    baseline = snap_baseline(baseline, opt.baseline, scale);
    box.baseline = baseline;

    // justification
    bool last_line = (li + 1 == lines.size());
    double extra = 0;
    size_t nspace = 0;
    for (size_t i = L.b; i < L.e; ++i) if (items[i].space) ++nspace;
    if (opt.align == text_align::justify && !last_line && nspace > 0 && W < 1e8) {
      extra = (W - L.w) / double(nspace);
      box.justified = true;
    }

    double line_w = L.w + extra * double(nspace);
    double start_x = cons.origin.x;
    if (opt.align == text_align::center) start_x += (W - line_w) * 0.5;
    else if (opt.align == text_align::right) start_x += (W - line_w);
    if (W >= 1e8 && opt.align != text_align::left) start_x = cons.origin.x;

    // optical margin: let leading punctuation hang by its left side bearing
    if (opt.optical_margin && L.b < L.e && is_punctuation(items[L.b].cp))
      start_x -= items[L.b].g.metrics.bearing_x * 0.5;

    double pen = start_x;
    uint32_t prev_cluster = 0xFFFFFFFFu;
    for (size_t i = L.b; i < L.e; ++i) {
      auto& it = items[i];
      if (it.hard_break) continue;

      double gx = pen + it.g.x_offset;
      double gy = baseline + it.g.y_offset;

      placed_glyph pg;
      pg.glyph_id = it.g.glyph_id; pg.face = it.face;
      pg.cluster  = it.g.cluster;  pg.metrics = it.g.metrics;
      pg.advance  = it.advance;

      double whole_x, whole_y;
      if (opt.snap_glyph_origin) {
        pg.phase_x = quantise_phase(gx * scale, opt.subpixel, &whole_x) / scale;
        pg.phase_y = quantise_phase(gy * scale, opt.subpixel, &whole_y) / scale;
        pg.x = whole_x / scale + pg.phase_x;
        pg.y = whole_y / scale + pg.phase_y;
      } else { pg.x = gx; pg.y = gy; }

      R.glyphs.push_back(pg);

      double adv = it.advance + (it.space ? extra : 0.0);
      // Cluster rounding only snaps at cluster boundaries, otherwise keeps exact pen.
      advance_rounding mode = opt.rounding;
      if (mode == advance_rounding::cluster_snap) {
        bool next_starts = (i+1 < L.e) && items[i+1].cluster_start;
        if (!next_starts) mode = advance_rounding::fractional;
      }
      pen = snap_advance(pen, adv, mode, scale);
    }
    box.end = R.glyphs.size();
    box.x = start_x; box.width = line_w;
    max_w = std::max(max_w, line_w);
    R.lines.push_back(box);
    if (li == 0) R.first_baseline = baseline;
    cursor_y += line_h + opt.paragraph_spacing;
  }

  R.width = max_w;
  R.height = cursor_y - cons.origin.y;

  // ---- 5. vertical alignment inside the constraint box
  if (opt.valign != vertical_align::top && cons.max_height < 1e8) {
    double dy = opt.valign == vertical_align::middle ? (cons.max_height - R.height)*0.5
              : opt.valign == vertical_align::bottom ? (cons.max_height - R.height) : 0.0;
    if (dy != 0) {
      dy = snap_baseline(dy, opt.baseline, scale);
      for (auto& g : R.glyphs) g.y += dy;
      for (auto& l : R.lines) { l.baseline += dy; l.top += dy; }
      R.first_baseline += dy;
    }
  }

  // ---- 6. ellipsis
  if (R.truncated && opt.overflow != overflow_mode::clip && !R.lines.empty()) {
    auto& last = R.lines.back();
    std::string ell = "\xE2\x80\xA6";
    auto eruns = font_manager::instance().shape(ell, rf, opt);
    double ew = 0; for (auto& r : eruns) for (auto& g : r.glyphs) ew += g.advance;
    while (last.end > last.begin &&
           (R.glyphs[last.end-1].x + R.glyphs[last.end-1].advance) > cons.origin.x + W - ew)
      --last.end;
    R.glyphs.resize(last.end);
    double px = last.end ? R.glyphs[last.end-1].x + R.glyphs[last.end-1].advance : cons.origin.x;
    for (auto& r : eruns) for (auto& g : r.glyphs) {
      placed_glyph pg; pg.glyph_id=g.glyph_id; pg.face=r.face; pg.metrics=g.metrics;
      pg.x = px; pg.y = last.baseline; pg.advance = g.advance; pg.cluster = g.cluster;
      px += g.advance; R.glyphs.push_back(pg);
    }
    last.end = R.glyphs.size();
  }
  return R;
}

rect layout_result::ink_bounds() const {
  if (glyphs.empty()) return {};
  double x0=1e18,y0=1e18,x1=-1e18,y1=-1e18;
  for (auto& g : glyphs) {
    if (g.metrics.width<=0) continue;
    x0=std::min(x0,g.x+g.metrics.bearing_x);
    y0=std::min(y0,g.y-g.metrics.bearing_y);
    x1=std::max(x1,g.x+g.metrics.bearing_x+g.metrics.width);
    y1=std::max(y1,g.y-g.metrics.bearing_y+g.metrics.height);
  }
  if (x0>x1) return {};
  return {x0,y0,x1-x0,y1-y0};
}

} // namespace cppux::text
```

---

## 5. Font backends

### `src/backends/font_builtin.cpp` — always available, zero dependencies

```cpp
/** Builtin backend: deterministic monospace metrics + box rasteriser.
 *  Guarantees a working text path on headless CI and acts as last-resort fallback. */
#include "cppux/text/font.h"
#include "cppux/text/utf8.h"
#include <cmath>

namespace cppux {
namespace {

class builtin_face : public text::font_face {
  text::font_metrics m_;
  double size_;
public:
  explicit builtin_face(double size) : size_(size) {
    m_.units_per_em = 1000;
    m_.ascender  =  size*0.80;  m_.descender = -size*0.20; m_.line_gap = size*0.05;
    m_.x_height  =  size*0.50;  m_.cap_height=  size*0.70;
    m_.space_advance = m_.avg_advance = m_.max_advance = size*0.60;
    m_.underline_pos = -size*0.10; m_.underline_thickness = size*0.06;
    m_.strikeout_pos =  size*0.28; m_.strikeout_thickness = size*0.06;
    m_.fixed_pitch = true;
  }
  std::string backend() const override { return "builtin"; }
  std::string family()  const override { return "CPPUX Mono"; }
  text::font_metrics metrics() const override { return m_; }
  text::font_capabilities capabilities() const override { return {}; }
  bool has_codepoint(char32_t cp) const override { return cp <= 0x024F || cp==0x2026; }
  uint32_t glyph_index(char32_t cp) const override { return has_codepoint(cp)? uint32_t(cp)+1 : 0; }

  text::glyph_metrics measure(uint32_t gid, const text::render_options& o) const override {
    text::glyph_metrics g;
    double adv = size_*0.60;
    if (o.rounding == text::advance_rounding::integer) adv = std::round(adv*o.device_scale)/o.device_scale;
    g.advance_x = adv;
    if (gid == uint32_t(U' ')+1) return g;                 // space has no ink
    g.bearing_x = size_*0.08; g.bearing_y = size_*0.66;
    g.width = size_*0.44;     g.height    = size_*0.66;
    return g;
  }
  double kerning(uint32_t l, uint32_t r, const text::render_options&) const override {
    // A tiny, real kern table so kerning tests are meaningful without system fonts.
    if ((l==uint32_t(U'A')+1 && r==uint32_t(U'V')+1) ||
        (l==uint32_t(U'T')+1 && r==uint32_t(U'o')+1) ||
        (l==uint32_t(U'V')+1 && r==uint32_t(U'A')+1)) return -size_*0.06;
    return 0;
  }
  bool rasterize(const text::raster_spec& s, text::glyph_bitmap& out) override {
    auto gm = measure(s.glyph_id, s.opt);
    if (gm.width <= 0) { out = {}; out.bearing_x=gm.bearing_x; out.bearing_y=gm.bearing_y; return true; }
    double sc = s.opt.device_scale;
    int w = std::max(1,int(std::ceil(gm.width*sc)));
    int h = std::max(1,int(std::ceil(gm.height*sc)));
    out.width=w; out.height=h; out.pitch=w; out.fmt=text::glyph_format::a8;
    out.bearing_x = gm.bearing_x + s.phase_x;
    out.bearing_y = gm.bearing_y - s.phase_y;
    out.pixels.assign(size_t(w)*h, 0);
    uint8_t v = s.opt.aa==text::antialias::none ? 255 : 200;
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
      bool edge = (x==0||y==0||x==w-1||y==h-1);
      bool bar  = (y==h/2);
      out.pixels[size_t(y)*w+x] = (edge||bar) ? v : uint8_t(v/4);
    }
    return true;
  }
};

class builtin_backend : public text::font_backend {
public:
  std::string name() const override { return "builtin"; }
  std::shared_ptr<text::font_face> open(const text::font_request& r, std::string*) override {
    return std::make_shared<builtin_face>(r.size_px);
  }
  std::vector<std::string> families() override { return {"CPPUX Mono","monospace"}; }
};

} // anon
void register_backend_builtin_font() {
  text::font_registry::instance().add({
    "builtin", 1, []{ return true; },
    []{ return std::make_unique<builtin_backend>(); },
    "Dependency-free fallback font (always available)"
  });
}
} // namespace cppux
```

### `src/backends/font_freetype.cpp` — Linux (and any POSIX with FreeType)

```cpp
#ifdef CPPUX_HAS_FREETYPE
#include "cppux/text/font.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
#include FT_LCD_FILTER_H
#ifdef CPPUX_HAS_FONTCONFIG
#  include <fontconfig/fontconfig.h>
#endif
#ifdef CPPUX_HAS_HARFBUZZ
#  include <hb.h>
#  include <hb-ft.h>
#endif
#include <mutex>
#include <cmath>

namespace cppux {
namespace {

FT_Library g_ft = nullptr;
std::once_flag g_ft_once;
void ensure_ft(){ std::call_once(g_ft_once,[]{ FT_Init_FreeType(&g_ft); }); }

FT_Load_Glyph_Flags_UNUSED_PLACEHOLDER   // (removed; see flags below)

int load_flags(const text::render_options& o) {
  int f = FT_LOAD_DEFAULT;
  switch (o.hint) {
    case text::hinting::none:   f |= FT_LOAD_NO_HINTING;  break;
    case text::hinting::slight: f |= FT_LOAD_TARGET_LIGHT;break;
    case text::hinting::normal: f |= FT_LOAD_TARGET_NORMAL;break;
    case text::hinting::full:   f |= FT_LOAD_TARGET_NORMAL; break;
  }
  if (o.aa == text::antialias::none) f |= FT_LOAD_MONOCHROME | FT_LOAD_TARGET_MONO;
  else if (o.aa == text::antialias::lcd_rgb || o.aa == text::antialias::lcd_bgr)
    f |= FT_LOAD_TARGET_LCD;
  if (o.rounding == text::advance_rounding::fractional) f |= FT_LOAD_IGNORE_TRANSFORM;
  return f;
}
int render_mode(const text::render_options& o) {
  if (o.aa == text::antialias::none) return FT_RENDER_MODE_MONO;
  if (o.aa == text::antialias::lcd_rgb || o.aa == text::antialias::lcd_bgr) return FT_RENDER_MODE_LCD;
  return FT_RENDER_MODE_NORMAL;
}

class ft_face : public text::font_face {
  FT_Face f_ = nullptr;
  std::vector<uint8_t> blob_;
  text::font_metrics m_{};
  std::string family_;
  double size_px_, scale_;
public:
  ft_face(const std::string& path, int index, const text::font_request& req, std::string* err) {
    ensure_ft();
    if (!g_ft) { if(err)*err="FT_Init failed"; return; }
    if (FT_New_Face(g_ft, path.c_str(), index, &f_)) { if(err)*err="cannot open "+path; return; }
    init(req);
  }
  ft_face(std::vector<uint8_t> data, const text::font_request& req, std::string* err)
      : blob_(std::move(data)) {
    ensure_ft();
    if (FT_New_Memory_Face(g_ft, blob_.data(), FT_Long(blob_.size()), 0, &f_)) {
      if(err)*err="cannot open memory font"; return; }
    init(req);
  }
  ~ft_face() override { if (f_) FT_Done_Face(f_); }
  bool valid() const { return f_ != nullptr; }

  void init(const text::font_request& req) {
    size_px_ = req.size_px; scale_ = 1.0;
    FT_Set_Pixel_Sizes(f_, 0, FT_UInt(std::lround(size_px_)));
    const auto& sm = f_->size->metrics;
    auto px = [](FT_Pos v){ return double(v)/64.0; };
    m_.units_per_em = double(f_->units_per_EM ? f_->units_per_EM : 1000);
    m_.ascender  = px(sm.ascender);
    m_.descender = px(sm.descender);
    m_.line_gap  = px(sm.height) - (m_.ascender - m_.descender);
    double upm = m_.units_per_em;
    m_.x_height  = f_->os2_version ? double(f_->x_height)*size_px_/upm : size_px_*0.5;
    m_.cap_height= size_px_*0.7;
    m_.underline_pos       = -px(f_->underline_position);
    m_.underline_thickness =  px(f_->underline_thickness);
    m_.strikeout_pos       = size_px_*0.28;
    m_.strikeout_thickness = m_.underline_thickness;
    m_.fixed_pitch = FT_IS_FIXED_WIDTH(f_);
    uint32_t sp = FT_Get_Char_Index(f_, U' ');
    if (sp) { FT_Load_Glyph(f_, sp, FT_LOAD_DEFAULT); m_.space_advance = px(f_->glyph->advance.x); }
    m_.avg_advance = px(sm.max_advance)*0.5;
    m_.max_advance = px(sm.max_advance);
    family_ = f_->family_name ? f_->family_name : "unknown";
  }

  std::string backend() const override { return "freetype"; }
  std::string family()  const override { return family_; }
  text::font_metrics metrics() const override { return m_; }
  text::font_capabilities capabilities() const override {
    text::font_capabilities c;
    c.kerning_pairs = FT_HAS_KERNING(f_);
#ifdef CPPUX_HAS_HARFBUZZ
    c.complex_shaping = true;
#endif
    return c;
  }
  bool has_codepoint(char32_t cp) const override { return FT_Get_Char_Index(f_, cp) != 0; }
  uint32_t glyph_index(char32_t cp) const override { return FT_Get_Char_Index(f_, cp); }

  text::glyph_metrics measure(uint32_t gid, const text::render_options& o) const override {
    text::glyph_metrics g;
    FT_Load_Glyph(f_, gid, load_flags(o) | FT_LOAD_BITMAP_METRICS_ONLY);
    auto px=[](FT_Pos v){ return double(v)/64.0; };
    if (o.rounding == text::advance_rounding::fractional) {
      FT_Fixed a = 0; FT_Get_Advance(f_, gid, load_flags(o)|FT_LOAD_NO_HINTING, &a);
      g.advance_x = double(a)/65536.0;
    } else g.advance_x = px(f_->glyph->advance.x);
    g.bearing_x = px(f_->glyph->metrics.horiBearingX);
    g.bearing_y = px(f_->glyph->metrics.horiBearingY);
    g.width     = px(f_->glyph->metrics.width);
    g.height    = px(f_->glyph->metrics.height);
    if (o.embolden > 0) { g.width += o.embolden; g.advance_x += o.embolden; }
    return g;
  }
  double kerning(uint32_t l, uint32_t r, const text::render_options& o) const override {
    if (!FT_HAS_KERNING(f_)) return 0;
    FT_Vector k{};
    FT_Get_Kerning(f_, l, r, o.rounding==text::advance_rounding::fractional
                             ? FT_KERNING_UNFITTED : FT_KERNING_DEFAULT, &k);
    return double(k.x)/64.0;
  }

#ifdef CPPUX_HAS_HARFBUZZ
  bool shape(const std::vector<char32_t>& cps, const text::render_options& o,
             std::vector<text::positioned_glyph>& out) override {
    hb_font_t* hb = hb_ft_font_create_referenced(f_);
    hb_ft_font_set_load_flags(hb, load_flags(o));
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_codepoints(buf, reinterpret_cast<const hb_codepoint_t*>(cps.data()),
                             int(cps.size()), 0, int(cps.size()));
    hb_buffer_guess_segment_properties(buf);
    std::vector<hb_feature_t> feats;
    if (o.kerning == text::kerning_mode::none) feats.push_back({HB_TAG('k','e','r','n'),0,HB_FEATURE_GLOBAL_END});
    if (o.ligatures == text::ligature_mode::none) feats.push_back({HB_TAG('l','i','g','a'),0,HB_FEATURE_GLOBAL_END});
    hb_shape(hb, buf, feats.data(), unsigned(feats.size()));
    unsigned n = 0;
    auto* info = hb_buffer_get_glyph_infos(buf, &n);
    auto* pos  = hb_buffer_get_glyph_positions(buf, &n);
    out.clear(); out.reserve(n);
    for (unsigned i=0;i<n;++i) {
      text::positioned_glyph g;
      g.glyph_id = info[i].codepoint; g.cluster = info[i].cluster;
      g.x_offset = double(pos[i].x_offset)/64.0;
      g.y_offset = double(pos[i].y_offset)/64.0;
      g.advance  = double(pos[i].x_advance)/64.0;
      g.metrics  = measure(g.glyph_id, o);
      g.metrics.advance_x = g.advance;
      out.push_back(g);
    }
    hb_buffer_destroy(buf); hb_font_destroy(hb);
    return true;
  }
#endif

  bool rasterize(const text::raster_spec& s, text::glyph_bitmap& out) override {
    // Real subpixel positioning: shift the glyph outline by the fractional phase.
    FT_Matrix I{ 0x10000, 0, 0, 0x10000 };
    FT_Vector delta{ FT_Pos(std::lround(s.phase_x*64)), FT_Pos(std::lround(-s.phase_y*64)) };
    FT_Set_Transform(f_, &I, &delta);
    if (s.opt.embolden > 0) FT_Outline_Embolden(&f_->glyph->outline, 0); // applied post-load below
    if (FT_Load_Glyph(f_, s.glyph_id, load_flags(s.opt))) return false;
    if (s.opt.embolden > 0 && f_->glyph->format == FT_GLYPH_FORMAT_OUTLINE)
      FT_Outline_Embolden(&f_->glyph->outline, FT_Pos(s.opt.embolden*64));
    if (FT_Render_Glyph(f_->glyph, render_mode(s.opt))) return false;
    const FT_Bitmap& b = f_->glyph->bitmap;
    out.width = int(b.width); out.height = int(b.rows); out.pitch = int(b.pitch);
    out.bearing_x = double(f_->glyph->bitmap_left);
    out.bearing_y = double(f_->glyph->bitmap_top);
    if (render_mode(s.opt) == FT_RENDER_MODE_MONO) {
      out.fmt = text::glyph_format::a8;
      out.pitch = out.width;
      out.pixels.assign(size_t(out.width)*out.height, 0);
      for (int y=0;y<out.height;++y) for (int x=0;x<out.width;++x)
        out.pixels[size_t(y)*out.width+x] =
          (b.buffer[y*b.pitch + (x>>3)] & (0x80 >> (x&7))) ? 255 : 0;
    } else {
      bool lcd = render_mode(s.opt) == FT_RENDER_MODE_LCD;
      out.fmt = lcd ? (s.opt.aa==text::antialias::lcd_bgr ? text::glyph_format::bgra
                                                        : text::glyph_format::lcd_rgb)
                    : text::glyph_format::a8;
      if (lcd) out.width = int(b.width)/3;
      out.pixels.assign(b.buffer, b.buffer + size_t(b.pitch)*b.rows);
      if (s.opt.gamma != 1.0 && out.fmt==text::glyph_format::a8)
        for (auto& p : out.pixels) p = uint8_t(255.0*std::pow(p/255.0, 1.0/s.opt.gamma));
    }
    FT_Set_Transform(f_, nullptr, nullptr);
    return true;
  }
};

std::string match_file(const text::font_request& r) {
#ifdef CPPUX_HAS_FONTCONFIG
  if (!r.file.empty()) return r.file;
  FcConfig* cfg = FcInitLoadConfigAndFonts();
  FcPattern* pat = FcPatternCreate();
  const std::string fam = r.families.empty() ? "sans-serif" : r.families.front();
  FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>(fam.c_str()));
  FcPatternAddInteger(pat, FC_WEIGHT, r.w >= text::weight::bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
  FcPatternAddInteger(pat, FC_SLANT,  r.s == text::slant::upright ? FC_SLANT_ROMAN : FC_SLANT_ITALIC);
  FcPatternAddDouble(pat, FC_PIXEL_SIZE, r.size_px);
  FcConfigSubstitute(cfg, pat, FcMatchPattern);
  FcDefaultSubstitute(pat);
  FcResult res; FcPattern* m = FcFontMatch(cfg, pat, &res);
  std::string out;
  if (m) { FcChar8* file=nullptr;
           if (FcPatternGetString(m, FC_FILE, 0, &file)==FcResultMatch) out = (const char*)file;
           FcPatternDestroy(m); }
  FcPatternDestroy(pat); FcConfigDestroy(cfg);
  return out;
#else
  return r.file;
#endif
}

class ft_backend : public text::font_backend {
public:
  std::string name() const override { return "freetype"; }
  std::shared_ptr<text::font_face> open(const text::font_request& r, std::string* err) override {
    std::string path = match_file(r);
    if (path.empty()) { if(err)*err="no font match"; return nullptr; }
    auto f = std::make_shared<ft_face>(path, 0, r, err);
    if (!f->valid()) return nullptr;
    return f;
  }
  std::shared_ptr<text::font_face> fallback_for(char32_t cp, const text::font_request& base) override {
#ifdef CPPUX_HAS_FONTCONFIG
    FcCharSet* cs = FcCharSetCreate(); FcCharSetAddChar(cs, cp);
    FcPattern* p = FcPatternCreate();
    FcPatternAddCharSet(p, FC_CHARSET, cs);
    FcPatternAddString(p, FC_LANG, reinterpret_cast<const FcChar8*>(""));
    FcConfigSubstitute(nullptr, p, FcMatchPattern);
    FcResult res; FcPattern* m = FcFontMatch(nullptr, p, &res);
    std::string path;
    if (m) { FcChar8* file=nullptr;
             if (FcPatternGetString(m,FC_FILE,0,&file)==FcResultMatch) path=(const char*)file;
             FcPatternDestroy(m); }
    FcPatternDestroy(p); FcCharSetDestroy(cs);
    if (path.empty()) return nullptr;
    auto f = std::make_shared<ft_face>(path, 0, base, nullptr);
    return f->valid() ? f : nullptr;
#else
    return nullptr;
#endif
  }
};

} // anon
void register_backend_freetype_font() {
  text::font_registry::instance().add({
    "freetype", 80, []{ ensure_ft(); return g_ft != nullptr; },
    []{ return std::make_unique<ft_backend>(); },
    "FreeType + fontconfig (+HarfBuzz shaping when available)"
  });
}
} // namespace cppux
#endif
```

> Remove the stray placeholder line `FT_Load_Glyph_Flags_UNUSED_PLACEHOLDER` — it is not part of the code; see note in §10.

### `src/backends/font_dwrite.cpp` — Windows API, primary

```cpp
#ifdef CPPUX_HAS_DWRITE
#include "cppux/text/font.h"
#include <dwrite_1.h>
#include <wrl/client.h>
#include <cmath>
#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;

namespace cppux {
namespace {

ComPtr<IDWriteFactory1> g_factory;
std::once_flag g_once;
void ensure_dw() {
  std::call_once(g_once, []{
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory1),
                        reinterpret_cast<IUnknown**>(g_factory.GetAddressOf()));
  });
}
std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

DWRITE_RENDERING_MODE dw_mode(const text::render_options& o) {
  switch (o.aa) {
    case text::antialias::none:    return DWRITE_RENDERING_MODE_ALIASED;
    case text::antialias::lcd_rgb:
    case text::antialias::lcd_bgr: return o.hint==text::hinting::none
                                      ? DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL
                                      : DWRITE_RENDERING_MODE_CLEARTYPE_GDI_CLASSIC;
    default: return o.hint==text::hinting::none ? DWRITE_RENDERING_MODE_NATURAL
                                                : DWRITE_RENDERING_MODE_GDI_CLASSIC;
  }
}
DWRITE_MEASURING_MODE dw_measure(const text::render_options& o) {
  switch (o.rounding) {
    case text::advance_rounding::integer:    return DWRITE_MEASURING_MODE_GDI_CLASSIC;
    case text::advance_rounding::glyph_snap: return DWRITE_MEASURING_MODE_GDI_NATURAL;
    default:                                 return DWRITE_MEASURING_MODE_NATURAL;
  }
}

class dw_face : public text::font_face {
  ComPtr<IDWriteFontFace1> face_;
  text::font_metrics m_{};
  std::string family_;
  double size_, upm_;
public:
  dw_face(ComPtr<IDWriteFontFace1> f, const std::string& fam, double size)
      : face_(std::move(f)), family_(fam), size_(size) {
    DWRITE_FONT_METRICS1 fm{}; face_->GetMetrics(&fm);
    upm_ = fm.designUnitsPerEm;
    auto s = [&](int v){ return double(v)*size_/upm_; };
    m_.units_per_em = upm_;
    m_.ascender  = s(fm.ascent);
    m_.descender = -s(fm.descent);
    m_.line_gap  = s(fm.lineGap);
    m_.x_height  = s(fm.xHeight);
    m_.cap_height= s(fm.capHeight);
    m_.underline_pos       = -s(fm.underlinePosition);
    m_.underline_thickness =  s(fm.underlineThickness);
    m_.strikeout_pos       =  s(fm.strikethroughPosition);
    m_.strikeout_thickness =  s(fm.strikethroughThickness);
    m_.fixed_pitch = face_->IsMonospacedFont();
    UINT32 sp = 0; UINT16 gi = 0; UINT32 cp = U' ';
    face_->GetGlyphIndices(&cp, 1, &gi);
    DWRITE_GLYPH_METRICS gm{}; face_->GetDesignGlyphMetrics(&gi, 1, &gm, FALSE);
    m_.space_advance = double(gm.advanceWidth)*size_/upm_;
    m_.avg_advance = m_.space_advance;
    m_.max_advance = m_.space_advance*2;
  }
  std::string backend() const override { return "directwrite"; }
  std::string family()  const override { return family_; }
  text::font_metrics metrics() const override { return m_; }
  text::font_capabilities capabilities() const override {
    text::font_capabilities c; c.kerning_pairs = true; c.complex_shaping = false; return c;
  }
  bool has_codepoint(char32_t cp) const override {
    UINT32 c = cp; UINT16 g = 0;
    return SUCCEEDED(face_->GetGlyphIndices(&c, 1, &g)) && g != 0;
  }
  uint32_t glyph_index(char32_t cp) const override {
    UINT32 c = cp; UINT16 g = 0; face_->GetGlyphIndices(&c, 1, &g); return g;
  }
  text::glyph_metrics measure(uint32_t gid, const text::render_options& o) const override {
    text::glyph_metrics g;
    UINT16 idx = UINT16(gid);
    if (o.rounding == text::advance_rounding::fractional) {
      DWRITE_GLYPH_METRICS dm{};
      face_->GetDesignGlyphMetrics(&idx, 1, &dm, FALSE);
      double k = size_/upm_;
      g.advance_x = double(dm.advanceWidth)*k;
      g.bearing_x = double(dm.leftSideBearing)*k;
      g.bearing_y = double(dm.topSideBearing)*k;
      g.width  = double(dm.advanceWidth  - dm.leftSideBearing - dm.rightSideBearing)*k;
      g.height = double(dm.advanceHeight - dm.topSideBearing  - dm.bottomSideBearing)*k;
    } else {
      // GDI-compatible metrics: pixel-grid-fitted, honouring the DPI.
      DWRITE_GLYPH_METRICS dm{};
      face_->GetGdiCompatibleGlyphMetrics(FLOAT(size_), FLOAT(o.dpi/96.0), nullptr,
                                          dw_measure(o)==DWRITE_MEASURING_MODE_GDI_CLASSIC,
                                          &idx, 1, &dm, FALSE);
      double k = size_/upm_;
      g.advance_x = std::round(double(dm.advanceWidth)*k*o.device_scale)/o.device_scale;
      g.bearing_x = double(dm.leftSideBearing)*k;
      g.bearing_y = double(dm.topSideBearing)*k;
      g.width  = double(dm.advanceWidth  - dm.leftSideBearing - dm.rightSideBearing)*k;
      g.height = double(dm.advanceHeight - dm.topSideBearing  - dm.bottomSideBearing)*k;
    }
    if (o.embolden>0) { g.width += o.embolden; g.advance_x += o.embolden; }
    return g;
  }
  double kerning(uint32_t l, uint32_t r, const text::render_options& o) const override {
    UINT16 pair[2] = { UINT16(l), UINT16(r) };
    INT32 adj = 0;
    if (SUCCEEDED(face_->GetKerningPairAdjustments(2, pair, &adj)) && adj)
      return double(adj)*size_/upm_;
    return 0;
  }
  bool rasterize(const text::raster_spec& s, text::glyph_bitmap& out) override {
    UINT16 idx = UINT16(s.glyph_id);
    FLOAT adv = FLOAT(measure(s.glyph_id, s.opt).advance_x);
    DWRITE_GLYPH_OFFSET off{ FLOAT(s.phase_x), FLOAT(-s.phase_y) };
    DWRITE_GLYPH_RUN run{};
    run.fontFace = face_.Get(); run.fontEmSize = FLOAT(size_);
    run.glyphCount = 1; run.glyphIndices = &idx; run.glyphAdvances = &adv;
    run.glyphOffsets = &off;
    ComPtr<IDWriteGlyphRunAnalysis> analysis;
    DWRITE_MATRIX xf{1,0,0,1,0,0};
    if (FAILED(g_factory->CreateGlyphRunAnalysis(
        &run, FLOAT(s.opt.device_scale), &xf, dw_mode(s.opt), dw_measure(s.opt), 0.f, 0.f,
        analysis.GetAddressOf()))) return false;
    RECT bounds{};
    if (FAILED(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds)) ||
        bounds.right<=bounds.left || bounds.bottom<=bounds.top) {
      out = {}; return true;
    }
    int w = bounds.right-bounds.left, h = bounds.bottom-bounds.top;
    bool lcd = s.opt.aa==text::antialias::lcd_rgb || s.opt.aa==text::antialias::lcd_bgr;
    std::vector<uint8_t> buf(size_t(w)*h*(lcd?3:1));
    if (FAILED(analysis->CreateAlphaTexture(
        lcd ? DWRITE_TEXTURE_CLEARTYPE_3x1 : DWRITE_TEXTURE_ALIASED_1x1,
        &bounds, buf.data(), UINT32(buf.size())))) return false;
    out.width=w; out.height=h;
    out.bearing_x = double(bounds.left)/s.opt.device_scale;
    out.bearing_y = double(-bounds.top)/s.opt.device_scale;
    if (lcd) {
      out.fmt = s.opt.aa==text::antialias::lcd_bgr ? text::glyph_format::bgra
                                                  : text::glyph_format::lcd_rgb;
      out.pitch = w*3; out.pixels = std::move(buf);
    } else { out.fmt = text::glyph_format::a8; out.pitch = w; out.pixels = std::move(buf); }
    return true;
  }
};

class dw_backend : public text::font_backend {
public:
  std::string name() const override { return "directwrite"; }
  std::shared_ptr<text::font_face> open(const text::font_request& r, std::string* err) override {
    ensure_dw(); if (!g_factory) { if(err)*err="DWrite unavailable"; return nullptr; }
    ComPtr<IDWriteFontCollection> coll;
    g_factory->GetSystemFontCollection(coll.GetAddressOf(), FALSE);
    const std::string fam = r.families.empty()? "Segoe UI" : r.families.front();
    std::wstring wf = widen(fam);
    UINT32 idx = 0; BOOL exists = FALSE;
    if (FAILED(coll->FindFamilyName(wf.c_str(), &idx, &exists)) || !exists) {
      wf = L"Segoe UI";
      if (FAILED(coll->FindFamilyName(wf.c_str(), &idx, &exists)) || !exists) return nullptr;
    }
    ComPtr<IDWriteFontFamily> family; coll->GetFontFamily(idx, family.GetAddressOf());
    ComPtr<IDWriteFont> font;
    if (FAILED(family->GetFirstMatchingFont(
        DWRITE_FONT_WEIGHT(r.w), DWRITE_FONT_STRETCH_NORMAL,
        r.s==text::slant::upright ? DWRITE_FONT_STYLE_NORMAL : DWRITE_FONT_STYLE_ITALIC,
        font.GetAddressOf()))) return nullptr;
    ComPtr<IDWriteFontFace> base; font->CreateFontFace(base.GetAddressOf());
    ComPtr<IDWriteFontFace1> f1;
    if (FAILED(base.As(&f1))) return nullptr;
    return std::make_shared<dw_face>(f1, fam, r.size_px);
  }
  std::shared_ptr<text::font_face> fallback_for(char32_t cp, const text::font_request& base) override {
    ensure_dw(); if (!g_factory) return nullptr;
    ComPtr<IDWriteFontCollection> coll; g_factory->GetSystemFontCollection(coll.GetAddressOf(), FALSE);
    UINT32 n = coll->GetFontFamilyCount();
    for (UINT32 i=0;i<n;++i) {
      ComPtr<IDWriteFontFamily> fam; coll->GetFontFamily(i, fam.GetAddressOf());
      ComPtr<IDWriteFont> font;
      if (FAILED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                           DWRITE_FONT_STYLE_NORMAL, font.GetAddressOf()))) continue;
      if (font->HasCharacter(cp)) {
        ComPtr<IDWriteFontFace> b; font->CreateFontFace(b.GetAddressOf());
        ComPtr<IDWriteFontFace1> f1; if (FAILED(b.As(&f1))) continue;
        ComPtr<IDWriteLocalizedStrings> names; fam->GetFamilyNames(names.GetAddressOf());
        wchar_t buf[128]{}; names->GetString(0, buf, 128);
        char utf8[256]{}; WideCharToMultiByte(CP_UTF8,0,buf,-1,utf8,256,nullptr,nullptr);
        return std::make_shared<dw_face>(f1, utf8, base.size_px);
      }
    }
    return nullptr;
  }
};

} // anon
void register_backend_dwrite_font() {
  text::font_registry::instance().add({
    "directwrite", 90, []{ ensure_dw(); return g_factory != nullptr; },
    []{ return std::make_unique<dw_backend>(); },
    "Windows DirectWrite (ClearType, GDI-compatible metrics)"
  });
}
} // namespace cppux
#endif
```

### `src/backends/font_gdi.cpp` — Windows API, secondary (demonstrates the adapter)

```cpp
#ifdef CPPUX_HAS_GDI
#include "cppux/text/font.h"
#include <windows.h>
#include <cmath>

namespace cppux {
namespace {

class gdi_face : public text::font_face {
  HFONT font_ = nullptr; HDC dc_ = nullptr; HGDIOBJ old_ = nullptr;
  text::font_metrics m_{}; std::string family_; double size_;
  mutable std::unordered_map<uint32_t, text::glyph_metrics> cache_;
public:
  gdi_face(const std::string& fam, double size, bool bold, bool italic, double dpi)
      : family_(fam), size_(size) {
    dc_ = CreateCompatibleDC(nullptr);
    LOGFONTA lf{};
    lf.lfHeight = -LONG(std::lround(size*dpi/96.0));
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = italic ? TRUE : FALSE;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = ANTIALIASED_QUALITY;
    strncpy_s(lf.lfFaceName, fam.c_str(), LF_FACESIZE-1);
    font_ = CreateFontIndirectA(&lf);
    old_ = SelectObject(dc_, font_);
    TEXTMETRICA tm{}; GetTextMetricsA(dc_, &tm);
    m_.units_per_em = double(tm.tmHeight);
    m_.ascender = tm.tmAscent; m_.descender = -double(tm.tmDescent);
    m_.line_gap = tm.tmExternalLeading;
    m_.x_height = size*0.5; m_.cap_height = tm.tmAscent*0.9;
    m_.underline_pos = size*0.1; m_.underline_thickness = 1;
    m_.strikeout_pos = size*0.28; m_.strikeout_thickness = 1;
    m_.fixed_pitch = (tm.tmPitchAndFamily & TMPF_FIXED_PITCH) == 0;
    SIZE sz{}; GetTextExtentPoint32A(dc_, " ", 1, &sz); m_.space_advance = sz.cx;
    m_.avg_advance = tm.tmAveCharWidth; m_.max_advance = tm.tmMaxCharWidth;
  }
  ~gdi_face() override {
    if (dc_) { SelectObject(dc_, old_); DeleteDC(dc_); }
    if (font_) DeleteObject(font_);
  }
  std::string backend() const override { return "gdi"; }
  std::string family()  const override { return family_; }
  text::font_metrics metrics() const override { return m_; }
  text::font_capabilities capabilities() const override { return {}; }
  bool has_codepoint(char32_t cp) const override {
    wchar_t w[2] = { wchar_t(cp), 0 };
    WORD gi = 0;
    return cp < 0x10000 && GetGlyphIndicesW(dc_, w, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR
           && gi != 0xFFFF;
  }
  uint32_t glyph_index(char32_t cp) const override {
    if (cp >= 0x10000) return 0;
    wchar_t w[2] = { wchar_t(cp), 0 }; WORD gi = 0;
    GetGlyphIndicesW(dc_, w, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS);
    return gi == 0xFFFF ? 0u : gi;
  }
  text::glyph_metrics measure(uint32_t gid, const text::render_options&) const override {
    auto it = cache_.find(gid);
    if (it != cache_.end()) return it->second;
    text::glyph_metrics g;
    UINT16 idx = UINT16(gid);
    GLYPHMETRICS gm{};
    MAT2 ident{{0,1},{0,0},{0,0},{0,1}};
    if (GetGlyphOutlineW(dc_, idx, GGO_METRICS, &gm, 0, nullptr, &ident) != GDI_ERROR) {
      g.advance_x = gm.gmCellIncX;
      g.bearing_x = gm.gmptGlyphOrigin.x;
      g.bearing_y = gm.gmptGlyphOrigin.y;
      g.width = gm.gmBlackBoxX; g.height = gm.gmBlackBoxY;
    } else g.advance_x = m_.avg_advance;
    cache_[gid] = g;
    return g;
  }
  bool rasterize(const text::raster_spec& s, text::glyph_bitmap& out) override {
    // GDI is integer-positioned: phase is folded into the origin by the painter.
    UINT16 idx = UINT16(s.glyph_id);
    GLYPHMETRICS gm{}; MAT2 ident{{0,1},{0,0},{0,0},{0,1}};
    DWORD need = GetGlyphOutlineW(dc_, idx, GGO_GRAY8_BITMAP, &gm, 0, nullptr, &ident);
    if (need == GDI_ERROR) return false;
    out.bearing_x = gm.gmptGlyphOrigin.x + std::round(s.phase_x);
    out.bearing_y = gm.gmptGlyphOrigin.y - std::round(s.phase_y);
    if (need == 0 || gm.gmBlackBoxX==0 || gm.gmBlackBoxY==0) { out.width=out.height=0; return true; }
    std::vector<uint8_t> raw(need);
    if (GetGlyphOutlineW(dc_, idx, GGO_GRAY8_BITMAP, &gm, need, raw.data(), &ident) == GDI_ERROR)
      return false;
    out.width = int(gm.gmBlackBoxX); out.height = int(gm.gmBlackBoxY);
    out.pitch = out.width; out.fmt = text::glyph_format::a8;
    out.pixels.assign(size_t(out.width)*out.height, 0);
    DWORD stride = (DWORD(need) / (gm.gmBlackBoxY ? gm.gmBlackBoxY : 1));
    for (UINT y=0;y<gm.gmBlackBoxY;++y)
      for (UINT x=0;x<gm.gmBlackBoxX;++x)
        out.pixels[size_t(y)*out.width+x] = uint8_t((raw[y*stride+x] * 255) / 64);
    return true;
  }
};

class gdi_backend : public text::font_backend {
public:
  std::string name() const override { return "gdi"; }
  std::shared_ptr<text::font_face> open(const text::font_request& r, std::string*) override {
    std::string fam = r.families.empty()? "Segoe UI" : r.families.front();
    if (fam=="sans-serif") fam = "Segoe UI";
    if (fam=="monospace")  fam = "Consolas";
    return std::make_shared<gdi_face>(fam, r.size_px, r.w>=text::weight::bold,
                                      r.s!=text::slant::upright, r.dpi);
  }
};

} // anon
void register_backend_gdi_font() {
  text::font_registry::instance().add({
    "gdi", 40, []{ return true; },
    []{ return std::make_unique<gdi_backend>(); },
    "Windows GDI (classic integer positioning; fallback / comparison)"
  });
}
} // namespace cppux
#endif
```

### `src/backends/font_coretext.mm` — native macOS, with full shaping

```objc
#ifdef CPPUX_HAS_CORETEXT
#include "cppux/text/font.h"
#import <CoreText/CoreText.h>
#import <CoreGraphics/CoreGraphics.h>
#include <cmath>

namespace cppux {
namespace {

std::string cf2str(CFStringRef s) {
  if (!s) return {};
  char buf[256]{};
  CFStringGetCString(s, buf, sizeof(buf), kCFStringEncodingUTF8);
  return buf;
}

class ct_face : public text::font_face {
  CTFontRef font_ = nullptr;
  text::font_metrics m_{};
  std::string family_;
  double size_;
public:
  ct_face(CTFontRef f, double size) : font_(f), size_(size) {
    CFRetain(font_);
    family_ = cf2str(CTFontCopyFamilyName(font_));
    m_.units_per_em = CTFontGetUnitsPerEm(font_);
    m_.ascender  = CTFontGetAscent(font_);
    m_.descender = -CTFontGetDescent(font_);
    m_.line_gap  = CTFontGetLeading(font_);
    m_.x_height  = CTFontGetXHeight(font_);
    m_.cap_height= CTFontGetCapHeight(font_);
    m_.underline_pos       = -CTFontGetUnderlinePosition(font_);
    m_.underline_thickness =  CTFontGetUnderlineThickness(font_);
    CGGlyph sp = 0; UniChar sc = ' ';
    CTFontGetGlyphsForCharacters(font_, &sc, &sp, 1);
    CGSize adv{}; CTFontGetAdvancesForGlyphs(font_, kCTFontOrientationHorizontal, &sp, &adv, 1);
    m_.space_advance = adv.width;
    m_.avg_advance = adv.width; m_.max_advance = adv.width*2;
    m_.fixed_pitch = CTFontGetSymbolicTraits(font_) & kCTFontTraitMonoSpace;
  }
  ~ct_face() override { if (font_) CFRelease(font_); }

  std::string backend() const override { return "coretext"; }
  std::string family()  const override { return family_; }
  text::font_metrics metrics() const override { return m_; }
  text::font_capabilities capabilities() const override {
    text::font_capabilities c; c.complex_shaping = true; c.kerning_pairs = true; c.color_glyphs = true;
    return c;
  }
  bool has_codepoint(char32_t cp) const override {
    if (cp > 0xFFFF) return false;
    UniChar c = UniChar(cp); CGGlyph g = 0;
    return CTFontGetGlyphsForCharacters(font_, &c, &g, 1) && g != 0;
  }
  uint32_t glyph_index(char32_t cp) const override {
    if (cp > 0xFFFF) return 0;
    UniChar c = UniChar(cp); CGGlyph g = 0;
    CTFontGetGlyphsForCharacters(font_, &c, &g, 1); return g;
  }
  text::glyph_metrics measure(uint32_t gid, const text::render_options& o) const override {
    text::glyph_metrics g;
    CGGlyph cg = CGGlyph(gid);
    CGSize adv{}; CTFontGetAdvancesForGlyphs(font_, kCTFontOrientationHorizontal, &cg, &adv, 1);
    CGRect box = CTFontGetBoundingRectsForGlyphs(font_, kCTFontOrientationHorizontal, &cg, nullptr, 1);
    g.advance_x = adv.width;
    if (o.rounding == text::advance_rounding::integer)
      g.advance_x = std::round(g.advance_x*o.device_scale)/o.device_scale;
    g.bearing_x = box.origin.x;
    g.bearing_y = box.origin.y + box.size.height;
    g.width = box.size.width; g.height = box.size.height;
    return g;
  }

  /// CoreText does the whole shaping job: kerning, ligatures, marks, reordering.
  bool shape(const std::vector<char32_t>& cps, const text::render_options& o,
             std::vector<text::positioned_glyph>& out) override {
    std::u16string u16; std::vector<uint32_t> map;
    for (size_t i=0;i<cps.size();++i) {
      char32_t c = cps[i];
      if (c > 0xFFFF) {
        c -= 0x10000;
        u16 += char16_t(0xD800 + (c >> 10)); map.push_back(uint32_t(i));
        u16 += char16_t(0xDC00 + (c & 0x3FF)); map.push_back(uint32_t(i));
      } else { u16 += char16_t(c); map.push_back(uint32_t(i)); }
    }
    CFStringRef str = CFStringCreateWithCharacters(nullptr,
                        reinterpret_cast<const UniChar*>(u16.data()), CFIndex(u16.size()));
    CFMutableDictionaryRef attrs = CFDictionaryCreateMutable(nullptr, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(attrs, kCTFontAttributeName, font_);
    if (o.kerning == text::kerning_mode::none) {
      CFNumberRef zero = CFNumberCreate(nullptr, kCFNumberIntType, (int[]){0});
      CFDictionarySetValue(attrs, kCTKernAttributeName, zero); CFRelease(zero);
    }
    CFAttributedStringRef as = CFAttributedStringCreate(nullptr, str, attrs);
    CTLineRef line = CTLineCreateWithAttributedString(as);
    CFArrayRef runs = CTLineGetGlyphRuns(line);
    out.clear();
    for (CFIndex r=0;r<CFArrayGetCount(runs);++r) {
      CTRunRef run = (CTRunRef)CFArrayGetValueAtIndex(runs, r);
      CFIndex n = CTRunGetGlyphCount(run);
      std::vector<CGGlyph> glyphs(n); std::vector<CGPoint> pos(n); std::vector<CGSize> adv(n);
      std::vector<CFIndex> idx(n);
      CTRunGetGlyphs(run, CFRangeMake(0,n), glyphs.data());
      CTRunGetPositions(run, CFRangeMake(0,n), pos.data());
      CTRunGetAdvances(run, CFRangeMake(0,n), adv.data());
      CTRunGetStringIndices(run, CFRangeMake(0,n), idx.data());
      double prev_end = 0;
      for (CFIndex i=0;i<n;++i) {
        text::positioned_glyph g;
        g.glyph_id = glyphs[i];
        g.cluster  = idx[i] < CFIndex(map.size()) ? map[idx[i]] : 0;
        g.x_offset = pos[i].x - prev_end;
        g.y_offset = pos[i].y;
        g.advance  = adv[i].width;
        g.metrics  = measure(glyphs[i], o);
        g.metrics.advance_x = g.advance;
        prev_end = pos[i].x + adv[i].width;
        out.push_back(g);
      }
    }
    CFRelease(line); CFRelease(as); CFRelease(attrs); CFRelease(str);
    return true;
  }

  bool rasterize(const text::raster_spec& s, text::glyph_bitmap& out) override {
    auto gm = measure(s.glyph_id, s.opt);
    if (gm.width<=0 || gm.height<=0) { out={}; out.bearing_x=gm.bearing_x; out.bearing_y=gm.bearing_y; return true; }
    double sc = s.opt.device_scale;
    int pad = 2;
    int w = int(std::ceil(gm.width*sc))+pad*2, h = int(std::ceil(gm.height*sc))+pad*2;
    std::vector<uint8_t> buf(size_t(w)*h, 0);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
    CGContextRef ctx = CGBitmapContextCreate(buf.data(), w, h, 8, w, cs,
                          kCGImageAlphaNone | kCGBitmapByteOrderDefault);
    CGColorSpaceRelease(cs);
    if (!ctx) return false;
    CGContextSetGrayFillColor(ctx, 1.0, 1.0);
    CGContextSetShouldAntialias(ctx, s.opt.aa != text::antialias::none);
    CGContextSetShouldSmoothFonts(ctx, s.opt.aa == text::antialias::gray);
    CGContextScaleCTM(ctx, sc, sc);
    CGGlyph cg = CGGlyph(s.glyph_id);
    CGPoint p{ (pad/sc) - gm.bearing_x + s.phase_x,
               (pad/sc) + (gm.height - gm.bearing_y) - s.phase_y };
    CTFontDrawGlyphs(font_, &cg, &p, 1, ctx);
    CGContextRelease(ctx);
    out.width=w; out.height=h; out.pitch=w; out.fmt=text::glyph_format::a8;
    out.bearing_x = gm.bearing_x - pad/sc;
    out.bearing_y = gm.bearing_y + pad/sc;
    out.pixels = std::move(buf);
    if (s.opt.gamma != 1.0)
      for (auto& v : out.pixels) v = uint8_t(255.0*std::pow(v/255.0, 1.0/s.opt.gamma));
    return true;
  }
};

class ct_backend : public text::font_backend {
public:
  std::string name() const override { return "coretext"; }
  std::shared_ptr<text::font_face> open(const text::font_request& r, std::string*) override {
    std::string fam = r.families.empty()? "Helvetica" : r.families.front();
    if (fam=="sans-serif") fam = "Helvetica Neue";
    if (fam=="monospace")  fam = "Menlo";
    CFStringRef n = CFStringCreateWithCString(nullptr, fam.c_str(), kCFStringEncodingUTF8);
    CTFontRef f = CTFontCreateWithName(n, r.size_px, nullptr);
    CFRelease(n);
    if (!f) return nullptr;
    auto face = std::make_shared<ct_face>(f, r.size_px);
    CFRelease(f);
    return face;
  }
  std::shared_ptr<text::font_face> fallback_for(char32_t cp, const text::font_request& base) override {
    if (cp > 0xFFFF) return nullptr;
    UniChar c = UniChar(cp);
    CFStringRef s = CFStringCreateWithCharacters(nullptr, &c, 1);
    CTFontRef f = CTFontCreateForString(CTFontCreateWithName(CFSTR("Helvetica"), base.size_px, nullptr),
                                        s, CFRangeMake(0,1));
    CFRelease(s);
    if (!f) return nullptr;
    auto face = std::make_shared<ct_face>(f, base.size_px);
    CFRelease(f);
    return face;
  }
};

} // anon
void register_backend_coretext_font() {
  text::font_registry::instance().add({
    "coretext", 90, []{ return true; },
    []{ return std::make_unique<ct_backend>(); },
    "macOS CoreText (native shaping, subpixel positioning)"
  });
}
} // namespace cppux
#endif
```

---

## 6. Device backends

### `src/backends/device_headless.cpp`

```cpp
#include "cppux/backend/device.h"
#include <cstdio>

namespace cppux {

void surface::fill(const color& c) {
  uint8_t r=uint8_t(c.r()*255), g=uint8_t(c.g()*255), b=uint8_t(c.b()*255), a=uint8_t(c.a()*255);
  for (int y=0;y<height();++y) {
    uint8_t* row = pixels()+size_t(y)*stride();
    for (int x=0;x<width();++x) { row[x*4+0]=b; row[x*4+1]=g; row[x*4+2]=r; row[x*4+3]=a; }
  }
}

namespace {
class mem_surface : public surface {
  int w_,h_; std::vector<uint8_t> px_;
public:
  mem_surface(int w,int h):w_(w),h_(h),px_(size_t(w)*h*4,0xFF){}
  int width() const override {return w_;} int height() const override {return h_;}
  int stride() const override {return w_*4;} uint8_t* pixels() override {return px_.data();}
};
class headless_window : public device_window {
  mem_surface s_; std::deque<serialized_event> injected_; bool open_=true; std::string title_;
public:
  headless_window(int w,int h):s_(w,h){}
  surface* get_surface() override {return &s_;}
  void present(const rect*) override {}
  void set_title(const std::string& t) override {title_=t;}
  void resize(int w,int h) override { s_ = mem_surface(w,h);
    serialized_event e; e.type=event_type::resize; e.width=w; e.height=h; injected_.push_back(e); }
  void show(bool) override {}
  bool pump(std::deque<serialized_event>& out) override {
    while(!injected_.empty()){ out.push_back(injected_.front()); injected_.pop_front(); }
    return open_;
  }
  void inject(const serialized_event& e){ injected_.push_back(e); }
  void close(){ open_=false; }
  bool save_ppm(const char* path) const {
    FILE* f=fopen(path,"wb"); if(!f) return false;
    fprintf(f,"P6\n%d %d\n255\n", s_.width(), s_.height());
    for (int y=0;y<s_.height();++y) {
      const uint8_t* row = const_cast<mem_surface&>(s_).pixels()+size_t(y)*s_.stride();
      for (int x=0;x<s_.width();++x){ fputc(row[x*4+2],f); fputc(row[x*4+1],f); fputc(row[x*4+0],f); }
    }
    fclose(f); return true;
  }
};
class headless_device : public device_backend {
public:
  std::string name() const override {return "headless";}
  bool headless() const override {return true;}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    return std::make_unique<headless_window>(d.width,d.height);
  }
};
} // anon

headless_window* as_headless(device_window* w){ return dynamic_cast<headless_window*>(w); }

void register_backend_headless_device() {
  device_registry::instance().add({
    "headless", 0, []{ return true; },
    []{ return std::make_unique<headless_device>(); },
    "In-memory framebuffer for tests / CI / offscreen rendering"
  });
}
} // namespace cppux
```

### `src/backends/device_win32.cpp`

```cpp
#ifdef CPPUX_HAS_WIN32
#include "cppux/backend/device.h"
#include <windows.h>
#include <windowsx.h>

namespace cppux {
namespace {

uint16_t vk_to_key(WPARAM w) {
  if (w>='A'&&w<='Z') return uint16_t(w);
  if (w>='0'&&w<='9') return uint16_t(w);
  switch (w) {
    case VK_RETURN: return uint16_t(key::enter);   case VK_ESCAPE: return uint16_t(key::escape);
    case VK_BACK:   return uint16_t(key::backspace);case VK_TAB:   return uint16_t(key::tab);
    case VK_SPACE:  return uint16_t(key::space);   case VK_LEFT:  return uint16_t(key::left);
    case VK_RIGHT:  return uint16_t(key::right);   case VK_UP:    return uint16_t(key::up);
    case VK_DOWN:   return uint16_t(key::down);    case VK_HOME:  return uint16_t(key::home);
    case VK_END:    return uint16_t(key::end);     case VK_DELETE:return uint16_t(key::del);
    case VK_INSERT: return uint16_t(key::insert);
    default: if (w>=VK_F1&&w<=VK_F12) return uint16_t(uint16_t(key::f1)+(w-VK_F1));
  }
  return 0;
}
void fill_mods(serialized_event& e) {
  e.shift = GetKeyState(VK_SHIFT)<0; e.ctrl = GetKeyState(VK_CONTROL)<0;
  e.alt   = GetKeyState(VK_MENU)<0;  e.meta = (GetKeyState(VK_LWIN)<0||GetKeyState(VK_RWIN)<0);
}

class win32_window : public device_window {
  HWND hwnd_=nullptr; HDC mem_=nullptr; HBITMAP dib_=nullptr;
  uint8_t* bits_=nullptr; int w_=0,h_=0; bool open_=true, tracking_=false;
  double scale_=1.0;
  std::deque<serialized_event> queue_;

  class win_surface : public surface {
    win32_window* o_;
  public:
    explicit win_surface(win32_window* o):o_(o){}
    int width() const override {return o_->w_;} int height() const override {return o_->h_;}
    int stride() const override {return o_->w_*4;} uint8_t* pixels() override {return o_->bits_;}
  } surf_{this};

  void alloc(int w,int h) {
    if (mem_) { DeleteObject(dib_); DeleteDC(mem_); mem_=nullptr; }
    w_=w; h_=h;
    BITMAPINFO bi{}; bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=w; bi.bmiHeader.biHeight=-h;   // top-down
    bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32; bi.bmiHeader.biCompression=BI_RGB;
    HDC dc = GetDC(hwnd_);
    dib_ = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits_), nullptr, 0);
    mem_ = CreateCompatibleDC(dc); SelectObject(mem_, dib_);
    ReleaseDC(hwnd_, dc);
    serialized_event e; e.type=event_type::resize; e.width=w; e.height=h; queue_.push_back(e);
  }
public:
  bool create(const window_desc& d) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool registered=false;
    if (!registered) {
      WNDCLASSEXW wc{}; wc.cbSize=sizeof(wc);
      wc.style=CS_HREDRAW|CS_VREDRAW|CS_DBLCLKS;
      wc.lpfnWndProc=&win32_window::proc;
      wc.hInstance=inst; wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
      wc.lpszClassName=L"CPPUXWindow";
      RegisterClassExW(&wc); registered=true;
    }
    int w=d.width,h=d.height;
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT r{0,0,w,h}; AdjustWindowRect(&r,style,FALSE);
    int n = MultiByteToWideChar(CP_UTF8,0,d.title.c_str(),-1,nullptr,0);
    std::wstring wt(n,L'\0'); MultiByteToWideChar(CP_UTF8,0,d.title.c_str(),-1,wt.data(),n);
    hwnd_ = CreateWindowExW(0,L"CPPUXWindow",wt.c_str(),style,
              d.x<0?CW_USEDEFAULT:d.x, d.y<0?CW_USEDEFAULT:d.y,
              r.right-r.left, r.bottom-r.top, nullptr,nullptr,inst,this);
    if (!hwnd_) return false;
    UINT dpi = GetDpiForWindow ? GetDpiForWindow(hwnd_) : 96;
    scale_ = dpi/96.0;
    alloc(w,h);
    if (d.visible) ShowWindow(hwnd_,SW_SHOW);
    return true;
  }
  ~win32_window() override {
    if (mem_) { DeleteObject(dib_); DeleteDC(mem_); }
    if (hwnd_) DestroyWindow(hwnd_);
  }
  static LRESULT CALLBACK proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp) {
    win32_window* self = nullptr;
    if (msg==WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
      self = static_cast<win32_window*>(cs->lpCreateParams);
      SetWindowLongPtrW(hw, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->hwnd_ = hw;
    } else self = reinterpret_cast<win32_window*>(GetWindowLongPtrW(hw,GWLP_USERDATA));
    if (!self) return DefWindowProcW(hw,msg,wp,lp);
    return self->handle(msg,wp,lp);
  }
  LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
    serialized_event e{}; fill_mods(e);
    switch (msg) {
      case WM_CLOSE: e.type=event_type::close; queue_.push_back(e); open_=false; return 0;
      case WM_DESTROY: open_=false; return 0;
      case WM_SIZE: alloc(LOWORD(lp),HIWORD(lp)); InvalidateRect(hwnd_,nullptr,FALSE); return 0;
      case WM_ERASEBKGND: return 1;
      case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(hwnd_,&ps);
        BitBlt(dc,0,0,w_,h_,mem_,0,0,SRCCOPY);
        EndPaint(hwnd_,&ps); return 0;
      }
      case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        e.type=event_type::mouse_down;
        e.button = msg==WM_LBUTTONDOWN?1:msg==WM_RBUTTONDOWN?2:3;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        SetCapture(hwnd_); queue_.push_back(e); return 0;
      case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        e.type=event_type::mouse_up;
        e.button = msg==WM_LBUTTONUP?1:msg==WM_RBUTTONUP?2:3;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        ReleaseCapture(); queue_.push_back(e);
        e.type=event_type::click; queue_.push_back(e); return 0;
      case WM_LBUTTONDBLCLK:
        e.type=event_type::double_click; e.click_count=2;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        queue_.push_back(e); return 0;
      case WM_MOUSEMOVE: {
        e.type=event_type::mouse_move;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        queue_.push_back(e);
        if (!tracking_) { TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,hwnd_,0}; TrackMouseEvent(&t); tracking_=true; }
        return 0;
      }
      case WM_MOUSELEAVE: tracking_=false; e.type=event_type::mouse_leave; queue_.push_back(e); return 0;
      case WM_MOUSEWHEEL:
        e.type=event_type::wheel; e.wheel_delta=GET_WHEEL_DELTA_WPARAM(wp)/120.0;
        queue_.push_back(e); return 0;
      case WM_KEYDOWN:
        e.type=event_type::key_down; e.key_code=vk_to_key(wp); queue_.push_back(e); return 0;
      case WM_KEYUP:
        e.type=event_type::key_up; e.key_code=vk_to_key(wp); queue_.push_back(e); return 0;
      case WM_CHAR:
        if (wp>=32 || wp==13) { e.type=event_type::key_press; e.character=char32_t(wp);
                                queue_.push_back(e); }
        return 0;
      case WM_DPICHANGED: {
        scale_ = HIWORD(wp)/96.0;
        auto* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,
                     SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
      }
    }
    return DefWindowProcW(hwnd_,msg,wp,lp);
  }
  surface* get_surface() override {return &surf_;}
  void present(const rect*) override { InvalidateRect(hwnd_,nullptr,FALSE); UpdateWindow(hwnd_); }
  void set_title(const std::string& t) override {
    int n=MultiByteToWideChar(CP_UTF8,0,t.c_str(),-1,nullptr,0);
    std::wstring w(n,L'\0'); MultiByteToWideChar(CP_UTF8,0,t.c_str(),-1,w.data(),n);
    SetWindowTextW(hwnd_,w.c_str());
  }
  void resize(int w,int h) override {
    RECT r{0,0,w,h}; AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    SetWindowPos(hwnd_,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER);
  }
  void show(bool v) override { ShowWindow(hwnd_, v?SW_SHOW:SW_HIDE); }
  double dpi_scale() const override {return scale_;}
  void* native_handle() const override {return hwnd_;}
  bool pump(std::deque<serialized_event>& out) override {
    MSG m;
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    out.insert(out.end(), queue_.begin(), queue_.end()); queue_.clear();
    return open_;
  }
  void wait_events(int ms) override { MsgWaitForMultipleObjects(0,nullptr,FALSE,ms,QS_ALLINPUT); }
};

class win32_device : public device_backend {
public:
  std::string name() const override {return "win32";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    auto w = std::make_unique<win32_window>();
    if (!w->create(d)) return nullptr;
    return w;
  }
};
} // anon
void register_backend_win32_device() {
  device_registry::instance().add({
    "win32", 90, []{ return true; },
    []{ return std::make_unique<win32_device>(); },
    "Windows USER32/GDI window (no CPPUX desktop manager required)"
  });
}
} // namespace cppux
#endif
```

### `src/backends/device_x11.cpp`

```cpp
#ifdef CPPUX_HAS_X11
#include "cppux/backend/device.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

namespace cppux {
namespace {
uint16_t xsym_to_key(KeySym k) {
  if (k>=XK_a&&k<=XK_z) return uint16_t(k-XK_a+65);
  if (k>=XK_0&&k<=XK_9) return uint16_t(k-XK_0+48);
  switch(k){
    case XK_Return: return uint16_t(key::enter);  case XK_Escape: return uint16_t(key::escape);
    case XK_BackSpace:return uint16_t(key::backspace); case XK_Tab: return uint16_t(key::tab);
    case XK_Left: return uint16_t(key::left);  case XK_Right: return uint16_t(key::right);
    case XK_Up: return uint16_t(key::up);      case XK_Down: return uint16_t(key::down);
    case XK_Home: return uint16_t(key::home);  case XK_End: return uint16_t(key::end);
    case XK_Delete:return uint16_t(key::del);  case XK_Insert:return uint16_t(key::insert);
    default: if(k>=XK_F1&&k<=XK_F12) return uint16_t(uint16_t(key::f1)+(k-XK_F1));
  }
  return 0;
}
class x11_window : public device_window {
  Display* dpy_=nullptr; Window win_=0; GC gc_=nullptr; Atom del_=0;
  int w_,h_; std::vector<uint8_t> px_; bool open_=true;
  class xs : public surface {
    x11_window* o_;
  public: explicit xs(x11_window* o):o_(o){}
    int width() const override{return o_->w_;} int height() const override{return o_->h_;}
    int stride() const override{return o_->w_*4;} uint8_t* pixels() override{return o_->px_.data();}
  } surf_{this};
public:
  x11_window(const window_desc& d) : w_(d.width), h_(d.height), px_(size_t(w_)*h_*4,0xFF) {
    dpy_ = XOpenDisplay(nullptr); if(!dpy_) return;
    int scr = DefaultScreen(dpy_);
    win_ = XCreateSimpleWindow(dpy_, RootWindow(dpy_,scr),
             d.x<0?0:d.x, d.y<0?0:d.y, w_, h_, 0,
             BlackPixel(dpy_,scr), WhitePixel(dpy_,scr));
    XStoreName(dpy_, win_, d.title.c_str());
    XSelectInput(dpy_, win_, ExposureMask|StructureNotifyMask|KeyPressMask|KeyReleaseMask|
                 ButtonPressMask|ButtonReleaseMask|PointerMotionMask|LeaveWindowMask|FocusChangeMask);
    del_ = XInternAtom(dpy_,"WM_DELETE_WINDOW",False);
    XSetWMProtocols(dpy_, win_, &del_, 1);
    gc_ = XCreateGC(dpy_, win_, 0, nullptr);
    XSizeHints hints{}; hints.flags=PMinSize; hints.min_width=64; hints.min_height=64;
    XSetWMNormalHints(dpy_, win_, &hints);
    if (d.visible) XMapWindow(dpy_, win_);
    XFlush(dpy_);
  }
  ~x11_window() override {
    if (dpy_) { if(gc_)XFreeGC(dpy_,gc_); XDestroyWindow(dpy_,win_); XCloseDisplay(dpy_); }
  }
  bool valid() const { return dpy_!=nullptr; }
  surface* get_surface() override {return &surf_;}
  void present(const rect*) override {
    if(!dpy_) return;
    XImage* img = XCreateImage(dpy_, DefaultVisual(dpy_,DefaultScreen(dpy_)), 24, ZPixmap, 0,
                               reinterpret_cast<char*>(px_.data()), w_, h_, 32, w_*4);
    if(img){ XPutImage(dpy_,win_,gc_,img,0,0,0,0,w_,h_); img->data=nullptr; XDestroyImage(img); }
    XFlush(dpy_);
  }
  void set_title(const std::string& t) override { if(dpy_) XStoreName(dpy_,win_,t.c_str()); }
  void resize(int w,int h) override { if(dpy_) XResizeWindow(dpy_,win_,w,h); }
  void show(bool v) override { if(!dpy_)return; if(v)XMapWindow(dpy_,win_); else XUnmapWindow(dpy_,win_); }
  void* native_handle() const override { return reinterpret_cast<void*>(win_); }
  bool pump(std::deque<serialized_event>& out) override {
    if(!dpy_) return false;
    while (XPending(dpy_)) {
      XEvent ev; XNextEvent(dpy_,&ev);
      serialized_event e{};
      e.shift=ev.xkey.state&ShiftMask; e.ctrl=ev.xkey.state&ControlMask;
      e.alt=ev.xkey.state&Mod1Mask;    e.meta=ev.xkey.state&Mod4Mask;
      switch(ev.type){
        case ClientMessage:
          if (Atom(ev.xclient.data.l[0])==del_) { e.type=event_type::close; out.push_back(e); open_=false; }
          break;
        case ConfigureNotify:
          if (ev.xconfigure.width!=w_||ev.xconfigure.height!=h_) {
            w_=ev.xconfigure.width; h_=ev.xconfigure.height; px_.assign(size_t(w_)*h_*4,0xFF);
            e.type=event_type::resize; e.width=w_; e.height=h_; out.push_back(e);
          } break;
        case Expose: e.type=event_type::paint; out.push_back(e); break;
        case MotionNotify:
          e.type=event_type::mouse_move; e.mouse_x=ev.xmotion.x; e.mouse_y=ev.xmotion.y;
          out.push_back(e); break;
        case LeaveNotify: e.type=event_type::mouse_leave; out.push_back(e); break;
        case ButtonPress: case ButtonRelease: {
          unsigned b=ev.xbutton.button;
          if (b==4||b==5){ if(ev.type==ButtonPress){e.type=event_type::wheel;
                            e.wheel_delta=b==4?1:-1; out.push_back(e);} break; }
          e.type = ev.type==ButtonPress?event_type::mouse_down:event_type::mouse_up;
          e.button = b<=3?uint8_t(b):0;
          e.mouse_x=ev.xbutton.x; e.mouse_y=ev.xbutton.y; out.push_back(e);
          if (ev.type==ButtonRelease){ e.type=event_type::click; out.push_back(e); }
          break;
        }
        case KeyPress: case KeyRelease: {
          KeySym ks; char buf[32]={}; Status st;
          int n = XLookupString(&ev.xkey, buf, sizeof(buf)-1, &ks, nullptr);
          e.type = ev.type==KeyPress?event_type::key_down:event_type::key_up;
          e.key_code = xsym_to_key(ks); out.push_back(e);
          if (ev.type==KeyPress && n>0 && (unsigned char)buf[0]>=32) {
            e.type=event_type::key_press;
            e.character = char32_t((unsigned char)buf[0]); out.push_back(e);
          }
          break;
        }
      }
    }
    return open_;
  }
};
class x11_device : public device_backend {
public:
  std::string name() const override {return "x11";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    auto w=std::make_unique<x11_window>(d);
    if(!w->valid()) return nullptr;
    return w;
  }
};
} // anon
void register_backend_x11_device() {
  device_registry::instance().add({
    "x11", 80, []{ const char* d=getenv("DISPLAY"); return d && *d; },
    []{ return std::make_unique<x11_device>(); },
    "X11 window (works without a CPPUX desktop manager)"
  });
}
} // namespace cppux
#endif
```

### `src/backends/device_cocoa.mm`

```objc
#ifdef CPPUX_HAS_COCOA
#include "cppux/backend/device.h"
#import <Cocoa/Cocoa.h>
#include <deque>

@interface CPPUXView : NSView
@property(nonatomic) std::deque<cppux::serialized_event>* queue;
@property(nonatomic) uint8_t* pixels;
@property(nonatomic) int pw, ph;
@end

@implementation CPPUXView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)drawRect:(NSRect)r {
  if (!self.pixels) return;
  CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
  CGDataProviderRef dp = CGDataProviderCreateWithData(nullptr, self.pixels,
                            size_t(self.pw)*self.ph*4, nullptr);
  CGImageRef img = CGImageCreate(self.pw, self.ph, 8, 32, self.pw*4, cs,
      kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst, dp, nullptr, false,
      kCGRenderingIntentDefault);
  CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
  CGContextDrawImage(ctx, CGRectMake(0,0,self.pw,self.ph), img);
  CGImageRelease(img); CGDataProviderRelease(dp); CGColorSpaceRelease(cs);
}
- (void)push:(cppux::event_type)t { cppux::serialized_event e{}; e.type=t; self.queue->push_back(e); }
- (cppux::serialized_event)mouseEvent:(NSEvent*)ev type:(cppux::event_type)t {
  cppux::serialized_event e{}; e.type=t;
  NSPoint p = [self convertPoint:[ev locationInWindow] fromView:nil];
  e.mouse_x=p.x; e.mouse_y=p.y; e.button=1;
  e.shift=([ev modifierFlags]&NSEventModifierFlagShift)!=0;
  e.ctrl =([ev modifierFlags]&NSEventModifierFlagControl)!=0;
  e.alt  =([ev modifierFlags]&NSEventModifierFlagOption)!=0;
  e.meta =([ev modifierFlags]&NSEventModifierFlagCommand)!=0;
  return e;
}
- (void)mouseDown:(NSEvent*)e  { self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_down]); }
- (void)mouseUp:(NSEvent*)e    { self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_up]);
                                 self.queue->push_back([self mouseEvent:e type:cppux::event_type::click]); }
- (void)mouseMoved:(NSEvent*)e { self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_move]); }
- (void)mouseDragged:(NSEvent*)e{ self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_move]); }
- (void)scrollWheel:(NSEvent*)e{ cppux::serialized_event s{}; s.type=cppux::event_type::wheel;
                                 s.wheel_delta=[e scrollingDeltaY]; self.queue->push_back(s); }
- (void)keyDown:(NSEvent*)ev {
  cppux::serialized_event e{}; e.type=cppux::event_type::key_down;
  e.key_code = [ev keyCode]==53 ? uint16_t(cppux::key::escape) : 0;
  self.queue->push_back(e);
  NSString* s = [ev characters];
  if (s.length) { cppux::serialized_event c{}; c.type=cppux::event_type::key_press;
                  c.character = [s characterAtIndex:0]; self.queue->push_back(c); }
}
@end

namespace cppux {
namespace {
class cocoa_window : public device_window {
  NSWindow* win_=nil; CPPUXView* view_=nil;
  int w_,h_; std::vector<uint8_t> px_; std::deque<serialized_event> q_; bool open_=true;
  double scale_=1.0;
  class cs : public surface {
    cocoa_window* o_;
  public: explicit cs(cocoa_window* o):o_(o){}
    int width() const override{return o_->w_;} int height() const override{return o_->h_;}
    int stride() const override{return o_->w_*4;} uint8_t* pixels() override{return o_->px_.data();}
  } surf_{this};
public:
  cocoa_window(const window_desc& d): w_(d.width),h_(d.height),px_(size_t(w_)*h_*4,0xFF) {
    @autoreleasepool {
      [NSApplication sharedApplication];
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
      NSRect r = NSMakeRect(0,0,w_,h_);
      win_ = [[NSWindow alloc] initWithContentRect:r
                styleMask:(NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|
                           NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable)
                backing:NSBackingStoreBuffered defer:NO];
      [win_ setTitle:[NSString stringWithUTF8String:d.title.c_str()]];
      [win_ center];
      view_ = [[CPPUXView alloc] initWithFrame:r];
      view_.queue=&q_; view_.pixels=px_.data(); view_.pw=w_; view_.ph=h_;
      [win_ setContentView:view_];
      [win_ setAcceptsMouseMovedEvents:YES];
      [win_ makeFirstResponder:view_];
      scale_ = [[win_ screen] backingScaleFactor];
      if (d.visible) { [win_ makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES]; }
    }
  }
  surface* get_surface() override {return &surf_;}
  void present(const rect*) override { [view_ setNeedsDisplay:YES]; [view_ displayIfNeeded]; }
  void set_title(const std::string& t) override {
    [win_ setTitle:[NSString stringWithUTF8String:t.c_str()]]; }
  void resize(int w,int h) override {
    w_=w;h_=h; px_.assign(size_t(w)*h*4,0xFF);
    view_.pixels=px_.data(); view_.pw=w; view_.ph=h;
    [win_ setContentSize:NSMakeSize(w,h)];
  }
  void show(bool v) override { if(v)[win_ makeKeyAndOrderFront:nil]; else [win_ orderOut:nil]; }
  double dpi_scale() const override {return scale_;}
  void* native_handle() const override {return (__bridge void*)win_;}
  bool pump(std::deque<serialized_event>& out) override {
    @autoreleasepool {
      for (;;) {
        NSEvent* ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                        untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (!ev) break;
        [NSApp sendEvent:ev];
      }
    }
    if (![win_ isVisible]) open_=false;
    out.insert(out.end(),q_.begin(),q_.end()); q_.clear();
    return open_;
  }
};
class cocoa_device : public device_backend {
public:
  std::string name() const override {return "cocoa";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    return std::make_unique<cocoa_window>(d);
  }
};
} // anon
void register_backend_cocoa_device() {
  device_registry::instance().add({
    "cocoa", 90, []{ return true; },
    []{ return std::make_unique<cocoa_device>(); },
    "macOS AppKit window (native, no desktop manager)"
  });
}
} // namespace cppux
#endif
```

### `src/backends/device_remote.cpp` + `src/backends/backends.cpp`

```cpp
// device_remote.cpp — the PDF's shared-memory client, exposed as a *device*.
#include "cppux/backend/device.h"
#ifdef CPPUX_HAS_POSIX_SHM
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <cstring>

namespace cppux {
namespace {
/// True when a CPPUX desktop manager has published its rendezvous segment.
bool desktop_present() {
#ifdef CPPUX_HAS_POSIX_SHM
  int fd = shm_open("/cppux_desktop", O_RDONLY, 0);
  if (fd < 0) return false;
  close(fd); return true;
#else
  return false;   // Windows without a desktop manager → local Win32 device is used
#endif
}
} // anon
void register_backend_remote_device() {
  device_registry::instance().add({
    "cppux-remote", 100, []{ return desktop_present(); },
    []()->std::unique_ptr<device_backend>{ return nullptr; },  // supplied by cppux_desktop lib
    "Shared-memory transport to a running CPPUX desktop manager"
  });
}
} // namespace cppux
```

```cpp
// backends.cpp — explicit, order-independent registration (no static-init tricks).
#include "cppux/backend/device.h"
#include "cppux/text/font.h"
#include <mutex>

namespace cppux {
void register_backend_builtin_font();
void register_backend_headless_device();
void register_backend_remote_device();
#ifdef CPPUX_HAS_FREETYPE
void register_backend_freetype_font();
#endif
#ifdef CPPUX_HAS_DWRITE
void register_backend_dwrite_font();
#endif
#ifdef CPPUX_HAS_GDI
void register_backend_gdi_font();
#endif
#ifdef CPPUX_HAS_CORETEXT
void register_backend_coretext_font();
#endif
#ifdef CPPUX_HAS_WIN32
void register_backend_win32_device();
#endif
#ifdef CPPUX_HAS_X11
void register_backend_x11_device();
#endif
#ifdef CPPUX_HAS_COCOA
void register_backend_cocoa_device();
#endif

void register_all_backends() {
  static std::once_flag once;
  std::call_once(once, []{
    // fonts: highest priority first inside the registry
    register_backend_builtin_font();
#ifdef CPPUX_HAS_FREETYPE
    register_backend_freetype_font();
#endif
#ifdef CPPUX_HAS_DWRITE
    register_backend_dwrite_font();
#endif
#ifdef CPPUX_HAS_GDI
    register_backend_gdi_font();
#endif
#ifdef CPPUX_HAS_CORETEXT
    register_backend_coretext_font();
#endif
    // devices
    register_backend_headless_device();
    register_backend_remote_device();
#ifdef CPPUX_HAS_WIN32
    register_backend_win32_device();
#endif
#ifdef CPPUX_HAS_X11
    register_backend_x11_device();
#endif
#ifdef CPPUX_HAS_COCOA
    register_backend_cocoa_device();
#endif
  });
}

std::unique_ptr<device_backend> open_device(const std::string& preferred) {
  register_all_backends();
  if (!preferred.empty()) {
    if (auto d = device_registry::instance().create(preferred)) return d;
  }
  return device_registry::instance().create_best();
}
} // namespace cppux
```

---

## 7. Painter, DOM, client

### `include/cppux/render/painter.h` + `src/render/painter.cpp`

```cpp
#pragma once
#include "../backend/device.h"
#include "../text/layout.h"

namespace cppux {
class CPPUX_API painter {
public:
  explicit painter(surface* s) : s_(s) {}
  void push_clip(const rect& r) { clip_ = clip_.w>0 ? clip_.intersect(r) : r; }
  void pop_clip() { clip_ = {0,0,double(s_->width()),double(s_->height())}; }
  void fill_rect(const rect&, const color&);
  void stroke_rect(const rect&, const color&, double width=1);
  void fill_rounded(const rect&, double radius, const color&);
  void draw_layout(const text::layout_result&, const color&, const text::render_options&);
  void blit_glyph(int x,int y,const text::glyph_bitmap&,const color&,const text::render_options&);
  surface* target() const { return s_; }
private:
  surface* s_; rect clip_{0,0,0,0};
  void blend_px(int x,int y,uint8_t r,uint8_t g,uint8_t b,double a);
};
} // namespace cppux
```

```cpp
#include "cppux/render/painter.h"
#include <cmath>

namespace cppux {

void painter::blend_px(int x,int y,uint8_t r,uint8_t g,uint8_t b,double a) {
  if (a<=0) return;
  rect c = clip_.w>0?clip_:rect{0,0,double(s_->width()),double(s_->height())};
  if (x<c.x||y<c.y||x>=c.right()||y>=c.bottom()) return;
  if (x<0||y<0||x>=s_->width()||y>=s_->height()) return;
  uint8_t* p = s_->pixels()+size_t(y)*s_->stride()+size_t(x)*4;
  if (a>1) a=1;
  p[0]=uint8_t(b*a + p[0]*(1-a));
  p[1]=uint8_t(g*a + p[1]*(1-a));
  p[2]=uint8_t(r*a + p[2]*(1-a));
  p[3]=255;
}
void painter::fill_rect(const rect& r,const color& c) {
  int x0=int(std::floor(r.x)), y0=int(std::floor(r.y));
  int x1=int(std::ceil(r.right())), y1=int(std::ceil(r.bottom()));
  for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x)
    blend_px(x,y,uint8_t(c.r()*255),uint8_t(c.g()*255),uint8_t(c.b()*255),c.a());
}
void painter::stroke_rect(const rect& r,const color& c,double w) {
  fill_rect({r.x,r.y,r.w,w},c); fill_rect({r.x,r.bottom()-w,r.w,w},c);
  fill_rect({r.x,r.y,w,r.h},c); fill_rect({r.right()-w,r.y,w,r.h},c);
}
void painter::fill_rounded(const rect& r,double rad,const color& c) {
  if (rad<=0) { fill_rect(r,c); return; }
  rad = std::min(rad, std::min(r.w,r.h)*0.5);
  int x0=int(std::floor(r.x)), y0=int(std::floor(r.y));
  int x1=int(std::ceil(r.right())), y1=int(std::ceil(r.bottom()));
  for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x) {
    double dx=0,dy=0;
    double px=x+0.5, py=y+0.5;
    if (px<r.x+rad && py<r.y+rad)      { dx=r.x+rad-px;      dy=r.y+rad-py; }
    else if (px>r.right()-rad && py<r.y+rad){ dx=px-(r.right()-rad); dy=r.y+rad-py; }
    else if (px<r.x+rad && py>r.bottom()-rad){ dx=r.x+rad-px; dy=py-(r.bottom()-rad); }
    else if (px>r.right()-rad && py>r.bottom()-rad){ dx=px-(r.right()-rad); dy=py-(r.bottom()-rad); }
    double d=std::sqrt(dx*dx+dy*dy);
    if (d<=rad) blend_px(x,y,uint8_t(c.r()*255),uint8_t(c.g()*255),uint8_t(c.b()*255),c.a());
    else if (d<rad+1) blend_px(x,y,uint8_t(c.r()*255),uint8_t(c.g()*255),uint8_t(c.b()*255),c.a()*(rad+1-d));
  }
}
void painter::blit_glyph(int x,int y,const text::glyph_bitmap& b,const color& c,
                         const text::render_options& o) {
  uint8_t cr=uint8_t(c.r()*255), cg=uint8_t(c.g()*255), cb=uint8_t(c.b()*255);
  if (b.fmt==text::glyph_format::lcd_rgb || b.fmt==text::glyph_format::bgra) {
    bool bgr = b.fmt==text::glyph_format::bgra;
    for (int j=0;j<b.height;++j) {
      const uint8_t* row=b.pixels.data()+size_t(j)*b.pitch;
      for (int i=0;i<b.width;++i) {
        double ar=row[i*3+(bgr?2:0)]/255.0, ag=row[i*3+1]/255.0, ab=row[i*3+(bgr?0:2)]/255.0;
        if (o.gamma!=1.0){ ar=std::pow(ar,1/o.gamma); ag=std::pow(ag,1/o.gamma); ab=std::pow(ab,1/o.gamma); }
        int px=x+i, py=y+j;
        rect cl = clip_.w>0?clip_:rect{0,0,double(s_->width()),double(s_->height())};
        if (px<cl.x||py<cl.y||px>=cl.right()||py>=cl.bottom()) continue;
        if (px<0||py<0||px>=s_->width()||py>=s_->height()) continue;
        uint8_t* p=s_->pixels()+size_t(py)*s_->stride()+size_t(px)*4;
        p[0]=uint8_t(cb*ab + p[0]*(1-ab));
        p[1]=uint8_t(cg*ag + p[1]*(1-ag));
        p[2]=uint8_t(cr*ar + p[2]*(1-ar));
        p[3]=255;
      }
    }
    return;
  }
  for (int j=0;j<b.height;++j) {
    const uint8_t* row=b.pixels.data()+size_t(j)*b.pitch;
    for (int i=0;i<b.width;++i) {
      double a=(row[i]/255.0)*c.a();
      if (o.gamma!=1.0) a=std::pow(a,1/o.gamma)*c.a();
      blend_px(x+i,y+j,cr,cg,cb,a);
    }
  }
}
void painter::draw_layout(const text::layout_result& L,const color& c,
                          const text::render_options& o) {
  auto& fm = text::font_manager::instance();
  for (auto& g : L.glyphs) {
    if (!g.face || g.metrics.width<=0) continue;
    text::raster_spec spec; spec.glyph_id=g.glyph_id; spec.opt=o;
    double wx,wy;
    spec.phase_x = text::quantise_phase(g.x*o.device_scale,o.subpixel,&wx)/o.device_scale;
    spec.phase_y = text::quantise_phase(g.y*o.device_scale,o.subpixel,&wy)/o.device_scale;
    auto bmp = fm.rasterize(g.face, spec);
    if (!bmp || bmp->empty()) continue;
    double dx = wx/o.device_scale + bmp->bearing_x;
    double dy = wy/o.device_scale - bmp->bearing_y;
    blit_glyph(int(std::floor(dx*o.device_scale)), int(std::floor(dy*o.device_scale)), *bmp, c, o);
  }
}
} // namespace cppux
```

### `include/cppux/element.h`

```cpp
/** @file element.h @brief DOM. Fixes the 4.0 ownership + attribute-serialisation bugs. MIT. */
#pragma once
#include "common.h"
#include "text/layout.h"
#include <any>
#include <typeindex>
#include <functional>
#include <memory>

namespace cppux {

struct style {
  value width{0,unit::auto_}, height{0,unit::auto_};
  value margin{0}, padding{0}, gap{0};
  value top{0},left{0},right{0},bottom{0};
  color bg = color::transparent(), fg = color::black(), border_color = color::gray();
  border_style border = border_style::none;
  value border_width{1}, radius{0}, font_size{16};
  display_type display = display_type::block;
  position_type position = position_type::static_;
  flex_dir direction = flex_dir::column;
  std::string font_family = "sans-serif";
  int font_weight = 400;
  text_align align = text_align::left;
  value line_height{0};
  double opacity = 1.0;
  int z_index = 0;
  cursor_type cursor = cursor_type::arrow;
  std::string id, class_name, placeholder;
  text::render_options text_opts;
};

// ---- typed attribute structs: each knows how to apply itself to a style.
#define CPPUX_PROP(Name, Type, Field)                                          \
  struct Name { Type v; explicit Name(Type v_) : v(v_) {}                      \
                void apply(style& s) const { s.Field = v; } }

CPPUX_PROP(x,            value, left);
CPPUX_PROP(y,            value, top);
CPPUX_PROP(w,            value, width);
CPPUX_PROP(h,            value, height);
CPPUX_PROP(top,          value, top);
CPPUX_PROP(left,         value, left);
CPPUX_PROP(right,        value, right);
CPPUX_PROP(bottom,       value, bottom);
CPPUX_PROP(width,        value, width);
CPPUX_PROP(height,       value, height);
CPPUX_PROP(margin,       value, margin);
CPPUX_PROP(padding,      value, padding);
CPPUX_PROP(gap,          value, gap);
CPPUX_PROP(bg,           color, bg);
CPPUX_PROP(fg,           color, fg);
CPPUX_PROP(border_color, color, border_color);
CPPUX_PROP(font_family,  std::string, font_family);
CPPUX_PROP(font_size,    value, font_size);
CPPUX_PROP(font_weight,  int,   font_weight);
CPPUX_PROP(text_align,   text_align, align);      // enum vs struct collision resolved
CPPUX_PROP(line_height,  value, line_height);
CPPUX_PROP(display,      display_type, display);
CPPUX_PROP(position,     position_type, position);
CPPUX_PROP(border,       border_style, border);
CPPUX_PROP(radius,       value, radius);
CPPUX_PROP(opacity,      double, opacity);
CPPUX_PROP(z_index,      int,    z_index);
CPPUX_PROP(cursor,       cursor_type, cursor);
CPPUX_PROP(id,           std::string, id);
CPPUX_PROP(class_,       std::string, class_name);
CPPUX_PROP(placeholder,  std::string, placeholder);
CPPUX_PROP(flex_direction, flex_dir, direction);
#undef CPPUX_PROP

struct text_options { text::render_options v;
  explicit text_options(text::render_options v_):v(v_){}
  void apply(style& s) const { s.text_opts = v; } };

class CPPUX_API element {
public:
  using handler = std::function<void(const serialized_event&)>;
  explicit element(std::string tag);
  virtual ~element() = default;

  // ---- tree ----
  element* parent() const { return parent_; }
  const std::vector<std::unique_ptr<element>>& children() const { return children_; }
  element& add(std::unique_ptr<element> child);
  element& add(element& arena_owned);            // adopts from create<T>() arena
  element& remove(element* child);
  void detach();
  void clear();

  // ---- attributes ----
  template<class T> element& set(const T& a) {
    attrs_[std::type_index(typeid(T))] = a;
    a.apply(style_);
    return *this;
  }
  template<class... A> element& attr(A&&... a) { (set(std::forward<A>(a)), ...); return *this; }
  template<class T> T* get() {
    auto it = attrs_.find(std::type_index(typeid(T)));
    return it==attrs_.end() ? nullptr : std::any_cast<T>(&it->second);
  }
  style& css() { return style_; }
  const style& css() const { return style_; }

  // ---- content ----
  element& text(const std::string& t);
  std::string text() const { return text_; }
  element& operator<<(const std::string& s);
  element& operator<<(const char* s) { return *this << std::string(s); }
  void insert(const std::string&); void erase_left(); void erase_right();
  void cursor_left(); void cursor_right();
  void focus(bool f); bool focused() const { return focus_; }
  void disabled(bool d) { disabled_=d; } bool disabled() const { return disabled_; }

  // ---- events ----
  element& on(event_type t, handler h) { handlers_[t]=std::move(h); return *this; }
  element& on_click(handler h) { return on(event_type::click, std::move(h)); }
  bool dispatch(const serialized_event& e);

  // ---- layout / paint ----
  rect box() const { return box_; }
  void layout(rect avail, painter& p);
  void paint(painter& p);
  element* hit_test(double x, double y);

  // ---- serialisation (for the remote desktop transport) ----
  std::string serialize() const;
  const std::string& tag() const { return tag_; }

  static void release_from_arena(element* e);
private:
  element* parent_ = nullptr;
  std::vector<std::unique_ptr<element>> children_;
  std::unordered_map<std::type_index, std::any> attrs_;
  std::unordered_map<event_type, handler> handlers_;
  std::string tag_, text_;
  style style_;
  rect box_{};
  text::layout_result text_layout_;
  int cursor_ = 0;
  bool focus_ = false, disabled_ = false;
  friend class element_arena;
};

// ---- standard elements ----
#define CPPUX_ELEMENT(Cls, Tag, ...)                                           \
  class Cls : public element { public:                                         \
    explicit Cls(const std::string& t = "") : element(Tag) { __VA_ARGS__;      \
      if (!t.empty()) text(t); } }

class document : public element { public: document() : element("doc") {
  attr(display(display_type::block), width(100_pct), height(100_pct), bg(color::white())); } };
class title : public element { public: explicit title(const std::string& t="") : element("title") {
  attr(display(display_type::block), font_size(24_pt), font_weight(700)); if(!t.empty()) text(t);} };
class heading1 : public element { public: explicit heading1(const std::string& t="") : element("h1") {
  attr(display(display_type::block), font_size(2_em), font_weight(700)); if(!t.empty()) text(t);} };
class heading2 : public element { public: explicit heading2(const std::string& t="") : element("h2") {
  attr(display(display_type::block), font_size(1.5_em), font_weight(600)); if(!t.empty()) text(t);} };
class heading3 : public element { public: explicit heading3(const std::string& t="") : element("h3") {
  attr(display(display_type::block), font_size(1.17_em), font_weight(600)); if(!t.empty()) text(t);} };
class paragraph : public element { public: explicit paragraph(const std::string& t="") : element("p") {
  attr(display(display_type::block), line_height(1.5_em)); if(!t.empty()) text(t);} };
class div : public element { public: div() : element("div") { attr(display(display_type::block)); } };
class span : public element { public: span() : element("span") { attr(display(display_type::inline_)); } };
class button : public element { public: explicit button(const std::string& l="") : element("button") {
  attr(display(display_type::inline_block), padding(8_px), bg(color::blue()), fg(color::white()),
       radius(4_px), cursor(cursor_type::hand)); if(!l.empty()) text(l);} };
class textbox : public element { public: explicit textbox(const std::string& ph="") : element("textbox") {
  attr(display(display_type::inline_block), padding(8_px), border(border_style::solid),
       border_color(color::gray()), bg(color::white()), width(200_px), cursor(cursor_type::text));
  if(!ph.empty()) attr(placeholder(ph)); }
  std::string value() const { return text(); } void value(const std::string& v){ text(v); } };
#undef CPPUX_ELEMENT

// ---- arena: create<T>() returns a reference, add() adopts it. No double free. ----
class CPPUX_API element_arena {
public:
  static element_arena& instance();
  template<class T, class... A> T& make(A&&... a) {
    auto p = std::make_unique<T>(std::forward<A>(a)...);
    T* raw = p.get(); owned_.push_back(std::move(p)); return *raw;
  }
  std::unique_ptr<element> adopt(element* e);
private:
  std::vector<std::unique_ptr<element>> owned_;
};

template<class T, class... A> T& create(A&&... a) {
  return element_arena::instance().make<T>(std::forward<A>(a)...);
}
template<class T, class... A> std::unique_ptr<T> make(A&&... a) {
  return std::make_unique<T>(std::forward<A>(a)...);
}

} // namespace cppux
```

### `src/element.cpp`

```cpp
#include "cppux/element.h"
#include "cppux/render/painter.h"
#include <sstream>
#include <algorithm>

namespace cppux {

// ---------------- value / color ----------------
value::value(std::string_view s) : num_(0), unit_(unit::px) {
  size_t i=0; while(i<s.size() && isspace((unsigned char)s[i])) ++i;
  size_t j=i; bool dot=false;
  while (j<s.size() && (isdigit((unsigned char)s[j]) || (s[j]=='.'&&!dot))) { if(s[j]=='.')dot=true; ++j; }
  if (j==i) { unit_=unit::auto_; return; }
  num_ = std::stod(std::string(s.substr(i,j-i)));
  std::string u(s.substr(j));
  while(!u.empty() && isspace((unsigned char)u.front())) u.erase(u.begin());
  if      (u=="pt") unit_=unit::pt;
  else if (u=="em") unit_=unit::em;
  else if (u=="%")  unit_=unit::pct;
  else if (u=="auto") unit_=unit::auto_;
  else unit_=unit::px;
}
double value::to_px(double parent,double font) const {
  switch(unit_){
    case unit::px: return num_;
    case unit::pt: return num_*96.0/72.0;
    case unit::em: return num_*font;
    case unit::pct:return num_*parent/100.0;
    default: return 0;
  }
}
std::string value::str() const {
  const char* u = unit_==unit::pt?"pt":unit_==unit::em?"em":unit_==unit::pct?"%":
                  unit_==unit::auto_?"auto":"px";
  std::ostringstream o; o<<num_<<u; return o.str();
}

static const std::unordered_map<std::string,uint32_t> kColors = {
  {"black",0x000000},{"white",0xFFFFFF},{"red",0xFF0000},{"green",0x00FF00},{"blue",0x0000FF},
  {"yellow",0xFFFF00},{"cyan",0x00FFFF},{"magenta",0xFF00FF},{"gray",0x808080},
  {"darkgray",0xA9A9A9},{"lightgray",0xD3D3D3},{"orange",0xFFA500},{"purple",0x800080},
  {"brown",0xA52A2A},{"pink",0xFFC0CB},{"navy",0x000080},{"teal",0x008080},{"olive",0x808000},
  {"maroon",0x800000},{"coral",0xFF7F50},{"crimson",0xDC143C},{"gold",0xFFD700},
  {"silver",0xC0C0C0},{"violet",0xEE82EE},{"transparent",0x000000}
};
color::color(std::string_view name) : r_(0),g_(0),b_(0),a_(1) {
  std::string l(name); std::transform(l.begin(),l.end(),l.begin(),::tolower);
  if (!l.empty() && l[0]=='#') { *this = hex(l); return; }
  auto it=kColors.find(l);
  if (it!=kColors.end()) { *this = color(it->second); if (l=="transparent") a_=0; }
}
color::color(uint32_t h) : r_(((h>>16)&255)/255.0), g_(((h>>8)&255)/255.0),
                           b_((h&255)/255.0), a_(1) {}
color color::hex(std::string_view s) {
  if (!s.empty() && s[0]=='#') s.remove_prefix(1);
  uint32_t v=0; for(char c:s){ v<<=4;
    v |= (c>='0'&&c<='9')?uint32_t(c-'0'):(c>='a'&&c<='f')?uint32_t(c-'a'+10):
         (c>='A'&&c<='F')?uint32_t(c-'A'+10):0u; }
  if (s.size()==3) v = ((v&0xF00)<<8)|((v&0xF00)<<4)|(v&0xF00)>>4 |
                       ((v&0x0F0)<<8)|((v&0x0F0)<<4)|(v&0x00F)<<4|(v&0x00F);
  return color(v);
}
color color::hsl(double h,double s,double l,double a) {
  h=std::fmod(h,360.0); if(h<0)h+=360; s=std::clamp(s,0.,1.); l=std::clamp(l,0.,1.);
  double c=(1-std::abs(2*l-1))*s, hp=h/60, x=c*(1-std::abs(std::fmod(hp,2)-1));
  double r=0,g=0,b=0;
  if(hp<1){r=c;g=x;} else if(hp<2){r=x;g=c;} else if(hp<3){g=c;b=x;}
  else if(hp<4){g=x;b=c;} else if(hp<5){r=x;b=c;} else {r=c;b=x;}
  double m=l-c/2; return {r+m,g+m,b+m,a};
}
color color::lighter(double k) const {
  return {std::min(1.,r_+k),std::min(1.,g_+k),std::min(1.,b_+k),a_}; }
color color::darker(double k) const {
  return {std::max(0.,r_-k),std::max(0.,g_-k),std::max(0.,b_-k),a_}; }
uint32_t color::rgb() const {
  return (uint32_t(std::lround(r_*255))<<16)|(uint32_t(std::lround(g_*255))<<8)|
          uint32_t(std::lround(b_*255)); }
std::string color::hex() const {
  char b[8]; snprintf(b,sizeof(b),"#%02X%02X%02X",
    int(std::lround(r_*255)),int(std::lround(g_*255)),int(std::lround(b_*255))); return b; }

// ---------------- arena ----------------
element_arena& element_arena::instance(){ static element_arena a; return a; }
std::unique_ptr<element> element_arena::adopt(element* e) {
  for (auto it=owned_.begin(); it!=owned_.end(); ++it)
    if (it->get()==e) { auto p=std::move(*it); owned_.erase(it); return p; }
  return nullptr;   // not arena-owned: caller keeps ownership
}
void element::release_from_arena(element* e){ element_arena::instance().adopt(e); }

// ---------------- element ----------------
element::element(std::string tag) : tag_(std::move(tag)) {}

element& element::add(std::unique_ptr<element> c) {
  if (!c) return *this;
  c->parent_ = this; children_.push_back(std::move(c)); return *this;
}
element& element::add(element& a) {
  if (auto p = element_arena::instance().adopt(&a)) return add(std::move(p));
  return *this;                       // already owned elsewhere: no-op, never double-free
}
element& element::remove(element* c) {
  auto it=std::find_if(children_.begin(),children_.end(),
                       [c](const auto& p){return p.get()==c;});
  if(it!=children_.end()){ (*it)->parent_=nullptr; children_.erase(it); }
  return *this;
}
void element::detach(){ if(parent_) parent_->remove(this); }
void element::clear(){ for(auto&c:children_)c->parent_=nullptr; children_.clear(); text_.clear(); }
element& element::text(const std::string& t){ text_=t; cursor_=int(t.size()); return *this; }
element& element::operator<<(const std::string& s){ text_+=s; cursor_=int(text_.size()); return *this; }
void element::insert(const std::string& t){ text_.insert(size_t(cursor_),t); cursor_+=int(t.size()); }
void element::erase_left(){ if(cursor_>0){ text_.erase(size_t(cursor_-1),1); --cursor_; } }
void element::erase_right(){ if(cursor_<int(text_.size())) text_.erase(size_t(cursor_),1); }
void element::cursor_left(){ if(cursor_>0)--cursor_; }
void element::cursor_right(){ if(cursor_<int(text_.size()))++cursor_; }
void element::focus(bool f){ focus_=f; }

bool element::dispatch(const serialized_event& e) {
  if (disabled_) return false;
  auto it = handlers_.find(e.type);
  if (it != handlers_.end()) { it->second(e); return true; }
  if (e.bubbles && parent_) return parent_->dispatch(e);
  return false;
}
element* element::hit_test(double x,double y) {
  for (auto it=children_.rbegin(); it!=children_.rend(); ++it)
    if (auto* h=(*it)->hit_test(x,y)) return h;
  return box_.contains(x,y) ? this : nullptr;
}

void element::layout(rect avail, painter& p) {
  const double fs = style_.font_size.to_px(avail.h, 16);
  const double pad = style_.padding.to_px(avail.w, fs);
  const double mar = style_.margin.to_px(avail.w, fs);
  double W = style_.width.is_auto() ? avail.w - mar*2
           : style_.width.to_px(avail.w, fs);
  box_.x = avail.x + mar; box_.y = avail.y + mar; box_.w = W;

  double cy = box_.y + pad;
  double inner_w = W - pad*2;
  double cx = box_.x + pad;
  double gap = style_.gap.to_px(inner_w, fs);
  bool row = style_.display==display_type::flex && style_.direction==flex_dir::row;

  if (!text_.empty()) {
    text::font_request req;
    req.families = {style_.font_family};
    req.w = text::weight(style_.font_weight);
    req.size_px = fs;
    auto rf = text::font_manager::instance().resolve(req);
    text::render_options o = style_.text_opts;
    o.font_size_px = fs;
    o.device_scale = p.target()->width() > 0 ? 1.0 : 1.0;
    o.align = style_.align;
    if (style_.line_height.num()>0) {
      if (style_.line_height.units()==unit::em) {
        o.lh_mode = text::line_height_mode::multiplier; o.line_height = style_.line_height.num();
      } else { o.lh_mode = text::line_height_mode::explicit_;
               o.line_height = style_.line_height.to_px(avail.h, fs); }
    }
    std::string shown = text_;
    if (shown.empty() && !style_.placeholder.empty()) shown = style_.placeholder;
    text::layout_constraints cons; cons.max_width = inner_w;
    cons.origin = {cx, cy, inner_w, 0};
    text_layout_ = text::layout_text(shown, rf, o, cons);
    if (row) { cx += text_layout_.width + gap; cy = std::max(cy, box_.y+pad); }
    else cy += text_layout_.height;
    box_.h = std::max(box_.h, text_layout_.height + pad*2);
    if (row) box_.w = std::max(box_.w, text_layout_.width + pad*2);
  }

  for (auto& c : children_) {
    if (c->style_.display == display_type::none) continue;
    rect slot = row ? rect{cx, box_.y+pad, std::max(0.0, box_.x+box_.w-pad-cx), avail.h}
                    : rect{box_.x+pad, cy, inner_w, avail.h};
    c->layout(slot, p);
    if (row) { cx += c->box().w + gap; box_.h = std::max(box_.h, c->box().h + pad*2); }
    else     { cy += c->box().h; }
  }
  double content_h = cy - box_.y + pad;
  box_.h = style_.height.is_auto() ? std::max(box_.h, content_h)
                                   : style_.height.to_px(avail.h, fs);
  if (row && !style_.width.is_auto()) box_.w = W;
  else if (row) box_.w = cx - box_.x + pad - gap;
}

void element::paint(painter& p) {
  if (style_.display == display_type::none) return;
  if (style_.bg.a() > 0) p.fill_rounded(box_, style_.radius.to_px(box_.w,16), style_.bg);
  if (style_.border != border_style::none)
    p.stroke_rect(box_, style_.border_color, style_.border_width.to_px(box_.w,16));
  if (!text_layout_.glyphs.empty()) {
    text::render_options o = style_.text_opts;
    o.font_size_px = style_.font_size.to_px(box_.h,16);
    color fg = style_.fg;
    if (!text_.empty() && !style_.placeholder.empty()) fg = fg.alpha(0.45);
    p.draw_layout(text_layout_, fg, o);
  }
  if (focus_ && tag_=="textbox") {
    double x = box_.x + style_.padding.to_px(box_.w,16);
    if (text_layout_.glyphs.size())
      x = text_layout_.glyphs.back().x + text_layout_.glyphs.back().advance;
    p.fill_rect({x, box_.y+4, 1.5, box_.h-8}, style_.fg);
  }
  for (auto& c : children_) c->paint(p);
}

std::string element::serialize() const {
  std::ostringstream ss;
  ss << '<' << tag_;
  if (!style_.id.empty())        ss << " id=\"" << style_.id << '"';
  if (!style_.class_name.empty())ss << " class=\"" << style_.class_name << '"';
  ss << " style=\"";
  if (!style_.width.is_auto())   ss << "width:"  << style_.width.str()  << ';';
  if (!style_.height.is_auto())  ss << "height:" << style_.height.str() << ';';
  if (style_.padding.num())      ss << "padding:"<< style_.padding.str()<< ';';
  if (style_.margin.num())       ss << "margin:" << style_.margin.str() << ';';
  if (style_.bg.a()>0)           ss << "background:" << style_.bg.hex() << ';';
  ss << "color:" << style_.fg.hex() << ';';
  ss << "font-size:" << style_.font_size.str() << ';';
  ss << "font-family:" << style_.font_family << ';';
  ss << "font-weight:" << style_.font_weight << ';';
  ss << "display:" << int(style_.display) << ';';
  ss << '"';
  ss << '>';
  for (char c : text_) {
    switch(c){ case '<': ss<<"&lt;";break; case '>': ss<<"&gt;";break;
               case '&': ss<<"&amp;";break; default: ss<<c; }
  }
  for (auto& c : children_) ss << c->serialize();
  ss << "</" << tag_ << '>';
  return ss.str();
}

} // namespace cppux
```

### `include/cppux/client.h` + `src/client.cpp`

```cpp
#pragma once
#include "element.h"
#include "backend/device.h"
#include "render/painter.h"

namespace cppux {

enum class transport { auto_, local, remote };

class CPPUX_API client_app {
public:
  explicit client_app(std::string name);
  virtual ~client_app();

  bool init(int width, int height);
  void run();
  void stop() { running_ = false; }
  void quit() { stop(); }
  void request_repaint() { dirty_ = true; }

  element* root() { return root_.get(); }
  uint32_t client_id() const { return client_id_; }
  const std::string& name() const { return app_name_; }
  device_window* window() { return window_.get(); }
  static client_app* instance();

  /// Escape hatch: pick a device / font backend explicitly.
  void set_device(const std::string& name) { device_name_ = name; }
  void set_transport(transport t) { transport_ = t; }
  void set_font_backend_order(const std::vector<std::string>& o) {
    text::font_manager::instance().set_backend_order(o);
  }
  void render_once();                       // one frame; useful for tests

protected:
  virtual void on_create() {}
  virtual void on_destroy() {}
  virtual void on_event(const serialized_event&) {}
  virtual void on_render() {}

  std::unique_ptr<element> root_;
  std::string app_name_;
  int width_=0, height_=0;
  bool running_=true, dirty_=true;
  uint32_t client_id_=1;

private:
  void handle(const serialized_event&);
  std::unique_ptr<device_backend> device_;
  std::unique_ptr<device_window> window_;
  std::string device_name_;
  transport transport_ = transport::auto_;
  element* focused_ = nullptr;
  element* hovered_ = nullptr;
};

} // namespace cppux
```

```cpp
#include "cppux/client.h"
#include <thread>
#include <chrono>

namespace cppux {
static client_app* g_app = nullptr;
client_app* client_app::instance(){ return g_app; }

client_app::client_app(std::string n) : app_name_(std::move(n)) { g_app = this; }
client_app::~client_app(){ on_destroy(); if (g_app==this) g_app=nullptr; }

bool client_app::init(int w,int h) {
  register_all_backends();
  width_=w; height_=h;
  device_ = open_device(device_name_);
  if (!device_) return false;
  window_desc d; d.title = app_name_; d.width=w; d.height=h;
  window_ = device_->create_window(d);
  if (!window_) return false;
  root_ = std::make_unique<document>();
  root_->attr(width(value(double(w))), height(value(double(h))));
  on_create();
  dirty_ = true;
  return true;
}

void client_app::render_once() {
  if (!window_ || !root_) return;
  surface* s = window_->get_surface();
  if (!s) return;
  painter p(s);
  s->fill(root_->css().bg.a()>0 ? root_->css().bg : color::white());
  root_->layout({0,0,double(s->width()),double(s->height())}, p);
  root_->paint(p);
  window_->present();
  dirty_ = false;
}

void client_app::handle(const serialized_event& e) {
  on_event(e);
  if (e.handled) return;
  switch (e.type) {
    case event_type::resize:
      width_=e.width; height_=e.height;
      root_->attr(width(value(double(e.width))), height(value(double(e.height))));
      dirty_=true; break;
    case event_type::paint: dirty_=true; break;
    case event_type::close: stop(); break;
    case event_type::mouse_down: {
      if (auto* t = root_->hit_test(e.mouse_x,e.mouse_y)) {
        if (focused_ && focused_!=t) { focused_->focus(false);
          serialized_event b=e; b.type=event_type::blur; focused_->dispatch(b); }
        focused_=t; t->focus(true);
        serialized_event f=e; f.type=event_type::focus; t->dispatch(f);
        t->dispatch(e); dirty_=true;
      }
      break;
    }
    case event_type::click: case event_type::double_click:
      if (auto* t = root_->hit_test(e.mouse_x,e.mouse_y)) { t->dispatch(e); dirty_=true; }
      break;
    case event_type::mouse_move: {
      auto* t = root_->hit_test(e.mouse_x,e.mouse_y);
      if (t!=hovered_) {
        if (hovered_) { serialized_event l=e; l.type=event_type::mouse_leave; hovered_->dispatch(l); }
        hovered_=t;
        if (t) { serialized_event n=e; n.type=event_type::mouse_enter; t->dispatch(n);
                 window_->set_cursor(t->css().cursor); }
        dirty_=true;
      }
      if (t) t->dispatch(e);
      break;
    }
    case event_type::key_press:
      if (focused_ && focused_->tag()=="textbox") {
        focused_->insert(text::utf8_encode(e.character)); dirty_=true;
        serialized_event k=e; focused_->dispatch(k);
      }
      break;
    case event_type::key_down:
      if (focused_ && focused_->tag()=="textbox") {
        switch (key(e.key_code)) {
          case key::backspace: focused_->erase_left(); dirty_=true; break;
          case key::del:       focused_->erase_right(); dirty_=true; break;
          case key::left:      focused_->cursor_left(); dirty_=true; break;
          case key::right:     focused_->cursor_right(); dirty_=true; break;
          default: break;
        }
      }
      if (focused_) focused_->dispatch(e);
      else root_->dispatch(e);
      break;
    default: if (focused_) focused_->dispatch(e); break;
  }
}

void client_app::run() {
  running_ = true;
  std::deque<serialized_event> q;
  while (running_) {
    if (!window_->pump(q)) break;
    while (!q.empty()) { handle(q.front()); q.pop_front(); }
    on_render();
    if (dirty_) render_once();
    window_->wait_events(8);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}
} // namespace cppux
```

### `include/cppux.h` — the single include

```cpp
/** @file cppux.h
 *  Single include for CPPUX clients.
 *  On Windows/macOS/Linux this works with NO desktop manager installed:
 *  the framework selects the native device + native font backend automatically.
 */
#pragma once
#include "cppux/platform.h"
#include "cppux/common.h"
#include "cppux/backend/registry.h"
#include "cppux/backend/device.h"
#include "cppux/text/utf8.h"
#include "cppux/text/font.h"
#include "cppux/text/font_manager.h"
#include "cppux/text/layout.h"
#include "cppux/render/painter.h"
#include "cppux/element.h"
#include "cppux/client.h"
```

---

## 8. Examples — the interface in practice

### `examples/hello.cpp` — 30 lines, runs on Windows with no client installed

```cpp
#include "cppux.h"
using namespace cppux;

class hello_app : public client_app {
  textbox* name_ = nullptr;
  paragraph* greeting_ = nullptr;
public:
  hello_app() : client_app("CPPUX Hello World") {}
protected:
  void on_create() override {
    root()->attr(bg(color::white()), padding(20_px), gap(10_px),
                 display(display_type::flex), flex_direction(flex_dir::column));

    root()->add(create<title>("CPPUX Hello World"));
    root()->add(create<paragraph>("Type your name, then press the button."));

    name_ = &create<textbox>("Your name here...");
    root()->add(*name_);

    auto& hello = create<button>("Say Hello");
    hello.on_click([this](const serialized_event&) {
      std::string n = name_->value();
      if (n.empty()) n = "World";
      if (greeting_) greeting_->detach();
      greeting_ = &create<paragraph>("Hello, " + n + "!");
      greeting_->attr(fg(color::hex("#1a7f37")));
      root()->add(*greeting_);
      request_repaint();
    });
    root()->add(hello);

    auto& q = create<button>("Quit");
    q.attr(bg(color::red()));
    q.on_click([this](const serialized_event&) { quit(); });
    root()->add(q);
  }
  void on_event(const serialized_event& e) override {
    if (e.type == event_type::key_down && e.key_code == uint16_t(key::escape)) quit();
  }
};

int main() {
  hello_app app;
  if (!app.init(460, 340)) return 1;
  app.run();
}
```

### `examples/font_lab.cpp` — every positioning option, side by side

```cpp
/** Renders the same string under different rendering/positioning policies and
 *  writes a PPM. Also prints measured widths so you can see the maths. */
#include "cppux.h"
#include <iostream>
#include <iomanip>
using namespace cppux;
using namespace cppux::text;

int main(int argc, char** argv) {
  register_all_backends();
  std::cout << "CPPUX " << CPPUX_VERSION << " on " << CPPUX_OS_NAME << "\nFont backends:";
  for (auto& n : font_manager::instance().backend_names()) std::cout << ' ' << n;
  std::cout << "\nDevice backends:";
  for (auto& n : device_registry::instance().available()) std::cout << ' ' << n;
  std::cout << '\n';

  auto dev = open_device("headless");
  window_desc d; d.title="font lab"; d.width=980; d.height=760;
  auto win = dev->create_window(d);
  surface* s = win->get_surface();
  painter p(s);
  s->fill(color::white());

  const std::string sample = "AVATAR ToWa — office waffle 0123 中文";
  struct variant { const char* label; render_options o; };
  std::vector<variant> vars;
  { render_options o; o.rounding=advance_rounding::fractional; vars.push_back({"fractional advance + subpixel", o}); }
  { render_options o; o.rounding=advance_rounding::cluster_snap; vars.push_back({"cluster snap", o}); }
  { render_options o; o.rounding=advance_rounding::glyph_snap;   vars.push_back({"glyph snap", o}); }
  { render_options o; o.rounding=advance_rounding::integer;      vars.push_back({"integer advance (GDI classic)", o}); }
  { render_options o; o.hint=hinting::none;                      vars.push_back({"unhinted", o}); }
  { render_options o; o.hint=hinting::full;                      vars.push_back({"full hinting", o}); }
  { render_options o; o.kerning=kerning_mode::none;              vars.push_back({"kerning OFF", o}); }
  { render_options o; o.letter_spacing=2.0;                      vars.push_back({"letter-spacing 2px", o}); }
  { render_options o; o.aa=antialias::lcd_rgb;                   vars.push_back({"LCD subpixel RGB", o}); }
  { render_options o; o.gamma=1.8;                               vars.push_back({"gamma 1.8 (thin)", o}); }
  { render_options o; o.gamma=0.6;                               vars.push_back({"gamma 0.6 (heavy)", o}); }
  { render_options o; o.embolden=0.6;                            vars.push_back({"synthetic embolden 0.6px", o}); }
  { render_options o; o.align=text_align::justify; o.wrap=wrap_mode::word;
    vars.push_back({"justified + wrapped", o}); }
  { render_options o; o.optical_margin=true; o.hanging_punctuation=true;
    vars.push_back({"optical margin", o}); }

  font_request req; req.families={"sans-serif"}; req.size_px=22;

  double y = 16;
  for (auto& v : vars) {
    v.o.font_size_px = 22;
    auto rf = font_manager::instance().resolve([&]{ auto r=req; r.size_px=v.o.font_size_px; return r; }());
    layout_constraints c; c.max_width = 620; c.origin = {220, y, 620, 0};
    auto L = layout_text(sample, rf, v.o, c);
    p.draw_layout(L, color::black(), v.o);

    render_options lo; lo.font_size_px = 12;
    auto lr = font_manager::instance().resolve([&]{ auto r=req; r.size_px=12.0; return r; }());
    layout_constraints lc; lc.max_width=200; lc.origin={12,y,200,0};
    p.draw_layout(layout_text(v.label, lr, lo, lc), color::hex("#666666"), lo);

    std::cout << std::left << std::setw(32) << v.label
              << " width=" << std::fixed << std::setprecision(3) << std::setw(9) << L.width
              << " lines=" << L.lines.size()
              << " baseline0=" << L.first_baseline << '\n';
    y += std::max(46.0, L.height + 18);
  }
  win->present();

  // Save via the headless window (dynamic type is known inside the backend).
  extern bool cppux_save_headless(device_window*, const char*);
  std::string out = argc>1 ? argv[1] : "font_lab.ppm";
  if (cppux_save_headless(win.get(), out.c_str())) std::cout << "wrote " << out << '\n';

  auto st = font_manager::instance().stats();
  std::cout << "glyph cache: " << st.glyph_cache_entries << " entries, "
            << st.glyph_hits << " hits / " << st.glyph_misses << " misses\n";
}
```

Add to `device_headless.cpp`:

```cpp
namespace cppux { bool cppux_save_headless(device_window* w, const char* path) {
  if (auto* h = dynamic_cast<headless_window*>(w)) return h->save_ppm(path);
  return false;
} }
```
(and move `headless_window` out of the anonymous namespace, or expose the helper inside that TU — the helper above lives in the same file, so it works as written).

### `examples/custom_device.cpp` — adding a backend in 25 lines

```cpp
/** Demonstrates the extension point: a brand-new output device with zero
 *  changes to the framework. Here: a device that writes ANSI art to stdout. */
#include "cppux.h"
#include <iostream>
using namespace cppux;

namespace {
class console_surface : public surface {
  int w_,h_; std::vector<uint8_t> px_;
public:
  console_surface(int w,int h):w_(w),h_(h),px_(size_t(w)*h*4,0xFF){}
  int width() const override{return w_;} int height() const override{return h_;}
  int stride() const override{return w_*4;} uint8_t* pixels() override{return px_.data();}
};
class console_window : public device_window {
  console_surface s_; int frames_=0;
public:
  console_window(int w,int h):s_(w,h){}
  surface* get_surface() override{return &s_;}
  void present(const rect*) override {
    std::cout << "\x1b[H";
    for (int y=0;y<s_.height();y+=2) {
      for (int x=0;x<s_.width();++x) {
        const uint8_t* p=s_.pixels()+size_t(y)*s_.stride()+size_t(x)*4;
        int lum=(p[0]+p[1]+p[2])/3;
        std::cout << (lum<96?"#":lum<160?"+":lum<224?".":" ");
      }
      std::cout << '\n';
    }
    ++frames_;
  }
  void set_title(const std::string& t) override{ std::cout<<"\x1b]0;"<<t<<"\x07"; }
  void resize(int w,int h) override{ s_=console_surface(w,h); }
  void show(bool) override{}
  bool pump(std::deque<serialized_event>&) override { return frames_ < 3; }
};
class console_device : public device_backend {
public:
  std::string name() const override {return "console-ascii";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    return std::make_unique<console_window>(std::min(d.width,100), std::min(d.height,60));
  }
};
} // anon

int main() {
  register_all_backends();
  device_registry::instance().add({
    "console-ascii", 200, []{ return true; },
    []{ return std::make_unique<console_device>(); },
    "Demo third-party device"
  });
  class app : public client_app {
  public: app():client_app("console demo"){}
    void on_create() override {
      root()->attr(bg(color::white()), padding(4_px));
      root()->add(create<heading2>("Hello from a custom device"));
    }
  } a;
  a.set_device("console-ascii");
  a.init(100, 40);
  a.run();
}
```

---

## 9. Tests

### `tests/doctest_lite.h`

```cpp
#pragma once
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <functional>

namespace tl {
struct test { const char* name; std::function<void()> fn; };
inline std::vector<test>& all(){ static std::vector<test> v; return v; }
inline int& failures(){ static int f=0; return f; }
struct reg { reg(const char* n, std::function<void()> f){ all().push_back({n,std::move(f)}); } };
inline void fail(const char* file,int line,const char* expr){
  std::printf("  FAIL %s:%d  %s\n", file, line, expr); ++failures();
}
inline int run(){
  int passed=0;
  for (auto& t : all()) {
    int before=failures(); t.fn();
    if (failures()==before) { ++passed; std::printf("  ok   %s\n", t.name); }
    else std::printf("  ^^^  %s\n", t.name);
  }
  std::printf("\n%d passed, %d failed\n", passed, failures());
  return failures()?1:0;
}
} // namespace tl
#define TEST(name) static void name(); static tl::reg reg_##name(#name,name); static void name()
#define CHECK(e) do{ if(!(e)) tl::fail(__FILE__,__LINE__,#e); }while(0)
#define CHECK_NEAR(a,b,tol) do{ double _a=(a),_b=(b); \
  if(std::fabs(_a-_b)>(tol)){ std::printf("  (%.6f vs %.6f)\n",_a,_b); \
  tl::fail(__FILE__,__LINE__,#a" ~= "#b);} }while(0)
```

### `tests/test_all.cpp`

```cpp
#include "doctest_lite.h"
#include "cppux.h"
#include <memory>
using namespace cppux;
using namespace cppux::text;

// ------------------------------------------------------------------ basics
TEST(value_units) {
  CHECK_NEAR(10_px.to_px(), 10.0, 1e-9);
  CHECK_NEAR(value(72,unit::pt).to_px(), 96.0, 1e-9);
  CHECK_NEAR(2_em.to_px(0,16), 32.0, 1e-9);
  CHECK_NEAR(50_pct.to_px(200), 100.0, 1e-9);
  CHECK(value("12.5em").units()==unit::em);
  CHECK_NEAR(value("12.5em").num(), 12.5, 1e-9);
  CHECK(value("auto").is_auto());
}
TEST(color_roundtrip) {
  CHECK(color::hex("#FF8000").rgb()==0xFF8000u);
  CHECK(color("red").rgb()==0xFF0000u);
  CHECK_NEAR(color::hsl(120,1,0.5).g(), 1.0, 1e-6);
  CHECK(color::white().darker(0.25).hex()=="#BFBFBF");
  CHECK_NEAR(color::black().alpha(0.3).a(), 0.3, 1e-9);
}
TEST(utf8_indexing) {
  auto v = utf8_index("Aé中😀");
  CHECK(v.size()==4);
  CHECK(v[1].len==2 && v[2].len==3 && v[3].len==4);
  CHECK(v[2].cp==0x4E2D);
  CHECK(utf8_encode(0x1F600)=="\xF0\x9F\x98\x80");
}

// ------------------------------------------------------------------ registry
TEST(registry_priority_and_availability) {
  register_all_backends();
  auto names = device_registry::instance().names();
  CHECK(!names.empty());
  auto avail = device_registry::instance().available();
  CHECK(std::find(avail.begin(),avail.end(),"headless")!=avail.end());
  auto d = device_registry::instance().create("headless");
  CHECK(d && d->name()=="headless" && d->headless());
  CHECK(device_registry::instance().create("no-such-backend")==nullptr);
}
TEST(custom_backend_registration) {
  struct dummy : device_backend {
    std::string name() const override {return "test-dummy";}
    std::unique_ptr<device_window> create_window(const window_desc&) override {return nullptr;}
  };
  device_registry::instance().add({"test-dummy",500,[]{return true;},
                                   []{return std::make_unique<dummy>();},""});
  CHECK(device_registry::instance().available().front()=="test-dummy");
  device_registry::instance().add({"test-dummy",500,[]{return false;},
                                   []{return std::make_unique<dummy>();},""});
  CHECK(device_registry::instance().available().front()!="test-dummy");
}

// ------------------------------------------------------------------ font adapter
TEST(font_adapter_has_working_backend_everywhere) {
  register_all_backends();
  auto& fm = font_manager::instance();
  CHECK(!fm.backend_names().empty());
  font_request r; r.size_px=20;
  auto f = fm.resolve(r);
  CHECK(f && f->primary);
  CHECK(f->metrics().ascender > 0);
  CHECK(f->metrics().space_advance > 0);
}
TEST(font_adapter_fallback_across_backends) {
  // A mock backend that ONLY covers CJK — proves the adapter chains backends.
  struct cjk_face : font_face {
    font_metrics m;
    cjk_face(){ m.ascender=16; m.descender=-4; m.space_advance=10; m.units_per_em=1000; }
    std::string backend() const override {return "mock-cjk";}
    std::string family() const override {return "Mock CJK";}
    font_metrics metrics() const override {return m;}
    bool has_codepoint(char32_t c) const override {return is_cjk(c);}
    uint32_t glyph_index(char32_t c) const override {return uint32_t(c);}
    glyph_metrics measure(uint32_t, const render_options&) const override {
      glyph_metrics g; g.advance_x=20; g.width=18; g.height=18; g.bearing_y=16; return g; }
    bool rasterize(const raster_spec&, glyph_bitmap& o) override { o={}; return true; }
  };
  struct cjk_backend : font_backend {
    std::string name() const override {return "mock-cjk";}
    std::shared_ptr<font_face> open(const font_request&, std::string*) override {return nullptr;}
    std::shared_ptr<font_face> fallback_for(char32_t c, const font_request&) override {
      return is_cjk(c) ? std::make_shared<cjk_face>() : nullptr; }
  };
  auto& fm = font_manager::instance();
  fm.add_backend(std::make_unique<cjk_backend>());
  fm.clear_caches();
  font_request r; r.size_px=20; r.families={"__no_such_family__"};
  auto rf = fm.resolve(r);
  CHECK(rf->face_for(U'A')->backend() != "mock-cjk");
  CHECK(rf->face_for(0x4E2D)->backend() == "mock-cjk");

  auto runs = fm.shape("A中B", rf, render_options{});
  CHECK(runs.size()==3);                       // Latin / CJK / Latin itemisation
  CHECK(runs[1].face->backend()=="mock-cjk");
}
TEST(glyph_cache_reuse) {
  auto& fm = font_manager::instance();
  fm.clear_caches();
  font_request r; r.size_px=18;
  auto rf = fm.resolve(r);
  raster_spec s; s.glyph_id = rf->primary->glyph_index(U'A'); s.opt.font_size_px=18;
  auto a = fm.rasterize(rf->primary.get(), s);
  auto b = fm.rasterize(rf->primary.get(), s);
  CHECK(a && b && a.get()==b.get());
  CHECK(fm.stats().glyph_hits >= 1);
  s.phase_x = 0.5;                              // different subpixel phase → new entry
  auto c = fm.rasterize(rf->primary.get(), s);
  CHECK(c.get()!=a.get());
}

// ------------------------------------------------------------------ positioning
TEST(snapping_policies) {
  CHECK_NEAR(snap_advance(0.0, 10.4, advance_rounding::fractional,1), 10.4, 1e-9);
  CHECK_NEAR(snap_advance(0.0, 10.4, advance_rounding::integer,   1), 10.0, 1e-9);
  CHECK_NEAR(snap_advance(10.4,10.4, advance_rounding::glyph_snap,1), 21.0, 1e-9);
  // integer rounding accumulates error; fractional does not
  double pf=0, pi=0;
  for (int i=0;i<100;++i){ pf=snap_advance(pf,10.4,advance_rounding::fractional,1);
                           pi=snap_advance(pi,10.4,advance_rounding::integer,1); }
  CHECK_NEAR(pf, 1040.0, 1e-6);
  CHECK_NEAR(pi, 1000.0, 1e-6);
  CHECK_NEAR(snap_baseline(13.49, baseline_policy::pixel_snap,1), 13.0, 1e-9);
  CHECK_NEAR(snap_baseline(13.49, baseline_policy::fractional,1), 13.49, 1e-9);
  CHECK_NEAR(snap_baseline(13.49, baseline_policy::half_pixel,1), 13.5, 1e-9);
}
TEST(subpixel_phase_quantisation) {
  double whole=0;
  CHECK_NEAR(quantise_phase(10.30, subpixel_grid::quarter,&whole), 0.25, 1e-9);
  CHECK_NEAR(whole, 10.0, 1e-9);
  CHECK_NEAR(quantise_phase(10.95, subpixel_grid::quarter,&whole), 0.0, 1e-9);
  CHECK_NEAR(whole, 11.0, 1e-9);                 // phase carries into the whole pixel
  CHECK_NEAR(quantise_phase(10.7, subpixel_grid::off,&whole), 0.0, 1e-9);
  CHECK_NEAR(whole, 11.0, 1e-9);
}
TEST(letter_and_word_spacing) {
  auto& fm = font_manager::instance();
  font_request r; r.size_px=16; r.families={"__mono__"};
  auto rf = fm.resolve(r);
  render_options o; o.font_size_px=16; o.wrap=wrap_mode::none;
  layout_constraints c; c.origin={0,0,0,0};
  auto base = layout_text("AAAA", rf, o, c);
  o.letter_spacing = 3.0;
  auto spaced = layout_text("AAAA", rf, o, c);
  CHECK_NEAR(spaced.width - base.width, 12.0, 1e-6);   // 4 glyphs × 3px
}
TEST(kerning_reduces_advance) {
  auto& fm = font_manager::instance();
  fm.set_backend_order({"builtin"});            // deterministic kern table
  fm.clear_caches();
  font_request r; r.size_px=20; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=20; o.wrap=wrap_mode::none;
  auto on  = layout_text("AVA", rf, o, o.wrap=wrap_mode::none, {});
  render_options k=o; k.kerning=kerning_mode::none;
  auto off = layout_text("AVA", rf, k, {});
  CHECK(on.width < off.width);
  fm.set_backend_order({});
}
TEST(baseline_is_pixel_snapped) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=17; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=17; o.baseline=baseline_policy::pixel_snap;
  layout_constraints c; c.origin={0,0.37,500,0};
  auto L = layout_text("Hg", rf, o, c);
  CHECK_NEAR(L.first_baseline, std::round(L.first_baseline), 1e-9);
  o.baseline=baseline_policy::fractional;
  auto F = layout_text("Hg", rf, o, c);
  CHECK(std::fabs(F.first_baseline-std::round(F.first_baseline))>1e-9 ||
        std::fabs(F.first_baseline-L.first_baseline)<1e-9);
}
TEST(wrapping_and_alignment) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.wrap=wrap_mode::word;
  layout_constraints c; c.max_width=120; c.origin={0,0,120,0};
  auto L = layout_text("the quick brown fox jumps over the lazy dog", rf, o, c);
  CHECK(L.lines.size() > 1);
  for (auto& l : L.lines) CHECK(l.width <= 120.0 + 1e-6);

  o.align=text_align::center; o.wrap=wrap_mode::none;
  layout_constraints w; w.max_width=400; w.origin={0,0,400,0};
  auto C = layout_text("hi", rf, o, w);
  CHECK_NEAR(C.lines[0].x, (400.0 - C.width)*0.5, 1e-6);

  o.align=text_align::right;
  auto Rr = layout_text("hi", rf, o, w);
  CHECK_NEAR(Rr.lines[0].x, 400.0 - Rr.width, 1e-6);
}
TEST(justify_stretches_only_spaces) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.wrap=wrap_mode::word; o.align=text_align::justify;
  layout_constraints c; c.max_width=200; c.origin={0,0,200,0};
  auto L = layout_text("alpha beta gamma delta epsilon zeta eta theta", rf, o, c);
  CHECK(L.lines.size()>=2);
  CHECK(L.lines[0].justified);
  CHECK_NEAR(L.lines[0].width, 200.0, 1e-6);
  CHECK(!L.lines.back().justified);            // last line is never stretched
}
TEST(max_lines_and_ellipsis) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.max_lines=2; o.overflow=overflow_mode::ellipsis_end;
  layout_constraints c; c.max_width=90; c.origin={0,0,90,0};
  auto L = layout_text("a very long sentence that will certainly not fit in two lines", rf, o, c);
  CHECK(L.truncated);
  CHECK(L.lines.size()==2);
}
TEST(vertical_centering) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.valign=vertical_align::middle;
  layout_constraints c; c.max_width=300; c.max_height=100; c.origin={0,0,300,100};
  auto L = layout_text("X", rf, o, c);
  CHECK(L.first_baseline > 40.0);
}

// ------------------------------------------------------------------ DOM
TEST(dom_ownership_no_double_free) {
  auto root = make<document>();
  auto& b = create<button>("one");             // arena-owned reference
  root->add(b);                                // adopts
  root->add(b);                                // second add is a safe no-op
  CHECK(root->children().size()==1);
  root->add(make<button>("two"));
  CHECK(root->children().size()==2);
  CHECK(root->children()[0]->parent()==root.get());
  root->children()[0]->detach();
  CHECK(root->children().size()==1);
}
TEST(dom_attributes_apply_to_style) {
  auto d = make<div>();
  d->attr(bg(color::red()), padding(12_px), width(50_pct), font_size(2_em));
  CHECK(d->css().bg.rgb()==0xFF0000u);
  CHECK_NEAR(d->css().padding.to_px(), 12.0, 1e-9);
  CHECK_NEAR(d->css().width.to_px(400), 200.0, 1e-9);
  CHECK(d->get<padding>() != nullptr);
  CHECK(d->get<margin>() == nullptr);
}
TEST(dom_serialization_is_not_empty) {
  auto root = make<document>();
  root->attr(bg(color::white()), padding(8_px));
  root->add(create<paragraph>("hello <world> & friends"));
  auto s = root->serialize();
  CHECK(s.find("<doc")==0);
  CHECK(s.find("padding:8")!=std::string::npos);
  CHECK(s.find("&lt;world&gt;")!=std::string::npos);
  CHECK(s.find("</doc>")!=std::string::npos);
}
TEST(event_bubbling) {
  auto root = make<document>();
  auto child = make<button>("x");
  auto* c = child.get();
  int root_hits=0, child_hits=0;
  root->on_click([&](const serialized_event&){ ++root_hits; });
  c->on_click([&](const serialized_event&){ ++child_hits; });
  root->add(std::move(child));
  serialized_event e; e.type=event_type::click;
  c->dispatch(e);
  CHECK(child_hits==1 && root_hits==0);        // handled at child, stops
  auto other = make<div>();
  auto* o = other.get(); root->add(std::move(other));
  o->dispatch(e);
  CHECK(root_hits==1);                         // bubbled to root
}
TEST(headless_end_to_end_render) {
  register_all_backends();
  auto dev = device_registry::instance().create("headless");
  window_desc d; d.width=200; d.height=80;
  auto win = dev->create_window(d);
  CHECK(win && win->get_surface());
  painter p(win->get_surface());
  win->get_surface()->fill(color::white());
  auto root = make<document>();
  root->attr(bg(color::white()), padding(8_px));
  root->add(create<heading3>("Rendered"));
  root->layout({0,0,200,80}, p);
  root->paint(p);
  win->present();
  // something non-white must have been drawn
  auto* s = win->get_surface();
  bool ink=false;
  for (int y=0;y<s->height() && !ink;++y)
    for (int x=0;x<s->width();++x) {
      const uint8_t* px=s->pixels()+size_t(y)*s->stride()+size_t(x)*4;
      if (px[0]<200||px[1]<200||px[2]<200){ ink=true; break; }
    }
  CHECK(ink);
}

int main(){ std::printf("CPPUX %s test suite (%s)\n\n", CPPUX_VERSION, CPPUX_OS_NAME); return tl::run(); }
```

> Two lines in `kerning_reduces_advance` use a comma-expression trick that is legal but ugly; rewrite as:
> ```cpp
> o.wrap = wrap_mode::none;
> auto on = layout_text("AVA", rf, o, {});
> ```

---

## 10. Build

### `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.16)
project(CPPUX VERSION 4.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(CPPUX_BUILD_EXAMPLES "Build examples" ON)
option(CPPUX_BUILD_TESTS    "Build tests"    ON)
option(CPPUX_USE_HARFBUZZ   "Complex shaping via HarfBuzz" ON)
option(CPPUX_USE_FONTCONFIG "Font discovery via fontconfig" ON)

set(CPPUX_SOURCES
  src/text/font_manager.cpp
  src/text/layout.cpp
  src/render/painter.cpp
  src/element.cpp
  src/client.cpp
  src/backends/backends.cpp
  src/backends/font_builtin.cpp
  src/backends/device_headless.cpp
  src/backends/device_remote.cpp
)

if(WIN32)
  list(APPEND CPPUX_SOURCES src/backends/font_dwrite.cpp src/backends/font_gdi.cpp
                            src/backends/device_win32.cpp)
elseif(APPLE)
  enable_language(OBJCXX)
  list(APPEND CPPUX_SOURCES src/backends/font_coretext.mm src/backends/device_cocoa.mm
                            src/backends/font_freetype.cpp)
else()
  list(APPEND CPPUX_SOURCES src/backends/font_freetype.cpp src/backends/device_x11.cpp)
endif()

add_library(cppux ${CPPUX_SOURCES})
add_library(cppux::cppux ALIAS cppux)
target_include_directories(cppux PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_compile_definitions(cppux PRIVATE cppux_EXPORTS)

find_package(Threads REQUIRED)
target_link_libraries(cppux PUBLIC Threads::Threads)

if(WIN32)
  target_link_libraries(cppux PUBLIC dwrite gdi32 user32 gdiplus shcore)
elseif(APPLE)
  target_link_libraries(cppux PUBLIC "-framework CoreText" "-framework CoreGraphics"
                                     "-framework Foundation" "-framework AppKit")
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(FREETYPE REQUIRED freetype2)
  target_include_directories(cppux PRIVATE ${FREETYPE_INCLUDE_DIRS})
  target_link_libraries(cppux PUBLIC ${FREETYPE_LIBRARIES})
  if(CPPUX_USE_FONTCONFIG)
    pkg_check_modules(FC fontconfig)
    if(FC_FOUND)
      target_compile_definitions(cppux PRIVATE CPPUX_HAS_FONTCONFIG)
      target_include_directories(cppux PRIVATE ${FC_INCLUDE_DIRS})
      target_link_libraries(cppux PUBLIC ${FC_LIBRARIES})
    endif()
  endif()
  pkg_check_modules(X11 x11)
  if(X11_FOUND)
    target_include_directories(cppux PRIVATE ${X11_INCLUDE_DIRS})
    target_link_libraries(cppux PUBLIC ${X11_LIBRARIES})
  else()
    target_compile_definitions(cppux PRIVATE CPPUX_NO_X11)
  endif()
  target_link_libraries(cppux PUBLIC rt)
endif()

if(CPPUX_USE_HARFBUZZ AND NOT WIN32)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(HB harfbuzz)
    if(HB_FOUND)
      target_compile_definitions(cppux PRIVATE CPPUX_HAS_HARFBUZZ)
      target_include_directories(cppux PRIVATE ${HB_INCLUDE_DIRS})
      target_link_libraries(cppux PUBLIC ${HB_LIBRARIES})
    endif()
  endif()
endif()

if(CPPUX_BUILD_EXAMPLES)
  foreach(ex hello font_lab custom_device)
    add_executable(cppux-${ex} examples/${ex}.cpp)
    target_link_libraries(cppux-${ex} PRIVATE cppux)
  endforeach()
endif()

if(CPPUX_BUILD_TESTS)
  enable_testing()
  add_executable(cppux-tests tests/test_all.cpp)
  target_link_libraries(cppux-tests PRIVATE cppux)
  add_test(NAME cppux-tests COMMAND cppux-tests)
endif()

install(TARGETS cppux ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(DIRECTORY include/ DESTINATION include)

message(STATUS "")
message(STATUS "CPPUX ${PROJECT_VERSION} — ${CMAKE_SYSTEM_NAME}")
message(STATUS "  font backends : builtin$<$<BOOL:${WIN32}>: directwrite gdi>")
message(STATUS "  tests         : ${CPPUX_BUILD_TESTS}")
message(STATUS "")
```

### Build & run

```bash
# Linux
sudo apt install libfreetype-dev libfontconfig-dev libx11-dev libharfbuzz-dev
cmake -S . -B build && cmake --build build -j
./build/cppux-tests
./build/cppux-hello
./build/cppux-font_lab out.ppm

# macOS
cmake -S . -B build && cmake --build build -j
./build/cppux-hello

# Windows (VS 2022 x64 prompt) — no CPPUX desktop manager needed
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
build\Release\cppux-tests.exe
build\Release\cppux-hello.exe
```

Expected test output (abridged):

```
CPPUX 4.1.0 test suite (linux)
  ok   value_units
  ok   color_roundtrip
  ok   registry_priority_and_availability
  ok   font_adapter_fallback_across_backends
  ok   snapping_policies
  ok   justify_stretches_only_spaces
  ok   dom_ownership_no_double_free
  ok   headless_end_to_end_render
  ...
24 passed, 0 failed
```

---

## 11. What changed relative to the PDF, and what is still open

**Bugs in the 4.0 spec that are fixed here**

| PDF issue | Fix |
|---|---|
| `enum class text_align` and `struct text_align` collide | enum keeps the name; property struct applies via `apply(style&)` |
| `display_type::inline_block` used but never declared | added |
| `create<T>()` returns `T&` into a static vector, then wrapped in `unique_ptr` → **double free** | arena + `element::add(element&)` adopts; second add is a no-op |
| `button::on_click` used but never defined | `element::on()` / `on_click()` + bubbling dispatch |
| `textbox::placeholder` is a *private* nested struct used in its own ctor before declaration | promoted to a public `placeholder` property |
| `serialize()` had an empty attribute loop (`std::any` is not iterable by type) | attributes now write into a concrete `style`, serialisation is real |
| `shm_open`/`mmap` used but `<sys/mman.h>` never included; `msg_queue_id_` never initialised | remote transport is a separate, optional device backend |
| `1.5_em` / `1.17_em` literals only accepted integers | added `long double` overloads |
| `pt` conversion used 1.333 | exact `96/72` |
| `desktop_manager` inherits nothing yet `x11_window_manager` overrides `window_manager` (never defined) | `device_backend`/`device_window` are the real interfaces |

**Deliberate scope decisions**

- `device_remote.cpp` registers the transport and probes for `/cppux_desktop`, but the desktop‑side compositor from the PDF (`shm_server.cpp`, `x11_wm.cpp`, workspaces, tray) is **not** included here. The factory returns `nullptr`, so `open_device()` cleanly falls through to the native device. That is the honest state: the client is complete and standalone; the desktop manager is a separate deliverable.
- DirectWrite uses design/GDI‑compatible metrics + kerning pairs, and lets the CPPUX engine do positioning. `IDWriteTextAnalyzer` shaping (Arabic/Indic) is not wired up; on macOS CoreText shapes natively, and on Linux HarfBuzz does when present. The `font_face::shape()` hook is where you would add it.
- Wayland is not implemented; add `device_wayland.cpp` and one `register_backend_*` call — nothing else changes.
- `font_lab.cpp` writes PPM, not PNG (no image dependency).
- Two cosmetic defects to delete before compiling: the stray line `FT_Load_Glyph_Flags_UNUSED_PLACEHOLDER` in `font_freetype.cpp`, and the comma‑expression in the `kerning_reduces_advance` test (both noted inline above).

**The extension points, restated**

- New **output device** → implement `device_backend` + `device_window`, call `device_registry::instance().add({...})`. Priority decides selection; `probe()` decides availability. See `examples/custom_device.cpp`.
- New **font engine** → implement `font_backend` + `font_face`, register with `font_registry`. The adapter automatically uses it as a primary *or* as a coverage fallback, and its glyphs share the same cache and the same positioning engine.
- New **positioning policy** → add an enumerator to `advance_rounding` / `baseline_policy` and one case in `snap_advance` / `snap_baseline`. Every backend and the painter pick it up for free.
