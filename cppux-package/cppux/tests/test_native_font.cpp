#include "../src/text/native_data.h"
#include "cppux.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace cppux;
using namespace cppux::text;
void check(bool b, const char *m) {
  if (!b)
    throw std::runtime_error(m);
}
struct buffer : surface {
  int w = 720, h = 210;
  std::vector<uint8_t> bytes = std::vector<uint8_t>(size_t(w) * h * 4, 255);
  int width() const override { return w; }
  int height() const override { return h; }
  int stride() const override { return w * 4; }
  uint8_t *pixels() override { return bytes.data(); }
};
buffer render(std::shared_ptr<resolved_font> font, double size,
              const std::string &text) {
  buffer out;
  painter pen(&out);
  render_options o;
  o.font_size_px = size;
  o.shaping = false;
  o.subpixel = subpixel_grid::off;
  auto runs = font_manager::instance().shape(text, font, o);
  double x = 18;
  for (auto &r : runs)
    for (auto &g : r.glyphs) {
      raster_spec spec;
      spec.glyph_id = g.glyph_id;
      spec.opt = o;
      glyph_bitmap b;
      check(r.face->rasterize(spec, b), "render raster");
      pen.blit_glyph(int(std::floor(x + b.bearing_x)), int(70 - b.bearing_y), b,
                     {.08, .12, .20, 1}, o);
      x += g.advance;
    }
  return out;
}
int main(int argc, char **argv) {
  try {
    check(argc >= 3,
          "usage: test_native_font font.cxf reference.ttf [out.ppm]");
    register_all_backends();
    auto &fm = font_manager::instance();
    font_request req;
    req.file = argv[1];
    req.size_px = 16;
    std::string error;
    auto face = open_native_font(req, &error);
    check(bool(face), error.c_str());
    check(face->backend() == "native", "backend identity");
    auto data = native::read(argv[1]);
    check(data.strikes.size() == 3, "strikes round-trip");
    render_options o;
    o.font_size_px = 16;
    o.shaping = false;
    auto &strike = data.strikes[1];
    check(face->metrics().ascender == strike.metrics.ascender,
          "ascender round-trip");
    check(face->metrics().descender == strike.metrics.descender,
          "descender round-trip");
    for (auto &g : strike.glyphs) {
      check(face->has_codepoint(g.cp) && face->glyph_index(g.cp) == g.id,
            "cmap round-trip");
      auto m = face->measure(g.id, o);
      check(m.advance_x == g.m.advance_x && m.bearing_y == g.m.bearing_y,
            "metrics round-trip");
      raster_spec spec;
      spec.glyph_id = g.id;
      spec.opt = o;
      glyph_bitmap b;
      check(face->rasterize(spec, b), "glyph raster");
      check(b.width == int(g.w) && b.height == int(g.h), "glyph dimensions");
      for (uint32_t y = 0; y < g.h; ++y)
        for (uint32_t x = 0; x < g.w; ++x)
          check(b.pixels[size_t(y) * b.pitch + x] ==
                    strike.pixels[size_t(g.y + y) * strike.width + g.x + x],
                "atlas round-trip");
    }
    check(!face->has_codepoint(0x4e2d), "missing glyph");
    auto a = face->glyph_index(U'A'), v = face->glyph_index(U'V');
    check(face->kerning(a, v, o) < 0, "AV kerning");
    o.font_size_px = 20;
    check(face->measure(a, o).advance_x > 0, "intermediate size");
    raster_spec scaled;
    scaled.glyph_id = a;
    scaled.opt = o;
    scaled.opt.device_scale = 2;
    glyph_bitmap b;
    check(face->rasterize(scaled, b) && b.width > 0, "HiDPI raster");
    scaled.opt.font_size_px = std::numeric_limits<double>::infinity();
    check(!face->rasterize(scaled, b), "reject invalid raster size");
    check(fm.load_font_file(argv[1], "desktop"), "load alias");
    font_request alias;
    alias.families = {"desktop"};
    alias.size_px = 32;
    auto aliased = fm.resolve(alias);
    check(aliased->primary->backend() == "native", "alias selection");
    check(aliased->metrics().ascender > face->metrics().ascender * 1.5,
          "alias must reopen at requested size");
    auto rf = fm.resolve(req);
    check(rf->primary->backend() == "native", "explicit path selection");
    check(rf->face_for(0x4e2d) != nullptr, "fallback chain retained");
    raster_spec phased;
    phased.glyph_id = a;
    phased.opt.font_size_px = 16;
    glyph_bitmap unshifted, shifted;
    check(face->rasterize(phased, unshifted), "zero phase");
    phased.phase_x = .5;
    phased.phase_y = .5;
    check(face->rasterize(phased, shifted), "fractional phase");
    check(shifted.width == unshifted.width + 1 &&
              shifted.height == unshifted.height + 1,
          "phase must preserve translated edges");
    auto ink = [](const glyph_bitmap &b) {
      uint64_t sum = 0;
      for (auto v : b.pixels)
        sum += v;
      return double(sum);
    };
    check(std::abs(ink(shifted) - ink(unshifted)) < shifted.pixels.size(),
          "phase conserves glyph coverage");
    raster_spec cached;
    cached.glyph_id = a;
    cached.opt.font_size_px = 16;
    auto first = fm.rasterize(rf->primary.get(), cached);
    auto second = fm.rasterize(aliased->primary.get(), cached);
    check(first && second && first.get() != second.get(),
          "glyph caches must be isolated by face");
    check(!fm.load_font_file("/missing/invalid.cxf", "bad"),
          "bad path cannot become builtin alias");
    // Public layout/painter integration, not only direct glyph blits.
    buffer integrated;
    painter integration_pen(&integrated);
    render_options integration_options;
    integration_options.font_size_px = 16;
    integration_options.shaping = false;
    auto laid_out = layout_text("Native layout AV", rf, integration_options);
    check(!laid_out.glyphs.empty(), "native layout");
    integration_pen.draw_layout(laid_out, {0, 0, 0, 1}, integration_options);
    check(std::count_if(integrated.bytes.begin(), integrated.bytes.end(),
                        [](uint8_t v) { return v != 255; }) > 100,
          "public painter draws native text");
    auto image =
        render(rf, 16, "AVATAR To Wa - native font / title bar 0123456789");
    if (auto *ft = fm.find_backend("freetype")) {
      font_request ref;
      ref.file = argv[2];
      ref.size_px = 16;
      auto f = ft->open(ref, &error);
      check(bool(f), "reference FreeType open");
      check(std::abs(f->metrics().ascender - face->metrics().ascender) < .02,
            "FreeType ascender tolerance");
      for (auto &g : strike.glyphs)
        check(std::abs(f->measure(g.id, render_options{}).advance_x -
                       g.m.advance_x) <= 1.0 / 64,
              "FreeType advance tolerance");
      auto reference = std::make_shared<resolved_font>();
      reference->primary = f;
      auto expected = render(
          reference, 16, "AVATAR To Wa - native font / title bar 0123456789");
      double difference = 0;
      for (size_t i = 0; i < image.bytes.size(); ++i)
        difference += std::abs(int(image.bytes[i]) - int(expected.bytes[i]));
      difference /= image.bytes.size();
      std::cout << "Offscreen native/FreeType mean absolute channel error: "
                << difference << " (limit 0.5)\n";
      check(difference <= .5, "offscreen FreeType tolerance");
    } else
      std::cout << "FreeType runtime disabled: comparison skipped; native-only "
                   "rendering verified\n";
    // Always execute validations (not assert): release builds test them too.
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
    auto bad = std::string(argv[1]) + ".bad";
    font_request invalid = req;
    invalid.file = bad;
    auto reject = [&](const std::vector<char> &content) {
      std::ofstream f(bad, std::ios::binary);
      f.write(content.data(), content.size());
      f.close();
      check(!open_native_font(invalid), "reject malformed font");
    };
    reject(std::vector<char>(bytes.begin(), bytes.begin() + 19));
    // Corrupt first strike atlas width and first glyph rectangle.
    auto write_u32 = [](std::vector<char> &b, size_t at, uint32_t v) {
      for (int i = 0; i < 4; ++i)
        b[at + i] = char(v >> (8 * i));
    };
    size_t first_strike = 20 + data.family.size();
    auto malformed = bytes;
    write_u32(malformed, first_strike + 4, 0xffffffff);
    reject(malformed);
    malformed = bytes;
    write_u32(malformed, first_strike + 20 + 56 + 8, 0xffffffff);
    reject(malformed);
    auto corrupt = bytes;
    corrupt[8] = 2;
    reject(corrupt);
    corrupt = bytes;
    corrupt.push_back(0);
    reject(corrupt);
    corrupt = bytes;
    corrupt[16] = 127;
    reject(corrupt);
    corrupt = bytes;
    corrupt.resize(corrupt.size() - 1);
    reject(corrupt);
    std::remove(bad.c_str());
    if (argc > 3) {
      // PPM proof comes from the same native-only face and software painter.
      auto proof = render(aliased, 32, "Native cppux fonts: AVATAR 0123");
      std::ofstream out(argv[3], std::ios::binary);
      out << "P6\n" << proof.w << " " << proof.h << "\n255\n";
      for (size_t i = 0; i < proof.bytes.size(); i += 4) {
        out.put(char(proof.bytes[i + 2]));
        out.put(char(proof.bytes[i + 1]));
        out.put(char(proof.bytes[i]));
      }
    }
    std::cout << "Native font metrics, cmap, atlas, kerning, scaling, "
                 "selection, malformed input: PASS\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
