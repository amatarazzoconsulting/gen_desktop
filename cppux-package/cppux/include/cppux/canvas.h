#pragma once
#include "common.h"
#include "backend/device.h"
#include "text/layout.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace cppux { class painter; }
namespace cppux::canvas {

enum class fill_rule : uint8_t { nonzero, evenodd };
enum class line_cap : uint8_t { butt, round, square };
enum class line_join : uint8_t { miter, round, bevel };
enum class blend : uint8_t { normal, multiply, screen, overlay, add };
struct stop { double pos=0; cppux::color c{}; };
struct image_data { int width=0,height=0,stride=0; pixel_format format=pixel_format::rgba8888; std::vector<uint8_t> pixels; };
using image_ref = std::shared_ptr<const image_data>;
using icon_ref = image_ref;
struct text_style { double size=14; text_align align=text_align::left; text::render_options options{}; };
struct shadow { double dx=0,dy=0,blur=0; cppux::color c=cppux::color::transparent(); };
using layer_id = uint64_t;

class CPPUX_API path {
public:
  enum class verb : uint8_t { move,line,close };
  struct node { verb op; point p; };
  path& move_to(double x,double y); path& line_to(double x,double y);
  path& quad_to(double cx,double cy,double x,double y);
  path& cubic_to(double a,double b,double c,double d,double x,double y);
  path& arc(double cx,double cy,double r,double a0,double a1,bool ccw=false);
  path& ellipse(double cx,double cy,double rx,double ry,double rot=0);
  path& rounded_rect(const rect&,double r); path& close(); path& add_path(const path&);
  rect bounds() const; uint64_t key() const; bool empty() const { return nodes_.empty(); }
  const std::vector<node>& nodes() const { return nodes_; }
private: std::vector<node> nodes_;
};
struct stroke_style { double width=1; line_cap cap=line_cap::round; line_join join=line_join::round; double miter_limit=4; std::vector<double> dash; double dash_offset=0; };
class CPPUX_API brush {
public:
  enum class kind : uint8_t { solid,linear,radial,conic,pattern };
  static brush solid(cppux::color); static brush linear(point,point,std::vector<stop>);
  static brush radial(point,double,point,double,std::vector<stop>);
  static brush conic(point,double,std::vector<stop>); static brush pattern(image_ref,bool repeat);
  cppux::color sample(point) const;
  kind type() const { return kind_; }
private:
  kind kind_=kind::solid; cppux::color color_{}; point a_{},b_{}; double r0_=0,r1_=0,angle_=0;
  bool repeat_=false; image_ref image_; std::vector<stop> stops_;
};
struct pointer_event { double x=0,y=0,delta=0; mouse_button button=mouse_button::none; std::string kind,hit; };

class CPPUX_API context {
public:
  explicit context(int width=0,int height=0,double dpi=1.0);
  void save(); void restore(); void translate(double,double); void rotate(double); void scale(double,double); void reset_transform();
  void clip(const path&,fill_rule=fill_rule::nonzero); void set_blend(blend); void set_opacity(double);
  void set_shadow(const shadow&); void clear_shadow();
  void fill(const path&,const brush&,fill_rule=fill_rule::nonzero);
  void stroke(const path&,const brush&,const stroke_style& = {});
  void fill_rect(const rect&,const brush&); void stroke_rect(const rect&,const brush&,const stroke_style& = {});
  void clear(const rect&); void draw_image(image_ref,const rect&,double opacity=1); void draw_icon(icon_ref,const rect&,cppux::color tint);
  void draw_text(std::string_view,point,const text_style&,const brush&);
  layer_id push_layer(const rect&,double opacity=1); void pop_layer();
  void static_layer(std::string_view,std::function<void(context&)>); void drop_static(std::string_view);
  void hit_region(std::string,const path&); std::string hit_test(point) const;
  void invalidate(); void invalidate(const rect&); int width()const{return width_;} int height()const{return height_;} double dpi_scale()const{return dpi_;}
  void render(surface&);
  void reset();
public:
  struct matrix { double a=1,b=0,c=0,d=1,e=0,f=0; point apply(point p)const{return {a*p.x+c*p.y+e,b*p.x+d*p.y+f};} };
private:
  struct state { matrix transform{}; double opacity=1; blend mode=blend::normal; rect clip{}; shadow shade{}; std::vector<std::vector<std::vector<point>>> clip_paths; std::vector<fill_rule> clip_rules; };
  struct command { enum class type:uint8_t{fill,stroke,image,text,clear}; type op; path shape; brush paint; fill_rule rule=fill_rule::nonzero; stroke_style stroke{}; state st{}; image_ref image; rect dst{}; double opacity=1; std::string text; point origin{}; text_style ts{}; };
  int width_=0,height_=0; double dpi_=1; state state_{}; std::vector<state> stack_; std::vector<command> commands_;
  std::vector<std::pair<rect,double>> layers_; std::unordered_map<std::string,std::vector<command>> static_;
  std::vector<std::pair<std::string,path>> hits_; rect damage_{};
  void append(command c);
};
} // namespace cppux::canvas
