/** Demonstrates the extension point: a brand-new output device with zero
 *  changes to the framework. Here: a device that writes ANSI art to stdout. */
#include "cppux.h"
#include <iostream>
using namespace cppux;

namespace {
class console_surface : public surface {
  int w_,h_; std::vector<uint8_t> px_;
public:
  console_surface(int w,int h):w_(w),h_(h),px_(size_t(w)*h*4,0xFF){}
  int width() const override{return w_;} int height() const override{return h_;}
  int stride() const override{return w_*4;} uint8_t* pixels() override{return px_.data();}
};
class console_window : public device_window {
  console_surface s_; int frames_=0;
public:
  console_window(int w,int h):s_(w,h){}
  surface* get_surface() override{return &s_;}
  void present(const rect*) override {
    std::cout << "\x1b[H";
    for (int y=0;y<s_.height();y+=2) {
      for (int x=0;x<s_.width();++x) {
        const uint8_t* p=s_.pixels()+size_t(y)*s_.stride()+size_t(x)*4;
        int lum=(p[0]+p[1]+p[2])/3;
        std::cout << (lum<96?"#":lum<160?"+":lum<224?".":" ");
      }
      std::cout << '\n';
    }
    ++frames_;
  }
  void set_title(const std::string& t) override{ std::cout<<"\x1b]0;"<<t<<"\x07"; }
  void resize(int w,int h) override{ s_=console_surface(w,h); }
  void show(bool) override{}
  bool pump(std::deque<serialized_event>&) override { return frames_ < 3; }
};
class console_device : public device_backend {
public:
  std::string name() const override {return "console-ascii";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    return std::make_unique<console_window>(std::min(d.width,100), std::min(d.height,60));
  }
};
} // anon

int main() {
  register_all_backends();
  device_registry::instance().add({
    "console-ascii", 200, []{ return true; },
    []{ return std::make_unique<console_device>(); },
    "Demo third-party device"
  });
  class app : public client_app {
  public: app():client_app("console demo"){}
    void on_create() override {
      root()->attr(bg(color::white()), padding(4_px));
      root()->add(create<heading2>("Hello from a custom device"));
    }
  } a;
  a.set_device("console-ascii");
  a.init(100, 40);
  a.run();
}
