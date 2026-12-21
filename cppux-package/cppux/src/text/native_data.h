// CPPUX native font v1: explicit little-endian encoding, never native structs.
#pragma once
#include "cppux/text/font.h"
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
namespace cppux::text::native {
constexpr uint32_t version = 1, max_bytes = 128 * 1024 * 1024;
struct glyph {
  uint32_t cp = 0, id = 0, x = 0, y = 0, w = 0, h = 0;
  glyph_metrics m;
  double bx = 0, by = 0;
};
struct strike {
  uint32_t size = 0, width = 0, height = 0;
  font_metrics metrics;
  std::vector<glyph> glyphs;
  std::map<uint32_t, size_t> by_id; // runtime-only index, never serialized
  std::map<std::pair<uint32_t, uint32_t>, double> kern;
  std::vector<uint8_t> pixels;
  const glyph *find(uint32_t id) const {
    auto it = by_id.find(id);
    return it == by_id.end() ? nullptr : &glyphs[it->second];
  }
};
struct data {
  std::string family;
  std::vector<strike> strikes;
};
inline void metric_values(font_metrics &m,
                          const std::function<void(double &)> &f) {
  f(m.units_per_em);
  f(m.ascender);
  f(m.descender);
  f(m.line_gap);
  f(m.x_height);
  f(m.cap_height);
  f(m.underline_pos);
  f(m.underline_thickness);
  f(m.strikeout_pos);
  f(m.strikeout_thickness);
  f(m.space_advance);
  f(m.avg_advance);
  f(m.max_advance);
}
inline void glyph_values(glyph &g, const std::function<void(double &)> &f) {
  f(g.m.advance_x);
  f(g.m.advance_y);
  f(g.m.bearing_x);
  f(g.m.bearing_y);
  f(g.m.width);
  f(g.m.height);
  f(g.bx);
  f(g.by);
}
inline void write(const std::string &path, data d) {
  std::ofstream out(path, std::ios::binary);
  auto u = [&](uint32_t n) {
    for (int i = 0; i < 4; ++i)
      out.put(char(n >> (8 * i)));
  };
  auto fixed = [&](double &n) {
    if (!std::isfinite(n) || std::abs(n) > 33554431)
      throw std::runtime_error("metric overflow");
    u(uint32_t(int32_t(std::llround(n * 64))));
  };
  out.write("CXFONT\r\n", 8);
  u(version);
  u(uint32_t(d.family.size()));
  u(uint32_t(d.strikes.size()));
  out.write(d.family.data(), std::streamsize(d.family.size()));
  for (auto &s : d.strikes) {
    u(s.size);
    u(s.width);
    u(s.height);
    u(uint32_t(s.glyphs.size()));
    u(uint32_t(s.kern.size()));
    metric_values(s.metrics, fixed);
    u(s.metrics.fixed_pitch ? 1 : 0);
    for (auto &g : s.glyphs) {
      u(g.cp);
      u(g.id);
      u(g.x);
      u(g.y);
      u(g.w);
      u(g.h);
      glyph_values(g, fixed);
    }
    for (auto &k : s.kern) {
      u(k.first.first);
      u(k.first.second);
      fixed(k.second);
    }
    out.write(reinterpret_cast<const char *>(s.pixels.data()),
              std::streamsize(s.pixels.size()));
  }
  if (!out)
    throw std::runtime_error("cannot write " + path);
}
inline data read(const std::string &path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in || in.tellg() < 20 || in.tellg() > max_bytes)
    throw std::runtime_error("invalid native font length");
  std::vector<uint8_t> b(size_t(in.tellg()));
  in.seekg(0);
  in.read(reinterpret_cast<char *>(b.data()), std::streamsize(b.size()));
  if (!in || std::string(b.begin(), b.begin() + 8) != "CXFONT\r\n")
    throw std::runtime_error("invalid native font magic");
  size_t pos = 8;
  auto u = [&]() -> uint32_t {
    if (b.size() - pos < 4)
      throw std::runtime_error("truncated native font");
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i)
      v |= uint32_t(b[pos++]) << (8 * i);
    return v;
  };
  auto fixed = [&](double &n) {
    uint32_t v = u();
    n = double(v <= 0x7fffffffU ? int64_t(v) : int64_t(v) - 0x100000000LL) / 64;
  };
  if (u() != version)
    throw std::runtime_error("unsupported native font version");
  auto len = u(), ns = u();
  if (!len || len > 4096 || len > b.size() - pos || !ns || ns > 64)
    throw std::runtime_error("invalid font header");
  data d;
  d.family.assign(b.begin() + pos, b.begin() + pos + len);
  pos += len;
  uint32_t previous_size = 0;
  for (uint32_t i = 0; i < ns; ++i) {
    strike s;
    s.size = u();
    s.width = u();
    s.height = u();
    auto ng = u(), nk = u();
    if (s.size <= previous_size || s.size > 512 || !s.width || s.width > 8192 ||
        !s.height || s.height > 8192 || !ng || ng > 65536 || nk > 1048576)
      throw std::runtime_error("invalid strike");
    previous_size = s.size;
    uint64_t required =
        56ULL + ng * 56ULL + nk * 12ULL + uint64_t(s.width) * s.height;
    if (required > b.size() - pos)
      throw std::runtime_error("truncated strike");
    metric_values(s.metrics, fixed);
    auto pitch = u();
    if (s.metrics.units_per_em <= 0 || s.metrics.line_height() <= 0)
      throw std::runtime_error("invalid metrics");
    if (pitch > 1)
      throw std::runtime_error("invalid fixed pitch");
    s.metrics.fixed_pitch = pitch;
    uint32_t prev = 0;
    for (uint32_t j = 0; j < ng; ++j) {
      glyph g;
      g.cp = u();
      g.id = u();
      g.x = u();
      g.y = u();
      g.w = u();
      g.h = u();
      glyph_values(g, fixed);
      if ((j && g.cp <= prev) || g.cp > 0x10ffff ||
          (g.cp >= 0xd800 && g.cp <= 0xdfff) || g.x > s.width ||
          g.y > s.height || g.w > s.width - g.x || g.h > s.height - g.y ||
          g.m.width < 0 || g.m.height < 0)
        throw std::runtime_error("invalid glyph");
      if (!g.id)
        throw std::runtime_error("zero glyph id");
      prev = g.cp;
      s.by_id.emplace(g.id, s.glyphs.size());
      s.glyphs.push_back(g);
    }
    for (uint32_t j = 0; j < nk; ++j) {
      auto l = u(), r = u();
      double v;
      fixed(v);
      if (!s.find(l) || !s.find(r) ||
          !s.kern.emplace(std::make_pair(l, r), v).second)
        throw std::runtime_error("invalid kerning");
    }
    auto count = size_t(s.width) * s.height;
    s.pixels.assign(b.begin() + pos, b.begin() + pos + count);
    pos += count;
    if (!d.strikes.empty()) {
      const auto &previous = d.strikes.front().glyphs;
      if (previous.size() != s.glyphs.size())
        throw std::runtime_error("inconsistent strike coverage");
      for (size_t k = 0; k < previous.size(); ++k)
        if (previous[k].cp != s.glyphs[k].cp ||
            previous[k].id != s.glyphs[k].id)
          throw std::runtime_error("inconsistent cmap");
    }
    d.strikes.push_back(std::move(s));
  }
  if (pos != b.size())
    throw std::runtime_error("trailing native font bytes");
  return d;
}
inline const strike &nearest(const data &d, double px) {
  auto *best = &d.strikes.front();
  for (auto &s : d.strikes)
    if (std::abs(s.size - px) < std::abs(best->size - px))
      best = &s;
  return *best;
}
} // namespace cppux::text::native
