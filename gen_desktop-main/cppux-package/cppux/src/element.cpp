#include "cppux/element.h"
#include "cppux/render/painter.h"
#include "cppux/text/utf8.h"
#include <sstream>
#include <algorithm>
#include <cmath>

namespace cppux {

// ---------------- value / color ----------------
value::value(std::string_view s) : num_(0), unit_(unit::px) {
  size_t i=0; while(i<s.size() && isspace((unsigned char)s[i])) ++i;
  size_t j=i; bool dot=false;
  while (j<s.size() && (isdigit((unsigned char)s[j]) || (s[j]=='.'&&!dot))) { if(s[j]=='.')dot=true; ++j; }
  if (j==i) { unit_=unit::auto_; return; }
  num_ = std::stod(std::string(s.substr(i,j-i)));
  std::string u(s.substr(j));
  while(!u.empty() && isspace((unsigned char)u.front())) u.erase(u.begin());
  if      (u=="pt") unit_=unit::pt;
  else if (u=="em") unit_=unit::em;
  else if (u=="%")  unit_=unit::pct;
  else if (u=="auto") unit_=unit::auto_;
  else unit_=unit::px;
}
double value::to_px(double parent,double font) const {
  switch(unit_){
    case unit::px: return num_;
    case unit::pt: return num_*96.0/72.0;
    case unit::em: return num_*font;
    case unit::pct:return num_*parent/100.0;
    default: return 0;
  }
}
std::string value::str() const {
  const char* u = unit_==unit::pt?"pt":unit_==unit::em?"em":unit_==unit::pct?"%":
                  unit_==unit::auto_?"auto":"px";
  std::ostringstream o; o<<num_<<u; return o.str();
}

static const std::unordered_map<std::string,uint32_t> kColors = {
  {"black",0x000000},{"white",0xFFFFFF},{"red",0xFF0000},{"green",0x00FF00},{"blue",0x0000FF},
  {"yellow",0xFFFF00},{"cyan",0x00FFFF},{"magenta",0xFF00FF},{"gray",0x808080},
  {"darkgray",0xA9A9A9},{"lightgray",0xD3D3D3},{"orange",0xFFA500},{"purple",0x800080},
  {"brown",0xA52A2A},{"pink",0xFFC0CB},{"navy",0x000080},{"teal",0x008080},{"olive",0x808000},
  {"maroon",0x800000},{"coral",0xFF7F50},{"crimson",0xDC143C},{"gold",0xFFD700},
  {"silver",0xC0C0C0},{"violet",0xEE82EE},{"transparent",0x000000}
};
color::color(std::string_view name) : r_(0),g_(0),b_(0),a_(1) {
  std::string l(name); std::transform(l.begin(),l.end(),l.begin(),::tolower);
  if (!l.empty() && l[0]=='#') { *this = hex(l); return; }
  auto it=kColors.find(l);
  if (it!=kColors.end()) { *this = color(it->second); if (l=="transparent") a_=0; }
}
color::color(uint32_t h) : r_(((h>>16)&255)/255.0), g_(((h>>8)&255)/255.0),
                           b_((h&255)/255.0), a_(1) {}
color color::hex(std::string_view s) {
  if (!s.empty() && s[0]=='#') s.remove_prefix(1);
  uint32_t v=0; for(char c:s){ v<<=4;
    v |= (c>='0'&&c<='9')?uint32_t(c-'0'):(c>='a'&&c<='f')?uint32_t(c-'a'+10):
         (c>='A'&&c<='F')?uint32_t(c-'A'+10):0u; }
  if (s.size()==3) v = ((v&0xF00)<<8)|((v&0xF00)<<4)|(v&0xF00)>>4 |
                       ((v&0x0F0)<<8)|((v&0x0F0)<<4)|(v&0x00F)<<4|(v&0x00F);
  return color(v);
}
color color::hsl(double h,double s,double l,double a) {
  h=std::fmod(h,360.0); if(h<0)h+=360; s=std::clamp(s,0.,1.); l=std::clamp(l,0.,1.);
  double c=(1-std::abs(2*l-1))*s, hp=h/60, x=c*(1-std::abs(std::fmod(hp,2)-1));
  double r=0,g=0,b=0;
  if(hp<1){r=c;g=x;} else if(hp<2){r=x;g=c;} else if(hp<3){g=c;b=x;}
  else if(hp<4){g=x;b=c;} else if(hp<5){r=x;b=c;} else {r=c;b=x;}
  double m=l-c/2; return {r+m,g+m,b+m,a};
}
color color::lighter(double k) const {
  return {std::min(1.,r_+k),std::min(1.,g_+k),std::min(1.,b_+k),a_}; }
color color::darker(double k) const {
  return {std::max(0.,r_-k),std::max(0.,g_-k),std::max(0.,b_-k),a_}; }
uint32_t color::rgb() const {
  return (uint32_t(std::lround(r_*255))<<16)|(uint32_t(std::lround(g_*255))<<8)|
          uint32_t(std::lround(b_*255)); }
std::string color::hex() const {
  char b[8]; snprintf(b,sizeof(b),"#%02X%02X%02X",
    int(std::lround(r_*255)),int(std::lround(g_*255)),int(std::lround(b_*255))); return b; }

// ---------------- arena ----------------
element_arena& element_arena::instance(){ static element_arena a; return a; }
std::unique_ptr<element> element_arena::adopt(element* e) {
  for (auto it=owned_.begin(); it!=owned_.end(); ++it)
    if (it->get()==e) { auto p=std::move(*it); owned_.erase(it); return p; }
  return nullptr;   // not arena-owned: caller keeps ownership
}
void element::release_from_arena(element* e){ element_arena::instance().adopt(e); }

// ---------------- element ----------------
element::element(std::string tag) : tag_(std::move(tag)) {}

element& element::add(std::unique_ptr<element> c) {
  if (!c) return *this;
  c->parent_ = this; children_.push_back(std::move(c)); return *this;
}
element& element::add(element& a) {
  if (auto p = element_arena::instance().adopt(&a)) return add(std::move(p));
  return *this;                       // already owned elsewhere: no-op, never double-free
}
element& element::remove(element* c) {
  auto it=std::find_if(children_.begin(),children_.end(),
                       [c](const auto& p){return p.get()==c;});
  if(it!=children_.end()){ (*it)->parent_=nullptr; children_.erase(it); }
  return *this;
}
void element::detach(){ if(parent_) parent_->remove(this); }
void element::clear(){ for(auto&c:children_)c->parent_=nullptr; children_.clear(); text_.clear(); }
element& element::text(const std::string& t){ text_=t; cursor_=int(t.size()); return *this; }
element& element::operator<<(const std::string& s){ text_+=s; cursor_=int(text_.size()); return *this; }
void element::insert(const std::string& t){ text_.insert(size_t(cursor_),t); cursor_+=int(t.size()); }
void element::erase_left(){ if(cursor_>0){ text_.erase(size_t(cursor_-1),1); --cursor_; } }
void element::erase_right(){ if(cursor_<int(text_.size())) text_.erase(size_t(cursor_),1); }
void element::cursor_left(){ if(cursor_>0)--cursor_; }
void element::cursor_right(){ if(cursor_<int(text_.size()))++cursor_; }
void element::focus(bool f){
  if (focus_ == f) return;
  focus_ = f;
  auto it = handlers_.find(f ? event_type::focus : event_type::blur);
  if (it != handlers_.end()) { serialized_event ev; ev.type = f ? event_type::focus : event_type::blur; it->second(ev); }
}

bool element::dispatch(const serialized_event& e) {
  if (disabled_) return false;
  if (e.type == event_type::click && focusable_) focus_self();
  auto it = handlers_.find(e.type);
  if (it != handlers_.end()) { it->second(e); return true; }
  if (e.bubbles && parent_) return parent_->dispatch(e);
  return false;
}
element* element::hit_test(double x,double y) {
  for (auto it=children_.rbegin(); it!=children_.rend(); ++it)
    if (auto* h=(*it)->hit_test(x,y)) return h;
  return box_.contains(x,y) ? this : nullptr;
}

void element::layout(rect avail, painter& p) {
  const double fs = style_.font_size.to_px(avail.h, 16);
  const double pad = style_.padding.to_px(avail.w, fs);
  const double mar = style_.margin.to_px(avail.w, fs);
  double W = style_.width.is_auto() ? avail.w - mar*2
           : style_.width.to_px(avail.w, fs);
  box_.x = avail.x + mar; box_.y = avail.y + mar; box_.w = W;

  double cy = box_.y + pad;
  double inner_w = W - pad*2;
  double cx = box_.x + pad;
  double gap = style_.gap.to_px(inner_w, fs);
  bool row = style_.display==display_type::flex && style_.direction==flex_dir::row;

  if (!text_.empty()) {
    text::font_request req;
    req.families = {style_.font_family};
    req.w = text::weight(style_.font_weight);
    req.size_px = fs;
    auto rf = text::font_manager::instance().resolve(req);
    text::render_options o = style_.text_opts;
    o.font_size_px = fs;
    o.device_scale = p.target()->width() > 0 ? 1.0 : 1.0;
    o.align = style_.align;
    if (style_.line_height.num()>0) {
      if (style_.line_height.units()==unit::em) {
        o.lh_mode = text::line_height_mode::multiplier; o.line_height = style_.line_height.num();
      } else { o.lh_mode = text::line_height_mode::explicit_;
               o.line_height = style_.line_height.to_px(avail.h, fs); }
    }
    std::string shown = text_;
    if (shown.empty() && !style_.placeholder.empty()) shown = style_.placeholder;
    text::layout_constraints cons; cons.max_width = inner_w;
    cons.origin = {cx, cy, inner_w, 0};
    text_layout_ = text::layout_text(shown, rf, o, cons);
    if (row) { cx += text_layout_.width + gap; cy = std::max(cy, box_.y+pad); }
    else cy += text_layout_.height;
    box_.h = std::max(box_.h, text_layout_.height + pad*2);
    if (row) box_.w = std::max(box_.w, text_layout_.width + pad*2);
  }

  for (auto& c : children_) {
    if (c->style_.display == display_type::none) continue;
    rect slot = row ? rect{cx, box_.y+pad, std::max(0.0, box_.x+box_.w-pad-cx), avail.h}
                    : rect{box_.x+pad, cy, inner_w, avail.h};
    c->layout(slot, p);
    if (row) { cx += c->box().w + gap; box_.h = std::max(box_.h, c->box().h + pad*2); }
    else     { cy += c->box().h; }
  }
  double content_h = cy - box_.y + pad;
  box_.h = style_.height.is_auto() ? std::max(box_.h, content_h)
                                   : style_.height.to_px(avail.h, fs);
  if (row && !style_.width.is_auto()) box_.w = W;
  else if (row) box_.w = cx - box_.x + pad - gap;
}

void element::paint(painter& p) {
  if (style_.display == display_type::none) return;
  if (style_.bg.a() > 0) p.fill_rounded(box_, style_.radius.to_px(box_.w,16), style_.bg);
  if (style_.border != border_style::none)
    p.stroke_rect(box_, style_.border_color, style_.border_width.to_px(box_.w,16));
  if (!text_layout_.glyphs.empty()) {
    text::render_options o = style_.text_opts;
    o.font_size_px = style_.font_size.to_px(box_.h,16);
    color fg = style_.fg;
    if (!text_.empty() && !style_.placeholder.empty()) fg = fg.alpha(0.45);
    p.draw_layout(text_layout_, fg, o);
  }
  if (focus_ && tag_=="textbox") {
    double x = box_.x + style_.padding.to_px(box_.w,16);
    if (text_layout_.glyphs.size())
      x = text_layout_.glyphs.back().x + text_layout_.glyphs.back().advance;
    p.fill_rect({x, box_.y+4, 1.5, box_.h-8}, style_.fg);
  }
  for (auto& c : children_) c->paint(p);
  if (focus_ && focusable_) p.stroke_rect(box_, color(0x2F6FEB), 2);
}

std::string element::serialize() const {
  std::ostringstream ss;
  ss << '<' << tag_;
  if (!style_.id.empty())        ss << " id=\"" << style_.id << '"';
  if (!style_.class_name.empty())ss << " class=\"" << style_.class_name << '"';
  ss << " style=\"";
  if (!style_.width.is_auto())   ss << "width:"  << style_.width.str()  << ';';
  if (!style_.height.is_auto())  ss << "height:" << style_.height.str() << ';';
  if (style_.padding.num())      ss << "padding:"<< style_.padding.str()<< ';';
  if (style_.margin.num())       ss << "margin:" << style_.margin.str() << ';';
  if (style_.bg.a()>0)           ss << "background:" << style_.bg.hex() << ';';
  ss << "color:" << style_.fg.hex() << ';';
  ss << "font-size:" << style_.font_size.str() << ';';
  ss << "font-family:" << style_.font_family << ';';
  ss << "font-weight:" << style_.font_weight << ';';
  ss << "display:" << int(style_.display) << ';';
  ss << '"';
  ss << '>';
  for (char c : text_) {
    switch(c){ case '<': ss<<"&lt;";break; case '>': ss<<"&gt;";break;
               case '&': ss<<"&amp;";break; default: ss<<c; }
  }
  for (auto& c : children_) ss << c->serialize();
  ss << "</" << tag_ << '>';
  return ss.str();
}

// ---------------- keyboard focus ----------------
namespace {
void collect_focusable(element* e, std::vector<element*>& out) {
  if (!e || e->css().display == display_type::none || e->disabled()) return;
  if (e->focusable()) out.push_back(e);
  for (auto& c : e->children()) collect_focusable(c.get(), out);
}
bool activate(element& el) {
  serialized_event c; c.type = event_type::click; c.bubbles = false;
  return el.dispatch(c);
}
bool is_key(const serialized_event& e) {
  return e.type == event_type::key_down || e.type == event_type::key_press;
}
}

element* element::root() {
  element* r = this;
  while (r->parent_) r = r->parent_;
  return r;
}

void element::focus_self() {
  std::vector<element*> order;
  collect_focusable(root(), order);
  for (auto* e : order) if (e != this) e->focus(false);
  focus(true);
}

element* element::focus_next(bool backward) {
  std::vector<element*> order;
  collect_focusable(root(), order);
  if (order.empty()) return nullptr;
  int idx = -1;
  for (int i = 0; i < int(order.size()); ++i) if (order[size_t(i)]->focused()) { idx = i; break; }
  const int n = int(order.size());
  int next = idx < 0 ? (backward ? n-1 : 0)
                     : (backward ? (idx-1+n)%n : (idx+1)%n);
  element* target = order[size_t(next)];
  target->focus_self();
  return target;
}

bool element::dispatch_key(const serialized_event& e) {
  if (is_key(e) && e.key_code == uint16_t(key::tab))
    return focus_next(e.shift) != nullptr;
  std::vector<element*> order;
  collect_focusable(root(), order);
  for (auto* f : order) if (f->focused()) return f->key_press(e);
  return false;
}

bool textbox::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  switch (key(e.key_code)) {
    case key::backspace: erase_left(); return true;
    case key::del:       erase_right(); return true;
    case key::left:      cursor_left(); return true;
    case key::right:     cursor_right(); return true;
    case key::home:      cursor_home(); return true;
    case key::end:       cursor_end(); return true;
    default: break;
  }
  if (e.character) { insert(text::utf8_encode(e.character)); return true; }
  return false;
}

