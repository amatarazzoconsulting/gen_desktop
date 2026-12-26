// AUTO-GENERATED facade for lib::input (L1 desktop) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_input(cppux::sys::facade& fx);
struct Sys_input : cppux::abi::library_component<Sys_input> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "input";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 9> methods = {{
    {"devices", "(...)->any", false},
    {"gestures", "(...)->any", false},
    {"pointer_enable", "(...)->any", false},
    {"keyboard_layout", "(...)->any", false},
    {"pointer_warp", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"input","L1","desktop","",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_input(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_input)
CPPUX_EXPORT_SYNC(devices)
CPPUX_EXPORT_SYNC(gestures)
CPPUX_EXPORT_SYNC(pointer_enable)
CPPUX_EXPORT_SYNC(keyboard_layout)
CPPUX_EXPORT_SYNC(pointer_warp)
