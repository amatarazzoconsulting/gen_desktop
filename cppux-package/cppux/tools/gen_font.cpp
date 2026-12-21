#include "../src/text/native_data.h"
#include "../src/text/freetype_metrics.h"
#include "font_atlas.h"
#include "cppux/text/utf8.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
#include <iostream>
#include <set>
#include <sstream>
using namespace cppux::text;
namespace {
uint32_t number(const std::string &v, int base = 10) {
  size_t n = 0;
  auto result = std::stoul(v, &n, base);
  if (n != v.size() || result > 0x10ffff)
    throw std::runtime_error("invalid number: " + v);
  return uint32_t(result);
}
std::vector<std::string> split(const std::string &v) {
  std::vector<std::string> out;
  std::stringstream s(v);
  std::string x;
  while (std::getline(s, x, ','))
    out.push_back(x);
  return out;
}
struct library {
  FT_Library v = nullptr;
  library() {
    if (FT_Init_FreeType(&v))
      throw std::runtime_error("FreeType init failed");
  }
  ~library() { FT_Done_FreeType(v); }
};
struct face {
  FT_Face v = nullptr;
  ~face() {
    if (v)
      FT_Done_Face(v);
  }
};
} // namespace
int main(int argc, char **argv) {
  try {
    std::string input, output, info, ranges = "U+0020-007E", charset;
    std::set<uint32_t> sizes{12, 16, 24, 32}, cps;
    for (int i = 1; i < argc; ++i) {
      std::string a = argv[i];
      auto value = [&]() {
        if (++i == argc)
          throw std::runtime_error("missing value for " + a);
        return std::string(argv[i]);
      };
      if (a == "--help") {
        std::cout << "gen_font INPUT.ttf --output FONT.cxf [--sizes "
                     "12,16,24,32] [--ranges U+0020-007E,U+FFFD] [--charset "
                     "UTF8]\ngen_font --info FONT.cxf\n";
        return 0;
      } else if (a == "--output" || a == "-o")
        output = value();
      else if (a == "--info")
        info = value();
      else if (a == "--sizes") {
        sizes.clear();
        for (auto &x : split(value())) {
          auto n = number(x);
          if (!n || n > 512)
            throw std::runtime_error("sizes must be 1..512");
          sizes.insert(n);
        }
      } else if (a == "--ranges")
        ranges = value();
      else if (a == "--charset")
        charset = value();
      else if (!a.empty() && a[0] == '-')
        throw std::runtime_error("unknown option " + a);
      else if (input.empty())
        input = a;
      else
        throw std::runtime_error("unexpected argument");
    }
    if (!info.empty()) {
      auto d = native::read(info);
      std::cout << "CXFONT v1 family=\"" << d.family
                << "\" strikes=" << d.strikes.size() << "\n";
      for (auto &s : d.strikes)
        std::cout << "size=" << s.size << " glyphs=" << s.glyphs.size()
                  << " kerning=" << s.kern.size() << " atlas=" << s.width << "x"
                  << s.height << " ascender=" << s.metrics.ascender
                  << " descender=" << s.metrics.descender << "\n";
      return 0;
    }
    if (sizes.size() > 64)
      throw std::runtime_error("at most 64 strikes supported");
    if (input.empty() || output.empty() || sizes.empty())
      throw std::runtime_error("input and --output required; see --help");
    for (auto x : split(ranges)) {
      if (x.rfind("U+", 0) == 0)
        x = x.substr(2);
      auto dash = x.find('-');
      auto lo = number(x.substr(0, dash), 16),
           hi = dash == std::string::npos ? lo : number(x.substr(dash + 1), 16);
      if (lo > hi || hi - lo > 65535)
        throw std::runtime_error("invalid/oversized range");
      for (auto cp = lo; cp <= hi; ++cp) {
        if (cp >= 0xd800 && cp <= 0xdfff)
          throw std::runtime_error("surrogate is not Unicode scalar");
        cps.insert(cp);
      }
    }
    for (auto &c : cppux::text::utf8_index(charset)) {
      if (c.cp > 0x10ffff || (c.cp >= 0xd800 && c.cp <= 0xdfff) ||
          cppux::text::utf8_encode(c.cp) != charset.substr(c.offset, c.len))
        throw std::runtime_error("invalid UTF-8 charset");
      cps.insert(uint32_t(c.cp));
    }
    if (cps.empty() || cps.size() > 4096)
      throw std::runtime_error(
          "select 1..4096 codepoints (kerning is quadratic)");
    library lib;
    face f;
    if (FT_New_Face(lib.v, input.c_str(), 0, &f.v))
      throw std::runtime_error("cannot open " + input);
    native::data d;
    d.family = f.v->family_name ? f.v->family_name : "unknown";
    for (auto size : sizes) {
      if (FT_Set_Pixel_Sizes(f.v, 0, size))
        throw std::runtime_error("unsupported pixel size");
      native::strike s;
      s.size = size;
      s.width = 1024;
      uint32_t x = 0, y = 0, row = 0;
      auto px = [](FT_Pos v) { return double(v) / 64; };
      auto &sm = f.v->size->metrics;
      auto &m = s.metrics;
      m.units_per_em = f.v->units_per_EM;
      m.ascender = px(sm.ascender);
      m.descender = px(sm.descender);
      m.line_gap = px(sm.height) - m.ascender + m.descender;
      m.x_height = freetype_x_height(f.v, size);
      m.cap_height = size * .7;
      m.underline_pos = -px(f.v->underline_position);
      m.underline_thickness = px(f.v->underline_thickness);
      m.strikeout_pos = size * .28;
      m.strikeout_thickness = m.underline_thickness;
      m.fixed_pitch = FT_IS_FIXED_WIDTH(f.v);
      m.avg_advance = px(sm.max_advance) * .5;
      m.max_advance = px(sm.max_advance);
      auto sp = FT_Get_Char_Index(f.v, 32);
      if (sp && !FT_Load_Glyph(f.v, sp, FT_LOAD_DEFAULT))
        m.space_advance = px(f.v->glyph->advance.x);
      for (auto cp : cps) {
        auto id = FT_Get_Char_Index(f.v, cp);
        if (!id)
          continue;
        if (FT_Load_Glyph(f.v, id, FT_LOAD_TARGET_LIGHT))
          throw std::runtime_error("glyph load failed");
        native::glyph g;
        g.cp = cp;
        g.id = id;
        auto &gm = f.v->glyph->metrics;
        g.m = {px(f.v->glyph->advance.x),
               0,
               px(gm.horiBearingX),
               px(gm.horiBearingY),
               px(gm.width),
               px(gm.height)};
        FT_Fixed advance = 0;
        if (FT_Get_Advance(f.v, id, FT_LOAD_NO_HINTING | FT_LOAD_TARGET_LIGHT,
                           &advance))
          throw std::runtime_error("advance failed");
        g.m.advance_x = double(advance) / 65536;
        if (FT_Load_Glyph(f.v, id, FT_LOAD_TARGET_LIGHT) ||
            FT_Render_Glyph(f.v->glyph, FT_RENDER_MODE_NORMAL))
          throw std::runtime_error("raster failed");
        auto &b = f.v->glyph->bitmap;
        g.w = b.width;
        g.h = b.rows;
        g.bx = f.v->glyph->bitmap_left;
        g.by = f.v->glyph->bitmap_top;
        if (b.pixel_mode != FT_PIXEL_MODE_GRAY || g.w > s.width - 2)
          throw std::runtime_error("only grayscale outline glyphs supported");
        if (x + g.w + 1 > s.width) {
          x = 0;
          y += row + 1;
          row = 0;
        }
        const auto padded_height = cppux::tools::atlas_height(y, g.h);
        g.x = x;
        g.y = y;
        s.height = std::max(s.height, padded_height);
        s.pixels.resize(size_t(s.width) * s.height);
        for (uint32_t j = 0; j < g.h; ++j)
          std::copy_n(b.buffer +
                          (b.pitch >= 0 ? j : g.h - 1 - j) * std::abs(b.pitch),
                      g.w, s.pixels.begin() + size_t(y + j) * s.width + x);
        s.glyphs.push_back(g);
        x += g.w + 1;
        row = std::max(row, g.h);
      }
      if (s.glyphs.empty())
        throw std::runtime_error("font contains none of selected codepoints");
      if (FT_HAS_KERNING(f.v))
        for (auto &l : s.glyphs)
          for (auto &r : s.glyphs) {
            FT_Vector k{};
            FT_Get_Kerning(f.v, l.id, r.id, FT_KERNING_UNFITTED, &k);
            if (k.x)
              s.kern[{l.id, r.id}] = px(k.x);
          }
      d.strikes.push_back(std::move(s));
    }
    uint64_t bytes = 20 + d.family.size();
    for (auto &s : d.strikes)
      bytes += 76 + s.glyphs.size() * 56ULL + s.kern.size() * 12ULL +
               s.pixels.size();
    if (bytes > native::max_bytes)
      throw std::runtime_error("font exceeds 128 MiB; reduce charset/sizes");
    native::write(output, d);
    std::cout << "Wrote " << output << " (" << d.strikes.size()
              << " strikes)\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "gen_font: " << e.what() << "\n";
    return 1;
  }
}
