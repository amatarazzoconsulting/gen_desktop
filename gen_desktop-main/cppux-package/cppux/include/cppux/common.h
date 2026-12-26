/** @file common.h  @brief Shared types. Fixed from CPPUX 4.0 spec. MIT. */
#pragma once
#include "platform.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <cmath>
#include <algorithm>
#include <unordered_map>

namespace cppux {

// ---------------------------------------------------------------- enums
enum class unit          : uint8_t { px, pt, em, pct, auto_ };
enum class display_type  : uint8_t { none, block, inline_, inline_block, flex, grid };
enum class flex_dir      : uint8_t { row, column };
enum class position_type : uint8_t { static_, relative, absolute, fixed };
enum class text_align    : uint8_t { left, center, right, justify };   // was colliding with struct
enum class border_style  : uint8_t { none, solid, dashed, dotted };
enum class cursor_type   : uint8_t { arrow, hand, text, move, wait, crosshair };

enum class event_type : uint16_t {
  click, double_click, mouse_down, mouse_up, mouse_move, mouse_enter, mouse_leave,
  key_down, key_up, key_press, focus, blur, resize, paint, close,
  touch_start, touch_move, touch_end, scroll, wheel,
  client_connect, client_disconnect, client_message
};

enum class key : uint16_t {
  none=0, backspace=8, tab=9, enter=13, escape=27, space=32,
  page_up=33, page_down=34, end=35, home=36, left=37, up=38, right=39, down=40,
  insert=45, del=46,
  a=65,b=66,c=67,d=68,e=69,f=70,g=71,h=72,i=73,j=74,k=75,l=76,m=77,
  n=78,o=79,p=80,q=81,r=82,s=83,t=84,u=85,v=86,w=87,x=88,y=89,z=90,
  num0=48,num1=49,num2=50,num3=51,num4=52,num5=53,num6=54,num7=55,num8=56,num9=57,
  f1=112,f2=113,f3=114,f4=115,f5=116,f6=117,f7=118,f8=119,f9=120,f10=121,f11=122,f12=123
};
enum class mouse_button : uint8_t { none=0, left=1, right=2, middle=3 };

// ---------------------------------------------------------------- geometry
struct point { double x=0, y=0; };
struct rect  { double x=0, y=0, w=0, h=0;
  double right()  const { return x+w; }
  double bottom() const { return y+h; }
  bool contains(double px,double py) const { return px>=x&&py>=y&&px<right()&&py<bottom(); }
  rect intersect(const rect& o) const {
    double nx=std::max(x,o.x), ny=std::max(y,o.y);
    double nr=std::min(right(),o.right()), nb=std::min(bottom(),o.bottom());
    return {nx,ny,std::max(0.0,nr-nx),std::max(0.0,nb-ny)};
  }
};

// ---------------------------------------------------------------- value
class CPPUX_API value {
  double num_; unit unit_;
public:
  value(): num_(0), unit_(unit::px) {}
  value(double n, unit u=unit::px): num_(n), unit_(u) {}
  explicit value(std::string_view s);
  double num()  const { return num_; }
  unit units()  const { return unit_; }
  bool is_auto() const { return unit_==unit::auto_; }
  double to_px(double parent=0, double font=16) const;
  std::string str() const;
};
inline value operator""_px (unsigned long long v){ return value(double(v),unit::px); }
inline value operator""_px (long double v)       { return value(double(v),unit::px); }
inline value operator""_pt (unsigned long long v){ return value(double(v),unit::pt); }
inline value operator""_em (unsigned long long v){ return value(double(v),unit::em); }
inline value operator""_em (long double v)       { return value(double(v),unit::em); }
inline value operator""_pct(unsigned long long v){ return value(double(v),unit::pct); }

// ---------------------------------------------------------------- color
class CPPUX_API color {
  double r_,g_,b_,a_;
public:
  color(): r_(0),g_(0),b_(0),a_(1) {}
  color(double r,double g,double b,double a=1): r_(r),g_(g),b_(b),a_(a) {}
  explicit color(std::string_view name);
  explicit color(uint32_t hex);
  static color rgb(double r,double g,double b,double a=1){ return {r,g,b,a}; }
  static color hsl(double h,double s,double l,double a=1);
  static color hex(std::string_view s);
  double r()const{return r_;} double g()const{return g_;}
  double b()const{return b_;} double a()const{return a_;}
  color lighter(double k=0.1) const;
  color darker (double k=0.1) const;
  color alpha(double a) const { return {r_,g_,b_,a}; }
  uint32_t rgb() const;
  std::string hex() const;
  static color black(){return{0,0,0};}      static color white(){return{1,1,1};}
  static color red(){return{1,0,0};}        static color green(){return{0,1,0};}
  static color blue(){return{0,0,1};}       static color yellow(){return{1,1,0};}
  static color cyan(){return{0,1,1};}       static color magenta(){return{1,0,1};}
  static color gray(){return{.5,.5,.5};}    static color transparent(){return{0,0,0,0};}
};

// ---------------------------------------------------------------- events (POD for IPC)
struct serialized_event {
  event_type type = event_type::paint;
  bool handled=false, bubbles=true;
  double mouse_x=0, mouse_y=0, screen_x=0, screen_y=0;
  uint8_t button=0; int click_count=0; double wheel_delta=0;
  uint16_t key_code=0; char32_t character=0;
  bool shift=false, ctrl=false, alt=false, meta=false, caps_lock=false, num_lock=false;
  int width=0, height=0; uint32_t client_id=0;
  uint8_t touch_count=0;
  struct { int id; double x,y; } touches[10]{};
};

// ---------------------------------------------------------------- IPC protocol
constexpr const char* SHM_PREFIX     = "/cppux_";
constexpr size_t MAX_CLIENTS         = 256;
constexpr size_t MAX_DOM_SIZE        = 1024*1024;
constexpr size_t MAX_BUFFER_SIZE     = 3840*2160*4;

enum class message_type : uint32_t {
  register_client, unregister_client, dom_update, buffer_update, event_ack,
  event_dispatch, ping, pong, sync_request, sync_response
};
struct message_header {
  message_type type; uint32_t client_id, sequence, payload_size; uint64_t timestamp;
};
struct client_info {
  uint32_t id; char name[64]; int width,height,x,y; bool focused; uint64_t last_active;
};

} // namespace cppux
