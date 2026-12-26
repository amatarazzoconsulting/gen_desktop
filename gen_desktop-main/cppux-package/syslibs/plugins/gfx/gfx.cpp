// AUTO-GENERATED facade for lib::gfx (L3 media) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_gfx(cppux::sys::facade& fx);
struct Sys_gfx : cppux::abi::library_component<Sys_gfx> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "gfx";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 17> methods = {{
    {"path_new", "(...)->any", false},
    {"move_to", "(...)->any", false},
    {"line_to", "(...)->any", false},
    {"cubic_to", "(...)->any", false},
    {"arc", "(...)->any", false},
    {"close", "(...)->any", false},
    {"bounds", "(...)->any", false},
    {"to_svg", "(...)->any", false},
    {"contains", "(...)->any", false},
    {"area", "(...)->any", false},
    {"rasterize", "(...)->any", false},
    {"render_async", "(...)->any cb(any,string)", true},
    {"save_png", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"gfx","L3","media","fs.write",{"linux", "windows", "macos", "mobile"},{"render_async"}};
  int on_load() { cppux_sys_register_gfx(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_gfx)
CPPUX_EXPORT_SYNC(path_new)
CPPUX_EXPORT_SYNC(move_to)
CPPUX_EXPORT_SYNC(line_to)
CPPUX_EXPORT_SYNC(cubic_to)
CPPUX_EXPORT_SYNC(arc)
CPPUX_EXPORT_SYNC(close)
CPPUX_EXPORT_SYNC(bounds)
CPPUX_EXPORT_SYNC(to_svg)
CPPUX_EXPORT_SYNC(contains)
CPPUX_EXPORT_SYNC(area)
CPPUX_EXPORT_SYNC(rasterize)
CPPUX_EXPORT_ASYNC(render_async)
CPPUX_EXPORT_SYNC(save_png)
