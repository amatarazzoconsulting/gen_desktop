#include "../text/native_data.h"
#include "cppux/text/native_font.h"
namespace cppux::text {
namespace {
class native_face final : public font_face {
  native::data data_;
  double size_;

public:
  native_face(native::data d, double size) : data_(std::move(d)), size_(size) {}
  std::string backend() const override { return "native"; }
  std::string family() const override { return data_.family; }
  font_metrics metrics() const override {
    auto &s = native::nearest(data_, size_);
    auto m = s.metrics;
    native::metric_values(m, [&](double &v) { v *= size_ / s.size; });
    m.units_per_em = s.metrics.units_per_em;
    return m;
  }
  font_capabilities capabilities() const override {
    font_capabilities c;
    c.lcd = false;
    c.kerning_pairs = true;
    return c;
  }
  uint32_t glyph_index(char32_t cp) const override {
    const auto &gs = data_.strikes.front().glyphs;
    auto it = std::lower_bound(
        gs.begin(), gs.end(), uint32_t(cp),
        [](const native::glyph &g, uint32_t v) { return g.cp < v; });
    return it != gs.end() && it->cp == uint32_t(cp) ? it->id : 0;
  }
  bool has_codepoint(char32_t cp) const override {
    return glyph_index(cp) != 0;
  }
  glyph_metrics measure(uint32_t id, const render_options &o) const override {
    auto &s = native::nearest(data_, o.font_size_px);
    auto *g = s.find(id);
    if (!g)
      return {};
    auto copy = *g;
    native::glyph_values(copy,
                         [&](double &v) { v *= o.font_size_px / s.size; });
    if (o.rounding == advance_rounding::integer)
      copy.m.advance_x = std::round(copy.m.advance_x);
    return copy.m;
  }
  double kerning(uint32_t l, uint32_t r,
                 const render_options &o) const override {
    if (o.kerning == kerning_mode::none)
      return 0;
    auto &s = native::nearest(data_, o.font_size_px);
    auto it = s.kern.find({l, r});
    return it == s.kern.end() ? 0 : it->second * o.font_size_px / s.size;
  }
  bool rasterize(const raster_spec &spec, glyph_bitmap &out) override {
    double px = spec.opt.font_size_px * spec.opt.device_scale;
    if (!std::isfinite(spec.phase_x) || !std::isfinite(spec.phase_y) ||
        std::abs(spec.phase_x) > 1 || std::abs(spec.phase_y) > 1)
      return false;
    if (!std::isfinite(px) || px <= 0 || px > 4096 ||
        !std::isfinite(spec.opt.gamma) || spec.opt.gamma <= 0)
      return false;
    auto &s = native::nearest(data_, px);
    auto *g = s.find(spec.glyph_id);
    if (!g)
      return false;
    double scale = px / s.size;
    out = {};
    // Include translated edge coverage rather than clipping the final
    // row/column.
    int left = int(std::floor(spec.phase_x)),
        top = int(std::floor(spec.phase_y));
    out.width = g->w ? int(std::ceil(g->w * scale + spec.phase_x)) - left : 0;
    out.height = g->h ? int(std::ceil(g->h * scale + spec.phase_y)) - top : 0;
    out.pitch = out.width;
    out.bearing_x = g->bx * scale + left;
    out.bearing_y = g->by * scale - top;
    if (uint64_t(out.width) * out.height > native::max_bytes)
      return false;
    out.pixels.resize(size_t(out.width) * out.height);
    auto sample = [&](int x, int y) -> double {
      if (x < 0 || y < 0 || x >= int(g->w) || y >= int(g->h))
        return 0;
      return s.pixels[size_t(g->y + y) * s.width + g->x + x];
    };
    for (int y = 0; y < out.height; ++y)
      for (int x = 0; x < out.width; ++x) {
        double sx = (x + left + .5 - spec.phase_x) / scale - .5,
               sy = (y + top + .5 - spec.phase_y) / scale - .5;
        int ix = int(std::floor(sx)), iy = int(std::floor(sy));
        double fx = sx - ix, fy = sy - iy;
        double v =
            (sample(ix, iy) * (1 - fx) + sample(ix + 1, iy) * fx) * (1 - fy) +
            (sample(ix, iy + 1) * (1 - fx) + sample(ix + 1, iy + 1) * fx) * fy;
        v = 255 * std::pow(v / 255, 1 / spec.opt.gamma);
        out.pixels[size_t(y) * out.width + x] = spec.opt.aa == antialias::none
                                                    ? (v >= 128 ? 255 : 0)
                                                    : uint8_t(std::lround(v));
      }
    return true;
  }
};
class native_backend final : public font_backend {
public:
  std::string name() const override { return "native"; }
  std::shared_ptr<font_face> open(const font_request &r,
                                  std::string *e) override {
    if (r.file.size() < 4 || r.file.substr(r.file.size() - 4) != ".cxf")
      return nullptr;
    return open_native_font(r, e);
  }
};
} // namespace
std::shared_ptr<font_face> open_native_font(const font_request &r,
                                            std::string *e) {
  try {
    if (!std::isfinite(r.size_px) || r.size_px <= 0 || r.size_px > 4096)
      throw std::runtime_error("invalid size");
    return std::make_shared<native_face>(native::read(r.file), r.size_px);
  } catch (const std::exception &ex) {
    if (e)
      *e = ex.what();
    return nullptr;
  }
}
} // namespace cppux::text
namespace cppux {
void register_backend_native_font() {
  text::font_registry::instance().add(
      {"native", 100, [] { return true; },
       [] { return std::make_unique<text::native_backend>(); },
       "Dependency-free native A8 strikes"});
}
} // namespace cppux