bool textarea::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  switch (key(e.key_code)) {
    case key::enter:     insert("\n"); return true;
    case key::backspace: erase_left(); return true;
    case key::del:       erase_right(); return true;
    case key::left:      cursor_left(); return true;
    case key::right:     cursor_right(); return true;
    case key::home:      cursor_home(); return true;
    case key::end:       cursor_end(); return true;
    default: break;
  }
  if (e.character) { insert(text::utf8_encode(e.character)); return true; }
  return false;
}

bool checkbox::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  return (e.key_code == uint16_t(key::space) || e.key_code == uint16_t(key::enter)) && activate(*this);
}
bool radio::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  return (e.key_code == uint16_t(key::space) || e.key_code == uint16_t(key::enter)) && activate(*this);
}
bool toggle::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  return (e.key_code == uint16_t(key::space) || e.key_code == uint16_t(key::enter)) && activate(*this);
}

bool slider::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  switch (key(e.key_code)) {
    case key::left: case key::down:  value_ = std::clamp(value_ - 0.05, 0.0, 1.0); return true;
    case key::right: case key::up:   value_ = std::clamp(value_ + 0.05, 0.0, 1.0); return true;
    case key::page_down:             value_ = std::clamp(value_ - 0.10, 0.0, 1.0); return true;
    case key::page_up:               value_ = std::clamp(value_ + 0.10, 0.0, 1.0); return true;
    case key::home:                  value_ = 0; return true;
    case key::end:                   value_ = 1; return true;
    default: return false;
  }
}

