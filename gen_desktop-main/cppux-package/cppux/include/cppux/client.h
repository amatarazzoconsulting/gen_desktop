#pragma once
#include "element.h"
#include "backend/device.h"
#include "render/painter.h"

namespace cppux {

enum class transport { auto_, local, remote };

class CPPUX_API client_app {
public:
  explicit client_app(std::string name);
  virtual ~client_app();

  bool init(int width, int height);
  void run();
  void stop() { running_ = false; }
  void quit() { stop(); }
  void request_repaint() { dirty_ = true; }

  element* root() { return root_.get(); }
  uint32_t client_id() const { return client_id_; }
  const std::string& name() const { return app_name_; }
  device_window* window() { return window_.get(); }
  static client_app* instance();

  /// Escape hatch: pick a device / font backend explicitly.
  void set_device(const std::string& name) { device_name_ = name; }
  void set_transport(transport t) { transport_ = t; }
  void set_font_backend_order(const std::vector<std::string>& o) {
    text::font_manager::instance().set_backend_order(o);
  }
  void render_once();                       // one frame; useful for tests

protected:
  virtual void on_create() {}
  virtual void on_destroy() {}
  virtual void on_event(const serialized_event&) {}
  virtual void on_render() {}

  std::unique_ptr<element> root_;
  std::string app_name_;
  int width_=0, height_=0;
  bool running_=true, dirty_=true;
  uint32_t client_id_=1;

private:
  void handle(const serialized_event&);
  std::unique_ptr<device_backend> device_;
  std::unique_ptr<device_window> window_;
  std::string device_name_;
  transport transport_ = transport::auto_;
  element* focused_ = nullptr;
  element* hovered_ = nullptr;
};

} // namespace cppux
