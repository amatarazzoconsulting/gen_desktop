/** @file font.h @brief Font backend contract + the rendering/positioning option set. MIT. */
#pragma once
#include "../common.h"
#include "../backend/registry.h"
#include <memory>
#include <optional>
#include <atomic>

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
  font_face() = default;
  font_face(const font_face&) {} // copied faces still get their own cache identity
  font_face& operator=(const font_face&) { return *this; }
  virtual ~font_face() = default;
  uint64_t cache_identity() const { return cache_id_; }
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
private:
  inline static std::atomic<uint64_t> next_cache_id_{1};
  const uint64_t cache_id_ = next_cache_id_.fetch_add(1, std::memory_order_relaxed);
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
