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
