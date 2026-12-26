// lib::ui host backend. The system-library facade stores its dynamic ABI values
// in cppux::abi so this TU can include the native cppux desktop API as well.
#include <cppux/abi/syslib.hpp>
#include <cppux/desktop.h>
#include <cppux/canvas.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

using namespace cppux::abi;
using namespace cppux::sys;
using cppux::point;
using cppux::rect;

namespace {

struct ui_node {
  std::string kind = "panel";
  std::string text;
  value props = value::record({});
  std::vector<std::shared_ptr<ui_node>> children;
  std::weak_ptr<ui_node> parent;
  rect frame{};
  bool visible = true;
  bool focused = false;
  bool checked = false;
  double number = 0.0;
  std::string selected;
  double scroll_y = 0.0;
  double scroll_max = 0.0;
  rect children_clip{};
  bool clips_children = false;
  std::shared_ptr<event_sink> on_click;
  std::shared_ptr<event_sink> on_change;
};

struct ui_runtime {
  cppux::desktop::manager host;
  bool initialized = false;
  std::vector<std::shared_ptr<ui_node>> roots;
  std::string requested_backend;
};

std::recursive_mutex g_mutex;
std::shared_ptr<ui_runtime> g_runtime;

std::shared_ptr<ui_node> node_arg(const value& v) {
  if (!v.is_handle()) return {};
  return std::static_pointer_cast<ui_node>(v.handle_ptr());
}
value node_value(const std::shared_ptr<ui_node>& n) { return value::box(std::static_pointer_cast<void>(n)); }

std::string str_arg(const value* a, size_t n, size_t i, const std::string& d = {}) {
  return i < n && a[i].is_str() ? a[i].as_str() : d;
}
value props_arg(const value* a, size_t n, size_t i) {
  return i < n && a[i].is_obj() ? a[i] : value::record({});
}

double number_prop(const value& p, const char* key, double fallback) {
  const value& v = p.get(key);
  return v.is_num() ? v.as_num() : fallback;
}
bool bool_prop(const value& p, const char* key, bool fallback) {
  const value& v = p.get(key);
  return v.is_bool() ? v.as_bool() : fallback;
}
std::string string_prop(const value& p, const char* key, const std::string& fallback = {}) {
  const value& v = p.get(key);
  return v.is_str() ? v.as_str() : fallback;
}
cppux::color color_prop(const value& p, const char* key, cppux::color fallback) {
  const value& v = p.get(key);
  if (!v.is_str()) return fallback;
  try { return cppux::color(v.as_str()); } catch (...) { return fallback; }
}

std::vector<std::pair<std::string, std::string>> radio_options(const value& props) {
  std::vector<std::pair<std::string, std::string>> out;
  const value& options = props.get("options");
  if (!options.is_arr()) return out;
  for (const auto& item : options.as_arr()) {
    if (item.is_str()) out.emplace_back(item.as_str(), item.as_str());
    else if (item.is_obj()) {
      const std::string label = string_prop(item, "label", string_prop(item, "text"));
      const std::string value = string_prop(item, "value", label);
      if (!label.empty() && !value.empty()) out.emplace_back(label, value);
    }
  }
  return out;
}

std::string radio_selected(const std::shared_ptr<ui_node>& node) {
  return node ? node->selected : std::string{};
}

bool ensure_runtime() {
  if (g_runtime && g_runtime->initialized) return true;
  auto r = std::make_shared<ui_runtime>();
  const char* env_backend = std::getenv("CPPUX_DESKTOP_BACKEND");
  r->requested_backend = env_backend ? env_backend : "";
  const std::string requested = r->requested_backend.empty() ? "" : r->requested_backend;
  if (!r->host.init(1280, 800, requested)) return false;
  r->initialized = true;
  g_runtime = std::move(r);
  return true;
}

void draw_text(cppux::canvas::context& c, const std::string& text, const rect& r,
               double size, cppux::color ink, cppux::text_align align = cppux::text_align::left) {
  cppux::canvas::text_style style;
  style.size = std::max(8.0, size);
  style.align = align;
  c.draw_text(text, {r.x + 8.0, r.y + std::max(size + 4.0, (r.h + size) * 0.5)},
              style, cppux::canvas::brush::solid(ink));
}

void layout_and_paint(cppux::canvas::context& c, const std::shared_ptr<ui_node>& n,
                      const rect& frame, int depth = 0) {
  if (!n || !n->visible || depth > 64) return;
  n->frame = frame;
  const std::string kind = n->kind;
  const cppux::color ink = color_prop(n->props, "color", cppux::color::hex("#202a36"));
  const cppux::color bg = color_prop(n->props, "background", cppux::color::transparent());
  const double font_size = number_prop(n->props, "font_size", 14.0);
  if (bg.a() > 0.0) c.fill_rect(frame, cppux::canvas::brush::solid(bg));

  if (kind == "label") {
    draw_text(c, n->text.empty() ? string_prop(n->props, "text") : n->text,
              frame, font_size, ink);
  } else if (kind == "button") {
    const cppux::color fill = color_prop(n->props, "background", cppux::color::hex("#e4edf7"));
    c.fill_rect(frame, cppux::canvas::brush::solid(fill));
    c.stroke_rect(frame, cppux::canvas::brush::solid(cppux::color::hex("#7892ad")));
    draw_text(c, n->text, frame, font_size, ink, cppux::text_align::center);
  } else if (kind == "textfield") {
    c.fill_rect(frame, cppux::canvas::brush::solid(cppux::color::white()));
    c.stroke_rect(frame, cppux::canvas::brush::solid(cppux::color::hex("#8899aa")));
    const std::string shown = n->text.empty() ? string_prop(n->props, "placeholder", "") : n->text;
    draw_text(c, shown, frame, font_size, n->text.empty() ? cppux::color::gray() : ink);
  } else if (kind == "checkbox" || kind == "toggle") {
    const rect box{frame.x + 8, frame.y + (frame.h - 16) * 0.5, 16, 16};
    c.stroke_rect(box, cppux::canvas::brush::solid(cppux::color::hex("#65788b")));
    if (n->checked || bool_prop(n->props, "checked", false))
      c.fill_rect({box.x + 3, box.y + 3, 10, 10}, cppux::canvas::brush::solid(cppux::color::hex("#438bd2")));
    draw_text(c, n->text, {frame.x + 24, frame.y, frame.w - 24, frame.h}, font_size, ink);
  } else if (kind == "radio_group") {
    const auto options = radio_options(n->props);
    const double row_h = number_prop(n->props, "option_height", 28.0);
    for (size_t i = 0; i < options.size(); ++i) {
      const double cy = frame.y + 14.0 + row_h * double(i);
      const rect ring{frame.x + 8.0, cy - 7.0, 14.0, 14.0};
      c.stroke_rect(ring, cppux::canvas::brush::solid(cppux::color::hex("#65788b")));
      if (n->selected == options[i].second)
        c.fill_rect({ring.x + 4.0, ring.y + 4.0, 6.0, 6.0},
                    cppux::canvas::brush::solid(cppux::color::hex("#438bd2")));
      draw_text(c, options[i].first, {frame.x + 30.0, frame.y + row_h * double(i),
                                      std::max(0.0, frame.w - 34.0), row_h}, font_size, ink);
    }
  } else if (kind == "slider") {
    const double v = std::clamp(number_prop(n->props, "value", n->number), 0.0, 1.0);
    const double cy = frame.y + frame.h * 0.5;
    c.fill_rect({frame.x + 8, cy - 2, std::max(0.0, frame.w - 16), 4},
                cppux::canvas::brush::solid(cppux::color::hex("#aab7c4")));
    c.fill_rect({frame.x + 8, cy - 4, (frame.w - 16) * v, 8},
                cppux::canvas::brush::solid(cppux::color::hex("#438bd2")));
  } else if (kind == "panel" || kind == "window" || kind == "column" || kind == "row" ||
             kind == "grid" || kind == "stack" || kind == "flow" || kind == "scroll" || kind == "tabs") {
    // Structural nodes paint only their explicit background.
  }

  if (n->children.empty()) return;
  const double pad = number_prop(n->props, "padding", kind == "window" || kind == "panel" ? 8.0 : 2.0);
  const double gap = std::max(0.0, number_prop(n->props, "gap", 6.0));
  rect inner{frame.x + pad, frame.y + pad, std::max(0.0, frame.w - pad * 2),
             std::max(0.0, frame.h - pad * 2)};
  std::vector<std::shared_ptr<ui_node>> visible;
  for (auto& child : n->children) if (child && child->visible) visible.push_back(child);
  if (visible.empty()) {
    if (kind == "scroll") { n->scroll_max = 0.0; n->scroll_y = 0.0; n->clips_children = false; }
    return;
  }

  if (kind == "row") {
    const double cell = std::max(0.0, (inner.w - gap * double(visible.size() - 1)) / double(visible.size()));
    double x = inner.x;
    for (auto& child : visible) {
      const double w = number_prop(child->props, "width", cell);
      const double h = number_prop(child->props, "height", std::min(40.0, inner.h));
      layout_and_paint(c, child, {x, inner.y, w, std::min(h, inner.h)}, depth + 1);
      x += w + gap;
    }
  } else if (kind == "flow") {
    double x = inner.x, y = inner.y, line_h = 0.0;
    for (auto& child : visible) {
      const double w = std::clamp(number_prop(child->props, "width", 140.0), 1.0, std::max(1.0, inner.w));
      const double h = std::max(1.0, number_prop(child->props, "height", 36.0));
      if (x > inner.x && x + w > inner.right()) { x = inner.x; y += line_h + gap; line_h = 0.0; }
      if (y >= inner.bottom()) break;
      layout_and_paint(c, child, {x, y, std::min(w, inner.right() - x),
                                  std::min(h, inner.bottom() - y)}, depth + 1);
      x += w + gap; line_h = std::max(line_h, h);
    }
  } else if (kind == "scroll") {
    double content_h = 0.0;
    for (const auto& child : visible)
      content_h += std::max(1.0, number_prop(child->props, "height", 40.0));
    if (visible.size() > 1) content_h += gap * double(visible.size() - 1);
    n->scroll_max = std::max(0.0, content_h - inner.h);
    n->scroll_y = std::clamp(n->scroll_y, 0.0, n->scroll_max);
    n->children_clip = inner; n->clips_children = true;
    cppux::canvas::path clip;
    clip.move_to(inner.x, inner.y).line_to(inner.right(), inner.y)
        .line_to(inner.right(), inner.bottom()).line_to(inner.x, inner.bottom()).close();
    c.save(); c.clip(clip);
    double y = inner.y - n->scroll_y;
    for (auto& child : visible) {
      const double h = std::max(1.0, number_prop(child->props, "height", 40.0));
      layout_and_paint(c, child, {inner.x, y, inner.w, h}, depth + 1);
      y += h + gap;
    }
    c.restore();
    if (n->scroll_max > 0.0 && inner.h > 12.0) {
      const double track_h = inner.h;
      const double thumb_h = std::max(18.0, track_h * inner.h / content_h);
      const double thumb_y = inner.y + (track_h - thumb_h) * n->scroll_y / n->scroll_max;
      c.fill_rect({inner.right() - 4.0, inner.y, 3.0, track_h},
                  cppux::canvas::brush::solid(cppux::color::hex("#dce3ea")));
      c.fill_rect({inner.right() - 4.0, thumb_y, 3.0, thumb_h},
                  cppux::canvas::brush::solid(cppux::color::hex("#7d91a4")));
    }
  } else if (kind == "stack") {
    for (auto& child : visible) layout_and_paint(c, child, inner, depth + 1);
  } else if (kind == "grid") {
    const int cols = std::max(1, int(number_prop(n->props, "columns", std::ceil(std::sqrt(double(visible.size()))))));
    const int rows = int((visible.size() + size_t(cols) - 1) / size_t(cols));
    const double cw = (inner.w - gap * (cols - 1)) / cols;
    const double ch = (inner.h - gap * (rows - 1)) / rows;
    for (size_t i = 0; i < visible.size(); ++i) {
      const int x = int(i % size_t(cols)), y = int(i / size_t(cols));
      layout_and_paint(c, visible[i], {inner.x + x * (cw + gap), inner.y + y * (ch + gap), cw, ch}, depth + 1);
    }
  } else {
    const double cell = std::max(1.0, (inner.h - gap * double(visible.size() - 1)) / double(visible.size()));
    double y = inner.y;
    for (auto& child : visible) {
      const double h = number_prop(child->props, "height", cell);
      layout_and_paint(c, child, {inner.x, y, inner.w, std::min(h, std::max(0.0, inner.y + inner.h - y))}, depth + 1);
      y += h + gap;
    }
  }
}

std::shared_ptr<ui_node> hit_node(const std::shared_ptr<ui_node>& n, point p) {
  if (!n || !n->visible || !n->frame.contains(p.x, p.y)) return {};
  if (n->clips_children && !n->children_clip.contains(p.x, p.y)) return {};
  for (auto it = n->children.rbegin(); it != n->children.rend(); ++it)
    if (auto found = hit_node(*it, p)) return found;
  if (n->kind == "button" || n->kind == "checkbox" || n->kind == "toggle" ||
      n->kind == "textfield" || n->kind == "slider" || n->kind == "radio_group")
    return n;
  return {};
}

void trigger(const std::shared_ptr<event_sink>& sink, const std::shared_ptr<ui_node>& n,
             const char* type) {
  if (!sink || !*sink) return;
  const value current = n && n->kind == "radio_group" ? value(n->selected) : value(n ? n->number : 0.0);
  (*sink)(value::record({{"type", value(type)}, {"text", value(n ? n->text : "")},
                         {"checked", value(n ? n->checked : false)},
                         {"value", current}, {"selected", value(n ? n->selected : "")}}));
}

bool contains_window_backend() {
  const auto names = cppux::desktop::manager::available_backends();
  for (const auto& name : names)
    if (name == "wayland" || name == "x11" || name == "win32" || name == "cocoa") return true;
  // CI and renderer-only hosts can opt in to the headless UI backend. It is
  // deliberately opt-in so a production desktop does not mistake an offscreen
  // renderer for a visible display server.
  const char* allow_headless = std::getenv("CPPUX_UI_ALLOW_HEADLESS");
  return allow_headless && std::string(allow_headless) == "1" &&
         std::find(names.begin(), names.end(), "headless") != names.end();
}

value ui_call(std::string_view method, const value* a, size_t n) {
  std::lock_guard<std::recursive_mutex> guard(g_mutex);
  if (method == "window") {
    if (!ensure_runtime()) return ioerr("ui.window: unable to open requested desktop display backend");
    value p = props_arg(a, n, 0);
    if (n && a[0].is_str()) p.set("title", a[0]);
    auto root = std::make_shared<ui_node>(); root->kind = "window"; root->props = p;
    cppux::desktop::window_desc d;
    d.title = string_prop(p, "title", "CPPUX Application");
    d.bounds = {number_prop(p,"x",40), number_prop(p,"y",40),
                std::max(180.0,number_prop(p,"width",720)), std::max(120.0,number_prop(p,"height",520))};
    std::weak_ptr<ui_node> weak = root;
    d.paint = [weak](cppux::canvas::context& c, const rect& r) {
      if (auto node = weak.lock()) {
        c.save(); c.translate(-r.x, -r.y);
        layout_and_paint(c, node, {0, 0, r.w, r.h});
        c.restore();
      }
    };
    d.event = [weak](const cppux::serialized_event& e) {
      auto root_node = weak.lock(); if (!root_node) return;
      if (e.type == cppux::event_type::click) {
        auto node = hit_node(root_node, {e.mouse_x, e.mouse_y}); if (!node) return;
        std::function<void(const std::shared_ptr<ui_node>&)> clear_focus = [&](const auto& cur) {
          if (!cur) return; cur->focused = false;
          for (const auto& child : cur->children) clear_focus(child);
        };
        clear_focus(root_node);
        if (node->kind == "button" || node->kind == "textfield" || node->kind == "checkbox" ||
            node->kind == "toggle" || node->kind == "slider" || node->kind == "radio_group")
          node->focused = true;
        if (node->kind == "radio_group") {
          const auto options = radio_options(node->props);
          const double row_h = number_prop(node->props, "option_height", 28.0);
          const double row = std::floor((e.mouse_y - node->frame.y) / row_h);
          if (row < 0.0 || row >= double(options.size())) return;
          const size_t index = size_t(row);
          if (node->selected != options[index].second) {
            node->selected = options[index].second;
            node->props.set("selected", value(node->selected));
            node->props.set("value", value(node->selected));
            trigger(node->on_change, node, "change");
          }
        } else if (node->kind == "checkbox" || node->kind == "toggle") {
          node->checked = !node->checked;
          node->props.set("checked", value(node->checked));
          trigger(node->on_change, node, "change");
        } else if (node->kind == "slider") {
          const double span = std::max(1.0, node->frame.w - 16.0);
          node->number = std::clamp((e.mouse_x - node->frame.x - 8.0) / span, 0.0, 1.0);
          node->props.set("value", value(node->number));
          trigger(node->on_change, node, "change");
        }
        trigger(node->on_click, node, "click");
      } else if (e.type == cppux::event_type::key_down) {
        std::function<std::shared_ptr<ui_node>(const std::shared_ptr<ui_node>&)> focused;
        focused = [&](const std::shared_ptr<ui_node>& cur) -> std::shared_ptr<ui_node> {
          if (!cur) return {};
          if (cur->focused) return cur;
          for (auto& child : cur->children) if (auto hit = focused(child)) return hit;
          return {};
        };
        auto target = focused(root_node);
        if (e.key_code == uint16_t(cppux::key::tab)) {
          std::vector<std::shared_ptr<ui_node>> items;
          std::function<void(const std::shared_ptr<ui_node>&)> collect = [&](const auto& cur) {
            if (!cur || !cur->visible) return;
            if (cur->kind == "button" || cur->kind == "textfield" || cur->kind == "checkbox" ||
                cur->kind == "toggle" || cur->kind == "slider" || cur->kind == "radio_group") items.push_back(cur);
            for (const auto& child : cur->children) collect(child);
          };
          collect(root_node);
          if (!items.empty()) {
            size_t idx = items.size();
            for (size_t i = 0; i < items.size(); ++i) if (items[i]->focused) { idx = i; break; }
            idx = e.shift ? (idx == items.size() ? items.size() - 1 : (idx + items.size() - 1) % items.size())
                          : (idx == items.size() ? 0 : (idx + 1) % items.size());
            for (const auto& item : items) item->focused = false;
            items[idx]->focused = true;
          }
        } else if (target && target->kind == "radio_group" &&
                   (e.key_code == uint16_t(cppux::key::left) || e.key_code == uint16_t(cppux::key::right) ||
                    e.key_code == uint16_t(cppux::key::up) || e.key_code == uint16_t(cppux::key::down))) {
          const auto options = radio_options(target->props);
          if (!options.empty()) {
            size_t idx = 0;
            for (size_t i = 0; i < options.size(); ++i) if (options[i].second == target->selected) idx = i;
            const bool backward = e.key_code == uint16_t(cppux::key::left) || e.key_code == uint16_t(cppux::key::up);
            idx = backward ? (idx + options.size() - 1) % options.size() : (idx + 1) % options.size();
            target->selected = options[idx].second;
            target->props.set("selected", value(target->selected)); target->props.set("value", value(target->selected));
            trigger(target->on_change, target, "change");
          }
        } else if (target && target->kind == "textfield") {
          if (e.key_code == uint16_t(cppux::key::backspace) && !target->text.empty()) {
            size_t start = target->text.size() - 1;
            while (start > 0 && (static_cast<unsigned char>(target->text[start]) & 0xC0) == 0x80) --start;
            target->text.erase(start);
            trigger(target->on_change, target, "change");
          } else if (e.key_code == uint16_t(cppux::key::enter)) {
            trigger(target->on_click, target, "submit");
          }
        } else if (target && (target->kind == "button" || target->kind == "checkbox" || target->kind == "toggle") &&
                   (e.key_code == uint16_t(cppux::key::enter) || e.key_code == uint16_t(cppux::key::space))) {
          if (target->kind != "button") {
            target->checked = !target->checked; target->props.set("checked", value(target->checked));
            trigger(target->on_change, target, "change");
          }
          trigger(target->on_click, target, "click");
        }
      } else if (e.type == cppux::event_type::key_press) {
        // The focused textfield owns simple printable input; full IME composition
        // remains the responsibility of the platform text-input protocol adapter.
        std::function<std::shared_ptr<ui_node>(const std::shared_ptr<ui_node>&)> focused;
        focused = [&](const std::shared_ptr<ui_node>& cur) -> std::shared_ptr<ui_node> {
          if (!cur) return {};
          if (cur->focused && cur->kind == "textfield") return cur;
          for (auto& child : cur->children) if (auto hit = focused(child)) return hit;
          return {};
        };
        if (auto field = focused(root_node); field && e.character >= 0x20 && e.character <= 0x10ffff) {
          // Encode one Unicode scalar value to UTF-8.
          const char32_t cp = e.character;
          if (cp < 0x80) field->text.push_back(char(cp));
          else if (cp < 0x800) { field->text.push_back(char(0xC0 | (cp >> 6))); field->text.push_back(char(0x80 | (cp & 63))); }
          else if (cp < 0x10000) { field->text.push_back(char(0xE0 | (cp >> 12))); field->text.push_back(char(0x80 | ((cp >> 6) & 63))); field->text.push_back(char(0x80 | (cp & 63))); }
          else { field->text.push_back(char(0xF0 | (cp >> 18))); field->text.push_back(char(0x80 | ((cp >> 12) & 63))); field->text.push_back(char(0x80 | ((cp >> 6) & 63))); field->text.push_back(char(0x80 | (cp & 63))); }
          trigger(field->on_change, field, "change");
        }
      } else if (e.type == cppux::event_type::wheel) {
        std::function<std::shared_ptr<ui_node>(const std::shared_ptr<ui_node>&)> scroll_at;
        scroll_at = [&](const std::shared_ptr<ui_node>& cur) -> std::shared_ptr<ui_node> {
          if (!cur || !cur->visible || !cur->frame.contains(e.mouse_x, e.mouse_y)) return {};
          if (cur->clips_children && !cur->children_clip.contains(e.mouse_x, e.mouse_y)) return {};
          for (auto it = cur->children.rbegin(); it != cur->children.rend(); ++it)
            if (auto found = scroll_at(*it)) return found;
          return cur->kind == "scroll" ? cur : std::shared_ptr<ui_node>{};
        };
        if (auto scroller = scroll_at(root_node))
          scroller->scroll_y = std::clamp(scroller->scroll_y - e.wheel_delta * 40.0, 0.0, scroller->scroll_max);
      }
    };
    const auto id = g_runtime->host.create_window(std::move(d));
    if (!id) return ioerr("ui.window: desktop manager could not create a managed window");
    root->props.set("window_id", value(double(id)));
    g_runtime->roots.push_back(root);
    return node_value(root);
  }

  if (!g_runtime || !g_runtime->initialized) return fail("invalid", std::string(method) + ": create a window first");
  auto first = n ? node_arg(a[0]) : std::shared_ptr<ui_node>{};
  auto second = n > 1 ? node_arg(a[1]) : std::shared_ptr<ui_node>{};

  // Only constructors with actual layout, paint, and interaction behavior are
  // accepted here. Other catalog entries deliberately return typed
  // unsupported failures below; a handle must never imply a fake control.
  static const std::vector<std::string> constructors = {
    "column","row","grid","stack","flow","scroll","spacer",
    "label","button","textfield","toggle","checkbox","radio_group","slider","panel"
  };
  if (std::find(constructors.begin(), constructors.end(), std::string(method)) != constructors.end()) {
    auto node = std::make_shared<ui_node>(); node->kind = std::string(method);
    const size_t option_index = (n && a[0].is_handle()) ? 1 : 0;
    node->props = props_arg(a, n, option_index);
    if (option_index < n && a[option_index].is_str()) node->text = a[option_index].as_str();
    else node->text = string_prop(node->props, "text", string_prop(node->props, "label"));
    node->checked = bool_prop(node->props, "checked", false);
    node->number = number_prop(node->props, "value", 0.0);
    node->selected = string_prop(node->props, "selected", string_prop(node->props, "value"));
    if (node->kind == "radio_group") {
      const auto options = radio_options(node->props);
      if (options.empty()) return invalid("radio_group requires a non-empty options array");
      if (node->selected.empty()) node->selected = options.front().second;
      const bool found = std::any_of(options.begin(), options.end(), [&](const auto& o) { return o.second == node->selected; });
      if (!found) return invalid("radio_group selected value is not present in options");
      node->props.set("selected", value(node->selected));
      node->props.set("value", value(node->selected));
      const double min_h = number_prop(node->props, "option_height", 28.0) * double(options.size());
      if (!node->props.get("height").is_num()) node->props.set("height", value(min_h));
    }
    if (first && first != node) { node->parent = first; first->children.push_back(node); }
    return node_value(node);
  }

  if (method == "add") {
    if (!first || !second) return invalid("add(parent, child) requires two widget handles");
    if (first == second) return invalid("a widget cannot contain itself");
    for (auto p = first; p; p = p->parent.lock()) if (p == second) return invalid("adding this child would create a UI cycle");
    if (auto old_parent = second->parent.lock()) {
      auto& siblings = old_parent->children;
      siblings.erase(std::remove(siblings.begin(), siblings.end(), second), siblings.end());
    }
    second->parent = first;
    first->children.push_back(second);
    return ok();
  }
  if (method == "remove") {
    if (!first) return invalid("remove(widget[, child]) requires a widget handle");
    if (second) {
      auto& children = first->children;
      auto it = std::find(children.begin(), children.end(), second);
      if (it == children.end()) return notfound("child widget");
      (*it)->parent.reset(); children.erase(it); return ok();
    }
    first->visible = false;
    return ok();
  }
  if (method == "set") {
    if (!first || n < 3 || !a[1].is_str()) return invalid("set(widget, property, value)");
    const std::string key = a[1].as_str();
    if ((key == "value" || key == "selected") && first->kind == "radio_group") {
      if (!a[2].is_str()) return invalid("radio_group value must be a string");
      const auto options = radio_options(first->props);
      const bool found = std::any_of(options.begin(), options.end(), [&](const auto& o) { return o.second == a[2].as_str(); });
      if (!found) return invalid("radio_group value is not present in options");
      first->selected = a[2].as_str();
      first->props.set("selected", a[2]);
      first->props.set("value", a[2]);
      return ok();
    }
    if (key == "scroll_y" && first->kind == "scroll") {
      if (!a[2].is_num()) return invalid("scroll_y must be numeric");
      first->scroll_y = std::clamp(a[2].as_num(), 0.0, first->scroll_max);
      first->props.set(key, value(first->scroll_y));
      return ok();
    }
    if (key == "value" && !a[2].is_num()) return invalid("value must be numeric for this widget");
    first->props.set(key, a[2]);
    if (key == "text" && a[2].is_str()) first->text = a[2].as_str();
    if (key == "visible") first->visible = a[2].as_bool(true);
    if (key == "checked") first->checked = a[2].as_bool();
    if (key == "value") first->number = a[2].as_num();
    return ok();
  }
  if (method == "get") {
    if (!first || n < 2 || !a[1].is_str()) return invalid("get(widget, property)");
    const auto& val = first->props.get(a[1].as_str());
    if (a[1].as_str() == "text") return value(first->text);
    if (a[1].as_str() == "checked") return value(first->checked);
    if (a[1].as_str() == "value") return first->kind == "radio_group" ? value(first->selected) : value(first->number);
    if (a[1].as_str() == "selected" && first->kind == "radio_group") return value(first->selected);
    if (a[1].as_str() == "scroll_y" && first->kind == "scroll") return value(first->scroll_y);
    if (a[1].as_str() == "scroll_max" && first->kind == "scroll") return value(first->scroll_max);
    return val;
  }
  if (method == "show" || method == "hide") {
    if (!first) return invalid(std::string(method) + "(widget)");
    const bool visible = method == "show";
    if (first->kind == "window") {
      const auto id = uint64_t(number_prop(first->props, "window_id", 0));
      if (!g_runtime->host.show_window(id, visible)) return notfound("managed window");
    }
    first->visible = visible; return ok();
  }
  if (method == "close_window" || method == "minimize_window" || method == "restore_window" ||
      method == "maximize_window" || method == "focus_window") {
    if (!first || first->kind != "window") return invalid(std::string(method) + "(window)");
    const auto id = uint64_t(number_prop(first->props, "window_id", 0));
    bool changed = false;
    if (method == "close_window") changed = g_runtime->host.close_window(id);
    else if (method == "minimize_window") changed = g_runtime->host.minimize_window(id);
    else if (method == "restore_window") changed = g_runtime->host.restore_window(id);
    else if (method == "maximize_window") changed = g_runtime->host.maximize_window(id);
    else changed = g_runtime->host.focus_window(id);
    if (!changed) return notfound("managed window");
    if (method == "close_window") g_runtime->roots.erase(std::remove(g_runtime->roots.begin(), g_runtime->roots.end(), first), g_runtime->roots.end());
    return ok();
  }
  auto clear_focus = [&] {
    for (auto& root : g_runtime->roots) {
      std::function<void(const std::shared_ptr<ui_node>&)> clear = [&](const auto& node) {
        if (!node) return;
        node->focused = false;
        for (auto& child : node->children) clear(child);
      };
      clear(root);
    }
  };
  auto collect_focusable = [&] {
    std::vector<std::shared_ptr<ui_node>> items;
    std::function<void(const std::shared_ptr<ui_node>&)> visit = [&](const auto& node) {
      if (!node || !node->visible) return;
      if (node->kind == "button" || node->kind == "textfield" ||
          node->kind == "checkbox" || node->kind == "toggle" || node->kind == "slider" ||
          node->kind == "radio_group")
        items.push_back(node);
      for (const auto& child : node->children) visit(child);
    };
    for (const auto& root : g_runtime->roots) visit(root);
    return items;
  };
  if (method == "focus") {
    if (!first) return invalid("focus(widget)");
    clear_focus(); first->focused = true; return ok();
  }
  if (method == "focus_next" || method == "focus_prev") {
    auto items = collect_focusable();
    if (items.empty()) return notfound("no visible focusable widgets");
    size_t current = items.size();
    for (size_t i = 0; i < items.size(); ++i) if (items[i]->focused) { current = i; break; }
    size_t next = method == "focus_next"
      ? (current == items.size() ? 0 : (current + 1) % items.size())
      : (current == items.size() ? items.size() - 1 : (current + items.size() - 1) % items.size());
    clear_focus(); items[next]->focused = true; return ok({{"focused", value(items[next]->text)}});
  }
  if (method == "activate_focused") {
    auto items = collect_focusable();
    for (const auto& node : items) if (node->focused) {
      if (node->kind == "checkbox" || node->kind == "toggle") {
        node->checked = !node->checked;
        node->props.set("checked", value(node->checked));
        trigger(node->on_change, node, "change");
      }
      if (node->kind == "button" || node->kind == "checkbox" || node->kind == "toggle" || node->kind == "radio_group")
        trigger(node->on_click, node, "click");
      return ok({{"activated", value(node->kind)}});
    }
    return notfound("no focused widget");
  }
  if (method == "on") {
    if (!first || n < 3 || !a[1].is_str() || !a[2].is_handle()) return invalid("on(widget, event, callback_handle)");
    auto sink = std::static_pointer_cast<event_sink>(a[2].handle_ptr());
    const std::string event = a[1].as_str();
    if (event == "click" || event == "activate") first->on_click = sink;
    else if (event == "change" || event == "input") first->on_change = sink;
    else return fail("unsupported", "ui.on supports click and change event names");
    return ok();
  }
  if (method == "instance") return value::record({{"backend",value(g_runtime->host.selected_backend())},
                                                    {"windows",value(double(g_runtime->roots.size()))}});
  if (method == "config") return value::record({{"backend",value(g_runtime->host.selected_backend())},
                                                  {"width",value(1280)}, {"height",value(800)}});
  if (method == "safe_area") return value::record({{"x",value(0)}, {"y",value(0)}, {"width",value(1280)}, {"height",value(756)}});
  if (method == "reduce_motion") return value(false);
  if (method == "frame_ms") return value(16);
  if (method == "available") return value(contains_window_backend());
  if (method == "backend") return value(g_runtime->host.selected_backend());
  if (method == "version") return value("1.0.0");
  if (method == "caps") {
    const auto available = cppux::desktop::manager::available_backends();
    const auto has = [&](const char* name) {
      return std::find(available.begin(), available.end(), name) != available.end();
    };
    return value::record({{"in_process_desktop_host",value(true)},
                          {"multi_window_workspace",value(true)},
                          {"wayland",value(has("wayland"))},
                          {"xserver",value(has("x11"))},
                          {"headless_test_mode",value(true)},
                          {"ime_composition",value(false)}});
  }
  if (method == "render") {
    g_runtime->host.pump_once();
    // Native title-bar close requests can remove a managed window. Prune the
    // script-side root handles before returning the new frame state.
    g_runtime->roots.erase(std::remove_if(g_runtime->roots.begin(), g_runtime->roots.end(),
      [&](const auto& root) {
        if (!root) return true;
        const auto id = uint64_t(number_prop(root->props, "window_id", 0));
        return !g_runtime->host.contains(id);
      }), g_runtime->roots.end());
    g_runtime->host.render_once();
    return value::record({{"ok",value(true)}, {"backend",value(g_runtime->host.selected_backend())},
                          {"windows",value(double(g_runtime->host.window_count()))}});
  }
  if (method == "focus_next" || method == "focus_prev" || method == "focus_row" ||
      method == "activate_focused" || method == "tween" || method == "semantics" ||
      method == "cite" || method == "toast" || method == "dialog" || method == "screen_off" ||
      method == "menu" || method == "popover" || method == "copilot" || method == "gauge" ||
      method == "trend_chart" || method == "sparkline" || method == "table" ||
      method == "tree_view" || method == "tabs" || method == "toast_host" ||
      method == "on_screen_keyboard" || method == "pin_pad" || method == "image" ||
      method == "canvas") {
    return fail("unsupported", std::string("ui.") + std::string(method) + ": control backend not implemented yet");
  }
  return unsupported(method);
}

bool ui_probe() { return contains_window_backend(); }

} // namespace

void cppux_sys_register_ui(cppux::sys::facade& fx) {
  fx.add({"cppux.desktop", ui_probe, ui_call, nullptr, [] {
    const auto available = cppux::desktop::manager::available_backends();
    const auto has = [&](const char* name) {
      return std::find(available.begin(), available.end(), name) != available.end();
    };
    const char* headless = std::getenv("CPPUX_UI_ALLOW_HEADLESS");
    value controls = value::array();
    for (const char* name : {"column", "row", "grid", "stack", "flow", "scroll", "spacer", "label",
                             "button", "textfield", "toggle", "checkbox", "radio_group", "slider", "panel"})
      controls.push(value(name));
    return value::record({{"workspace", value("in-process")},
                          {"window_host", value("cppux::desktop::manager")},
                          {"wayland_client", value(has("wayland"))},
                          {"xserver_client", value(has("x11"))},
                          {"headless_test_mode", value(headless && std::string(headless) == "1")},
                          {"implemented_controls", controls},
                          {"ime_composition", value(false)},
                          {"runtime", value("host event loop must call ui.render")}});
  }});
}