bool dropdown::key_press(const serialized_event& e) {
  if (!is_key(e) || options_.empty()) return false;
  switch (key(e.key_code)) {
    case key::up:   select_index(selected_ - 1); return true;
    case key::down: select_index(selected_ + 1); return true;
    case key::home: select_index(0); return true;
    case key::end:  select_index(int(options_.size()) - 1); return true;
    default: return false;
  }
}

bool menu_item::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  if (e.key_code == uint16_t(key::enter) || e.key_code == uint16_t(key::space))
    return activate(*this);
  if (e.key_code != uint16_t(key::up) && e.key_code != uint16_t(key::down)) return false;
  auto* par = parent();
  if (!par) return false;
  std::vector<element*> items;
  for (auto& c : par->children())
    if (dynamic_cast<menu_item*>(c.get()) && !c->disabled()) items.push_back(c.get());
  int idx = -1;
  for (int i = 0; i < int(items.size()); ++i) if (items[size_t(i)] == this) idx = i;
  if (idx < 0) return false;
  const int n = int(items.size());
  int next = e.key_code == uint16_t(key::up) ? (idx-1+n)%n : (idx+1)%n;
  items[size_t(next)]->focus_self();
  return true;
}

tab& tab::selected(bool s) {
  selected_ = s;
  css().font_weight = s ? 600 : 400;
  css().fg = s ? color(0x2F6FEB) : color::black();
  return *this;
}

