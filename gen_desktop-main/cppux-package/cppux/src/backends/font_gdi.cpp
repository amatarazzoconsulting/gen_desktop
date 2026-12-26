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
