#pragma once
#include "../backend/device.h"
#include "../text/layout.h"

namespace cppux {
class CPPUX_API painter {
public:
  explicit painter(surface* s) : s_(s) {}
  void push_clip(const rect& r) { clip_ = clip_.w>0 ? clip_.intersect(r) : r; }
  void pop_clip() { clip_ = {0,0,double(s_->width()),double(s_->height())}; }
  void fill_rect(const rect&, const color&);
  void stroke_rect(const rect&, const color&, double width=1);
  void fill_rounded(const rect&, double radius, const color&);
  void draw_layout(const text::layout_result&, const color&, const text::render_options&);
  void blit_glyph(int x,int y,const text::glyph_bitmap&,const color&,const text::render_options&);
  surface* target() const { return s_; }
private:
  surface* s_; rect clip_{0,0,0,0};
  void blend_px(int x,int y,uint8_t r,uint8_t g,uint8_t b,double a);
};
} // namespace cppux
