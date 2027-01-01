#include "cppux/backend/device.h"
#include <cstdlib>
#include <cstring>

#ifdef CPPUX_HAS_WAYLAND
#include <wayland-client.h>
#include <wayland-client-protocol.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon-names.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <array>
#include <algorithm>
#include <string>
#include "xdg-shell-client-protocol.h"

namespace cppux {
namespace {

uint16_t wl_keysym_to_key(xkb_keysym_t sym) {
  if (sym >= XKB_KEY_a && sym <= XKB_KEY_z) return uint16_t(sym - XKB_KEY_a + uint16_t(key::a));
  if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) return uint16_t(sym - XKB_KEY_A + uint16_t(key::a));
  if (sym >= XKB_KEY_0 && sym <= XKB_KEY_9) return uint16_t(sym - XKB_KEY_0 + uint16_t(key::num0));
  switch (sym) {
    case XKB_KEY_BackSpace: return uint16_t(key::backspace);
    case XKB_KEY_Tab: return uint16_t(key::tab);
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: return uint16_t(key::enter);
    case XKB_KEY_Escape: return uint16_t(key::escape);
    case XKB_KEY_space: return uint16_t(key::space);
    case XKB_KEY_Left: return uint16_t(key::left);
    case XKB_KEY_Right: return uint16_t(key::right);
    case XKB_KEY_Up: return uint16_t(key::up);
    case XKB_KEY_Down: return uint16_t(key::down);
    case XKB_KEY_Home: return uint16_t(key::home);
    case XKB_KEY_End: return uint16_t(key::end);
    case XKB_KEY_Delete: return uint16_t(key::del);
    case XKB_KEY_Insert: return uint16_t(key::insert);
    case XKB_KEY_Page_Up: return uint16_t(key::page_up);
    case XKB_KEY_Page_Down: return uint16_t(key::page_down);
    default:
      if (sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12)
        return uint16_t(uint16_t(key::f1) + (sym - XKB_KEY_F1));
      return uint16_t(key::none);
  }
}

class wayland_window final : public device_window {
  struct shm_buffer {
    wl_buffer* buffer = nullptr;
    void* mapping = MAP_FAILED;
    size_t size = 0;
    int fd = -1;
    bool busy = false;
  };

  wl_display* display_ = nullptr;
  wl_registry* registry_ = nullptr;
  wl_compositor* compositor_ = nullptr;
  wl_shm* shm_ = nullptr;
  wl_seat* seat_ = nullptr;
  wl_pointer* pointer_ = nullptr;
  wl_keyboard* keyboard_ = nullptr;
  wl_surface* surface_ = nullptr;
  xdg_wm_base* wm_base_ = nullptr;
  xdg_surface* xdg_surface_ = nullptr;
  xdg_toplevel* toplevel_ = nullptr;
  xkb_context* xkb_context_ = nullptr;
  xkb_keymap* xkb_keymap_ = nullptr;
  xkb_state* xkb_state_ = nullptr;
  std::array<shm_buffer, 3> buffers_{};
  std::vector<uint8_t> pixels_;
  std::deque<serialized_event> pending_;
  int width_ = 0;
  int height_ = 0;
  bool open_ = true;
  bool configured_ = false;
  bool resize_pending_ = false;
  bool shift_ = false, ctrl_ = false, alt_ = false, meta_ = false;
  double pointer_x_ = 0.0, pointer_y_ = 0.0;
  std::string title_;

  class wl_surface_view final : public cppux::surface {
    wayland_window* owner_;
  public:
    explicit wl_surface_view(wayland_window* p) : owner_(p) {}
    int width() const override { return owner_->width_; }
    int height() const override { return owner_->height_; }
    int stride() const override { return owner_->width_ * 4; }
    uint8_t* pixels() override { return owner_->pixels_.data(); }
    pixel_format format() const override { return pixel_format::bgra8888; }
  } frame_surface_{this};

  static int create_shm_file(size_t size) {
    char name[] = "/tmp/cppux-wayland-XXXXXX";
    int fd = mkstemp(name);
    if (fd >= 0) {
      unlink(name);
      if (ftruncate(fd, static_cast<off_t>(size)) == 0) return fd;
      close(fd);
    }
    return -1;
  }

