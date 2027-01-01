/** @file element.h @brief DOM. Fixes the 4.0 ownership + attribute-serialisation bugs. MIT. */
#pragma once
#include "common.h"
#include "text/layout.h"
#include "render/painter.h"
#include "canvas.h"
#include <any>
#include <typeindex>
#include <functional>
#include <memory>

namespace cppux {

struct style {
  value width{0,unit::auto_}, height{0,unit::auto_};
  value margin{0}, padding{0}, gap{0};
  value top{0},left{0},right{0},bottom{0};
  color bg = color::transparent(), fg = color::black(), border_color = color::gray();
  border_style border = border_style::none;
  value border_width{1}, radius{0}, font_size{16};
  display_type display = display_type::block;
  position_type position = position_type::static_;
  flex_dir direction = flex_dir::column;
  std::string font_family = "sans-serif";
  int font_weight = 400;
  text_align align = text_align::left;
  value line_height{0};
  double opacity = 1.0;
  int z_index = 0;
  cursor_type cursor = cursor_type::arrow;
  std::string id, class_name, placeholder;
  text::render_options text_opts;
};

// ---- typed attribute structs: each knows how to apply itself to a style.
#define CPPUX_PROP(Name, Type, Field)                                          \
  struct Name { Type v; explicit Name(Type v_) : v(v_) {}                      \
                void apply(style& s) const { s.Field = v; } }

CPPUX_PROP(x,            value, left);
CPPUX_PROP(y,            value, top);
CPPUX_PROP(w,            value, width);
CPPUX_PROP(h,            value, height);
CPPUX_PROP(top,          value, top);
CPPUX_PROP(left,         value, left);
CPPUX_PROP(right,        value, right);
CPPUX_PROP(bottom,       value, bottom);
CPPUX_PROP(width,        value, width);
CPPUX_PROP(height,       value, height);
CPPUX_PROP(margin,       value, margin);
CPPUX_PROP(padding,      value, padding);
CPPUX_PROP(gap,          value, gap);
CPPUX_PROP(bg,           color, bg);
CPPUX_PROP(fg,           color, fg);
CPPUX_PROP(border_color, color, border_color);
CPPUX_PROP(font_family,  std::string, font_family);
CPPUX_PROP(font_size,    value, font_size);
CPPUX_PROP(font_weight,  int,   font_weight);
CPPUX_PROP(text_alignment, text_align, align);
CPPUX_PROP(line_height,  value, line_height);
CPPUX_PROP(display,      display_type, display);
CPPUX_PROP(position,     position_type, position);
CPPUX_PROP(border,       border_style, border);
CPPUX_PROP(radius,       value, radius);
CPPUX_PROP(opacity,      double, opacity);
CPPUX_PROP(z_index,      int,    z_index);
CPPUX_PROP(cursor,       cursor_type, cursor);
CPPUX_PROP(id,           std::string, id);
CPPUX_PROP(class_,       std::string, class_name);
CPPUX_PROP(placeholder,  std::string, placeholder);
CPPUX_PROP(flex_direction, flex_dir, direction);
#undef CPPUX_PROP

struct text_options { text::render_options v;
  explicit text_options(text::render_options v_):v(v_){}
  void apply(style& s) const { s.text_opts = v; } };

class CPPUX_API element {
public:
  using handler = std::function<void(const serialized_event&)>;
  explicit element(std::string tag);
  virtual ~element() = default;
  element(const element&) = delete;
  element& operator=(const element&) = delete;

  // ---- tree ----
  element* parent() const { return parent_; }
  const std::vector<std::unique_ptr<element>>& children() const { return children_; }
  element& add(std::unique_ptr<element> child);
  element& add(element& arena_owned);            // adopts from create<T>() arena
  element& remove(element* child);
  void detach();
  void clear();

