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
