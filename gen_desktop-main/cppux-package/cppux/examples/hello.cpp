#include "cppux.h"
using namespace cppux;

class hello_app : public client_app {
  textbox* name_ = nullptr;
  paragraph* greeting_ = nullptr;
public:
  hello_app() : client_app("CPPUX Hello World") {}
protected:
  void on_create() override {
    root()->attr(bg(color::white()), padding(20_px), gap(10_px),
                 display(display_type::flex), flex_direction(flex_dir::column));

    root()->add(create<title>("CPPUX Hello World"));
    root()->add(create<paragraph>("Type your name, then press the button."));

    name_ = &create<textbox>("Your name here...");
    root()->add(*name_);

    auto& hello = create<button>("Say Hello");
    hello.on_click([this](const serialized_event&) {
      std::string n = name_->value();
      if (n.empty()) n = "World";
      if (greeting_) greeting_->detach();
      greeting_ = &create<paragraph>("Hello, " + n + "!");
      greeting_->attr(fg(color::hex("#1a7f37")));
      root()->add(*greeting_);
      request_repaint();
    });
    root()->add(hello);

    auto& q = create<button>("Quit");
    q.attr(bg(color::red()));
    q.on_click([this](const serialized_event&) { quit(); });
    root()->add(q);
  }
  void on_event(const serialized_event& e) override {
    if (e.type == event_type::key_down && e.key_code == uint16_t(key::escape)) quit();
  }
};

int main() {
  hello_app app;
  if (!app.init(460, 340)) return 1;
  app.run();
}
