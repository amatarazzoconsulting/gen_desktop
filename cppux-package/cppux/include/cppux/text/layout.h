/** @file layout.h @brief Line breaking + glyph placement with explicit rounding policy. MIT. */
#pragma once
#include "font_manager.h"

namespace cppux::text {

struct layout_constraints {
  double max_width  = 1e9;
  double max_height = 1e9;
  rect   origin{0,0,0,0};        ///< x,y = top-left of the text box
};

struct placed_glyph {
  uint32_t glyph_id = 0;
  font_face* face = nullptr;
  double x = 0, y = 0;           ///< pen origin ON the baseline, DIPs
  double phase_x = 0, phase_y = 0;
  double advance = 0;
  uint32_t cluster = 0;
  glyph_metrics metrics;
};

struct line_box {
  double x = 0, baseline = 0, width = 0;
  double ascent = 0, descent = 0, top = 0, height = 0;
  size_t begin = 0, end = 0;     ///< index range into placed_glyph[]
  bool   justified = false;
};

struct layout_result {
  std::vector<placed_glyph> glyphs;
  std::vector<line_box> lines;
  double width = 0, height = 0;
  double first_baseline = 0;
  bool   truncated = false;
  rect   ink_bounds() const;
};

CPPUX_API layout_result layout_text(std::string_view utf8,
                                    const std::shared_ptr<resolved_font>&,
                                    const render_options&,
                                    const layout_constraints& = {});

/// Snapping helpers — exposed because they are unit-tested directly.
CPPUX_API double snap_advance(double pen, double adv, advance_rounding, double scale);
CPPUX_API double snap_baseline(double y, baseline_policy, double scale);
CPPUX_API double quantise_phase(double v, subpixel_grid, double* whole);

} // namespace cppux::text