bool tab::dispatch(const serialized_event& e) {
  if (!disabled() && e.type == event_type::click) {
    if (auto* par = parent()) for (auto& c : par->children())
      if (auto* t = dynamic_cast<tab*>(c.get()); t && t != this) t->selected(false);
    selected(true);
  }
  return element::dispatch(e);
}

bool tab::key_press(const serialized_event& e) {
  if (!is_key(e)) return false;
  if (e.key_code != uint16_t(key::left) && e.key_code != uint16_t(key::right)) return false;
  auto* par = parent();
  if (!par) return false;
  std::vector<tab*> tabs_;
  for (auto& c : par->children())
    if (auto* t = dynamic_cast<tab*>(c.get()); t && !t->disabled()) tabs_.push_back(t);
  int idx = -1;
  for (int i = 0; i < int(tabs_.size()); ++i) if (tabs_[size_t(i)] == this) idx = i;
  if (idx < 0) return false;
  const int n = int(tabs_.size());
  int next = e.key_code == uint16_t(key::left) ? (idx-1+n)%n : (idx+1)%n;
  tab* target = tabs_[size_t(next)];
  for (auto* t : tabs_) t->selected(t == target);
  target->focus_self();
  return true;
}

void spinner::paint(painter& p) {
  rect b = box();
  double cx = b.x + b.w*0.5, cy = b.y + b.h*0.5;
  double r = std::min(b.w, b.h)*0.34;
  double d = std::max(2.0, std::min(b.w, b.h)*0.16);
  for (int i = 0; i < 8; ++i) {
    double a = i * 3.14159265358979323846 / 4.0;
    double x = cx + std::cos(a)*r - d*0.5;
    double y = cy + std::sin(a)*r - d*0.5;
    p.fill_rounded({x,y,d,d}, d*0.5, color(0x2F6FEB).alpha(0.25 + 0.75*(i/7.0)));
  }
}