  void destroy_buffer(shm_buffer& b) {
    if (b.buffer) wl_buffer_destroy(b.buffer);
    if (b.mapping != MAP_FAILED && b.mapping) munmap(b.mapping, b.size);
    if (b.fd >= 0) close(b.fd);
    b = {};
    b.fd = -1;
    b.mapping = MAP_FAILED;
  }

  bool allocate_buffers() {
    const size_t bytes = size_t(width_) * size_t(height_) * 4;
    if (width_ <= 0 || height_ <= 0 || bytes > size_t(1024) * 1024 * 1024) return false;
    for (auto& b : buffers_) destroy_buffer(b);
    for (auto& b : buffers_) {
      b.fd = create_shm_file(bytes);
      if (b.fd < 0) return false;
      b.size = bytes;
      b.mapping = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, b.fd, 0);
      if (b.mapping == MAP_FAILED) return false;
      wl_shm_pool* pool = wl_shm_create_pool(shm_, b.fd, static_cast<int32_t>(bytes));
      if (!pool) return false;
      b.buffer = wl_shm_pool_create_buffer(pool, 0, width_, height_, width_ * 4,
                                           WL_SHM_FORMAT_ARGB8888);
      wl_shm_pool_destroy(pool);
      if (!b.buffer) return false;
      static const wl_buffer_listener listener = {
        [](void* data, wl_buffer*) { static_cast<shm_buffer*>(data)->busy = false; }
      };
      wl_buffer_add_listener(b.buffer, &listener, &b);
    }
    pixels_.assign(bytes, 0);
    return true;
  }

  void apply_size(int w, int h) {
    if (w <= 0) w = width_;
    if (h <= 0) h = height_;
    w = std::max(1, w); h = std::max(1, h);
    if (w == width_ && h == height_) return;
    width_ = w; height_ = h;
    if (shm_) allocate_buffers();
    serialized_event e{};
    e.type = event_type::resize; e.width = width_; e.height = height_;
    pending_.push_back(e);
    resize_pending_ = true;
  }

  static void registry_global(void* data, wl_registry* registry, uint32_t name,
                              const char* interface, uint32_t version) {
    auto* self = static_cast<wayland_window*>(data);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
      self->compositor_ = static_cast<wl_compositor*>(wl_registry_bind(
        registry, name, &wl_compositor_interface, std::min(version, 4u)));
    } else if (std::strcmp(interface, wl_shm_interface.name) == 0) {
      self->shm_ = static_cast<wl_shm*>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (std::strcmp(interface, wl_seat_interface.name) == 0) {
      self->seat_ = static_cast<wl_seat*>(wl_registry_bind(registry, name, &wl_seat_interface,
                                                            std::min(version, 7u)));
    } else if (std::strcmp(interface, xdg_wm_base_interface.name) == 0) {
      self->wm_base_ = static_cast<xdg_wm_base*>(wl_registry_bind(
        registry, name, &xdg_wm_base_interface, std::min(version, 6u)));
    }
  }
  static void registry_remove(void*, wl_registry*, uint32_t) {}

  static void wm_ping(void*, xdg_wm_base* base, uint32_t serial) { xdg_wm_base_pong(base, serial); }
  static void buffer_release(void* data, wl_buffer*) { static_cast<shm_buffer*>(data)->busy = false; }
  static void xdg_surface_configure(void* data, xdg_surface* surf, uint32_t serial) {
    auto* self = static_cast<wayland_window*>(data);
    xdg_surface_ack_configure(surf, serial);
    self->configured_ = true;
  }
  static void toplevel_configure(void* data, xdg_toplevel*, int32_t w, int32_t h, wl_array*) {
    auto* self = static_cast<wayland_window*>(data);
    self->apply_size(w, h);
  }
  static void toplevel_close(void* data, xdg_toplevel*) {
    auto* self = static_cast<wayland_window*>(data);
    serialized_event e{}; e.type = event_type::close; self->pending_.push_back(e); self->open_ = false;
  }
  static void toplevel_configure_bounds(void*, xdg_toplevel*, int32_t, int32_t) {}
  static void toplevel_wm_capabilities(void*, xdg_toplevel*, wl_array*) {}

