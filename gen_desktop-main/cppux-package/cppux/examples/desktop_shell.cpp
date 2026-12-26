#include "cppux.h"
#include <string>

namespace {
void fill_round(cppux::canvas::context& c, const cppux::rect& r, double radius, cppux::color ink) {
  cppux::canvas::path p; p.rounded_rect(r, radius);
  c.fill(p, cppux::canvas::brush::solid(ink));
}
}

int main() {
  cppux::desktop::manager desktop;
  if (!desktop.init(1100, 720)) return 1;

  cppux::desktop::window_desc welcome;
  welcome.title = "Welcome to CPPUX";
  welcome.bounds = {90, 70, 560, 360};
  welcome.paint = [](cppux::canvas::context& c, const cppux::rect& area) {
    using namespace cppux;
    canvas::text_style heading; heading.size = 24;
    c.draw_text("A native desktop workspace", {area.x + 28, area.y + 54}, heading,
                canvas::brush::solid(color::hex("#20344a")));
    canvas::text_style body; body.size = 15;
    c.draw_text("Move windows by dragging their title bars.",
                {area.x + 28, area.y + 100}, body,
                canvas::brush::solid(color::hex("#415267")));
    c.draw_text("Resize from the lower-right corner. Use the title-bar controls",
                {area.x + 28, area.y + 128}, body,
                canvas::brush::solid(color::hex("#415267")));
    c.draw_text("to minimize, maximize, restore, or close each window.",
                {area.x + 28, area.y + 154}, body,
                canvas::brush::solid(color::hex("#415267")));
    fill_round(c,{area.x + 28, area.y + 190, 200, 54}, 9, color::hex("#e8f1fb"));
    c.draw_text("Rendered by CPPUX", {area.x + 44, area.y + 223}, body,
                canvas::brush::solid(color::hex("#245f9e")));
  };
  desktop.create_window(std::move(welcome));

  cppux::desktop::window_desc tools;
  tools.title = "Tool palette";
  tools.bounds = {690, 120, 300, 420};
  tools.paint = [](cppux::canvas::context& c, const cppux::rect& area) {
    using namespace cppux;
    const char* names[] = {"Pointer", "Select", "Shape", "Text", "Image"};
    for (int i = 0; i < 5; ++i) {
      const double y = area.y + 18 + i * 54;
      fill_round(c,{area.x + 16, y, area.w - 32, 42}, 6,
                 color::hex(i == 0 ? "#dcecff" : "#edf0f4"));
      canvas::text_style label; label.size = 14;
      c.draw_text(names[i], {area.x + 30, y + 27}, label,
                  canvas::brush::solid(color::hex("#253448")));
    }
  };
  desktop.create_window(std::move(tools));
  desktop.run();
  return 0;
}
