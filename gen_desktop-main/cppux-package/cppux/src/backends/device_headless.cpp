#include "cppux/backend/device.h"
#include <cstdio>

namespace cppux {

void surface::fill(const color& c) {
  const auto byte = [](double v) {
    return static_cast<uint8_t>(std::lround(std::max(0.0, std::min(1.0, v)) * 255.0));
  };
  const uint8_t r=byte(c.r()), g=byte(c.g()), b=byte(c.b()), a=byte(c.a());
  for (int y=0;y<height();++y) {
    uint8_t* row = pixels()+size_t(y)*stride();
    for (int x=0;x<width();++x) {
      if (format()==pixel_format::a8) { row[x]=a; continue; }
      uint8_t* px=row+size_t(x)*4;
      if (format()==pixel_format::rgba8888) { px[0]=r; px[1]=g; px[2]=b; px[3]=a; }
      else { px[0]=b; px[1]=g; px[2]=r; px[3]=a; }
    }
  }
}

namespace {
class mem_surface : public surface {
  int w_,h_; std::vector<uint8_t> px_;
public:
  mem_surface(int w,int h):w_(w),h_(h),px_(size_t(w)*h*4,0xFF){}
  int width() const override {return w_;} int height() const override {return h_;}
  int stride() const override {return w_*4;} uint8_t* pixels() override {return px_.data();}
};
class headless_window : public device_window {
  mem_surface s_; std::deque<serialized_event> injected_; bool open_=true; std::string title_;
public:
  headless_window(int w,int h):s_(w,h){}
  surface* get_surface() override {return &s_;}
  void present(const rect*) override {}
  void set_title(const std::string& t) override {title_=t;}
  void resize(int w,int h) override { s_ = mem_surface(w,h);
    serialized_event e; e.type=event_type::resize; e.width=w; e.height=h; injected_.push_back(e); }
  void show(bool) override {}
  bool pump(std::deque<serialized_event>& out) override {
    while(!injected_.empty()){ out.push_back(injected_.front()); injected_.pop_front(); }
    return open_;
  }
  void inject(const serialized_event& e){ injected_.push_back(e); }
  void close(){ open_=false; }
  bool save_ppm(const char* path) const {
    FILE* f=fopen(path,"wb"); if(!f) return false;
    fprintf(f,"P6\n%d %d\n255\n", s_.width(), s_.height());
    for (int y=0;y<s_.height();++y) {
      const uint8_t* row = const_cast<mem_surface&>(s_).pixels()+size_t(y)*s_.stride();
      for (int x=0;x<s_.width();++x){ fputc(row[x*4+2],f); fputc(row[x*4+1],f); fputc(row[x*4+0],f); }
    }
    fclose(f); return true;
  }
};
class headless_device : public device_backend {
public:
  std::string name() const override {return "headless";}
  bool headless() const override {return true;}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    return std::make_unique<headless_window>(d.width,d.height);
  }
};
} // anon

headless_window* as_headless(device_window* w){ return dynamic_cast<headless_window*>(w); }

void register_backend_headless_device() {
  device_registry::instance().add({
    "headless", 0, []{ return true; },
    []{ return std::make_unique<headless_device>(); },
    "In-memory framebuffer for tests / CI / offscreen rendering"
  });
}
} // namespace cppux

bool cppux_save_headless(cppux::device_window* w, const char* path) {
  if (!w || !path) return false;
  auto* h = cppux::as_headless(w);
  return h && h->save_ppm(path);
}