  static void seat_capabilities(void* data, wl_seat* seat, uint32_t caps) {
    auto* self = static_cast<wayland_window*>(data);
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !self->pointer_) {
      self->pointer_ = wl_seat_get_pointer(seat);
      static const wl_pointer_listener listener = {
        [](void* d, wl_pointer*, uint32_t, wl_surface*, wl_fixed_t x, wl_fixed_t y) {
          auto* s = static_cast<wayland_window*>(d);
          s->pointer_x_ = wl_fixed_to_double(x); s->pointer_y_ = wl_fixed_to_double(y);
          serialized_event e{}; e.type = event_type::mouse_enter;
          e.mouse_x = s->pointer_x_; e.mouse_y = s->pointer_y_; s->copy_modifiers(e);
          s->pending_.push_back(e);
        },
        [](void* d, wl_pointer*, uint32_t, wl_surface*) {
          auto* s = static_cast<wayland_window*>(d); serialized_event e{};
          e.type = event_type::mouse_leave; e.mouse_x = s->pointer_x_; e.mouse_y = s->pointer_y_;
          s->copy_modifiers(e); s->pending_.push_back(e);
        },
        [](void* d, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {
          auto* s = static_cast<wayland_window*>(d); serialized_event e{};
          e.type = event_type::mouse_move; e.mouse_x = wl_fixed_to_double(x); e.mouse_y = wl_fixed_to_double(y);
          s->pointer_x_ = e.mouse_x; s->pointer_y_ = e.mouse_y;
          s->copy_modifiers(e); s->pending_.push_back(e);
        },
        [](void* d, wl_pointer*, uint32_t, uint32_t, uint32_t button, uint32_t state) {
          auto* s = static_cast<wayland_window*>(d); serialized_event e{};
          e.type = state == WL_POINTER_BUTTON_STATE_PRESSED ? event_type::mouse_down : event_type::mouse_up;
          e.mouse_x = s->pointer_x_; e.mouse_y = s->pointer_y_;
          e.button = button == BTN_LEFT ? uint8_t(mouse_button::left) :
                     button == BTN_RIGHT ? uint8_t(mouse_button::right) :
                     button == BTN_MIDDLE ? uint8_t(mouse_button::middle) : 0;
          s->copy_modifiers(e); s->pending_.push_back(e);
          if (state == WL_POINTER_BUTTON_STATE_RELEASED) { e.type = event_type::click; s->pending_.push_back(e); }
        },
        [](void* d, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t value) {
          auto* s = static_cast<wayland_window*>(d); serialized_event e{};
          e.type = event_type::wheel; e.wheel_delta = -wl_fixed_to_double(value) / 10.0;
          // The event position is the pointer location; scroll distance belongs
          // only in wheel_delta and must not offset hit testing.
          e.mouse_x = s->pointer_x_; e.mouse_y = s->pointer_y_;
          (void)axis;
          s->copy_modifiers(e); s->pending_.push_back(e);
        },
        [](void*, wl_pointer*) {},
        [](void*, wl_pointer*, uint32_t) {},
        [](void*, wl_pointer*, uint32_t, uint32_t) {},
        [](void*, wl_pointer*, uint32_t, int32_t) {}
      };
      wl_pointer_add_listener(self->pointer_, &listener, self);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && self->pointer_) {
      wl_pointer_destroy(self->pointer_); self->pointer_ = nullptr;
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !self->keyboard_) {
      self->keyboard_ = wl_seat_get_keyboard(seat);
      static const wl_keyboard_listener listener = {
        // keymap(format, fd, size)
        [](void* d, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {
          auto* s = static_cast<wayland_window*>(d);
          if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || size == 0) { close(fd); return; }
          void* map = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0); close(fd);
          if (map == MAP_FAILED) return;
          if (!s->xkb_context_) s->xkb_context_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
          if (s->xkb_context_) {
            if (s->xkb_keymap_) xkb_keymap_unref(s->xkb_keymap_);
            if (s->xkb_state_) xkb_state_unref(s->xkb_state_);
            s->xkb_keymap_ = xkb_keymap_new_from_string(s->xkb_context_, static_cast<const char*>(map),
                                                        XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
            s->xkb_state_ = s->xkb_keymap_ ? xkb_state_new(s->xkb_keymap_) : nullptr;
          }
          munmap(map, size);
        },
        // enter(serial, surface, keys)
        [](void* d, wl_keyboard*, uint32_t, wl_surface*, wl_array*) {
          auto* s = static_cast<wayland_window*>(d); serialized_event e{};
          e.type = event_type::focus; s->copy_modifiers(e); s->pending_.push_back(e);
        },
        // leave(serial, surface)
        [](void* d, wl_keyboard*, uint32_t, wl_surface*) {
          auto* s = static_cast<wayland_window*>(d); serialized_event e{};
          e.type = event_type::blur; s->copy_modifiers(e); s->pending_.push_back(e);
          s->shift_ = s->ctrl_ = s->alt_ = s->meta_ = false;
        },
        // key(serial, time, key, state)
        [](void* d, wl_keyboard*, uint32_t, uint32_t, uint32_t keycode, uint32_t state) {
          auto* s = static_cast<wayland_window*>(d);
          if (!s->xkb_state_) return;
          xkb_state_update_key(s->xkb_state_, keycode + 8,
            state == WL_KEYBOARD_KEY_STATE_PRESSED ? XKB_KEY_DOWN : XKB_KEY_UP);
          xkb_keysym_t sym = xkb_state_key_get_one_sym(s->xkb_state_, keycode + 8);
          serialized_event e{}; e.type = state == WL_KEYBOARD_KEY_STATE_PRESSED ? event_type::key_down : event_type::key_up;
          e.key_code = wl_keysym_to_key(sym); s->copy_modifiers(e); s->pending_.push_back(e);
          if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
            char32_t cp = xkb_keysym_to_utf32(sym);
            if (cp >= 0x20 && cp != 0x7f) { e.type = event_type::key_press; e.character = cp; s->pending_.push_back(e); }
          }
        },
        // modifiers(serial, depressed, latched, locked, group)
        [](void* d, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched,
           uint32_t locked, uint32_t group) {
          auto* s = static_cast<wayland_window*>(d);
          if (s->xkb_state_) xkb_state_update_mask(s->xkb_state_, depressed, latched, locked, 0, 0, group);
          if (!s->xkb_state_) return;
          s->shift_ = xkb_state_mod_name_is_active(s->xkb_state_, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
          s->ctrl_ = xkb_state_mod_name_is_active(s->xkb_state_, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
          s->alt_ = xkb_state_mod_name_is_active(s->xkb_state_, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
          s->meta_ = xkb_state_mod_name_is_active(s->xkb_state_, "Logo", XKB_STATE_MODS_EFFECTIVE) > 0;
        },
        // repeat_info(rate, delay)
        [](void*, wl_keyboard*, int32_t, int32_t) {}
      };
      wl_keyboard_add_listener(self->keyboard_, &listener, self);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && self->keyboard_) {
      wl_keyboard_destroy(self->keyboard_); self->keyboard_ = nullptr;
    }
  }

  void copy_modifiers(serialized_event& e) const {
    e.shift = shift_; e.ctrl = ctrl_; e.alt = alt_; e.meta = meta_;
    if (xkb_state_) {
      e.caps_lock = xkb_state_mod_name_is_active(xkb_state_, XKB_MOD_NAME_CAPS,
                                                  XKB_STATE_MODS_EFFECTIVE) > 0;
      e.num_lock = xkb_state_mod_name_is_active(xkb_state_, "NumLock",
                                                 XKB_STATE_MODS_EFFECTIVE) > 0;
    }
  }

  // Correct Wayland read loop: prepare_read must be paired with read_events or
  // cancel_read. wl_display_dispatch() can block after poll and can therefore
  // stall the desktop loop when only a partial protocol frame is available.
  bool dispatch_display(int timeout_ms) {
    if (!display_ || !open_) return false;
    if (wl_display_dispatch_pending(display_) < 0) { open_ = false; return false; }
    while (wl_display_prepare_read(display_) != 0) {
      if (wl_display_dispatch_pending(display_) < 0) { open_ = false; return false; }
    }
    bool need_write = false;
    if (wl_display_flush(display_) < 0) {
      if (errno == EAGAIN) need_write = true;
      else { wl_display_cancel_read(display_); open_ = false; return false; }
    }
    pollfd pfd{wl_display_get_fd(display_), short(POLLIN | (need_write ? POLLOUT : 0)), 0};
    int rc;
    do { rc = poll(&pfd, 1, std::max(0, timeout_ms)); } while (rc < 0 && errno == EINTR);
    if (rc < 0) {
      const int saved = errno;
      wl_display_cancel_read(display_);
      errno = saved; open_ = false; return false;
    }
    if (rc == 0) {
      wl_display_cancel_read(display_);
      return open_;
    }
    if (pfd.revents & POLLIN) {
      if (wl_display_read_events(display_) < 0) open_ = false;
    } else {
      wl_display_cancel_read(display_);
    }
    if (open_ && need_write && (pfd.revents & POLLOUT)) {
      if (wl_display_flush(display_) < 0 && errno != EAGAIN) open_ = false;
    }
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) open_ = false;
    if (open_ && wl_display_dispatch_pending(display_) < 0) open_ = false;
    return open_;
  }

  bool setup(const cppux::window_desc& d) {
    display_ = wl_display_connect(nullptr);
    if (!display_) return false;
    registry_ = wl_display_get_registry(display_);
    static const wl_registry_listener registry_listener = { registry_global, registry_remove };
    wl_registry_add_listener(registry_, &registry_listener, this);
    if (wl_display_roundtrip(display_) < 0 || !compositor_ || !shm_ || !wm_base_) return false;
    static const xdg_wm_base_listener wm_listener = { wm_ping };
    xdg_wm_base_add_listener(wm_base_, &wm_listener, this);
    if (seat_) {
      static const wl_seat_listener seat_listener = { seat_capabilities, [](void*, wl_seat*, const char*) {} };
      wl_seat_add_listener(seat_, &seat_listener, this);
    }
    surface_ = wl_compositor_create_surface(compositor_);
    if (!surface_) return false;
    xdg_surface_ = xdg_wm_base_get_xdg_surface(wm_base_, surface_);
    if (!xdg_surface_) return false;
    static const xdg_surface_listener surface_listener = { xdg_surface_configure };
    xdg_surface_add_listener(xdg_surface_, &surface_listener, this);
    toplevel_ = xdg_surface_get_toplevel(xdg_surface_);
    if (!toplevel_) return false;
    static const xdg_toplevel_listener top_listener = {
      toplevel_configure, toplevel_close, toplevel_configure_bounds, toplevel_wm_capabilities
    };
    xdg_toplevel_add_listener(toplevel_, &top_listener, this);
    title_ = d.title;
    xdg_toplevel_set_title(toplevel_, title_.c_str());
    xdg_toplevel_set_app_id(toplevel_, "org.cppux.desktop");
    width_ = std::max(1, d.width); height_ = std::max(1, d.height);
    wl_surface_commit(surface_);
    if (wl_display_roundtrip(display_) < 0 || !configured_) return false;
    if (width_ <= 0 || height_ <= 0) { width_ = d.width; height_ = d.height; }
    if (!allocate_buffers()) return false;
    if (!d.visible) xdg_toplevel_set_minimized(toplevel_);
    wl_display_flush(display_);
    return true;
  }

public:
  explicit wayland_window(const cppux::window_desc& d) : width_(d.width), height_(d.height) {
    pixels_.assign(size_t(std::max(1, width_)) * size_t(std::max(1, height_)) * 4, 0);
    open_ = setup(d);
  }
  ~wayland_window() override {
    for (auto& b : buffers_) destroy_buffer(b);
    if (xkb_state_) xkb_state_unref(xkb_state_);
    if (xkb_keymap_) xkb_keymap_unref(xkb_keymap_);
    if (xkb_context_) xkb_context_unref(xkb_context_);
    if (keyboard_) wl_keyboard_destroy(keyboard_);
    if (pointer_) wl_pointer_destroy(pointer_);
    if (seat_) wl_seat_destroy(seat_);
    if (toplevel_) xdg_toplevel_destroy(toplevel_);
    if (xdg_surface_) xdg_surface_destroy(xdg_surface_);
    if (surface_) wl_surface_destroy(surface_);
    if (wm_base_) xdg_wm_base_destroy(wm_base_);
    if (shm_) wl_shm_destroy(shm_);
    if (compositor_) wl_compositor_destroy(compositor_);
    if (registry_) wl_registry_destroy(registry_);
    if (display_) wl_display_disconnect(display_);
  }
  bool valid() const { return open_ && display_ && surface_ && configured_; }
  surface* get_surface() override { return valid() ? &frame_surface_ : nullptr; }
  void present(const rect*) override {
    if (!valid()) return;
    shm_buffer* chosen = nullptr;
    for (auto& b : buffers_) if (!b.busy) { chosen = &b; break; }
    if (!chosen) return; // compositor still owns all buffers; a later release permits the next frame.
    std::memcpy(chosen->mapping, pixels_.data(), std::min(chosen->size, pixels_.size()));
    chosen->busy = true;
    wl_surface_attach(surface_, chosen->buffer, 0, 0);
    wl_surface_damage(surface_, 0, 0, width_, height_);
    wl_surface_commit(surface_);
    // EAGAIN only means the compositor socket's output buffer is full. Keep
    // the connection alive; the next pump retries flushing with POLLOUT.
    if (wl_display_flush(display_) < 0 && errno != EAGAIN) open_ = false;
  }
  void set_title(const std::string& value) override {
    title_ = value; if (toplevel_) xdg_toplevel_set_title(toplevel_, title_.c_str());
    if (display_) wl_display_flush(display_);
  }
  void resize(int w, int h) override {
    if (toplevel_) xdg_toplevel_set_min_size(toplevel_, std::max(1, w), std::max(1, h));
  }
  void show(bool visible) override {
    // Wayland clients cannot hide/unmap a toplevel and later remap it by policy.
    // Keep the surface alive and use the shell's minimized state when hiding.
    if (visible) {
      if (surface_) wl_surface_commit(surface_);
    } else if (toplevel_) xdg_toplevel_set_minimized(toplevel_);
  }
  void* native_handle() const override { return reinterpret_cast<void*>(surface_); }
  bool pump(std::deque<serialized_event>& out) override {
    if (display_ && open_) dispatch_display(0);
    out.insert(out.end(), pending_.begin(), pending_.end()); pending_.clear();
    return open_;
  }
  void wait_events(int timeout_ms) override {
    if (display_ && open_) dispatch_display(timeout_ms);
  }
};

class wayland_device final : public device_backend {
public:
  std::string name() const override { return "wayland"; }
  std::unique_ptr<device_window> create_window(const cppux::window_desc& d) override {
    auto w = std::make_unique<wayland_window>(d);
    if (!w->valid()) return nullptr;
    return w;
  }
};

bool wayland_probe() {
  const char* display = std::getenv("WAYLAND_DISPLAY");
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  if (!display || !*display || !runtime || !*runtime) return false;
  wl_display* d = wl_display_connect(nullptr);
  if (!d) return false;
  wl_display_disconnect(d);
  return true;
}
} // namespace
void register_backend_wayland_device() {
  device_registry::instance().add({
    "wayland", 100, wayland_probe,
    [] { return std::make_unique<wayland_device>(); },
    "Wayland xdg-shell client with shared-memory framebuffer and xkbcommon input"
  });
}
} // namespace cppux
#else
namespace cppux {
void register_backend_wayland_device() {
  device_registry::instance().add({
    "wayland", 100, [] { return false; },
    []() -> std::unique_ptr<device_backend> { return nullptr; },
    "Wayland support was not built (requires wayland-client, wayland-protocols, wayland-scanner, and xkbcommon)"
  });
}
} // namespace cppux
#endif
