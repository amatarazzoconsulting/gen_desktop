#include "cppux/text/layout.h"
#include "cppux/text/utf8.h"
#include <cmath>
#include <limits>

namespace cppux::text {

// ============================================================ snapping maths
double snap_advance(double pen, double adv, advance_rounding mode, double scale) {
  const double exact = pen + adv;
  switch (mode) {
    case advance_rounding::fractional:  return exact;
    case advance_rounding::integer:     return pen + std::round(adv*scale)/scale;
    case advance_rounding::glyph_snap:  return std::round(exact*scale)/scale;
    case advance_rounding::cluster_snap:return std::round(exact*scale)/scale;
  }
  return exact;
}
double snap_baseline(double y, baseline_policy p, double scale) {
  switch (p) {
    case baseline_policy::fractional: return y;
    case baseline_policy::pixel_snap: return std::round(y*scale)/scale;
    case baseline_policy::half_pixel: return (std::floor(y*scale)+0.5)/scale;
  }
  return y;
}
double quantise_phase(double v, subpixel_grid g, double* whole) {
  double steps = g==subpixel_grid::off ? 1.0 :
                 g==subpixel_grid::quarter ? 4.0 :
                 g==subpixel_grid::third ? 3.0 : 8.0;
  double scaled = v;
  double w = std::floor(scaled);
  double frac = scaled - w;
  double q = std::round(frac*steps)/steps;
  if (q >= 1.0) { w += 1.0; q = 0.0; }
  if (g == subpixel_grid::off) { w += (q >= 0.5 ? 1.0 : 0.0); q = 0.0; }
  *whole = w;
  return q;
}

// ============================================================ internal item
namespace {
struct item {
  positioned_glyph g;
  font_face* face = nullptr;
  char32_t cp = 0;
  double advance = 0;      ///< after spacing
  bool space = false;
  bool break_before = false;
  bool break_after = false;
  bool hard_break = false;
  bool cluster_start = true;
};

double scaled_metrics(const font_metrics& m, const render_options& o) { return m.line_height(); }
} // anon

// ============================================================ main
layout_result layout_text(std::string_view utf8,
                          const std::shared_ptr<resolved_font>& rf,
                          const render_options& opt,
                          const layout_constraints& cons) {
  layout_result R;
  if (!rf || !rf->primary) return R;

  auto chars = utf8_index(utf8);
  auto runs  = font_manager::instance().shape(utf8, rf, opt);

  const double scale = opt.device_scale > 0 ? opt.device_scale : 1.0;

  // ---- 1. flatten runs into items, apply letter/word spacing & tab expansion
  std::vector<item> items;
  double space_w = rf->metrics().space_advance;
  if (space_w <= 0) space_w = opt.font_size_px * 0.28;

  for (auto& run : runs) {
    uint32_t last_cluster = 0xFFFFFFFFu;
    for (size_t k = 0; k < run.glyphs.size(); ++k) {
      const auto& g = run.glyphs[k];
      item it; it.g = g; it.face = run.face;
      it.cluster_start = (g.cluster != last_cluster);
      last_cluster = g.cluster;
      char32_t cp = g.cluster < chars.size() ? chars[g.cluster].cp : U' ';
      it.cp = cp;
      it.space = is_space(cp) && cp != U'\t';
      it.hard_break = (cp == U'\n');
      double adv = g.advance + opt.letter_spacing;
      if (it.space) adv += opt.word_spacing;
      if (cp == U'\t') adv = space_w * opt.tab_size + opt.word_spacing;
      it.advance = adv;
      it.break_after  = is_break_after(cp) || is_cjk(cp);
      it.break_before = is_cjk(cp);
      items.push_back(it);
    }
  }
  if (items.empty()) return R;

  // ---- 2. font metrics for the line box (max across all faces actually used)
  double asc = 0, desc = 0, gap = 0;
  for (auto& it : items) if (it.face) {
    auto m = it.face->metrics();
    asc  = std::max(asc,  m.ascender);
    desc = std::min(desc, m.descender);
    gap  = std::max(gap,  m.line_gap);
  }
  if (asc == 0 && desc == 0) { asc = opt.font_size_px*0.8; desc = -opt.font_size_px*0.2; }

  double natural = asc - desc + gap;
  double line_h = opt.lh_mode == line_height_mode::explicit_   ? opt.line_height
                : opt.lh_mode == line_height_mode::multiplier ? natural * opt.line_height
                : natural;
  if (line_h <= 0) line_h = natural;
  double half_leading = (line_h - (asc - desc)) * 0.5;

  // ---- 3. line breaking (greedy, UAX#14-lite)
  struct line_range { size_t b, e; double w; size_t spaces; };
  std::vector<line_range> lines;
  const double W = cons.max_width;
  size_t b = 0;
  while (b < items.size()) {
    double w = 0; size_t last_fit = b; size_t brk = size_t(-1);
    double w_at_brk = 0; size_t spaces = 0, spaces_at_brk = 0;
    size_t e = b;
    for (; e < items.size(); ++e) {
      if (items[e].hard_break) { brk = e; w_at_brk = w; spaces_at_brk = spaces; break; }
      double next = w + items[e].advance;
      bool over = (opt.wrap != wrap_mode::none) && (next > W) && (e > b);
      // Hanging punctuation: a trailing punctuation mark may sit in the margin
      // instead of forcing an early break.
      if (over && opt.hanging_punctuation && !items[e].space && is_punctuation(items[e].cp))
        over = false;
      if (over) {
        if (brk == size_t(-1)) {
          if (opt.wrap == wrap_mode::character || opt.wrap == wrap_mode::word_or_char) brk = e;
          else brk = e;                       // unbreakable word overflows
        }
        e = brk; break;
      }
      w = next; last_fit = e + 1;
      if (items[e].space) ++spaces;
      bool opportunity;
      if (opt.wrap == wrap_mode::character) {
        opportunity = true;              // every glyph is a break point
      } else {
        opportunity = items[e].break_after ||
                      (e+1 < items.size() && items[e+1].break_before);
      }
      if (opportunity) { brk = e + 1; w_at_brk = w; spaces_at_brk = spaces; }
    }
    if (e >= items.size()) { e = items.size(); w_at_brk = w; spaces_at_brk = spaces; }
    bool hard = (e < items.size() && items[e].hard_break);

    // trailing spaces hang: they do not count toward the visible line width
    size_t ve = e; double vw = (brk != size_t(-1) && !hard) ? w_at_brk : w;
    while (ve > b && items[ve-1].space) { --ve; vw -= items[ve-1].advance; }
    // Hanging punctuation does not contribute to the visible line width, so it
    // can be pushed into the margin without affecting centring or justification.
    if (opt.hanging_punctuation)
      while (ve > b && !items[ve-1].space && is_punctuation(items[ve-1].cp)) {
        vw -= items[ve-1].advance; --ve;
      }
    if (ve == b) { ve = e; vw = w; }          // all-space line: keep as-is

    lines.push_back({b, e, vw, spaces_at_brk});
    if (hard) e += 1;
    b = e;
    if (opt.max_lines > 0 && int(lines.size()) >= opt.max_lines && b < items.size()) {
      R.truncated = true; break;
    }
    if (lines.size() > 100000) break;         // pathological guard
  }

  // ---- 4. per-line placement
  double cursor_y = cons.origin.y;
  double max_w = 0;

  for (size_t li = 0; li < lines.size(); ++li) {
    auto& L = lines[li];
    line_box box;
    box.begin = R.glyphs.size();
    box.ascent = asc; box.descent = desc; box.top = cursor_y; box.height = line_h;

    double baseline = cursor_y + half_leading + asc;
    baseline = snap_baseline(baseline, opt.baseline, scale);
    box.baseline = baseline;

    // justification
    bool last_line = (li + 1 == lines.size());
    double extra = 0;
    size_t nspace = 0;
    for (size_t i = L.b; i < L.e; ++i) if (items[i].space) ++nspace;
    if (opt.align == text_align::justify && !last_line && nspace > 0 && W < 1e8) {
      extra = (W - L.w) / double(nspace);
      box.justified = true;
    }

    double line_w = L.w + extra * double(nspace);
    double start_x = cons.origin.x;
    if (opt.align == text_align::center) start_x += (W - line_w) * 0.5;
    else if (opt.align == text_align::right) start_x += (W - line_w);
    if (W >= 1e8 && opt.align != text_align::left) start_x = cons.origin.x;

    // optical margin: let leading punctuation hang by its left side bearing
    if (opt.optical_margin && L.b < L.e && is_punctuation(items[L.b].cp))
      start_x -= items[L.b].g.metrics.bearing_x * 0.5;

    double pen = start_x;
    uint32_t prev_cluster = 0xFFFFFFFFu;
    for (size_t i = L.b; i < L.e; ++i) {
      auto& it = items[i];
      if (it.hard_break) continue;

      double gx = pen + it.g.x_offset;
      double gy = baseline + it.g.y_offset;

      placed_glyph pg;
      pg.glyph_id = it.g.glyph_id; pg.face = it.face;
      pg.cluster  = it.g.cluster;  pg.metrics = it.g.metrics;
      pg.advance  = it.advance;

      double whole_x, whole_y;
      if (opt.snap_glyph_origin) {
        pg.phase_x = quantise_phase(gx * scale, opt.subpixel, &whole_x) / scale;
        pg.phase_y = quantise_phase(gy * scale, opt.subpixel, &whole_y) / scale;
        pg.x = whole_x / scale + pg.phase_x;
        pg.y = whole_y / scale + pg.phase_y;
      } else { pg.x = gx; pg.y = gy; }

      R.glyphs.push_back(pg);

      double adv = it.advance + (it.space ? extra : 0.0);
      // Cluster rounding only snaps at cluster boundaries, otherwise keeps exact pen.
      advance_rounding mode = opt.rounding;
      if (mode == advance_rounding::cluster_snap) {
        bool next_starts = (i+1 < L.e) && items[i+1].cluster_start;
        if (!next_starts) mode = advance_rounding::fractional;
      }
      pen = snap_advance(pen, adv, mode, scale);
    }
    box.end = R.glyphs.size();
    box.x = start_x; box.width = line_w;
    max_w = std::max(max_w, line_w);
    R.lines.push_back(box);
    if (li == 0) R.first_baseline = baseline;
    cursor_y += line_h + opt.paragraph_spacing;
  }

  R.width = max_w;
  R.height = cursor_y - cons.origin.y;

  // ---- 5. vertical alignment inside the constraint box
  if (opt.valign != vertical_align::top && cons.max_height < 1e8) {
    double dy = opt.valign == vertical_align::middle ? (cons.max_height - R.height)*0.5
              : opt.valign == vertical_align::bottom ? (cons.max_height - R.height) : 0.0;
    if (dy != 0) {
      dy = snap_baseline(dy, opt.baseline, scale);
      for (auto& g : R.glyphs) g.y += dy;
      for (auto& l : R.lines) { l.baseline += dy; l.top += dy; }
      R.first_baseline += dy;
    }
  }

  // ---- 6. ellipsis (end, middle or start)
  if (R.truncated && opt.overflow != overflow_mode::clip && !R.lines.empty()) {
    auto& last = R.lines.back();
    const std::string ell = "\xE2\x80\xA6";
    auto eruns = font_manager::instance().shape(ell, rf, opt);
    std::vector<placed_glyph> ell_glyphs;
    double ew = 0;
    for (auto& r : eruns) for (auto& g : r.glyphs) {
      placed_glyph pg; pg.glyph_id=g.glyph_id; pg.face=r.face; pg.metrics=g.metrics;
      pg.advance=g.advance; pg.cluster=g.cluster;
      ell_glyphs.push_back(pg); ew += g.advance;
    }

    const size_t lb = last.begin, le = last.end;
    const double base_x = last.x, base_y = last.baseline;
    const double avail = std::max(0.0, W - ew);
    std::vector<placed_glyph> out;

    if (opt.overflow == overflow_mode::ellipsis_end) {
      size_t end = le;
      while (end > lb && (R.glyphs[end-1].x + R.glyphs[end-1].advance) > cons.origin.x + W - ew)
        --end;
      for (size_t i = lb; i < end; ++i) out.push_back(R.glyphs[i]);
      double px = end > lb ? out.back().x + out.back().advance : base_x;
      for (auto g : ell_glyphs) { g.x = px; g.y = base_y; px += g.advance; out.push_back(g); }
    } else if (opt.overflow == overflow_mode::ellipsis_start) {
      size_t ts = le; double tw = 0;
      while (ts > lb && tw + R.glyphs[ts-1].advance <= avail) {
        tw += R.glyphs[ts-1].advance; --ts;
      }
      double px = base_x;
      for (auto g : ell_glyphs) { g.x = px; g.y = base_y; px += g.advance; out.push_back(g); }
      double delta = (ts < le) ? px - R.glyphs[ts].x : 0.0;
      for (size_t i = ts; i < le; ++i) { auto g = R.glyphs[i]; g.x += delta; out.push_back(g); }
    } else {                                  // ellipsis_middle: keep head + tail
      size_t hs = lb; double hw = 0;
      const double head_budget = avail * 0.5;
      while (hs < le && hw + R.glyphs[hs].advance <= head_budget) {
        hw += R.glyphs[hs].advance; ++hs;
      }
      size_t ts = le; double tw = 0;
      while (ts > hs && tw + R.glyphs[ts-1].advance <= avail - hw) {
        tw += R.glyphs[ts-1].advance; --ts;
      }
      for (size_t i = lb; i < hs; ++i) out.push_back(R.glyphs[i]);
      double px = base_x + hw;
      for (auto g : ell_glyphs) { g.x = px; g.y = base_y; px += g.advance; out.push_back(g); }
      double delta = (ts < le) ? px - R.glyphs[ts].x : 0.0;
      for (size_t i = ts; i < le; ++i) { auto g = R.glyphs[i]; g.x += delta; out.push_back(g); }
    }

    R.glyphs.erase(R.glyphs.begin() + std::ptrdiff_t(lb), R.glyphs.begin() + std::ptrdiff_t(le));
    R.glyphs.insert(R.glyphs.begin() + std::ptrdiff_t(lb), out.begin(), out.end());
    last.end = lb + out.size();
  }
  return R;
}

rect layout_result::ink_bounds() const {
  if (glyphs.empty()) return {};
  double x0=1e18,y0=1e18,x1=-1e18,y1=-1e18;
  for (auto& g : glyphs) {
    if (g.metrics.width<=0) continue;
    x0=std::min(x0,g.x+g.metrics.bearing_x);
    y0=std::min(y0,g.y-g.metrics.bearing_y);
    x1=std::max(x1,g.x+g.metrics.bearing_x+g.metrics.width);
    y1=std::max(y1,g.y-g.metrics.bearing_y+g.metrics.height);
  }
  if (x0>x1) return {};
  return {x0,y0,x1-x0,y1-y0};
}

} // namespace cppux::text
