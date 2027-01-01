#include "cppux/desktop.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace cppux::desktop {
namespace {
constexpr double kButtonWidth = 24.0;
constexpr double kButtonRight = 7.0;
constexpr double kTaskButtonWidth = 148.0;
constexpr double kTaskButtonGap = 5.0;

bool inside(const rect& r, point p) { return r.contains(p.x, p.y); }

void fill_rounded(canvas::context& c, const rect& r, double radius, color ink) {
  canvas::path p; p.rounded_rect(r, radius);
  c.fill(p, canvas::brush::solid(ink));
}

void draw_line(canvas::context& c, point a, point b, color ink, double width = 1.4) {
  canvas::path p;
  p.move_to(a.x, a.y).line_to(b.x, b.y);
  canvas::stroke_style s; s.width = width; s.cap = canvas::line_cap::round;
  c.stroke(p, canvas::brush::solid(ink), s);
}

void draw_button_glyph(canvas::context& c, int a, const rect& r, color ink) {
  const double cx = r.x + r.w * 0.5;
  const double cy = r.y + r.h * 0.5;
  if (a == 1) {
    draw_line(c, {cx - 4, cy - 4}, {cx + 4, cy + 4}, ink);
    draw_line(c, {cx + 4, cy - 4}, {cx - 4, cy + 4}, ink);
  } else if (a == 2) {
    draw_line(c, {cx - 4, cy + 3}, {cx + 4, cy + 3}, ink);
  } else if (a == 3) {
    canvas::path p;
    p.move_to(cx - 4, cy - 4).line_to(cx + 4, cy - 4)
     .line_to(cx + 4, cy + 4).line_to(cx - 4, cy + 4).close();
    c.stroke(p, canvas::brush::solid(ink));
  }
}
} // namespace

const char* backend_name(backend_kind value) {
  switch (value) {
    case backend_kind::automatic: return "";
    case backend_kind::wayland: return "wayland";
    case backend_kind::xserver: return "xserver";
    case backend_kind::win32: return "win32";
    case backend_kind::cocoa: return "cocoa";
    case backend_kind::headless: return "headless";
  }
  return "";
}

manager::manager() = default;
manager::~manager() { stop(); }

bool manager::init(int width, int height, backend_kind preferred) {
  return init(width, height, std::string(backend_name(preferred)));
}

bool manager::init(int width, int height, const std::string& preferred) {
  if (width < 1 || height < 1) return false;
  stop();
  // Tear down the native window before replacing its backend. An explicit
  // backend change or a failed re-init must not leave an orphaned old display
  // connection attached to a manager that reports itself uninitialized.
  native_.reset();
  device_.reset();
  windows_.clear(); z_order_.clear();
  focused_ = dragging_ = resizing_ = action_window_ = 0;
  pressed_action_ = action::none;
  next_id_ = 1;
  register_all_backends();
  width_ = width;
  height_ = height;
  device_ = open_device(preferred, preferred.empty() || preferred == "auto");
  if (!device_) return false;
  cppux::window_desc native_desc;
  native_desc.title = "CPPUX Desktop";
  native_desc.width = width;
  native_desc.height = height;
  native_desc.decorated = true;
  native_desc.resizable = true;
  native_desc.visible = true;
  native_ = device_->create_window(native_desc);
  if (!native_) { device_.reset(); return false; }
  running_ = true;
  dirty_ = true;
  return true;
}

std::string manager::selected_backend() const {
  return device_ ? device_->name() : std::string{};
}

std::vector<std::string> manager::registered_backends() {
  return registered_device_backends();
}

std::vector<std::string> manager::available_backends() {
  return available_device_backends();
}

