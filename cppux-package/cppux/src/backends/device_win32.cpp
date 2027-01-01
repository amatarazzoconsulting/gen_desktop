#ifdef CPPUX_HAS_WIN32
#include "cppux/backend/device.h"
#include <windows.h>
#include <windowsx.h>

namespace cppux {
namespace {

uint16_t vk_to_key(WPARAM w) {
  if (w>='A'&&w<='Z') return uint16_t(w);
  if (w>='0'&&w<='9') return uint16_t(w);
  switch (w) {
    case VK_RETURN: return uint16_t(key::enter);   case VK_ESCAPE: return uint16_t(key::escape);
    case VK_BACK:   return uint16_t(key::backspace);case VK_TAB:   return uint16_t(key::tab);
    case VK_SPACE:  return uint16_t(key::space);   case VK_LEFT:  return uint16_t(key::left);
    case VK_RIGHT:  return uint16_t(key::right);   case VK_UP:    return uint16_t(key::up);
    case VK_DOWN:   return uint16_t(key::down);    case VK_HOME:  return uint16_t(key::home);
    case VK_END:    return uint16_t(key::end);     case VK_DELETE:return uint16_t(key::del);
    case VK_INSERT: return uint16_t(key::insert);
    default: if (w>=VK_F1&&w<=VK_F12) return uint16_t(uint16_t(key::f1)+(w-VK_F1));
  }
  return 0;
}
void fill_mods(serialized_event& e) {
  e.shift = GetKeyState(VK_SHIFT)<0; e.ctrl = GetKeyState(VK_CONTROL)<0;
  e.alt   = GetKeyState(VK_MENU)<0;  e.meta = (GetKeyState(VK_LWIN)<0||GetKeyState(VK_RWIN)<0);
}

class win32_window : public device_window {
  HWND hwnd_=nullptr; HDC mem_=nullptr; HBITMAP dib_=nullptr;
  uint8_t* bits_=nullptr; int w_=0,h_=0; bool open_=true, tracking_=false;
  double scale_=1.0;
  std::deque<serialized_event> queue_;

  class win_surface : public surface {
    win32_window* o_;
  public:
    explicit win_surface(win32_window* o):o_(o){}
    int width() const override {return o_->w_;} int height() const override {return o_->h_;}
    int stride() const override {return o_->w_*4;} uint8_t* pixels() override {return o_->bits_;}
  } surf_{this};