  // ---- attributes ----
  template<class T> element& set(const T& a) {
    attrs_[std::type_index(typeid(T))] = a;
    a.apply(style_);
    return *this;
  }
  template<class... A> element& attr(A&&... a) { (set(std::forward<A>(a)), ...); return *this; }
  template<class T> T* get() {
    auto it = attrs_.find(std::type_index(typeid(T)));
    return it==attrs_.end() ? nullptr : std::any_cast<T>(&it->second);
  }
  style& css() { return style_; }
  const style& css() const { return style_; }

  // ---- content ----
  element& text(const std::string& t);
  std::string text() const { return text_; }
  element& operator<<(const std::string& s);
  element& operator<<(const char* s) { return *this << std::string(s); }
  void insert(const std::string&); void erase_left(); void erase_right();
  void cursor_left(); void cursor_right();
  void cursor_home() { cursor_ = 0; }
  void cursor_end() { cursor_ = int(text_.size()); }
  void focus(bool f); bool focused() const { return focus_; }
  bool focusable() const { return focusable_; }
  element& focusable(bool f) { focusable_ = f; return *this; }
  void disabled(bool d) { disabled_=d; } bool disabled() const { return disabled_; }

  // ---- keyboard focus ----
  element* root();
  element* focus_next(bool backward = false);   ///< Tab / Shift+Tab traversal
  void focus_self();                            ///< focus this, clearing the tree
  bool dispatch_key(const serialized_event& e); ///< Tab traversal + route to focus
  virtual bool key_press(const serialized_event& e) { return false; }

  // ---- events ----
  element& on(event_type t, handler h) { handlers_[t]=std::move(h); return *this; }
  element& on_click(handler h) { return on(event_type::click, std::move(h)); }
  virtual bool dispatch(const serialized_event& e);

  // ---- layout / paint ----
  rect box() const { return box_; }
  void layout(rect avail, painter& p);
  virtual void paint(painter& p);
  element* hit_test(double x, double y);

  // ---- serialisation (for the remote desktop transport) ----
  std::string serialize() const;
  const std::string& tag() const { return tag_; }

