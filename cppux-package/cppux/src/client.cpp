#include "cppux/client.h"
#include "cppux/text/utf8.h"
#include <thread>
#include <chrono>

namespace cppux {
static client_app* g_app = nullptr;
client_app* client_app::instance(){ return g_app; }

client_app::client_app(std::string n) : app_name_(std::move(n)) { g_app = this; }
client_app::~client_app(){ on_destroy(); if (g_app==this) g_app=nullptr; }

bool client_app::init(int w,int h) {
  register_all_backends();
  width_=w; height_=h;
  device_ = open_device(device_name_);
  if (!device_) return false;
  window_desc d; d.title = app_name_; d.width=w; d.height=h;
  window_ = device_->create_window(d);
  if (!window_) return false;
  root_ = std::make_unique<document>();
  root_->attr(width(value(double(w))), height(value(double(h))));
  on_create();
  dirty_ = true;
  return true;
}

void client_app::render_once() {
  if (!window_ || !root_) return;
  surface* s = window_->get_surface();
  if (!s) return;
  painter p(s);
  s->fill(root_->css().bg.a()>0 ? root_->css().bg : color::white());
  root_->layout({0,0,double(s->width()),double(s->height())}, p);
  root_->paint(p);
  window_->present();
  dirty_ = false;
}

void client_app::handle(const serialized_event& e) {
  on_event(e);
  if (e.handled) return;
  switch (e.type) {
    case event_type::resize:
      width_=e.width; height_=e.height;
      root_->attr(width(value(double(e.width))), height(value(double(e.height))));
      dirty_=true; break;
    case event_type::paint: dirty_=true; break;
    case event_type::close: stop(); break;
    case event_type::mouse_down: {
      if (auto* t = root_->hit_test(e.mouse_x,e.mouse_y)) {
        if (focused_ && focused_!=t) { focused_->focus(false);
          serialized_event b=e; b.type=event_type::blur; focused_->dispatch(b); }
        focused_=t; t->focus(true);
        serialized_event f=e; f.type=event_type::focus; t->dispatch(f);
        t->dispatch(e); dirty_=true;
      }
      break;
    }
    case event_type::click: case event_type::double_click:
      if (auto* t = root_->hit_test(e.mouse_x,e.mouse_y)) { t->dispatch(e); dirty_=true; }
      break;
    case event_type::mouse_move: {
      auto* t = root_->hit_test(e.mouse_x,e.mouse_y);
      if (t!=hovered_) {
        if (hovered_) { serialized_event l=e; l.type=event_type::mouse_leave; hovered_->dispatch(l); }
        hovered_=t;
        if (t) { serialized_event n=e; n.type=event_type::mouse_enter; t->dispatch(n);
                 window_->set_cursor(t->css().cursor); }
        dirty_=true;
      }
      if (t) t->dispatch(e);
      break;
    }
    case event_type::key_press:
      if (focused_ && focused_->tag()=="textbox") {
        focused_->insert(text::utf8_encode(e.character)); dirty_=true;
        serialized_event k=e; focused_->dispatch(k);
      }
      break;
    case event_type::key_down:
      if (focused_ && focused_->tag()=="textbox") {
        switch (key(e.key_code)) {
          case key::backspace: focused_->erase_left(); dirty_=true; break;
          case key::del:       focused_->erase_right(); dirty_=true; break;
          case key::left:      focused_->cursor_left(); dirty_=true; break;
          case key::right:     focused_->cursor_right(); dirty_=true; break;
          default: break;
        }
      }
      if (focused_) focused_->dispatch(e);
      else root_->dispatch(e);
      break;
    default: if (focused_) focused_->dispatch(e); break;
  }
}

void client_app::run() {
  running_ = true;
  std::deque<serialized_event> q;
  while (running_) {
    if (!window_->pump(q)) break;
    while (!q.empty()) { handle(q.front()); q.pop_front(); }
    on_render();
    if (dirty_) render_once();
    window_->wait_events(8);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}
} // namespace cppux
