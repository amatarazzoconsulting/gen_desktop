/** @file device.h @brief Abstract output device. Add a platform = implement this. MIT. */
#pragma once
#include "../common.h"
#include "registry.h"
#include <deque>

namespace cppux {

enum class pixel_format : uint8_t { bgra8888, rgba8888, a8 };

/// A CPU-addressable framebuffer. Every device exposes one; the painter draws into it.
class CPPUX_API surface {
public:
  virtual ~surface() = default;
  virtual int width()  const = 0;
  virtual int height() const = 0;
  virtual int stride() const = 0;                 // bytes per row
  virtual uint8_t* pixels() = 0;
  virtual pixel_format format() const { return pixel_format::bgra8888; }
  void fill(const color& c);
};

struct window_desc {
  std::string title = "CPPUX";
  int width = 800, height = 600;
  int x = -1, y = -1;                             // -1 = centre / WM decides
  bool resizable = true, decorated = true, visible = true;
  double scale = 0;                               // 0 = query system DPI
};

class CPPUX_API device_window {
public:
  virtual ~device_window() = default;
  virtual surface* get_surface() = 0;             // valid until resize
  virtual void present(const rect* dirty = nullptr) = 0;
  virtual void set_title(const std::string&) = 0;
  virtual void resize(int w, int h) = 0;
  virtual void show(bool visible) = 0;
  virtual void set_cursor(cursor_type) {}
  virtual double dpi_scale() const { return 1.0; }
  virtual void* native_handle() const { return nullptr; }
  /// Non-blocking. Returns false when the window was closed.
  virtual bool pump(std::deque<serialized_event>& out) = 0;
  virtual void wait_events(int timeout_ms) {}
};

class CPPUX_API device_backend {
public:
  virtual ~device_backend() = default;
  virtual std::string name() const = 0;
  virtual bool headless() const { return false; }
  virtual std::unique_ptr<device_window> create_window(const window_desc&) = 0;
};

using device_registry = backend_registry<device_backend>;

/// Open a named backend. "xserver" is an API alias for the X11 implementation.
/// When allow_fallback is false, an unavailable explicit preference returns null.
CPPUX_API std::unique_ptr<device_backend> open_device(const std::string& preferred = "",
                                                       bool allow_fallback = true);
CPPUX_API std::vector<std::string> registered_device_backends();
CPPUX_API std::vector<std::string> available_device_backends();
CPPUX_API std::string canonical_device_backend(std::string preferred);
CPPUX_API void register_all_backends();   // idempotent; called lazily too

} // namespace cppux
