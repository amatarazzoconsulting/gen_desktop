#include "cppux/render/painter.h"
#include <cmath>

namespace cppux {

void painter::blend_px(int x,int y,uint8_t r,uint8_t g,uint8_t b,double a) {
  if (a<=0) return;
  rect c = clip_.w>0?clip_:rect{0,0,double(s_->width()),double(s_->height())};
  if (x<c.x||y<c.y||x>=c.right()||y>=c.bottom()) return;
  if (x<0||y<0||x>=s_->width()||y>=s_->height()) return;
  uint8_t* p = s_->pixels()+size_t(y)*s_->stride()+size_t(x)*4;
  if (a>1) a=1;
  p[0]=uint8_t(b*a + p[0]*(1-a));
  p[1]=uint8_t(g*a + p[1]*(1-a));
  p[2]=uint8_t(r*a + p[2]*(1-a));
  p[3]=255;
}
void painter::fill_rect(const rect& r,const color& c) {
  int x0=int(std::floor(r.x)), y0=int(std::floor(r.y));
  int x1=int(std::ceil(r.right())), y1=int(std::ceil(r.bottom()));
  for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x)
    blend_px(x,y,uint8_t(c.r()*255),uint8_t(c.g()*255),uint8_t(c.b()*255),c.a());
}
void painter::stroke_rect(const rect& r,const color& c,double w) {
  fill_rect({r.x,r.y,r.w,w},c); fill_rect({r.x,r.bottom()-w,r.w,w},c);
  fill_rect({r.x,r.y,w,r.h},c); fill_rect({r.right()-w,r.y,w,r.h},c);
}
void painter::fill_rounded(const rect& r,double rad,const color& c) {
  if (rad<=0) { fill_rect(r,c); return; }
  rad = std::min(rad, std::min(r.w,r.h)*0.5);
  int x0=int(std::floor(r.x)), y0=int(std::floor(r.y));
  int x1=int(std::ceil(r.right())), y1=int(std::ceil(r.bottom()));
  for (int y=y0;y<y1;++y) for (int x=x0;x<x1;++x) {
    double dx=0,dy=0;
    double px=x+0.5, py=y+0.5;
    if (px<r.x+rad && py<r.y+rad)      { dx=r.x+rad-px;      dy=r.y+rad-py; }
    else if (px>r.right()-rad && py<r.y+rad){ dx=px-(r.right()-rad); dy=r.y+rad-py; }
    else if (px<r.x+rad && py>r.bottom()-rad){ dx=r.x+rad-px; dy=py-(r.bottom()-rad); }
    else if (px>r.right()-rad && py>r.bottom()-rad){ dx=px-(r.right()-rad); dy=py-(r.bottom()-rad); }
    double d=std::sqrt(dx*dx+dy*dy);
    if (d<=rad) blend_px(x,y,uint8_t(c.r()*255),uint8_t(c.g()*255),uint8_t(c.b()*255),c.a());
    else if (d<rad+1) blend_px(x,y,uint8_t(c.r()*255),uint8_t(c.g()*255),uint8_t(c.b()*255),c.a()*(rad+1-d));
  }
}
void painter::blit_glyph(int x,int y,const text::glyph_bitmap& b,const color& c,
                         const text::render_options& o) {
  uint8_t cr=uint8_t(c.r()*255), cg=uint8_t(c.g()*255), cb=uint8_t(c.b()*255);
  if (b.fmt==text::glyph_format::lcd_rgb || b.fmt==text::glyph_format::bgra) {
    bool bgr = b.fmt==text::glyph_format::bgra;
    for (int j=0;j<b.height;++j) {
      const uint8_t* row=b.pixels.data()+size_t(j)*b.pitch;
      for (int i=0;i<b.width;++i) {
        double ar=row[i*3+(bgr?2:0)]/255.0, ag=row[i*3+1]/255.0, ab=row[i*3+(bgr?0:2)]/255.0;
        if (o.gamma!=1.0){ ar=std::pow(ar,1/o.gamma); ag=std::pow(ag,1/o.gamma); ab=std::pow(ab,1/o.gamma); }
        int px=x+i, py=y+j;
        rect cl = clip_.w>0?clip_:rect{0,0,double(s_->width()),double(s_->height())};
        if (px<cl.x||py<cl.y||px>=cl.right()||py>=cl.bottom()) continue;
        if (px<0||py<0||px>=s_->width()||py>=s_->height()) continue;
        uint8_t* p=s_->pixels()+size_t(py)*s_->stride()+size_t(px)*4;
        p[0]=uint8_t(cb*ab + p[0]*(1-ab));
        p[1]=uint8_t(cg*ag + p[1]*(1-ag));
        p[2]=uint8_t(cr*ar + p[2]*(1-ar));
        p[3]=255;
      }
    }
    return;
  }
  for (int j=0;j<b.height;++j) {
    const uint8_t* row=b.pixels.data()+size_t(j)*b.pitch;
    for (int i=0;i<b.width;++i) {
      double a=(row[i]/255.0)*c.a();
      if (o.gamma!=1.0) a=std::pow(a,1/o.gamma)*c.a();
      blend_px(x+i,y+j,cr,cg,cb,a);
    }
  }
}
void painter::draw_layout(const text::layout_result& L,const color& c,
                          const text::render_options& o) {
  auto& fm = text::font_manager::instance();
  for (auto& g : L.glyphs) {
    if (!g.face || g.metrics.width<=0) continue;
    text::raster_spec spec; spec.glyph_id=g.glyph_id; spec.opt=o;
    double wx,wy;
    spec.phase_x = text::quantise_phase(g.x*o.device_scale,o.subpixel,&wx)/o.device_scale;
    spec.phase_y = text::quantise_phase(g.y*o.device_scale,o.subpixel,&wy)/o.device_scale;
    auto bmp = fm.rasterize(g.face, spec);
    if (!bmp || bmp->empty()) continue;
    double dx = wx/o.device_scale + bmp->bearing_x;
    double dy = wy/o.device_scale - bmp->bearing_y;
    blit_glyph(int(std::floor(dx*o.device_scale)), int(std::floor(dy*o.device_scale)), *bmp, c, o);
  }
}
} // namespace cppux
