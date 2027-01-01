// AUTO-GENERATED facade for lib::display (L1 desktop) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_display(cppux::sys::facade& fx);
struct Sys_display : cppux::abi::library_component<Sys_display> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "display";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 9> methods = {{
    {"monitors", "(...)->any", false},
    {"primary", "(...)->any", false},
    {"set_rotation", "(...)->any", false},
    {"brightness", "(...)->any", false},
    {"set_brightness", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"display","L1","desktop","",{"linux", "windows", "macos"},{}};
  int on_load() { cppux_sys_register_display(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_display)
CPPUX_EXPORT_SYNC(monitors)
CPPUX_EXPORT_SYNC(primary)
CPPUX_EXPORT_SYNC(set_rotation)
CPPUX_EXPORT_SYNC(brightness)
CPPUX_EXPORT_SYNC(set_brightness)
