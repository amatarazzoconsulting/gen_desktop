/** Builtin backend: deterministic monospace metrics + box rasteriser.
 *  Guarantees a working text path on headless CI and acts as last-resort fallback. */
#include "cppux/text/font.h"
#include "cppux/text/utf8.h"
#include <algorithm>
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
    const double sc = s.opt.device_scale > 0 ? s.opt.device_scale : 1.0;
    int w = std::max(1,int(std::ceil(gm.width*sc)));
    int h = std::max(1,int(std::ceil(gm.height*sc)));
    const text::antialias aa = s.opt.aa;
    const bool lcd = (aa == text::antialias::lcd_rgb || aa == text::antialias::lcd_bgr);
    out.width=w; out.height=h;
    out.fmt = lcd ? (aa==text::antialias::lcd_bgr ? text::glyph_format::bgra
                                                  : text::glyph_format::lcd_rgb)
                  : text::glyph_format::a8;
    out.pitch = lcd ? w*3 : w;
    out.bearing_x = gm.bearing_x + s.phase_x;
    out.bearing_y = gm.bearing_y - s.phase_y;
    out.pixels.assign(size_t(out.pitch)*h, 0);

    // Synthetic weight: embolden widens the stem/edge band in device pixels.
    const int ti = int(std::min<double>(
        std::max(1.0, std::round(1.0 + s.opt.embolden*sc)), std::min(w,h)*0.5));
    const int bar_half = std::max(1, int(std::lround(1.0 + s.opt.embolden*sc*0.5)));

    auto clamp01 = [](double v){ return v<0?0.0:(v>1?1.0:v); };
    // Coverage of the reference cell: solid border, a bar, and a light body so a
    // single glyph reads as a distinct, deterministic box at any size.
    auto ink = [&](int x, int y)->double {
      bool edge = (x < ti || y < ti || x >= w-ti || y >= h-ti);
      bool bar  = std::abs(y - h/2) < bar_half;
      if (!edge && !bar) {
        if (aa == text::antialias::none) return 0.0;
        return s.opt.stem_darkening ? 0.34 : 0.18;
      }
      if (aa == text::antialias::none) return 1.0;
      return s.opt.stem_darkening ? 0.85 : 0.72;
    };
    auto shaped = [&](double c){
      return clamp01((c - 0.5) * s.opt.contrast + 0.5);
    };

    for (int y=0;y<h;++y) {
      if (!lcd) {
        uint8_t* row = out.pixels.data() + size_t(y)*out.pitch;
        for (int x=0;x<w;++x) {
          double c = shaped(ink(x,y));
          row[x] = (aa == text::antialias::none) ? uint8_t(c >= 0.5 ? 255 : 0)
                                                 : uint8_t(std::lround(c*255.0));
        }
      } else {
        uint8_t* row = out.pixels.data() + size_t(y)*out.pitch;
        const bool bgr = (aa == text::antialias::lcd_bgr);
        for (int x=0;x<w;++x) {
          for (int ch=0; ch<3; ++ch) {
            int xa = std::min(std::max(x + (ch-1), 0), w-1);
            double c = shaped(0.5*(ink(x,y) + ink(xa,y)));
            int idx = bgr ? (2-ch) : ch;      // bgra stores blue first
            row[x*3 + idx] = uint8_t(std::lround(c*255.0));
          }
        }
      }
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
