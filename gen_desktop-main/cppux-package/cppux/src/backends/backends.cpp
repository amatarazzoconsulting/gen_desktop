// backends.cpp — explicit, order-independent registration (no static-init tricks).
#include "cppux/backend/device.h"
#include "cppux/text/font.h"
#include <mutex>

namespace cppux {
void register_backend_builtin_font();
void register_backend_native_font();
void register_backend_headless_device();
void register_backend_remote_device();
void register_backend_wayland_device();
#ifdef CPPUX_HAS_FREETYPE
void register_backend_freetype_font();
#endif
#ifdef CPPUX_HAS_DWRITE
void register_backend_dwrite_font();
#endif
#ifdef CPPUX_HAS_GDI
void register_backend_gdi_font();
#endif
#ifdef CPPUX_HAS_CORETEXT
void register_backend_coretext_font();
#endif
#ifdef CPPUX_HAS_WIN32
void register_backend_win32_device();
#endif
#ifdef CPPUX_HAS_X11
void register_backend_x11_device();
#endif
#ifdef CPPUX_HAS_COCOA
void register_backend_cocoa_device();
#endif

void register_all_backends() {
  static std::once_flag once;
  std::call_once(once, []{
    // fonts: highest priority first inside the registry
    register_backend_builtin_font();
    register_backend_native_font();
#ifdef CPPUX_HAS_FREETYPE
    register_backend_freetype_font();
#endif
#ifdef CPPUX_HAS_DWRITE
    register_backend_dwrite_font();
#endif
#ifdef CPPUX_HAS_GDI
    register_backend_gdi_font();
#endif
#ifdef CPPUX_HAS_CORETEXT
    register_backend_coretext_font();
#endif
    // devices
    register_backend_headless_device();
    register_backend_remote_device();
    register_backend_wayland_device();
#ifdef CPPUX_HAS_WIN32
    register_backend_win32_device();
#endif
#ifdef CPPUX_HAS_X11
    register_backend_x11_device();
#endif
#ifdef CPPUX_HAS_COCOA
    register_backend_cocoa_device();
#endif
  });
}

std::string canonical_device_backend(std::string preferred) {
  if (preferred == "xserver") return "x11";
  if (preferred == "auto") return "";
  return preferred;
}
std::vector<std::string> registered_device_backends() {
  register_all_backends();
  return device_registry::instance().names();
}
std::vector<std::string> available_device_backends() {
  register_all_backends();
  return device_registry::instance().available();
}
std::unique_ptr<device_backend> open_device(const std::string& preferred, bool allow_fallback) {
  register_all_backends();
  const std::string name = canonical_device_backend(preferred);
  if (!name.empty()) {
    if (auto d = device_registry::instance().create(name)) return d;
    return allow_fallback ? device_registry::instance().create_best() : nullptr;
  }
  return device_registry::instance().create_best();
}
} // namespace cppux