// ---------------- control painting ----------------
namespace {
inline color accent() { return color(0x2F6FEB); }
inline color track()  { return color(0xD0D4DA); }
inline double clamp01(double v){ return v<0?0:(v>1?1:v); }
}

bool checkbox::dispatch(const serialized_event& e) {
  bool handled = false;
  if (!disabled() && e.type == event_type::click) { checked_ = !checked_; handled = true; }
  return element::dispatch(e) || handled;
}

bool radio::dispatch(const serialized_event& e) {
  bool handled = false;
  if (!disabled() && e.type == event_type::click) {
    checked_ = true; handled = true;
    if (auto* par = parent()) for (auto& c : par->children())
      if (auto* r = dynamic_cast<radio*>(c.get()); r && r != this) r->checked_ = false;
  }
  return element::dispatch(e) || handled;
}

bool toggle::dispatch(const serialized_event& e) {
  bool handled = false;
  if (!disabled() && e.type == event_type::click) { checked_ = !checked_; handled = true; }
  return element::dispatch(e) || handled;
}

bool slider::dispatch(const serialized_event& e) {
  bool handled = false;
  if (!disabled() && e.type == event_type::click) {
    rect b = box();
    if (b.w > 0) { value_ = clamp01((e.mouse_x - b.x) / b.w); handled = true; }
  }
  return element::dispatch(e) || handled;
}

