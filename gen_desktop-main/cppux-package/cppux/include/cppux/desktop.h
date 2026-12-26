#pragma once

#include "backend/device.h"
#include "canvas.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace cppux::desktop {

using window_id = uint64_t;

/// Stable desktop-host backend preferences. `xserver` names the X11 display
/// server client backend; it is not an X11 window manager implementation.
enum class backend_kind : uint8_t {
  automatic,
  wayland,
  xserver,
  x11 = xserver,
  win32,
  cocoa,
  headless
};

CPPUX_API const char* backend_name(backend_kind value);

struct window_desc {
  std::string title = "Application";
  rect bounds{48, 48, 640, 420};
  bool resizable = true;
  bool minimizable = true;
  bool maximizable = true;
  bool closable = true;
  std::function<void(canvas::context&, const rect&)> paint;
  std::function<void(const serialized_event&)> event;
};

struct theme {
  color desktop = color::hex("#202a36");
  color taskbar = color::hex("#111923");
  color taskbar_border = color::hex("#3b4858");
  color window = color::hex("#f5f7fa");
  color title_active = color::hex("#25364a");
  color title_inactive = color::hex("#596777");
  color title_text = color::white();
  color text = color::hex("#17202a");
  color accent = color::hex("#438bd2");
  color button_hover = color::hex("#40546a");
};

/// A small retained desktop host. App windows are composed into one native
/// device window, so the same manager works with X11, Win32, Cocoa, and headless
/// devices. It deliberately does not pretend to be a Wayland compositor.
class CPPUX_API manager {
public:
  manager();
  ~manager();
  manager(const manager&) = delete;
  manager& operator=(const manager&) = delete;

  /// Automatic Linux selection prefers Wayland, then X11/X-server, then
  /// headless. An explicit backend request is strict and never silently falls
  /// back to a different display server.
  bool init(int width, int height, backend_kind preferred = backend_kind::automatic);
  /// String overload retained for existing callers. Accepted values include
  /// auto, wayland, xserver, x11, win32, cocoa, and headless.
  bool init(int width, int height, const std::string& device);
  std::string selected_backend() const;
  static std::vector<std::string> registered_backends();
  static std::vector<std::string> available_backends();
  void run();
  void stop();
  bool pump_once();
  void render_once();
  bool dispatch(const serialized_event& event);

  window_id create_window(window_desc desc);
  bool close_window(window_id id);
  bool show_window(window_id id, bool visible = true);
  bool minimize_window(window_id id);
  bool restore_window(window_id id);
  bool maximize_window(window_id id);
  bool focus_window(window_id id);

  size_t window_count() const;
  window_id focused_window() const { return focused_; }
  bool contains(window_id id) const;
  bool minimized(window_id id) const;
  bool maximized(window_id id) const;
  rect bounds(window_id id) const;
  const theme& get_theme() const { return theme_; }
  void set_theme(theme value);
  device_window* native_window() const { return native_.get(); }

  static constexpr double titlebar_height = 32.0;
  static constexpr double taskbar_height = 44.0;
  static constexpr double minimum_width = 180.0;
  static constexpr double minimum_height = 120.0;

private:
  enum class action : uint8_t { none, close, minimize, maximize };
  struct managed_window {
    window_id id = 0;
    window_desc desc;
    rect restore_bounds{};
    bool visible = true;
    bool minimized = false;
    bool maximized = false;
  };

  int width_ = 0;
  int height_ = 0;
  bool running_ = false;
  bool dirty_ = true;
  window_id next_id_ = 1;
  window_id focused_ = 0;
  std::unordered_map<window_id, managed_window> windows_;
  std::vector<window_id> z_order_; // bottom to top
  std::unique_ptr<device_backend> device_;
  std::unique_ptr<device_window> native_;
  theme theme_{};

  window_id dragging_ = 0;
  window_id resizing_ = 0;
  point pointer_origin_{};
  rect bounds_origin_{};
  window_id action_window_ = 0;
  action pressed_action_ = action::none;

  managed_window* find(window_id id);
  const managed_window* find(window_id id) const;
  rect work_area() const;
  rect content_bounds(const managed_window&) const;
  action action_at(const managed_window&, point) const;
  window_id hit_window(point) const;
  void clamp_to_work_area(managed_window&);
  void draw_window(canvas::context&, const managed_window&);
  void draw_taskbar(canvas::context&);
  void update_focus(window_id);
  void erase_window(window_id);
};

} // namespace cppux::desktop