  void alloc(int w,int h) {
    if (mem_) { DeleteObject(dib_); DeleteDC(mem_); mem_=nullptr; }
    w_=w; h_=h;
    BITMAPINFO bi{}; bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=w; bi.bmiHeader.biHeight=-h;   // top-down
    bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32; bi.bmiHeader.biCompression=BI_RGB;
    HDC dc = GetDC(hwnd_);
    dib_ = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits_), nullptr, 0);
    mem_ = CreateCompatibleDC(dc); SelectObject(mem_, dib_);
    ReleaseDC(hwnd_, dc);
    serialized_event e; e.type=event_type::resize; e.width=w; e.height=h; queue_.push_back(e);
  }
public:
  bool create(const window_desc& d) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool registered=false;
    if (!registered) {
      WNDCLASSEXW wc{}; wc.cbSize=sizeof(wc);
      wc.style=CS_HREDRAW|CS_VREDRAW|CS_DBLCLKS;
      wc.lpfnWndProc=&win32_window::proc;
      wc.hInstance=inst; wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
      wc.lpszClassName=L"CPPUXWindow";
      RegisterClassExW(&wc); registered=true;
    }
    int w=d.width,h=d.height;
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT r{0,0,w,h}; AdjustWindowRect(&r,style,FALSE);
    int n = MultiByteToWideChar(CP_UTF8,0,d.title.c_str(),-1,nullptr,0);
    std::wstring wt(n,L'\0'); MultiByteToWideChar(CP_UTF8,0,d.title.c_str(),-1,wt.data(),n);
    hwnd_ = CreateWindowExW(0,L"CPPUXWindow",wt.c_str(),style,
              d.x<0?CW_USEDEFAULT:d.x, d.y<0?CW_USEDEFAULT:d.y,
              r.right-r.left, r.bottom-r.top, nullptr,nullptr,inst,this);
    if (!hwnd_) return false;
    UINT dpi = GetDpiForWindow ? GetDpiForWindow(hwnd_) : 96;
    scale_ = dpi/96.0;
    alloc(w,h);
    if (d.visible) ShowWindow(hwnd_,SW_SHOW);
    return true;
  }
  ~win32_window() override {
    if (mem_) { DeleteObject(dib_); DeleteDC(mem_); }
    if (hwnd_) DestroyWindow(hwnd_);
  }
  static LRESULT CALLBACK proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp) {
    win32_window* self = nullptr;
    if (msg==WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
      self = static_cast<win32_window*>(cs->lpCreateParams);
      SetWindowLongPtrW(hw, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->hwnd_ = hw;
    } else self = reinterpret_cast<win32_window*>(GetWindowLongPtrW(hw,GWLP_USERDATA));
    if (!self) return DefWindowProcW(hw,msg,wp,lp);
    return self->handle(msg,wp,lp);
  }
  LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
    serialized_event e{}; fill_mods(e);
    switch (msg) {
      case WM_CLOSE: e.type=event_type::close; queue_.push_back(e); open_=false; return 0;
      case WM_DESTROY: open_=false; return 0;
      case WM_SIZE: alloc(LOWORD(lp),HIWORD(lp)); InvalidateRect(hwnd_,nullptr,FALSE); return 0;
      case WM_ERASEBKGND: return 1;
      case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(hwnd_,&ps);
        BitBlt(dc,0,0,w_,h_,mem_,0,0,SRCCOPY);
        EndPaint(hwnd_,&ps); return 0;
      }
      case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        e.type=event_type::mouse_down;
        e.button = msg==WM_LBUTTONDOWN?1:msg==WM_RBUTTONDOWN?2:3;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        SetCapture(hwnd_); queue_.push_back(e); return 0;
      case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        e.type=event_type::mouse_up;
        e.button = msg==WM_LBUTTONUP?1:msg==WM_RBUTTONUP?2:3;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        ReleaseCapture(); queue_.push_back(e);
        e.type=event_type::click; queue_.push_back(e); return 0;
      case WM_LBUTTONDBLCLK:
        e.type=event_type::double_click; e.click_count=2;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        queue_.push_back(e); return 0;
      case WM_MOUSEMOVE: {
        e.type=event_type::mouse_move;
        e.mouse_x=GET_X_LPARAM(lp)/scale_; e.mouse_y=GET_Y_LPARAM(lp)/scale_;
        queue_.push_back(e);
        if (!tracking_) { TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,hwnd_,0}; TrackMouseEvent(&t); tracking_=true; }
        return 0;
      }
      case WM_MOUSELEAVE: tracking_=false; e.type=event_type::mouse_leave; queue_.push_back(e); return 0;
      case WM_MOUSEWHEEL:
        e.type=event_type::wheel; e.wheel_delta=GET_WHEEL_DELTA_WPARAM(wp)/120.0;
        queue_.push_back(e); return 0;
      case WM_KEYDOWN:
        e.type=event_type::key_down; e.key_code=vk_to_key(wp); queue_.push_back(e); return 0;
      case WM_KEYUP:
        e.type=event_type::key_up; e.key_code=vk_to_key(wp); queue_.push_back(e); return 0;
      case WM_CHAR:
        if (wp>=32 || wp==13) { e.type=event_type::key_press; e.character=char32_t(wp);
                                queue_.push_back(e); }
        return 0;
      case WM_DPICHANGED: {
        scale_ = HIWORD(wp)/96.0;
        auto* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,
                     SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
      }
    }
    return DefWindowProcW(hwnd_,msg,wp,lp);
  }
  surface* get_surface() override {return &surf_;}
  void present(const rect*) override { InvalidateRect(hwnd_,nullptr,FALSE); UpdateWindow(hwnd_); }
  void set_title(const std::string& t) override {
    int n=MultiByteToWideChar(CP_UTF8,0,t.c_str(),-1,nullptr,0);
    std::wstring w(n,L'\0'); MultiByteToWideChar(CP_UTF8,0,t.c_str(),-1,w.data(),n);
    SetWindowTextW(hwnd_,w.c_str());
  }
  void resize(int w,int h) override {
    RECT r{0,0,w,h}; AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    SetWindowPos(hwnd_,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER);
  }
  void show(bool v) override { ShowWindow(hwnd_, v?SW_SHOW:SW_HIDE); }
  double dpi_scale() const override {return scale_;}
  void* native_handle() const override {return hwnd_;}
  bool pump(std::deque<serialized_event>& out) override {
    MSG m;
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    out.insert(out.end(), queue_.begin(), queue_.end()); queue_.clear();
    return open_;
  }
  void wait_events(int ms) override { MsgWaitForMultipleObjects(0,nullptr,FALSE,ms,QS_ALLINPUT); }
};

class win32_device : public device_backend {
public:
  std::string name() const override {return "win32";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    auto w = std::make_unique<win32_window>();
    if (!w->create(d)) return nullptr;
    return w;
  }
};
} // anon
void register_backend_win32_device() {
  device_registry::instance().add({
    "win32", 90, []{ return true; },
    []{ return std::make_unique<win32_device>(); },
    "Windows USER32/GDI window (no CPPUX desktop manager required)"
  });
}
} // namespace cppux
#endif