void manager::run() {
  if (!native_) return;
  running_ = true;
  while (running_ && pump_once()) {
    if (dirty_) render_once();
    native_->wait_events(8);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

void manager::stop() { running_ = false; }

bool manager::pump_once() {
  if (!native_) return false;
  std::deque<serialized_event> events;
  // A backend can report that its connection/window has closed while also
  // returning a final batch of queued events (notably WM_DELETE_WINDOW and
  // xdg_toplevel.close). Always deliver that batch before ending the loop.
  const bool alive = native_->pump(events);
  while (!events.empty()) {
    dispatch(events.front());
    events.pop_front();
  }
  if (!alive) running_ = false;
  return alive;
}

void manager::render_once() {
  if (!native_) return;
  surface* target = native_->get_surface();
  if (!target) return;
  width_ = target->width();
  height_ = target->height();
  canvas::context frame(width_, height_, native_->dpi_scale());
  frame.fill_rect({0, 0, double(width_), double(height_)}, canvas::brush::solid(theme_.desktop));
  // Paint callbacks may mutate the window list, so iterate over a stable z-order
  // snapshot and resolve each id immediately before drawing it.
  const auto frame_order = z_order_;
  for (window_id id : frame_order) {
    const auto* w = find(id);
    if (w && w->visible && !w->minimized) draw_window(frame, *w);
  }
  draw_taskbar(frame);
  frame.render(*target);
  native_->present();
  dirty_ = false;
}

window_id manager::create_window(window_desc desc) {
  if (!native_) return 0;
  desc.bounds.w = std::max(desc.bounds.w, minimum_width);
  desc.bounds.h = std::max(desc.bounds.h, minimum_height);
  if (desc.bounds.x < 0) desc.bounds.x = 24.0 + 22.0 * double(windows_.size());
  if (desc.bounds.y < 0) desc.bounds.y = 24.0 + 22.0 * double(windows_.size());
  managed_window w;
  w.id = next_id_++;
  w.desc = std::move(desc);
  w.restore_bounds = w.desc.bounds;
  clamp_to_work_area(w);
  const window_id id = w.id;
  windows_.emplace(id, std::move(w));
  z_order_.push_back(id);
  update_focus(id);
  dirty_ = true;
  return id;
}

bool manager::close_window(window_id id) {
  if (!contains(id)) return false;
  erase_window(id);
  dirty_ = true;
  return true;
}

bool manager::show_window(window_id id, bool visible) {
  auto* w = find(id); if (!w) return false;
  w->visible = visible;
  if (visible) { w->minimized = false; focus_window(id); }
  else if (focused_ == id) {
    focused_ = 0;
    for (auto it=z_order_.rbegin();it!=z_order_.rend();++it) {
      auto* candidate=find(*it);
      if (candidate && candidate->visible && !candidate->minimized) { focused_=*it; break; }
    }
    dirty_=true;
  }
  dirty_ = true;
  return true;
}

bool manager::minimize_window(window_id id) {
  auto* w = find(id); if (!w || !w->desc.minimizable) return false;
  w->minimized = true;
  if (focused_ == id) {
    focused_ = 0;
    for (auto it=z_order_.rbegin();it!=z_order_.rend();++it) {
      auto* candidate=find(*it);
      if (candidate && candidate->id != id && candidate->visible && !candidate->minimized) { focused_=*it; break; }
    }
  }
  dirty_ = true;
  return true;
}

bool manager::restore_window(window_id id) {
  auto* w = find(id); if (!w) return false;
  w->visible = true;
  w->minimized = false;
  return focus_window(id);
}

bool manager::maximize_window(window_id id) {
  auto* w = find(id); if (!w || !w->desc.maximizable) return false;
  if (w->maximized) {
    w->desc.bounds = w->restore_bounds;
    w->maximized = false;
  } else {
    w->restore_bounds = w->desc.bounds;
    w->desc.bounds = work_area();
    w->maximized = true;
  }
  clamp_to_work_area(*w);
  dirty_ = true;
  return true;
}

bool manager::focus_window(window_id id) {
  auto* w = find(id); if (!w || !w->visible) return false;
  w->minimized = false;
  update_focus(id);
  auto it = std::find(z_order_.begin(), z_order_.end(), id);
  if (it != z_order_.end()) { z_order_.erase(it); z_order_.push_back(id); }
  dirty_ = true;
  return true;
}

size_t manager::window_count() const { return windows_.size(); }
bool manager::contains(window_id id) const { return windows_.find(id) != windows_.end(); }
bool manager::minimized(window_id id) const { auto* w=find(id); return w && w->minimized; }
bool manager::maximized(window_id id) const { auto* w=find(id); return w && w->maximized; }
rect manager::bounds(window_id id) const { auto* w=find(id); return w ? w->desc.bounds : rect{}; }

void manager::set_theme(theme value) { theme_ = std::move(value); dirty_ = true; }

bool manager::dispatch(const serialized_event& e) {
  if (!native_) return false;
  const point p{e.mouse_x, e.mouse_y};
  switch (e.type) {
    case event_type::resize:
      width_ = std::max(1, e.width); height_ = std::max(1, e.height);
      for (auto& item : windows_) if (item.second.maximized) item.second.desc.bounds = work_area();
      dirty_ = true; return true;
    case event_type::close:
      stop(); return true;
    case event_type::mouse_down:
      if (e.button != uint8_t(mouse_button::left)) break;
      action_window_ = 0;
      pressed_action_ = action::none;
      if (p.y >= height_ - taskbar_height) {
        const double start = 76.0;
        size_t task_index = 0;
        for (window_id id : z_order_) {
          auto* w = find(id); if (!w || !w->visible) continue;
          const rect tab{start + double(task_index++) * (kTaskButtonWidth + kTaskButtonGap),
                         height_ - taskbar_height + 7, kTaskButtonWidth, 30};
          if (inside(tab, p)) { restore_window(id); return true; }
        }
        return true;
      }
      if (window_id id = hit_window(p)) {
        focus_window(id);
        auto* w = find(id);
        action a = action_at(*w, p);
        if (a != action::none) { action_window_ = id; pressed_action_ = a; return true; }
        const rect b = w->desc.bounds;
        if (p.y < b.y + titlebar_height) {
          dragging_ = id; pointer_origin_ = p; bounds_origin_ = b; return true;
        }
        const rect grip{b.right() - 18, b.bottom() - 18, 18, 18};
        if (w->desc.resizable && inside(grip, p) && !w->maximized) {
          resizing_ = id; pointer_origin_ = p; bounds_origin_ = b; return true;
        }
        serialized_event local = e;
        local.mouse_x -= b.x + 1;
        local.mouse_y -= b.y + titlebar_height;
        if (w->desc.event) w->desc.event(local);
        return true;
      }
      update_focus(0);
      return true;
    case event_type::mouse_move:
      if (dragging_) {
        auto* w = find(dragging_);
        if (w) {
          w->desc.bounds.x = bounds_origin_.x + p.x - pointer_origin_.x;
          w->desc.bounds.y = bounds_origin_.y + p.y - pointer_origin_.y;
          clamp_to_work_area(*w); dirty_ = true;
        }
        return true;
      }
      if (resizing_) {
        auto* w = find(resizing_);
        if (w) {
          w->desc.bounds.w = std::max(minimum_width, bounds_origin_.w + p.x - pointer_origin_.x);
          w->desc.bounds.h = std::max(minimum_height, bounds_origin_.h + p.y - pointer_origin_.y);
          clamp_to_work_area(*w); dirty_ = true;
        }
        return true;
      }
      break;
    case event_type::mouse_up: {
      const bool captured_by_chrome = dragging_ || resizing_ || action_window_;
      dragging_ = resizing_ = 0;
      if (captured_by_chrome) return true;
      break;
    }
    case event_type::click:
      // The matching mouse-down already handled taskbar tabs/start affordance.
      // Do not leak the follow-up click into the focused application content.
      if (p.y >= height_ - taskbar_height) return true;
      if (action_window_) {
        const window_id id = action_window_;
        const action a = pressed_action_;
        action_window_ = 0; pressed_action_ = action::none;
        auto* w = find(id);
        if (w && action_at(*w, p) == a) {
          if (a == action::close) close_window(id);
          else if (a == action::minimize) minimize_window(id);
          else if (a == action::maximize) maximize_window(id);
        }
        return true;
      }
      if (focused_) {
        if (auto* w=find(focused_); w && w->desc.event) {
          // The title bar belongs to the manager, never to application content.
          if (p.y < w->desc.bounds.y + titlebar_height) return true;
          serialized_event local=e; local.mouse_x-=w->desc.bounds.x+1;
          local.mouse_y-=w->desc.bounds.y+titlebar_height; w->desc.event(local);
        }
      }
      break;
    default: break;
  }
  if (focused_) {
    auto* w = find(focused_);
    if (w && w->desc.event) {
      serialized_event local = e;
      local.mouse_x -= w->desc.bounds.x + 1;
      local.mouse_y -= w->desc.bounds.y + titlebar_height;
      w->desc.event(local);
    }
  }
  return false;
}

manager::managed_window* manager::find(window_id id) {
  auto it = windows_.find(id); return it == windows_.end() ? nullptr : &it->second;
}
const manager::managed_window* manager::find(window_id id) const {
  auto it = windows_.find(id); return it == windows_.end() ? nullptr : &it->second;
}

rect manager::work_area() const {
  return {0, 0, double(std::max(1, width_)), double(std::max(1, height_)) - taskbar_height};
}
rect manager::content_bounds(const managed_window& w) const {
  const rect b=w.desc.bounds;
  return {b.x + 1, b.y + titlebar_height, std::max(0.0,b.w-2), std::max(0.0,b.h-titlebar_height-1)};
}

manager::action manager::action_at(const managed_window& w, point p) const {
  const rect b=w.desc.bounds;
  const double y=b.y+4, h=24;
  double x=b.right()-kButtonRight-kButtonWidth;
  if (w.desc.closable && rect{x,y,kButtonWidth,h}.contains(p.x,p.y)) return action::close;
  x-=kButtonWidth;
  if (w.desc.maximizable && rect{x,y,kButtonWidth,h}.contains(p.x,p.y)) return action::maximize;
  x-=kButtonWidth;
  if (w.desc.minimizable && rect{x,y,kButtonWidth,h}.contains(p.x,p.y)) return action::minimize;
  return action::none;
}

window_id manager::hit_window(point p) const {
  for (auto it=z_order_.rbegin(); it!=z_order_.rend(); ++it) {
    const auto* w=find(*it);
    if (w && w->visible && !w->minimized && w->desc.bounds.contains(p.x,p.y)) return *it;
  }
  return 0;
}

void manager::clamp_to_work_area(managed_window& w) {
  const rect area=work_area();
  auto& b=w.desc.bounds;
  b.w=std::max(minimum_width,std::min(b.w,area.w));
  b.h=std::max(minimum_height,std::min(b.h,area.h));
  b.x=std::max(0.0,std::min(b.x,std::max(0.0,area.w-b.w)));
  b.y=std::max(0.0,std::min(b.y,std::max(0.0,area.h-b.h)));
}

void manager::draw_window(canvas::context& c, const managed_window& w) {
  // Copy callback and presentation data before invoking user code. A paint
  // callback is allowed to close its own window or create another one.
  const window_id id = w.id;
  const rect b=w.desc.bounds;
  const bool active=id==focused_;
  const bool resizable=w.desc.resizable;
  const bool maximized=w.maximized;
  const std::string title=w.desc.title;
  const auto paint=w.desc.paint;
  c.set_shadow({0,4,10,color(0,0,0,0.32)});
  c.fill_rect(b,canvas::brush::solid(theme_.window));
  c.clear_shadow();
  c.stroke_rect(b,canvas::brush::solid(active?theme_.accent:theme_.taskbar_border));
  c.fill_rect({b.x,b.y,b.w,titlebar_height},canvas::brush::solid(active?theme_.title_active:theme_.title_inactive));
  canvas::text_style ts; ts.size=14;
  c.draw_text(title,{b.x+12,b.y+21},ts,canvas::brush::solid(theme_.title_text));
  double x=b.right()-kButtonRight-kButtonWidth;
  const rect close{x,b.y+4,kButtonWidth,24};
  x-=kButtonWidth;
  const rect maximize{x,b.y+4,kButtonWidth,24};
  x-=kButtonWidth;
  const rect minimize{x,b.y+4,kButtonWidth,24};
  if (w.desc.minimizable) draw_button_glyph(c,static_cast<int>(action::minimize),minimize,theme_.title_text);
  if (w.desc.maximizable) draw_button_glyph(c,static_cast<int>(action::maximize),maximize,theme_.title_text);
  if (w.desc.closable) draw_button_glyph(c,static_cast<int>(action::close),close,theme_.title_text);
  const rect content=content_bounds(w);
  c.save();
  canvas::path clip;
  clip.move_to(content.x,content.y).line_to(content.right(),content.y)
      .line_to(content.right(),content.bottom()).line_to(content.x,content.bottom()).close();
  c.clip(clip);
  if (paint) paint(c,content);
  c.restore();
  if (resizable && !maximized) {
    draw_line(c,{b.right()-12,b.bottom()-4},{b.right()-4,b.bottom()-12},theme_.taskbar_border,1.0);
    draw_line(c,{b.right()-7,b.bottom()-4},{b.right()-4,b.bottom()-7},theme_.taskbar_border,1.0);
  }
}

void manager::draw_taskbar(canvas::context& c) {
  const double y=height_-taskbar_height;
  c.fill_rect({0,y,double(width_),taskbar_height},canvas::brush::solid(theme_.taskbar));
  c.fill_rect({0,y,double(width_),1},canvas::brush::solid(theme_.taskbar_border));
  fill_rounded(c,{10,y+7,50,30},7,theme_.accent);
  canvas::text_style ts; ts.size=13; ts.align=text_align::center;
  c.draw_text("UI",{35,y+27},ts,canvas::brush::solid(color::white()));
  size_t index=0;
  for (window_id id : z_order_) {
    const auto* w=find(id); if (!w || !w->visible) continue;
    const double x=76.0+double(index++)*(kTaskButtonWidth+kTaskButtonGap);
    if (x+kTaskButtonWidth>width_) break;
    const bool active=id==focused_ && !w->minimized;
    fill_rounded(c,{x,y+7,kTaskButtonWidth,30},5,
      active?theme_.button_hover:color::hex("#202b39"));
    if (active) c.fill_rect({x+8,y+34,kTaskButtonWidth-16,2},canvas::brush::solid(theme_.accent));
    canvas::text_style label; label.size=12;
    const std::string title=w->desc.title.size()>19?w->desc.title.substr(0,18)+"…":w->desc.title;
    c.draw_text(title,{x+9,y+26},label,canvas::brush::solid(color::white()));
  }
}

void manager::update_focus(window_id id) {
  if (id && !contains(id)) id=0;
  focused_=id;
  dirty_=true;
}

void manager::erase_window(window_id id) {
  windows_.erase(id);
  z_order_.erase(std::remove(z_order_.begin(),z_order_.end(),id),z_order_.end());
  if (focused_==id) {
    focused_=0;
    for (auto it=z_order_.rbegin();it!=z_order_.rend();++it) {
      auto* w=find(*it); if (w && w->visible && !w->minimized) { focused_=*it; break; }
    }
  }
  if (dragging_==id) dragging_=0;
  if (resizing_==id) resizing_=0;
  if (action_window_==id) { action_window_=0; pressed_action_=action::none; }
}

} // namespace cppux::desktop
