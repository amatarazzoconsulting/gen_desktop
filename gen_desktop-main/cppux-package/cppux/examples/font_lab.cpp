/** Renders the same string under different rendering/positioning policies and
 *  writes a PPM. Also prints measured widths so you can see the maths. */
#include "cppux.h"
#include <iostream>
#include <iomanip>
using namespace cppux;
using namespace cppux::text;

int main(int argc, char** argv) {
  register_all_backends();
  std::cout << "CPPUX " << CPPUX_VERSION << " on " << CPPUX_OS_NAME << "\nFont backends:";
  for (auto& n : font_manager::instance().backend_names()) std::cout << ' ' << n;
  std::cout << "\nDevice backends:";
  for (auto& n : device_registry::instance().available()) std::cout << ' ' << n;
  std::cout << '\n';

  auto dev = open_device("headless");
  window_desc d; d.title="font lab"; d.width=980; d.height=760;
  auto win = dev->create_window(d);
  surface* s = win->get_surface();
  painter p(s);
  s->fill(color::white());

  const std::string sample = "AVATAR ToWa — office waffle 0123 中文";
  struct variant { const char* label; render_options o; };
  std::vector<variant> vars;
  { render_options o; o.rounding=advance_rounding::fractional; vars.push_back({"fractional advance + subpixel", o}); }
  { render_options o; o.rounding=advance_rounding::cluster_snap; vars.push_back({"cluster snap", o}); }
  { render_options o; o.rounding=advance_rounding::glyph_snap;   vars.push_back({"glyph snap", o}); }
  { render_options o; o.rounding=advance_rounding::integer;      vars.push_back({"integer advance (GDI classic)", o}); }
  { render_options o; o.hint=hinting::none;                      vars.push_back({"unhinted", o}); }
  { render_options o; o.hint=hinting::full;                      vars.push_back({"full hinting", o}); }
  { render_options o; o.kerning=kerning_mode::none;              vars.push_back({"kerning OFF", o}); }
  { render_options o; o.letter_spacing=2.0;                      vars.push_back({"letter-spacing 2px", o}); }
  { render_options o; o.aa=antialias::lcd_rgb;                   vars.push_back({"LCD subpixel RGB", o}); }
  { render_options o; o.gamma=1.8;                               vars.push_back({"gamma 1.8 (thin)", o}); }
  { render_options o; o.gamma=0.6;                               vars.push_back({"gamma 0.6 (heavy)", o}); }
  { render_options o; o.embolden=0.6;                            vars.push_back({"synthetic embolden 0.6px", o}); }
  { render_options o; o.align=text_align::justify; o.wrap=wrap_mode::word;
    vars.push_back({"justified + wrapped", o}); }
  { render_options o; o.optical_margin=true; o.hanging_punctuation=true;
    vars.push_back({"optical margin", o}); }

  font_request req; req.families={"sans-serif"}; req.size_px=22;

  double y = 16;
  for (auto& v : vars) {
    v.o.font_size_px = 22;
    auto rf = font_manager::instance().resolve([&]{ auto r=req; r.size_px=v.o.font_size_px; return r; }());
    layout_constraints c; c.max_width = 620; c.origin = {220, y, 620, 0};
    auto L = layout_text(sample, rf, v.o, c);
    p.draw_layout(L, color::black(), v.o);

    render_options lo; lo.font_size_px = 12;
    auto lr = font_manager::instance().resolve([&]{ auto r=req; r.size_px=12.0; return r; }());
    layout_constraints lc; lc.max_width=200; lc.origin={12,y,200,0};
    p.draw_layout(layout_text(v.label, lr, lo, lc), color::hex("#666666"), lo);

    std::cout << std::left << std::setw(32) << v.label
              << " width=" << std::fixed << std::setprecision(3) << std::setw(9) << L.width
              << " lines=" << L.lines.size()
              << " baseline0=" << L.first_baseline << '\n';
    y += std::max(46.0, L.height + 18);
  }
  win->present();

  // Save via the headless window (dynamic type is known inside the backend).
  extern bool cppux_save_headless(device_window*, const char*);
  std::string out = argc>1 ? argv[1] : "font_lab.ppm";
  if (cppux_save_headless(win.get(), out.c_str())) std::cout << "wrote " << out << '\n';

  auto st = font_manager::instance().stats();
  std::cout << "glyph cache: " << st.glyph_cache_entries << " entries, "
            << st.glyph_hits << " hits / " << st.glyph_misses << " misses\n";
}