void separator::paint(painter& p) {
  // A hairline rule: draw the line rather than filling the whole element box.
  rect b = box();
  double y = b.y + b.h*0.5;
  color c = css().bg.a() > 0 ? css().bg : color::gray();
  p.fill_rect({b.x, y-0.5, b.w, std::max(1.0, b.h)}, c);
}

void checkbox::paint(painter& p) {
  element::paint(p);
  if (!checked_) return;
  rect b = box();
  double inset = std::min(b.w, b.h) * 0.24;
  p.fill_rounded({b.x+inset, b.y+inset, b.w-2*inset, b.h-2*inset}, 2, accent());
}

void radio::paint(painter& p) {
  element::paint(p);
  if (!checked_) return;
  rect b = box();
  double inset = std::min(b.w, b.h) * 0.30;
  double d = std::max(1.0, std::min(b.w, b.h) - 2*inset);
  p.fill_rounded({b.x+(b.w-d)*0.5, b.y+(b.h-d)*0.5, d, d}, d*0.5, accent());
}

void toggle::paint(painter& p) {
  rect b = box();
  double r = b.h*0.5;
  p.fill_rounded(b, r, checked_ ? accent() : color(0x9AA0A6));
  double d = b.h*0.72;
  double pad = (b.h-d)*0.5;
  double x = checked_ ? b.x+b.w-d-pad : b.x+pad;
  p.fill_rounded({x, b.y+pad, d, d}, d*0.5, color::white());
}

void slider::paint(painter& p) {
  rect b = box();
  double cy = b.y + b.h*0.5;
  double th = std::max(2.0, b.h*0.18);
  double r = th*0.5;
  double v = clamp01(value_);
  p.fill_rounded({b.x, cy-r, b.w, th}, r, track());
  if (v > 0) p.fill_rounded({b.x, cy-r, b.w*v, th}, r, accent());
  double d = b.h*0.70;
  double x = b.x + b.w*v - d*0.5;
  p.fill_rounded({x, b.y+(b.h-d)*0.5, d, d}, d*0.5, color::white());
  p.stroke_rect({x, b.y+(b.h-d)*0.5, d, d}, accent(), 1);
}

void progress::paint(painter& p) {
  rect b = box();
  double r = std::min(b.w, b.h)*0.5;
  double v = clamp01(value_);
  p.fill_rounded(b, r, track());
  if (v > 0) p.fill_rounded({b.x, b.y, b.w*v, b.h}, std::min(r, b.w*v*0.5), accent());
}

} // namespace cppux
