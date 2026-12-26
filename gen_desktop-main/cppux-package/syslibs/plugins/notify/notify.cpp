// AUTO-GENERATED facade for lib::notify (L1 desktop) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_notify(cppux::sys::facade& fx);
struct Sys_notify : cppux::abi::library_component<Sys_notify> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "notify";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 6> methods = {{
    {"send", "(...)->any", false},
    {"close", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"notify","L1","desktop","",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_notify(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_notify)
CPPUX_EXPORT_SYNC(send)
CPPUX_EXPORT_SYNC(close)
