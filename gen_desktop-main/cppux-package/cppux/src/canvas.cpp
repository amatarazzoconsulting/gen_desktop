#include "cppux/canvas.h"
#include "cppux/render/painter.h"
#include "cppux/client.h"
#include "cppux/element.h"
#include "cppux/text/font_manager.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstring>

namespace cppux::canvas {
namespace {
constexpr double PI=3.14159265358979323846;
double clamp01(double x){return std::max(0.0,std::min(1.0,x));}
double segdist(point p,point a,point b){double dx=b.x-a.x,dy=b.y-a.y,l=dx*dx+dy*dy;if(l<=1e-20)return std::hypot(p.x-a.x,p.y-a.y);double t=clamp01(((p.x-a.x)*dx+(p.y-a.y)*dy)/l);return std::hypot(p.x-(a.x+t*dx),p.y-(a.y+t*dy));}
point inverse_apply(const context::matrix& m,point p){double det=m.a*m.d-m.b*m.c;if(std::abs(det)<1e-18)return {std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::quiet_NaN()};double x=p.x-m.e,y=p.y-m.f;return {(m.d*x-m.c*y)/det,(-m.b*x+m.a*y)/det};}
bool stroke_hit(const std::vector<std::vector<point>>& polys,point q,const stroke_style& st){double half=std::max(0.0,st.width)*0.5;for(auto& poly:polys){double distance=0;for(size_t i=1;i<poly.size();++i){point a=poly[i-1],b=poly[i];double len=std::hypot(b.x-a.x,b.y-a.y);if(len<1e-12)continue;double along=std::max(0.0,std::min(len,((q.x-a.x)*(b.x-a.x)+(q.y-a.y)*(b.y-a.y))/len));double d=segdist(q,a,b);if(d>half) {distance+=len;continue;}if(!st.dash.empty()){double period=0;for(double v:st.dash)period+=std::max(0.0,v);if(period<=1e-12)return true;double at=std::fmod(distance+along+st.dash_offset,period);if(at<0)at+=period;bool on=true;for(double v:st.dash){if(at<=v)break;at-=v;on=!on;}if(!on){distance+=len;continue;}}if(st.cap==line_cap::butt&&(along<=0||along>=len))continue;if(st.cap==line_cap::square&&((along< -half)||(along>len+half)))continue;return true;} }return false;}
std::vector<std::vector<point>> flatten(const path& p,const context::matrix& m){std::vector<std::vector<point>> out; for(auto& n:p.nodes()){if(n.op==path::verb::move){out.emplace_back();out.back().push_back(m.apply(n.p));}else if(n.op==path::verb::line){if(out.empty())out.emplace_back();out.back().push_back(m.apply(n.p));}else if(n.op==path::verb::close){if(!out.empty()&&out.back().size()>1)out.back().push_back(out.back().front());}} return out;}
bool inside(const std::vector<std::vector<point>>& polys,point p,fill_rule rule){int winding=0;bool odd=false;for(auto& poly:polys){for(size_t i=1;i<poly.size();++i){point a=poly[i-1],b=poly[i];if((a.y<=p.y&&b.y>p.y)||(a.y>p.y&&b.y<=p.y)){double x=a.x+(p.y-a.y)*(b.x-a.x)/(b.y-a.y);if(x>p.x){odd=!odd;if(b.y>a.y)++winding;else --winding;}}}}return rule==fill_rule::evenodd?odd:winding!=0;}
rect bounds_of(const std::vector<std::vector<point>>& ps){double x0=std::numeric_limits<double>::max(),y0=x0,x1=-x0,y1=-x0;for(auto& v:ps)for(auto p:v){x0=std::min(x0,p.x);y0=std::min(y0,p.y);x1=std::max(x1,p.x);y1=std::max(y1,p.y);}if(x1<x0)return {};return {x0,y0,x1-x0,y1-y0};}
void blend_pixel(surface& s,int x,int y,cppux::color c,double alpha,blend mode){
  if(x<0||y<0||x>=s.width()||y>=s.height()||s.format()==pixel_format::a8)return;
  alpha=clamp01(alpha*c.a());
  auto* p=s.pixels()+size_t(y)*s.stride()+size_t(x)*4;
  const bool rgba=s.format()==pixel_format::rgba8888;
  double dr=p[rgba?0:2]/255.0, dg=p[1]/255.0, db=p[rgba?2:0]/255.0;
  double sr=c.r(),sg=c.g(),sb=c.b();
  if(mode==blend::multiply){sr*=dr;sg*=dg;sb*=db;}
  else if(mode==blend::screen){sr=1-(1-sr)*(1-dr);sg=1-(1-sg)*(1-dg);sb=1-(1-sb)*(1-db);}
  else if(mode==blend::add){sr=std::min(1.0,sr+dr);sg=std::min(1.0,sg+dg);sb=std::min(1.0,sb+db);}
  else if(mode==blend::overlay){sr=dr<0.5?2*sr*dr:1-2*(1-sr)*(1-dr);sg=dg<0.5?2*sg*dg:1-2*(1-sg)*(1-dg);sb=db<0.5?2*sb*db:1-2*(1-sb)*(1-db);}
  auto byte=[](double v){return static_cast<uint8_t>(std::lround(clamp01(v)*255.0));};
  p[rgba?0:2]=byte(sr*alpha+dr*(1-alpha));
  p[1]=byte(sg*alpha+dg*(1-alpha));
  p[rgba?2:0]=byte(sb*alpha+db*(1-alpha));
  p[3]=255;
}
}
path& path::move_to(double x,double y){nodes_.push_back({verb::move,{x,y}});return *this;} path& path::line_to(double x,double y){nodes_.push_back({verb::line,{x,y}});return *this;}
path& path::quad_to(double cx,double cy,double x,double y){point p0=nodes_.empty()?point{}:nodes_.back().p,p1{cx,cy},p2{x,y};for(int i=1;i<=16;++i){double t=i/16.0,u=1-t;line_to(u*u*p0.x+2*u*t*p1.x+t*t*p2.x,u*u*p0.y+2*u*t*p1.y+t*t*p2.y);}return *this;}
path& path::cubic_to(double a,double b,double c,double d,double x,double y){point p0=nodes_.empty()?point{}:nodes_.back().p;for(int i=1;i<=24;++i){double t=i/24.0,u=1-t;line_to(u*u*u*p0.x+3*u*u*t*a+3*u*t*t*c+t*t*t*x,u*u*u*p0.y+3*u*u*t*b+3*u*t*t*d+t*t*t*y);}return *this;}
path& path::arc(double cx,double cy,double r,double a0,double a1,bool ccw){
  if(!std::isfinite(cx)||!std::isfinite(cy)||!std::isfinite(r)||!std::isfinite(a0)||!std::isfinite(a1)||r<0)return *this;
  const long double raw=static_cast<long double>(a1)-static_cast<long double>(a0);
  double delta=std::abs(raw)>=static_cast<long double>(2*PI)
      ? (ccw ? -2*PI : 2*PI) : static_cast<double>(raw);
  if(!std::isfinite(delta))return *this;
  if(std::abs(raw)<static_cast<long double>(2*PI)) {
    if(ccw){if(delta>0)delta-=2*PI;}else if(delta<0)delta+=2*PI;
  }
  const double segments=std::ceil(std::abs(delta)*std::max(4.0,r/3.0));
  const int n=static_cast<int>(std::max(2.0,std::min(4096.0,segments)));
  for(int i=0;i<=n;++i){double a=a0+delta*double(i)/n;point p{cx+std::cos(a)*r,cy+std::sin(a)*r};if(i==0&&nodes_.empty())move_to(p.x,p.y);else line_to(p.x,p.y);}
  return *this;
}
path& path::ellipse(double cx,double cy,double rx,double ry,double rot){if(rx<0||ry<0)return *this;for(int i=0;i<=64;++i){double a=2*PI*i/64, x=rx*std::cos(a),y=ry*std::sin(a);double px=cx+x*std::cos(rot)-y*std::sin(rot),py=cy+x*std::sin(rot)+y*std::cos(rot);if(!i)move_to(px,py);else line_to(px,py);}return close();}
path& path::rounded_rect(const rect& r,double rad){rad=std::max(0.0,std::min(rad,std::min(r.w,r.h)/2));if(rad==0){move_to(r.x,r.y).line_to(r.right(),r.y).line_to(r.right(),r.bottom()).line_to(r.x,r.bottom()).close();return *this;}move_to(r.x+rad,r.y).line_to(r.right()-rad,r.y).arc(r.right()-rad,r.y+rad,rad,-PI/2,0).line_to(r.right(),r.bottom()-rad).arc(r.right()-rad,r.bottom()-rad,rad,0,PI/2).line_to(r.x+rad,r.bottom()).arc(r.x+rad,r.bottom()-rad,rad,PI/2,PI).line_to(r.x,r.y+rad).arc(r.x+rad,r.y+rad,rad,PI,PI*1.5).close();return *this;}
path& path::close(){nodes_.push_back({verb::close,{}});return *this;} path& path::add_path(const path& p){nodes_.insert(nodes_.end(),p.nodes_.begin(),p.nodes_.end());return *this;}
rect path::bounds()const{double x0=1e300,y0=1e300,x1=-1e300,y1=-1e300;for(auto& n:nodes_)if(n.op!=verb::close){x0=std::min(x0,n.p.x);y0=std::min(y0,n.p.y);x1=std::max(x1,n.p.x);y1=std::max(y1,n.p.y);}return x1<x0?rect{}:rect{x0,y0,x1-x0,y1-y0};}
uint64_t path::key()const{uint64_t h=1469598103934665603ull;for(auto& n:nodes_){h^=uint64_t(n.op);h*=1099511628211ull;uint64_t x,y;std::memcpy(&x,&n.p.x,8);std::memcpy(&y,&n.p.y,8);h^=x;h*=1099511628211ull;h^=y;h*=1099511628211ull;}return h;}
brush brush::solid(cppux::color c){brush b;b.color_=c;return b;} brush brush::linear(point a,point z,std::vector<stop>s){brush b;b.kind_=kind::linear;b.a_=a;b.b_=z;b.stops_=std::move(s);std::stable_sort(b.stops_.begin(),b.stops_.end(),[](const stop&x,const stop&y){return x.pos<y.pos;});return b;} brush brush::radial(point a,double ar,point z,double zr,std::vector<stop>s){brush b;b.kind_=kind::radial;b.a_=a;b.b_=z;b.r0_=ar;b.r1_=zr;b.stops_=std::move(s);std::stable_sort(b.stops_.begin(),b.stops_.end(),[](const stop&x,const stop&y){return x.pos<y.pos;});return b;} brush brush::conic(point c,double a,std::vector<stop>s){brush b;b.kind_=kind::conic;b.a_=c;b.angle_=a;b.stops_=std::move(s);std::stable_sort(b.stops_.begin(),b.stops_.end(),[](const stop&x,const stop&y){return x.pos<y.pos;});return b;} brush brush::pattern(image_ref i,bool r){brush b;b.kind_=kind::pattern;b.image_=std::move(i);b.repeat_=r;return b;}
cppux::color brush::sample(point p)const{
  if(kind_==kind::solid)return color_;
  if(kind_==kind::pattern&&image_&&image_->width>0&&image_->height>0&&image_->stride>=image_->width*4&&image_->pixels.size()>=size_t(image_->stride)*size_t(image_->height)){
    int x=int(std::floor(p.x)),y=int(std::floor(p.y));
    if(repeat_){x=(x%image_->width+image_->width)%image_->width;y=(y%image_->height+image_->height)%image_->height;}
    else{x=std::max(0,std::min(image_->width-1,x));y=std::max(0,std::min(image_->height-1,y));}
    auto* q=image_->pixels.data()+size_t(y)*image_->stride+size_t(x)*4;
    return image_->format==pixel_format::bgra8888?color(q[2]/255.0,q[1]/255.0,q[0]/255.0,q[3]/255.0):color(q[0]/255.0,q[1]/255.0,q[2]/255.0,q[3]/255.0);
  }
  double t=0;
  if(kind_==kind::linear){double dx=b_.x-a_.x,dy=b_.y-a_.y;t=((p.x-a_.x)*dx+(p.y-a_.y)*dy)/std::max(1e-20,dx*dx+dy*dy);}
  else if(kind_==kind::radial){
    // Solve |p-(c0+t*(c1-c0))| = r0+t*(r1-r0), supporting two moving centres.
    double dx=b_.x-a_.x,dy=b_.y-a_.y,dr=r1_-r0_,qx=p.x-a_.x,qy=p.y-a_.y;
    double A=dx*dx+dy*dy-dr*dr,B=-2*(qx*dx+qy*dy+r0_*dr),C=qx*qx+qy*qy-r0_*r0_;
    if(std::abs(A)<1e-14)t=std::abs(B)<1e-14?0:-C/B;
    else {double disc=B*B-4*A*C;if(disc<0)t=0;else{double root=std::sqrt(disc),t0=(-B-root)/(2*A),t1=(-B+root)/(2*A);t=std::max(t0,t1);}}
  } else {t=(std::atan2(p.y-a_.y,p.x-a_.x)-angle_)/(2*PI);t-=std::floor(t);}
  if(stops_.empty())return {};
  if(t<=stops_.front().pos)return stops_.front().c;
  if(t>=stops_.back().pos)return stops_.back().c;
  auto it=std::upper_bound(stops_.begin(),stops_.end(),t,[](double v,const stop&s){return v<s.pos;});
  auto& z=*it;auto& a=*(it-1);double u=(t-a.pos)/std::max(1e-20,z.pos-a.pos);
  return color(a.c.r()+(z.c.r()-a.c.r())*u,a.c.g()+(z.c.g()-a.c.g())*u,a.c.b()+(z.c.b()-a.c.b())*u,a.c.a()+(z.c.a()-a.c.a())*u);
}
context::context(int w,int h,double d):width_(w),height_(h),dpi_(d>0?d:1){state_.clip={0,0,double(w),double(h)};}
void context::save(){stack_.push_back(state_);}void context::restore(){if(!stack_.empty()){state_=stack_.back();stack_.pop_back();}}
void context::translate(double x,double y){state_.transform.e+=state_.transform.a*x+state_.transform.c*y;state_.transform.f+=state_.transform.b*x+state_.transform.d*y;}void context::rotate(double r){double c=std::cos(r),s=std::sin(r);auto m=state_.transform;state_.transform.a=m.a*c+m.c*s;state_.transform.c=-m.a*s+m.c*c;state_.transform.b=m.b*c+m.d*s;state_.transform.d=-m.b*s+m.d*c;}void context::scale(double x,double y){state_.transform.a*=x;state_.transform.b*=x;state_.transform.c*=y;state_.transform.d*=y;}void context::reset_transform(){state_.transform={};}
void context::clip(const path& p,fill_rule rule){
  auto r=p.bounds();
  point corners[]={state_.transform.apply({r.x,r.y}),state_.transform.apply({r.right(),r.y}),
                   state_.transform.apply({r.x,r.bottom()}),state_.transform.apply({r.right(),r.bottom()})};
  double x0=corners[0].x,y0=corners[0].y,x1=x0,y1=y0;
  for(const auto& q:corners){x0=std::min(x0,q.x);y0=std::min(y0,q.y);x1=std::max(x1,q.x);y1=std::max(y1,q.y);}
  state_.clip=state_.clip.intersect({x0,y0,x1-x0,y1-y0});
  state_.clip_paths.push_back(flatten(p,state_.transform));state_.clip_rules.push_back(rule);
}void context::set_blend(blend b){state_.mode=b;}void context::set_opacity(double a){state_.opacity=clamp01(a);}void context::set_shadow(const shadow&s){state_.shade=s;}void context::clear_shadow(){state_.shade={};}
void context::append(command c){c.st=state_;commands_.push_back(std::move(c));}
void context::fill(const path&p,const brush&b,fill_rule r){command c;c.op=command::type::fill;c.shape=p;c.paint=b;c.rule=r;append(std::move(c));}void context::stroke(const path&p,const brush&b,const stroke_style&s){command c;c.op=command::type::stroke;c.shape=p;c.paint=b;c.stroke=s;append(std::move(c));}
void context::fill_rect(const rect&r,const brush&b){path p;p.move_to(r.x,r.y).line_to(r.right(),r.y).line_to(r.right(),r.bottom()).line_to(r.x,r.bottom()).close();fill(p,b);}void context::stroke_rect(const rect&r,const brush&b,const stroke_style&s){path p;p.move_to(r.x,r.y).line_to(r.right(),r.y).line_to(r.right(),r.bottom()).line_to(r.x,r.bottom()).close();stroke(p,b,s);}
void context::clear(const rect&r){command c;c.op=command::type::clear;c.dst=r;append(std::move(c));}void context::draw_image(image_ref i,const rect&r,double o){command c;c.op=command::type::image;c.image=std::move(i);c.dst=r;c.opacity=clamp01(o);append(std::move(c));}void context::draw_icon(icon_ref i,const rect&r,cppux::color tint){auto cp=std::make_shared<image_data>();if(i)*cp=*i;for(size_t n=0;n+3<cp->pixels.size();n+=4){if(cp->format==pixel_format::bgra8888){cp->pixels[n]=uint8_t(cp->pixels[n]*tint.b());cp->pixels[n+1]=uint8_t(cp->pixels[n+1]*tint.g());cp->pixels[n+2]=uint8_t(cp->pixels[n+2]*tint.r());}else{cp->pixels[n]=uint8_t(cp->pixels[n]*tint.r());cp->pixels[n+1]=uint8_t(cp->pixels[n+1]*tint.g());cp->pixels[n+2]=uint8_t(cp->pixels[n+2]*tint.b());}cp->pixels[n+3]=uint8_t(cp->pixels[n+3]*tint.a());}draw_image(cp,r);}
void context::draw_text(std::string_view s,point p,const text_style&t,const brush&b){command c;c.op=command::type::text;c.text=std::string(s);c.origin=p;c.ts=t;c.paint=b;append(std::move(c));}
layer_id context::push_layer(const rect&r,double o){layers_.push_back({r,clamp01(o)});save();set_opacity(state_.opacity*o);clip(path{}.move_to(r.x,r.y).line_to(r.right(),r.y).line_to(r.right(),r.bottom()).line_to(r.x,r.bottom()).close());return layers_.size();}void context::pop_layer(){if(!layers_.empty()){layers_.pop_back();restore();}}
void context::static_layer(std::string_view k,std::function<void(context&)> fn){
  auto it=static_.find(std::string(k));
  if(it==static_.end()){context sub(width_,height_,dpi_);fn(sub);it=static_.emplace(std::string(k),std::move(sub.commands_)).first;}
  for(auto c:it->second){auto a=state_.transform,b=c.st.transform;matrix m;
    m.a=a.a*b.a+a.c*b.b;m.b=a.b*b.a+a.d*b.b;m.c=a.a*b.c+a.c*b.d;m.d=a.b*b.c+a.d*b.d;
    m.e=a.a*b.e+a.c*b.f+a.e;m.f=a.b*b.e+a.d*b.f+a.f;c.st.transform=m;c.st.opacity*=state_.opacity;
    c.st.clip=c.st.clip.intersect(state_.clip);commands_.push_back(std::move(c));}
}void context::drop_static(std::string_view k){static_.erase(std::string(k));}
void context::hit_region(std::string id,const path&p){path transformed;for(auto& n:p.nodes()){if(n.op==path::verb::move){auto q=state_.transform.apply(n.p);transformed.move_to(q.x,q.y);}else if(n.op==path::verb::line){auto q=state_.transform.apply(n.p);transformed.line_to(q.x,q.y);}else transformed.close();}hits_.push_back({std::move(id),std::move(transformed)});}std::string context::hit_test(point p)const{for(auto i=hits_.rbegin();i!=hits_.rend();++i){context::matrix m;auto polys=flatten(i->second,m);if(inside(polys,p,fill_rule::nonzero))return i->first;}return {};}
void context::reset(){commands_.clear();hits_.clear();stack_.clear();layers_.clear();state_={};state_.clip={0,0,double(width_),double(height_)};damage_={};}
void context::invalidate(){damage_={0,0,double(width_),double(height_)};}void context::invalidate(const rect&r){if(damage_.w<=0||damage_.h<=0){damage_=r;return;}double x=std::min(damage_.x,r.x),y=std::min(damage_.y,r.y),rr=std::max(damage_.right(),r.right()),bb=std::max(damage_.bottom(),r.bottom());damage_={x,y,rr-x,bb-y};}
void context::render(surface& s) {
  // The vector renderer operates on four-channel color framebuffers. A8 is
  // reserved for glyph/icon masks and must never be indexed as four bytes/pixel.
  if(s.format()==pixel_format::a8)return;
  auto clipped = [](const state& st, point q) {
    if(q.x<st.clip.x||q.y<st.clip.y||q.x>=st.clip.right()||q.y>=st.clip.bottom()) return false;
    for(size_t i=0;i<st.clip_paths.size();++i)
      if(!inside(st.clip_paths[i],q,st.clip_rules[i])) return false;
    return true;
  };
  for(const auto& c:commands_) {
    auto polys=flatten(c.shape,c.st.transform);
    rect bb;
    if(c.op==command::type::image||c.op==command::type::clear) {
      point a=c.st.transform.apply({c.dst.x,c.dst.y});
      point b=c.st.transform.apply({c.dst.right(),c.dst.y});
      point d=c.st.transform.apply({c.dst.x,c.dst.bottom()});
      point e=c.st.transform.apply({c.dst.right(),c.dst.bottom()});
      double x0=std::min({a.x,b.x,d.x,e.x}),y0=std::min({a.y,b.y,d.y,e.y});
      double x1=std::max({a.x,b.x,d.x,e.x}),y1=std::max({a.y,b.y,d.y});bb={x0,y0,x1-x0,y1-y0};
    } else bb=bounds_of(polys);
    if(c.op==command::type::stroke){double pad=std::max(0.0,c.stroke.width)*0.5+1;bb.x-=pad;bb.y-=pad;bb.w+=2*pad;bb.h+=2*pad;}
    if(c.st.shade.blur>0||c.st.shade.c.a()>0){double px=std::abs(c.st.shade.dx)+c.st.shade.blur+1,py=std::abs(c.st.shade.dy)+c.st.shade.blur+1;bb.x-=px;bb.y-=py;bb.w+=2*px;bb.h+=2*py;}
    if(c.op==command::type::image&&(!c.image||c.image->width<=0||c.image->height<=0||c.image->stride<c.image->width*4||c.image->pixels.size()<size_t(c.image->stride)*size_t(c.image->height)||c.dst.w<=0||c.dst.h<=0))continue;
    bb=bb.intersect(c.st.clip).intersect({0,0,double(s.width()),double(s.height())});
    if(damage_.w>0&&damage_.h>0)bb=bb.intersect(damage_);
    int x0=std::max(0,int(std::floor(bb.x))),y0=std::max(0,int(std::floor(bb.y)));
    int x1=std::min(s.width(),int(std::ceil(bb.right()))),y1=std::min(s.height(),int(std::ceil(bb.bottom())));
    if(c.op==command::type::text) {
      auto& fm=text::font_manager::instance();text::font_request req;req.size_px=c.ts.size;auto rf=fm.resolve(req);
      text::render_options opt=c.ts.options;opt.font_size_px=c.ts.size;
      double scale=std::sqrt(std::abs(c.st.transform.a*c.st.transform.d-c.st.transform.b*c.st.transform.c));
      opt.device_scale*=std::max(0.01,scale*dpi_);text::layout_constraints lc;point origin=c.st.transform.apply(c.origin);lc.origin={origin.x,origin.y,0,0};
      auto L=text::layout_text(c.text,rf,opt,lc);painter p(&s);p.push_clip(c.st.clip);auto tc=c.paint.sample(origin);tc=tc.alpha(tc.a()*c.st.opacity);p.draw_layout(L,tc,opt);continue;
    }
    auto sample_shape=[&](point q){if(c.op==command::type::fill)return inside(polys,q,c.rule);if(c.op==command::type::stroke)return stroke_hit(polys,q,c.stroke);return false;};
    for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
      constexpr point offsets[4]={{0.25,0.25},{0.75,0.25},{0.25,0.75},{0.75,0.75}};
      int covered=0;point center{x+0.5,y+0.5};
      if(c.op==command::type::clear){
        if(clipped(c.st,center)){point local=inverse_apply(c.st.transform,center);
          if(std::isfinite(local.x)&&local.x>=c.dst.x&&local.y>=c.dst.y&&local.x<c.dst.right()&&local.y<c.dst.bottom()){
            auto* z=s.pixels()+size_t(y)*s.stride()+size_t(x)*4;z[0]=z[1]=z[2]=z[3]=0;
          }}continue;
      }
      if(c.op==command::type::image){if(!clipped(c.st,center))continue;point local=inverse_apply(c.st.transform,center);if(!std::isfinite(local.x))continue;double u=(local.x-c.dst.x)/c.dst.w,v=(local.y-c.dst.y)/c.dst.h;if(u<0||v<0||u>=1||v>=1)continue;int ix=std::max(0,std::min(c.image->width-1,int(u*c.image->width))),iy=std::max(0,std::min(c.image->height-1,int(v*c.image->height)));auto* z=c.image->pixels.data()+size_t(iy)*c.image->stride+size_t(ix)*4;cppux::color col=c.image->format==pixel_format::bgra8888?cppux::color(z[2]/255.0,z[1]/255.0,z[0]/255.0,z[3]/255.0):cppux::color(z[0]/255.0,z[1]/255.0,z[2]/255.0,z[3]/255.0);blend_pixel(s,x,y,col,c.st.opacity*c.opacity,c.st.mode);continue;}
      for(auto o:offsets){point q{x+o.x,y+o.y};if(clipped(c.st,q)&&sample_shape(q))++covered;}
      if(c.st.shade.blur>0||c.st.shade.c.a()>0){ // soft-ish shadow from a 3x3 coverage estimate
        int sh=0;for(double oy:{-0.5,0.0,0.5})for(double ox:{-0.5,0.0,0.5}){point q{x+0.5+ox*c.st.shade.blur-c.st.shade.dx,y+0.5+oy*c.st.shade.blur-c.st.shade.dy};if(clipped(c.st,q)&&sample_shape(q))++sh;}
        if(sh)blend_pixel(s,x,y,c.st.shade.c,c.st.opacity*(double(sh)/9.0),c.st.mode);
      }
      if(covered){point local=inverse_apply(c.st.transform,center);if(!std::isfinite(local.x))continue;auto col=c.paint.sample(local);blend_pixel(s,x,y,col,c.st.opacity*(covered/4.0),c.st.mode);}
    }
  }
  damage_={};
}
} // namespace cppux::canvas

