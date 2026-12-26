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
