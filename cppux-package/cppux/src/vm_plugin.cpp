#include "cppux/plugin.h"
#include "cppux/canvas.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
struct mem_surface final : cppux::surface {
  int w=0,h=0; std::vector<uint8_t> px;
  mem_surface(int W,int H):w(W),h(H),px(size_t(W)*size_t(H)*4u,0){}
  int width()const override{return w;} int height()const override{return h;}
  int stride()const override{return w*4;} uint8_t* pixels()override{return px.data();}
  cppux::pixel_format format()const override{return cppux::pixel_format::rgba8888;}
};
struct canvas_handle {
  mem_surface target; cppux::canvas::context ctx; cppux::canvas::path current;
  cppux::canvas::brush active_brush=cppux::canvas::brush::solid(cppux::color::black());
  bool has_active_brush=false;
  std::vector<cppux::canvas::layer_id> layers; std::string last_string;
  canvas_handle(int w,int h):target(w,h),ctx(w,h){}
};
struct plugin_state {
  cppux_vm_host_api_v1 host{};
  std::mutex mutex;
  std::unordered_set<canvas_handle*> live;
};
std::mutex states_mutex;
std::unordered_map<void*,plugin_state*> states;

bool number(const cppux_vm_value_v1* a,size_t n,size_t i,double& v) {
  if(!a||i>=n||a[i].type!=CPPUX_VM_VALUE_NUMBER)return false;
  v=a[i].as.number; return std::isfinite(v);
}
bool string_arg(const cppux_vm_value_v1* a,size_t n,size_t i,const char*& v) {
  if(!a||i>=n||a[i].type!=CPPUX_VM_VALUE_STRING||!a[i].as.string)return false;
  v=a[i].as.string; return true;
}
bool decode_base64_rgba(const char* input,std::vector<uint8_t>& out,size_t expected) {
  if(!input || expected>64u*1024u*1024u)return false;
  static const signed char map[256] = {
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
    52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-2,-1,-1,
    -1,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,
    15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
    -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
    41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
    // Remaining bytes are invalid ASCII/non-ASCII.
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
    -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
  };
  const size_t len=std::strlen(input);
  if(len%4!=0 || len>expected*2+8)return false;
  out.clear();out.reserve(expected);
  for(size_t i=0;i<len;i+=4){
    int a=map[static_cast<unsigned char>(input[i])],b=map[static_cast<unsigned char>(input[i+1])];
    int c=input[i+2]=='='?-2:map[static_cast<unsigned char>(input[i+2])];
    int d=input[i+3]=='='?-2:map[static_cast<unsigned char>(input[i+3])];
    if(a<0||b<0||c==-1||d==-1||c==-2&&d!=-2)return false;
    const uint32_t bits=(uint32_t(a)<<18)|(uint32_t(b)<<12)|(uint32_t(c<0?0:c)<<6)|uint32_t(d<0?0:d);
    out.push_back(uint8_t(bits>>16));
    if(c>=0)out.push_back(uint8_t(bits>>8));
    if(d>=0)out.push_back(uint8_t(bits));
    if((c==-2||d==-2)&&i+4!=len)return false;
  }
  return out.size()==expected;
}
void null_result(cppux_vm_value_v1* r){r->type=CPPUX_VM_VALUE_NULL;r->as.handle=nullptr;}
plugin_state* state(void* p){return static_cast<plugin_state*>(p);}
canvas_handle* get_locked(plugin_state* st,const cppux_vm_value_v1* a,size_t n){
  if(!st||!a||n==0||a[0].type!=CPPUX_VM_VALUE_HANDLE)return nullptr;
  auto* c=static_cast<canvas_handle*>(a[0].as.handle);
  return st->live.count(c)?c:nullptr;
}
int create_canvas(void* p,const cppux_vm_value_v1* a,size_t n,cppux_vm_value_v1* r){
  auto* st=state(p);double w=0,h=0;
  if(!st||!r||n!=2||!number(a,n,0,w)||!number(a,n,1,h)||w<1||h<1||w>4096||h>4096||std::floor(w)!=w||std::floor(h)!=h||w*h>16777216.0)return 0;
  std::unique_ptr<canvas_handle> c;
  try{c=std::make_unique<canvas_handle>(int(w),int(h));}catch(...){return 0;}
  {std::lock_guard<std::mutex> lk(st->mutex);st->live.insert(c.get());}
  r->type=CPPUX_VM_VALUE_HANDLE;r->as.handle=c.release();return 1;
}
int destroy_canvas(void* p,const cppux_vm_value_v1* a,size_t n,cppux_vm_value_v1* r){
  auto* st=state(p);if(!st||!r||!a||n!=1||a[0].type!=CPPUX_VM_VALUE_HANDLE)return 0;
  auto* c=static_cast<canvas_handle*>(a[0].as.handle);
  {std::lock_guard<std::mutex> lk(st->mutex);if(!st->live.erase(c))return 0;}
  delete c;null_result(r);return 1;
}
int begin(void* p,const cppux_vm_value_v1* a,size_t n,cppux_vm_value_v1* r){
  auto* st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex> lk(st->mutex);auto* c=get_locked(st,a,n);if(!c)return 0;
  c->ctx.reset();c->current={};c->layers.clear();c->has_active_brush=false;std::fill(c->target.px.begin(),c->target.px.end(),0);null_result(r);return 1;
}
int rect_fn(void* p,const cppux_vm_value_v1* a,size_t n,cppux_vm_value_v1* r){
  auto* st=state(p);double x,y,w,h,rr,g,b,al=1;
  if(!st||!r||n<8||n>9||!number(a,n,1,x)||!number(a,n,2,y)||!number(a,n,3,w)||!number(a,n,4,h)||!number(a,n,5,rr)||!number(a,n,6,g)||!number(a,n,7,b)||(n==9&&!number(a,n,8,al)))return 0;
  if(w<0||h<0)return 0;
  std::lock_guard<std::mutex> lk(st->mutex);
  auto*c=get_locked(st,a,n);if(!c)return 0;
  c->ctx.fill_rect({x,y,w,h},cppux::canvas::brush::solid({rr,g,b,al}));null_result(r);return 1;
}
int circle_fn(void* p,const cppux_vm_value_v1* a,size_t n,cppux_vm_value_v1* r){
  auto* st=state(p);double x,y,rad,rr,g,b,al=1;
  if(!st||!r||n<7||n>8||!number(a,n,1,x)||!number(a,n,2,y)||!number(a,n,3,rad)||!number(a,n,4,rr)||!number(a,n,5,g)||!number(a,n,6,b)||(n==8&&!number(a,n,7,al))||rad<0)return 0;
  std::lock_guard<std::mutex> lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;
  cppux::canvas::path q;q.ellipse(x,y,rad,rad);c->ctx.fill(q,cppux::canvas::brush::solid({rr,g,b,al}));null_result(r);return 1;
}
int line_fn(void* p,const cppux_vm_value_v1* a,size_t n,cppux_vm_value_v1* r){
  auto* st=state(p);double x1,y1,x2,y2,w,rr,g,b,al=1;
  if(!st||!r||n<9||n>10||!number(a,n,1,x1)||!number(a,n,2,y1)||!number(a,n,3,x2)||!number(a,n,4,y2)||!number(a,n,5,w)||!number(a,n,6,rr)||!number(a,n,7,g)||!number(a,n,8,b)||(n==10&&!number(a,n,9,al))||w<0)return 0;
  std::lock_guard<std::mutex> lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;
  cppux::canvas::path q;q.move_to(x1,y1).line_to(x2,y2);cppux::canvas::stroke_style ss;ss.width=w;c->ctx.stroke(q,cppux::canvas::brush::solid({rr,g,b,al}),ss);null_result(r);return 1;
}
int path_begin(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current={};null_result(r);return 1;}
int path_move(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y;auto*st=state(p);if(!st||!r||n!=3||!number(a,n,1,x)||!number(a,n,2,y))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.move_to(x,y);null_result(r);return 1;}
int path_line(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y;auto*st=state(p);if(!st||!r||n!=3||!number(a,n,1,x)||!number(a,n,2,y))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.line_to(x,y);null_result(r);return 1;}
int path_quad(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double cx,cy,x,y;auto*st=state(p);if(!st||!r||n!=5||!number(a,n,1,cx)||!number(a,n,2,cy)||!number(a,n,3,x)||!number(a,n,4,y))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.quad_to(cx,cy,x,y);null_result(r);return 1;}
int path_cubic(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double a1,b,c1,d,x,y;auto*st=state(p);if(!st||!r||n!=7||!number(a,n,1,a1)||!number(a,n,2,b)||!number(a,n,3,c1)||!number(a,n,4,d)||!number(a,n,5,x)||!number(a,n,6,y))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.cubic_to(a1,b,c1,d,x,y);null_result(r);return 1;}
int path_arc(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y,rad,a0,a1,ccw=0;auto*st=state(p);if(!st||!r||(n!=6&&n!=7)||!number(a,n,1,x)||!number(a,n,2,y)||!number(a,n,3,rad)||!number(a,n,4,a0)||!number(a,n,5,a1)||(n==7&&!number(a,n,6,ccw))||rad<0||(ccw!=0&&ccw!=1))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.arc(x,y,rad,a0,a1,ccw!=0);null_result(r);return 1;}
int path_close(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.close();null_result(r);return 1;}
int path_ellipse(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[5];auto*st=state(p);if(!st||!r||n!=6)return 0;for(size_t i=0;i<5;++i)if(!number(a,n,i+1,v[i]))return 0;if(v[2]<0||v[3]<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.ellipse(v[0],v[1],v[2],v[3],v[4]);null_result(r);return 1;}
int path_rounded_rect(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[5];auto*st=state(p);if(!st||!r||n!=6)return 0;for(size_t i=0;i<5;++i)if(!number(a,n,i+1,v[i]))return 0;if(v[2]<0||v[3]<0||v[4]<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->current.rounded_rect({v[0],v[1],v[2],v[3]},v[4]);null_result(r);return 1;}
int fill_path(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double rr,g,b,al=1,even=0;auto*st=state(p);if(!st||!r||(n!=5&&n!=6)||!number(a,n,1,rr)||!number(a,n,2,g)||!number(a,n,3,b)||(n>=5&&!number(a,n,4,al))||(n==6&&!number(a,n,5,even))||(even!=0&&even!=1))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.fill(c->current,cppux::canvas::brush::solid({rr,g,b,al}),even?cppux::canvas::fill_rule::evenodd:cppux::canvas::fill_rule::nonzero);null_result(r);return 1;}
int stroke_path(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double rr,g,b,w=1,al=1;auto*st=state(p);if(!st||!r||(n!=5&&n!=6)||!number(a,n,1,rr)||!number(a,n,2,g)||!number(a,n,3,b)||!number(a,n,4,w)||(n==6&&!number(a,n,5,al))||w<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;cppux::canvas::stroke_style ss;ss.width=w;c->ctx.stroke(c->current,cppux::canvas::brush::solid({rr,g,b,al}),ss);null_result(r);return 1;}
int linear_gradient(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[10];auto*st=state(p);if(!st||!r||n!=11)return 0;for(size_t i=0;i<10;++i)if(!number(a,n,i+1,v[i]))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->active_brush=cppux::canvas::brush::linear({v[0],v[1]},{v[2],v[3]},{{0,{v[4],v[5],v[6],1}},{1,{v[7],v[8],v[9],1}}});c->has_active_brush=true;null_result(r);return 1;}
int solid_brush(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[4]={0,0,0,1};auto*st=state(p);if(!st||!r||(n!=4&&n!=5))return 0;for(size_t i=0;i<n-1;++i)if(!number(a,n,i+1,v[i]))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->active_brush=cppux::canvas::brush::solid({v[0],v[1],v[2],v[3]});c->has_active_brush=true;null_result(r);return 1;}
int fill_brush(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double even=0;auto*st=state(p);if(!st||!r||(n!=1&&n!=2)||(n==2&&!number(a,n,1,even))||(even!=0&&even!=1))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c||!c->has_active_brush)return 0;c->ctx.fill(c->current,c->active_brush,even?cppux::canvas::fill_rule::evenodd:cppux::canvas::fill_rule::nonzero);null_result(r);return 1;}
int stroke_brush(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double width=1;auto*st=state(p);if(!st||!r||(n!=1&&n!=2)||(n==2&&!number(a,n,1,width))||width<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c||!c->has_active_brush)return 0;cppux::canvas::stroke_style ss;ss.width=width;c->ctx.stroke(c->current,c->active_brush,ss);null_result(r);return 1;}
int opacity(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v;auto*st=state(p);if(!st||!r||n!=2||!number(a,n,1,v)||v<0||v>1)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.set_opacity(v);null_result(r);return 1;}
int translate(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y;auto*st=state(p);if(!st||!r||n!=3||!number(a,n,1,x)||!number(a,n,2,y))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.translate(x,y);null_result(r);return 1;}
int rotate(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v;auto*st=state(p);if(!st||!r||n!=2||!number(a,n,1,v))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.rotate(v);null_result(r);return 1;}
int scale(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y;auto*st=state(p);if(!st||!r||n!=3||!number(a,n,1,x)||!number(a,n,2,y)||x==0||y==0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.scale(x,y);null_result(r);return 1;}
int draw_text(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){const char*s;double x,y,size,rr,g,b;auto*st=state(p);if(!st||!r||n!=8||!string_arg(a,n,1,s)||!number(a,n,2,x)||!number(a,n,3,y)||!number(a,n,4,size)||!number(a,n,5,rr)||!number(a,n,6,g)||!number(a,n,7,b)||size<=0||size>512)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;cppux::canvas::text_style ts;ts.size=size;c->ctx.draw_text(s,{x,y},ts,cppux::canvas::brush::solid({rr,g,b,1}));null_result(r);return 1;}
int image_rgba(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){
  const char* encoded=nullptr;double v[7];auto*st=state(p);
  if(!st||!r||(n!=8&&n!=9)||!string_arg(a,n,1,encoded))return 0;
  for(size_t i=0;i<n-2;++i)if(!number(a,n,i+2,v[i]))return 0;
  if(v[0]<1||v[1]<1||v[0]>4096||v[1]>4096||std::floor(v[0])!=v[0]||std::floor(v[1])!=v[1]||v[0]*v[1]>16777216.0||v[4]<0||v[5]<0)return 0;
  const size_t bytes=size_t(v[0])*size_t(v[1])*4u;std::shared_ptr<cppux::canvas::image_data> image;
  try{image=std::make_shared<cppux::canvas::image_data>();image->width=int(v[0]);image->height=int(v[1]);image->stride=image->width*4;if(!decode_base64_rgba(encoded,image->pixels,bytes))return 0;}catch(...){return 0;}
  const double opacity=n==9?v[6]:1.0;if(opacity<0||opacity>1)return 0;
  std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.draw_image(image,{v[2],v[3],v[4],v[5]},opacity);null_result(r);return 1;
}
int icon_rgba(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){
  const char* encoded=nullptr;double v[10];auto*st=state(p);
  if(!st||!r||(n!=11&&n!=12)||!string_arg(a,n,1,encoded))return 0;
  for(size_t i=0;i<n-2;++i)if(!number(a,n,i+2,v[i]))return 0;
  if(v[0]<1||v[1]<1||v[0]>4096||v[1]>4096||std::floor(v[0])!=v[0]||std::floor(v[1])!=v[1]||v[0]*v[1]>16777216.0||v[4]<0||v[5]<0)return 0;
  const size_t bytes=size_t(v[0])*size_t(v[1])*4u;std::shared_ptr<cppux::canvas::image_data> image;
  try{image=std::make_shared<cppux::canvas::image_data>();image->width=int(v[0]);image->height=int(v[1]);image->stride=image->width*4;if(!decode_base64_rgba(encoded,image->pixels,bytes))return 0;}catch(...){return 0;}
  const double alpha=n==12?v[9]:1.0;if(v[6]<0||v[6]>1||v[7]<0||v[7]>1||v[8]<0||v[8]>1||alpha<0||alpha>1)return 0;
  std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.draw_icon(image,{v[2],v[3],v[4],v[5]},{v[6],v[7],v[8],alpha});null_result(r);return 1;
}
int present(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){
  auto*st=state(p);if(!st||!r)return 0;
  cppux_vm_host_api_v1 host{};canvas_handle* handle=nullptr;int width=0,height=0,stride=0;
  std::vector<uint8_t> frame;
  {
    std::lock_guard<std::mutex>lk(st->mutex);
    auto*c=get_locked(st,a,n);if(!c||!st->host.publish_surface)return 0;
    c->ctx.render(c->target);host=st->host;handle=c;width=c->target.w;height=c->target.h;stride=c->target.stride();
    try { frame=c->target.px; } catch(...) { return 0; }
  }
  // Never invoke host code under the plugin mutex: a host callback may itself
  // call another cppux.canvas native (for example to acknowledge a frame).
  const int ok=host.publish_surface(host.user,handle,width,height,frame.data(),size_t(stride));
  null_result(r);return ok;
}

int save_state(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.save();null_result(r);return 1;}
int restore_state(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.restore();null_result(r);return 1;}
int reset_transform(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.reset_transform();null_result(r);return 1;}
int clear_rect(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y,w,h;auto*st=state(p);if(!st||!r||n!=5||!number(a,n,1,x)||!number(a,n,2,y)||!number(a,n,3,w)||!number(a,n,4,h)||w<0||h<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.clear({x,y,w,h});null_result(r);return 1;}
int clip_path(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double even=0;auto*st=state(p);if(!st||!r||(n!=1&&n!=2)||(n==2&&!number(a,n,1,even))||(even!=0&&even!=1))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.clip(c->current,even?cppux::canvas::fill_rule::evenodd:cppux::canvas::fill_rule::nonzero);null_result(r);return 1;}
int set_blend(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v;auto*st=state(p);if(!st||!r||n!=2||!number(a,n,1,v)||v<0||v>4||std::floor(v)!=v)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.set_blend(cppux::canvas::blend(int(v)));null_result(r);return 1;}
int set_shadow(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[7];auto*st=state(p);if(!st||!r||n!=8)return 0;for(size_t i=0;i<7;++i)if(!number(a,n,i+1,v[i]))return 0;if(v[2]<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.set_shadow({v[0],v[1],v[2],{v[3],v[4],v[5],v[6]}});null_result(r);return 1;}
int clear_shadow(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.clear_shadow();null_result(r);return 1;}
int rounded_rect(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[9];auto*st=state(p);if(!st||!r||n!=10)return 0;for(size_t i=0;i<9;++i)if(!number(a,n,i+1,v[i]))return 0;if(v[2]<0||v[3]<0||v[4]<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;cppux::canvas::path q;q.rounded_rect({v[0],v[1],v[2],v[3]},v[4]);c->ctx.fill(q,cppux::canvas::brush::solid({v[5],v[6],v[7],v[8]}));null_result(r);return 1;}
int stroke_rect(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[9];auto*st=state(p);if(!st||!r||n!=10)return 0;for(size_t i=0;i<9;++i)if(!number(a,n,i+1,v[i]))return 0;if(v[2]<0||v[3]<0||v[4]<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;cppux::canvas::stroke_style ss;ss.width=v[4];c->ctx.stroke_rect({v[0],v[1],v[2],v[3]},cppux::canvas::brush::solid({v[5],v[6],v[7],v[8]}),ss);null_result(r);return 1;}
int radial_gradient(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[12];auto*st=state(p);if(!st||!r||n!=13)return 0;for(size_t i=0;i<12;++i)if(!number(a,n,i+1,v[i]))return 0;if(v[2]<0||v[5]<0)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->active_brush=cppux::canvas::brush::radial({v[0],v[1]},v[2],{v[3],v[4]},v[5],{{0,{v[6],v[7],v[8],1}},{1,{v[9],v[10],v[11],1}}});c->has_active_brush=true;null_result(r);return 1;}
int conic_gradient(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double v[9];auto*st=state(p);if(!st||!r||n!=10)return 0;for(size_t i=0;i<9;++i)if(!number(a,n,i+1,v[i]))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->active_brush=cppux::canvas::brush::conic({v[0],v[1]},v[2],{{0,{v[3],v[4],v[5],1}},{1,{v[6],v[7],v[8],1}}});c->has_active_brush=true;null_result(r);return 1;}
int hit_region(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){const char*id;auto*st=state(p);if(!st||!r||n!=2||!string_arg(a,n,1,id))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->ctx.hit_region(id,c->current);null_result(r);return 1;}
int hit_test(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y;auto*st=state(p);if(!st||!r||n!=3||!number(a,n,1,x)||!number(a,n,2,y))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->last_string=c->ctx.hit_test({x,y});r->type=CPPUX_VM_VALUE_STRING;r->as.string=c->last_string.c_str();return 1;}
int invalidate(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y,w,h;auto*st=state(p);if(!st||!r||(n!=1&&n!=5))return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;if(n==1)c->ctx.invalidate();else{if(!number(a,n,1,x)||!number(a,n,2,y)||!number(a,n,3,w)||!number(a,n,4,h)||w<0||h<0)return 0;c->ctx.invalidate({x,y,w,h});}null_result(r);return 1;}
int push_layer(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){double x,y,w,h,o=1;auto*st=state(p);if(!st||!r||(n!=5&&n!=6)||!number(a,n,1,x)||!number(a,n,2,y)||!number(a,n,3,w)||!number(a,n,4,h)||(n==6&&!number(a,n,5,o))||w<0||h<0||o<0||o>1)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c)return 0;c->layers.push_back(c->ctx.push_layer({x,y,w,h},o));null_result(r);return 1;}
int pop_layer(void*p,const cppux_vm_value_v1*a,size_t n,cppux_vm_value_v1*r){auto*st=state(p);if(!st||!r)return 0;std::lock_guard<std::mutex>lk(st->mutex);auto*c=get_locked(st,a,n);if(!c||c->layers.empty())return 0;c->ctx.pop_layer();c->layers.pop_back();null_result(r);return 1;}

struct native { const char* name; cppux_vm_native_fn_v1 fn; };
const native natives[]={
 {"create",create_canvas},{"destroy",destroy_canvas},{"begin",begin},{"rect",rect_fn},{"circle",circle_fn},{"line",line_fn},
 {"path_begin",path_begin},{"move_to",path_move},{"line_to",path_line},{"quad_to",path_quad},{"cubic_to",path_cubic},{"arc",path_arc},{"close",path_close},{"path_ellipse",path_ellipse},{"path_rounded_rect",path_rounded_rect},
 {"fill",fill_path},{"stroke",stroke_path},{"linear_gradient",linear_gradient},{"radial_gradient",radial_gradient},{"conic_gradient",conic_gradient},
 {"opacity",opacity},{"blend",set_blend},{"shadow",set_shadow},{"clear_shadow",clear_shadow},{"solid_brush",solid_brush},{"fill_brush",fill_brush},{"stroke_brush",stroke_brush},
 {"translate",translate},{"rotate",rotate},{"scale",scale},{"reset_transform",reset_transform},{"save",save_state},{"restore",restore_state},
 {"rounded_rect",rounded_rect},{"stroke_rect",stroke_rect},{"clear",clear_rect},{"clip",clip_path},{"hit",hit_region},{"hit_test",hit_test},
 {"invalidate",invalidate},{"push_layer",push_layer},{"pop_layer",pop_layer},{"text",draw_text},{"image_rgba",image_rgba},{"icon_rgba",icon_rgba},{"present",present}
};
const cppux_plugin_info_v1 info{CPPUX_VM_PLUGIN_ABI,"cppux.native.canvas","4.1.0"};
}
extern "C" const cppux_plugin_info_v1* cppux_vm_plugin_info(void){return &info;}
extern "C" int cppux_vm_plugin_init(const cppux_vm_host_api_v1* h){
  if(!h||!h->user||h->abi_version!=CPPUX_VM_PLUGIN_ABI||!h->register_native||!h->unregister_native||!h->publish_surface)return 0;
  std::lock_guard<std::mutex> lock(states_mutex);
  if(states.count(h->user))return 0;
  auto* st=new(std::nothrow) plugin_state;if(!st)return 0;st->host=*h;
  size_t registered=0;
  for(const auto& f:natives){
    if(!h->register_native(h->user,"cppux.canvas",f.name,f.fn,st)){
      while(registered)h->unregister_native(h->user,"cppux.canvas",natives[--registered].name);
      delete st;return 0;
    }
    ++registered;
  }
  states[h->user]=st;
  if(h->log)h->log(h->user,1,"CPPUX native canvas plugin registered");
  return 1;
}
extern "C" void cppux_vm_plugin_shutdown(void* host_user){
  plugin_state* st=nullptr;{std::lock_guard<std::mutex> lock(states_mutex);auto i=states.find(host_user);if(i==states.end())return;st=i->second;states.erase(i);}
  for(const auto& f:natives)st->host.unregister_native(st->host.user,"cppux.canvas",f.name);
  {std::lock_guard<std::mutex> lk(st->mutex);for(auto* c:st->live)delete c;st->live.clear();}delete st;
}