namespace cppux {
void canvas_element::request_frame(){ if(auto* app=client_app::instance()) app->request_repaint(); }
void canvas_element::paint(painter& p){
  element::paint(p);
  auto* s=p.target(); if(!s || !paint_) return;
  if(!context_ || context_->width()!=s->width() || context_->height()!=s->height())
    context_=std::make_unique<canvas::context>(s->width(),s->height());
  context_->reset();
  const rect b=box();
  if(b.w>0&&b.h>0){
    context_->save();context_->translate(b.x,b.y);
    canvas::path bounds;bounds.move_to(0,0).line_to(b.w,0).line_to(b.w,b.h).line_to(0,b.h).close();
    context_->clip(bounds);
  }
  paint_(*context_);
  if(b.w>0&&b.h>0)context_->restore();
  context_->render(*s);
}
bool canvas_element::dispatch(const serialized_event& e){
  bool handled=element::dispatch(e);
  if(pointer_){ canvas::pointer_event p; p.x=e.mouse_x-box().x;p.y=e.mouse_y-box().y;p.delta=e.wheel_delta;p.button=mouse_button(e.button);if(context_)p.hit=context_->hit_test({e.mouse_x,e.mouse_y});
    switch(e.type){case event_type::mouse_move:p.kind="move";break;case event_type::mouse_down:p.kind="down";break;case event_type::mouse_up:p.kind="up";break;case event_type::mouse_enter:p.kind="enter";break;case event_type::mouse_leave:p.kind="leave";break;case event_type::wheel:p.kind="wheel";break;default:break;}
    if(!p.kind.empty()) pointer_(p);
  } return handled;
}
} // namespace cppux