  static void release_from_arena(element* e);
private:
  element* parent_ = nullptr;
  std::vector<std::unique_ptr<element>> children_;
  std::unordered_map<std::type_index, std::any> attrs_;
  std::unordered_map<event_type, handler> handlers_;
  std::string tag_, text_;
  style style_;
  rect box_{};
  text::layout_result text_layout_;
  int cursor_ = 0;
  bool focus_ = false, disabled_ = false, focusable_ = false;
  friend class element_arena;
};

// Native vector canvas element. The drawing callback records a frame into the
// CPU vector renderer; the same element participates in the ordinary DOM tree.
class CPPUX_API canvas_element : public element {
public:
  explicit canvas_element(std::string id = "") : element("canvas") { if(!id.empty()) attr(cppux::id(std::move(id))); }
  void on_paint(std::function<void(canvas::context&)> fn) { paint_ = std::move(fn); }
  void on_pointer(std::function<void(const canvas::pointer_event&)> fn) { pointer_ = std::move(fn); }
  void request_frame();
  void set_frame_interval(int ms) { frame_interval_ = std::max(0,ms); }
  int frame_interval() const { return frame_interval_; }
  void paint(painter& p) override;
  bool dispatch(const serialized_event& e) override;
private:
  std::function<void(canvas::context&)> paint_;
  std::function<void(const canvas::pointer_event&)> pointer_;
  std::unique_ptr<canvas::context> context_;
  int frame_interval_=0;
};

// ---- standard elements ----
#define CPPUX_ELEMENT(Cls, Tag, ...)                                           \
  class Cls : public element { public:                                         \
    explicit Cls(const std::string& t = "") : element(Tag) { __VA_ARGS__;      \
      if (!t.empty()) text(t); } }

class document : public element { public: document() : element("doc") {
  attr(display(display_type::block), width(100_pct), height(100_pct), bg(color::white())); } };
class title : public element { public: explicit title(const std::string& t="") : element("title") {
  attr(display(display_type::block), font_size(24_pt), font_weight(700)); if(!t.empty()) text(t);} };
class heading1 : public element { public: explicit heading1(const std::string& t="") : element("h1") {
  attr(display(display_type::block), font_size(2_em), font_weight(700)); if(!t.empty()) text(t);} };
class heading2 : public element { public: explicit heading2(const std::string& t="") : element("h2") {
  attr(display(display_type::block), font_size(1.5_em), font_weight(600)); if(!t.empty()) text(t);} };
class heading3 : public element { public: explicit heading3(const std::string& t="") : element("h3") {
  attr(display(display_type::block), font_size(1.17_em), font_weight(600)); if(!t.empty()) text(t);} };
class paragraph : public element { public: explicit paragraph(const std::string& t="") : element("p") {
  attr(display(display_type::block), line_height(1.5_em)); if(!t.empty()) text(t);} };
class div : public element { public: div() : element("div") { attr(display(display_type::block)); } };
class span : public element { public: span() : element("span") { attr(display(display_type::inline_)); } };
class button : public element { public: explicit button(const std::string& l="") : element("button") {
  attr(display(display_type::inline_block), padding(8_px), bg(color::blue()), fg(color::white()),
       radius(4_px), cursor(cursor_type::hand)); focusable(true);
  if(!l.empty()) text(l);} };
class textbox : public element { public: explicit textbox(const std::string& ph="") : element("textbox") {
  attr(display(display_type::inline_block), padding(8_px), border(border_style::solid),
       border_color(color::gray()), bg(color::white()), width(200_px), cursor(cursor_type::text));
  focusable(true);
  if(!ph.empty()) attr(placeholder(ph)); }
  bool key_press(const serialized_event& e) override;
  std::string value() const { return text(); } void value(const std::string& v){ text(v); } };
#undef CPPUX_ELEMENT

// ---- form / navigation / content elements --------------------------------
class label : public element { public: explicit label(const std::string& t="") : element("label") {
  attr(display(display_type::block)); if(!t.empty()) text(t);} };

class link : public element { public: explicit link(const std::string& t="") : element("a") {
  attr(display(display_type::inline_), fg(color::blue()), cursor(cursor_type::hand));
  focusable(true);
  if(!t.empty()) text(t);}
  element& url(const std::string& u){ url_=u; return *this; }
  const std::string& url() const { return url_; }
private: std::string url_; };

class textarea : public element { public: explicit textarea(const std::string& ph="") : element("textarea") {
  attr(display(display_type::block), padding(8_px), border(border_style::solid),
       border_color(color::gray()), bg(color::white()), width(240_px), height(96_px),
       cursor(cursor_type::text));
  css().text_opts.wrap = text::wrap_mode::word;
  focusable(true);
  if(!ph.empty()) attr(placeholder(ph)); }
  bool key_press(const serialized_event& e) override;
  std::string value() const { return text(); } void value(const std::string& v){ text(v); } };

class list : public element { public: list() : element("ul") {
  attr(display(display_type::block), padding(0_px), margin(0_px)); } };

class list_item : public element { public: explicit list_item(const std::string& t="") : element("li") {
  attr(display(display_type::block), padding(4_px)); if(!t.empty()) text(t);} };

class CPPUX_API separator : public element { public: separator() : element("hr") {
  attr(display(display_type::block), width(100_pct), height(1_px), margin(8_px), bg(color::gray())); }
  void paint(painter& p) override;
};

// Stateful controls paint their own chrome, so they are meant to be composed
// with a separate label inside a flex row.
class CPPUX_API checkbox : public element { public: checkbox() : element("checkbox") {
  attr(display(display_type::inline_block), width(16_px), height(16_px), radius(3_px),
       border(border_style::solid), border_color(color::gray()), bg(color::white()),
       cursor(cursor_type::hand)); focusable(true); }
  bool checked() const { return checked_; }
  checkbox& checked(bool c){ checked_=c; return *this; }
  void paint(painter& p) override;
  bool dispatch(const serialized_event& e) override;
  bool key_press(const serialized_event& e) override;
private: bool checked_ = false;
};

class CPPUX_API radio : public element { public: radio() : element("radio") {
  attr(display(display_type::inline_block), width(16_px), height(16_px), radius(8_px),
       border(border_style::solid), border_color(color::gray()), bg(color::white()),
       cursor(cursor_type::hand)); focusable(true); }
  bool checked() const { return checked_; }
  radio& checked(bool c){ checked_=c; return *this; }
  void paint(painter& p) override;
  bool dispatch(const serialized_event& e) override;
  bool key_press(const serialized_event& e) override;
private: bool checked_ = false;
};

class CPPUX_API toggle : public element { public: toggle() : element("toggle") {
  attr(display(display_type::inline_block), width(40_px), height(22_px), bg(color(0x9AA0A6)),
       cursor(cursor_type::hand)); focusable(true); }
  bool checked() const { return checked_; }
  toggle& checked(bool c){ checked_=c; return *this; }
  void paint(painter& p) override;
  bool dispatch(const serialized_event& e) override;
  bool key_press(const serialized_event& e) override;
private: bool checked_ = false;
};

class CPPUX_API slider : public element { public: slider() : element("slider") {
  attr(display(display_type::inline_block), width(200_px), height(20_px),
       cursor(cursor_type::hand)); focusable(true); }
  double value() const { return value_; }
  slider& value(double v){ value_ = v<0?0:(v>1?1:v); return *this; }
  void paint(painter& p) override;
  bool dispatch(const serialized_event& e) override;
  bool key_press(const serialized_event& e) override;
private: double value_ = 0.0;
};

class CPPUX_API progress : public element { public: progress() : element("progress") {
  attr(display(display_type::inline_block), width(200_px), height(8_px)); }
  double value() const { return value_; }
  progress& value(double v){ value_ = v<0?0:(v>1?1:v); return *this; }
  void paint(painter& p) override;
private: double value_ = 0.0;
};

// ---- remaining content, navigation and form elements ---------------------
class image : public element { public: explicit image(const std::string& alt="") : element("img") {
  attr(display(display_type::inline_block), width(120_px), height(80_px), bg(color(0xE8EAED)),
       border(border_style::solid), border_color(color::gray()));
  if(!alt.empty()) text(alt);} };

class icon : public element { public: explicit icon(const std::string& glyph="") : element("icon") {
  attr(display(display_type::inline_), width(16_px), height(16_px), font_size(14_px),
       text_alignment(text_align::center)); if(!glyph.empty()) text(glyph);} };

class badge : public element { public: explicit badge(const std::string& t="") : element("badge") {
  attr(display(display_type::inline_block), padding(2_px), radius(8_px), bg(color(0x2F6FEB)),
       fg(color::white()), font_size(12_px)); if(!t.empty()) text(t);} };

class card : public element { public: card() : element("card") {
  attr(display(display_type::block), padding(12_px), radius(8_px), border(border_style::solid),
       border_color(color(0xD0D4DA)), bg(color::white())); } };

class tooltip : public element { public: explicit tooltip(const std::string& t="") : element("tooltip") {
  attr(display(display_type::block), padding(4_px), radius(4_px), bg(color(0x3C4043)),
       fg(color::white()), font_size(12_px)); if(!t.empty()) text(t);} };

class dialog : public element { public: explicit dialog(const std::string& t="") : element("dialog") {
  attr(display(display_type::block), padding(16_px), radius(8_px), border(border_style::solid),
       border_color(color(0xD0D4DA)), bg(color::white()), width(320_px));
  if(!t.empty()) text(t);} };

class spinner : public element { public: spinner() : element("spinner") {
  attr(display(display_type::inline_block), width(20_px), height(20_px)); }
  void paint(painter& p) override; };

class table : public element { public: table() : element("table") {
  attr(display(display_type::block), width(100_pct)); } };
class table_row : public element { public: table_row() : element("tr") {
  attr(display(display_type::flex), flex_direction(flex_dir::row)); } };
class table_cell : public element { public: explicit table_cell(const std::string& t="") : element("td") {
  attr(display(display_type::block), padding(6_px), border(border_style::solid),
       border_color(color(0xE0E0E0))); if(!t.empty()) text(t);} };

// A compact single-choice control. Keyboard: up/down/home/end change selection.
class CPPUX_API dropdown : public element {
public:
  explicit dropdown(std::vector<std::string> opts = {}) : element("select") {
    attr(display(display_type::inline_block), padding(6_px), border(border_style::solid),
         border_color(color::gray()), bg(color::white()), cursor(cursor_type::hand));
    focusable(true);
    if (!opts.empty()) options(std::move(opts));
  }
  dropdown& options(std::vector<std::string> opts) {
    options_ = std::move(opts);
    const int n = int(options_.size());
    if (selected_ >= n) selected_ = n > 0 ? n-1 : 0;
    sync(); return *this;
  }
  const std::vector<std::string>& options() const { return options_; }
  int selected() const { return selected_; }
  dropdown& select_index(int i) {
    const int n = int(options_.size());
    selected_ = n == 0 ? 0 : (i < 0 ? 0 : (i >= n ? n-1 : i));
    sync(); return *this;
  }
  std::string value() const {
    return selected_ >= 0 && selected_ < int(options_.size()) ? options_[size_t(selected_)] : std::string();
  }
  bool key_press(const serialized_event& e) override;
private:
  void sync() { text(value()); }
  std::vector<std::string> options_;
  int selected_ = 0;
};

class menu : public element { public: menu() : element("menu") {
  attr(display(display_type::block), padding(4_px), bg(color::white()), border(border_style::solid),
       border_color(color(0xD0D4DA)), radius(6_px)); } };
class menu_item : public element { public: explicit menu_item(const std::string& t="") : element("menuitem") {
  attr(display(display_type::block), padding(6_px), cursor(cursor_type::hand)); focusable(true);
  if(!t.empty()) text(t);}
  bool key_press(const serialized_event& e) override; };

class tabs : public element { public: tabs() : element("tabs") {
  attr(display(display_type::flex), flex_direction(flex_dir::row), gap(4_px)); } };
class CPPUX_API tab : public element {
public:
  explicit tab(const std::string& t="") : element("tab") {
    attr(display(display_type::inline_block), padding(8_px), cursor(cursor_type::hand),
         border(border_style::solid), border_color(color(0xD0D4DA)));
    focusable(true); if(!t.empty()) text(t);
  }
  bool selected() const { return selected_; }
  tab& selected(bool s);
  bool dispatch(const serialized_event& e) override;
  bool key_press(const serialized_event& e) override;
private:
  bool selected_ = false;
};

// ---- arena: create<T>() returns a reference, add() adopts it. No double free. ----
class CPPUX_API element_arena {
public:
  element_arena() = default;
  element_arena(const element_arena&) = delete;
  element_arena& operator=(const element_arena&) = delete;

  static element_arena& instance();
  template<class T, class... A> T& make(A&&... a) {
    auto p = std::make_unique<T>(std::forward<A>(a)...);
    T* raw = p.get(); owned_.push_back(std::move(p)); return *raw;
  }
  std::unique_ptr<element> adopt(element* e);
private:
  std::vector<std::unique_ptr<element>> owned_;
};

template<class T, class... A> T& create(A&&... a) {
  return element_arena::instance().make<T>(std::forward<A>(a)...);
}
template<class T, class... A> std::unique_ptr<T> make(A&&... a) {
  return std::make_unique<T>(std::forward<A>(a)...);
}

} // namespace cppux
