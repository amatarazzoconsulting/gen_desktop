#ifdef CPPUX_HAS_X11
#include "cppux/backend/device.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <chrono>
#include <clocale>
#include <thread>
#include <string_view>
#include "cppux/text/utf8.h"

namespace cppux {
namespace {
Display* open_x11_display() {
  for (int attempt = 0; attempt < 25; ++attempt) {
    if (Display* display = XOpenDisplay(nullptr)) return display;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return nullptr;
}

uint16_t xsym_to_key(KeySym k) {
  if (k>=XK_a&&k<=XK_z) return uint16_t(k-XK_a+uint16_t(key::a));
  if (k>=XK_A&&k<=XK_Z) return uint16_t(k-XK_A+uint16_t(key::a));
  if (k>=XK_0&&k<=XK_9) return uint16_t(k-XK_0+uint16_t(key::num0));
  switch(k){
    case XK_Return: return uint16_t(key::enter);  case XK_Escape: return uint16_t(key::escape);
    case XK_BackSpace:return uint16_t(key::backspace); case XK_Tab: return uint16_t(key::tab);
    case XK_Left: return uint16_t(key::left);  case XK_Right: return uint16_t(key::right);
    case XK_Up: return uint16_t(key::up);      case XK_Down: return uint16_t(key::down);
    case XK_Home: return uint16_t(key::home);  case XK_End: return uint16_t(key::end);
    case XK_Delete:return uint16_t(key::del);  case XK_Insert:return uint16_t(key::insert);
    default: if(k>=XK_F1&&k<=XK_F12) return uint16_t(uint16_t(key::f1)+(k-XK_F1));
  }
  return 0;
}
class x11_window : public device_window {
  Display* dpy_=nullptr; Window win_=0; GC gc_=nullptr; Atom del_=0;
  XIM input_method_=nullptr; XIC input_context_=nullptr;
  int w_,h_; std::vector<uint8_t> px_; bool open_=true;
  class xs : public surface {
    x11_window* o_;
  public: explicit xs(x11_window* o):o_(o){}
    int width() const override{return o_->w_;} int height() const override{return o_->h_;}
    int stride() const override{return o_->w_*4;} uint8_t* pixels() override{return o_->px_.data();}
  } surf_{this};
public:
  x11_window(const window_desc& d) : w_(d.width), h_(d.height), px_(size_t(w_)*h_*4,0xFF) {
    dpy_ = open_x11_display(); if(!dpy_) return;
    int scr = DefaultScreen(dpy_);
    win_ = XCreateSimpleWindow(dpy_, RootWindow(dpy_,scr),
             d.x<0?0:d.x, d.y<0?0:d.y, w_, h_, 0,
             BlackPixel(dpy_,scr), WhitePixel(dpy_,scr));
    XStoreName(dpy_, win_, d.title.c_str());
    XSelectInput(dpy_, win_, ExposureMask|StructureNotifyMask|KeyPressMask|KeyReleaseMask|
                 ButtonPressMask|ButtonReleaseMask|PointerMotionMask|LeaveWindowMask|FocusChangeMask);
    del_ = XInternAtom(dpy_,"WM_DELETE_WINDOW",False);
    XSetWMProtocols(dpy_, win_, &del_, 1);
    gc_ = XCreateGC(dpy_, win_, 0, nullptr);
    XSizeHints hints{}; hints.flags=PMinSize; hints.min_width=64; hints.min_height=64;
    XSetWMNormalHints(dpy_, win_, &hints);
    std::setlocale(LC_CTYPE, "");
    input_method_ = XOpenIM(dpy_, nullptr, nullptr, nullptr);
    if (input_method_) input_context_ = XCreateIC(input_method_, XNInputStyle,
        XIMPreeditNothing | XIMStatusNothing, XNClientWindow, win_, XNFocusWindow, win_, nullptr);
    if (d.visible) XMapWindow(dpy_, win_);
    XFlush(dpy_);
  }
  ~x11_window() override {
    if (dpy_) {
      if (input_context_) XDestroyIC(input_context_);
      if (input_method_) XCloseIM(input_method_);
      if(gc_)XFreeGC(dpy_,gc_);
      if(win_) XDestroyWindow(dpy_,win_);
      XCloseDisplay(dpy_);
    }
  }
  bool valid() const { return dpy_ != nullptr && win_ != 0; }
  surface* get_surface() override {return &surf_;}
  void present(const rect*) override {
    if(!dpy_) return;
    XImage* img = XCreateImage(dpy_, DefaultVisual(dpy_,DefaultScreen(dpy_)), 24, ZPixmap, 0,
                               reinterpret_cast<char*>(px_.data()), w_, h_, 32, w_*4);
    if(img){ XPutImage(dpy_,win_,gc_,img,0,0,0,0,w_,h_); img->data=nullptr; XDestroyImage(img); }
    XFlush(dpy_);
  }
  void set_title(const std::string& t) override { if(dpy_) XStoreName(dpy_,win_,t.c_str()); }
  void resize(int w,int h) override { if(dpy_) XResizeWindow(dpy_,win_,w,h); }
  void show(bool v) override { if(!dpy_)return; if(v)XMapWindow(dpy_,win_); else XUnmapWindow(dpy_,win_); }
  void* native_handle() const override { return reinterpret_cast<void*>(win_); }
  bool pump(std::deque<serialized_event>& out) override {
    if(!dpy_) return false;
    while (XPending(dpy_)) {
      XEvent ev; XNextEvent(dpy_,&ev);
      serialized_event e{};
      switch(ev.type){
        case ClientMessage:
          if (Atom(ev.xclient.data.l[0])==del_) { e.type=event_type::close; out.push_back(e); open_=false; }
          break;
        case ConfigureNotify:
          if (ev.xconfigure.width!=w_||ev.xconfigure.height!=h_) {
            w_=ev.xconfigure.width; h_=ev.xconfigure.height; px_.assign(size_t(w_)*h_*4,0xFF);
            e.type=event_type::resize; e.width=w_; e.height=h_; out.push_back(e);
          } break;
        case Expose: e.type=event_type::paint; out.push_back(e); break;
        case MotionNotify:
          e.type=event_type::mouse_move; e.mouse_x=ev.xmotion.x; e.mouse_y=ev.xmotion.y;
          e.shift=ev.xmotion.state&ShiftMask; e.ctrl=ev.xmotion.state&ControlMask;
          e.alt=ev.xmotion.state&Mod1Mask; e.meta=ev.xmotion.state&Mod4Mask;
          out.push_back(e); break;
        case LeaveNotify: e.type=event_type::mouse_leave; out.push_back(e); break;
        case ButtonPress: case ButtonRelease: {
          unsigned b=ev.xbutton.button;
          if (b==4||b==5){ if(ev.type==ButtonPress){e.type=event_type::wheel;
                            e.wheel_delta=b==4?1:-1; e.mouse_x=ev.xbutton.x; e.mouse_y=ev.xbutton.y;
                            e.shift=ev.xbutton.state&ShiftMask; e.ctrl=ev.xbutton.state&ControlMask;
                            e.alt=ev.xbutton.state&Mod1Mask; e.meta=ev.xbutton.state&Mod4Mask;
                            out.push_back(e);} break; }
          e.type = ev.type==ButtonPress?event_type::mouse_down:event_type::mouse_up;
          e.button = b<=3?uint8_t(b):0;
          e.mouse_x=ev.xbutton.x; e.mouse_y=ev.xbutton.y;
          e.shift=ev.xbutton.state&ShiftMask; e.ctrl=ev.xbutton.state&ControlMask;
          e.alt=ev.xbutton.state&Mod1Mask; e.meta=ev.xbutton.state&Mod4Mask;
          out.push_back(e);
          if (ev.type==ButtonRelease){ e.type=event_type::click; out.push_back(e); }
          break;
        }
        case FocusIn:
          if (input_context_) XSetICFocus(input_context_);
          e.type=event_type::focus; out.push_back(e); break;
        case FocusOut:
          if (input_context_) XUnsetICFocus(input_context_);
          e.type=event_type::blur; out.push_back(e); break;
        case KeyPress: case KeyRelease: {
          KeySym ks = NoSymbol;
          Status status = XLookupNone;
          char local[128] = {};
          std::string committed_text;
          if (input_context_) {
            int count = Xutf8LookupString(input_context_, &ev.xkey, local,
                                          int(sizeof(local) - 1), &ks, &status);
            if (status == XBufferOverflow && count > 0) {
              std::vector<char> expanded(size_t(count) + 1, '\0');
              count = Xutf8LookupString(input_context_, &ev.xkey, expanded.data(),
                                        count, &ks, &status);
              if (count > 0 && status != XLookupKeySym && status != XLookupNone)
                committed_text.assign(expanded.data(), size_t(count));
            } else if (count > 0 && status != XLookupKeySym && status != XLookupNone) {
              committed_text.assign(local, size_t(count));
            }
          } else {
            const int count = XLookupString(&ev.xkey, local, int(sizeof(local) - 1), &ks, nullptr);
            if (count > 0) committed_text.assign(local, size_t(count));
          }
          e.type = ev.type==KeyPress?event_type::key_down:event_type::key_up;
          e.key_code = xsym_to_key(ks);
          e.shift=ev.xkey.state&ShiftMask; e.ctrl=ev.xkey.state&ControlMask;
          e.alt=ev.xkey.state&Mod1Mask; e.meta=ev.xkey.state&Mod4Mask;
          out.push_back(e);
          if (ev.type == KeyPress && !committed_text.empty()) {
            // XIM compose sequences can commit more than one Unicode scalar.
            // Preserve the full UTF-8 result instead of silently dropping all
            // but the first codepoint.
            for (const auto& decoded : text::utf8_index(committed_text)) {
              if (decoded.cp < 0x20 || decoded.cp == 0x7f) continue;
              serialized_event text_event = e;
              text_event.type = event_type::key_press;
              text_event.character = decoded.cp;
              out.push_back(text_event);
            }
          }
          break;
        }
      }
    }
    return open_;
  }
};
class x11_device : public device_backend {
public:
  std::string name() const override {return "x11";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    auto w=std::make_unique<x11_window>(d);
    if(!w->valid()) return nullptr;
    return w;
  }
};
} // anon
void register_backend_x11_device() {
  device_registry::instance().add({
    "x11", 80, []{ Display* d = open_x11_display(); if (!d) return false; XCloseDisplay(d); return true; },
    []{ return std::make_unique<x11_device>(); },
    "X11 window (works without a CPPUX desktop manager)"
  });
}
} // namespace cppux
#endif
