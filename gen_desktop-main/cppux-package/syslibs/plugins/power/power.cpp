// AUTO-GENERATED facade for lib::power (L2 device) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_power(cppux::sys::facade& fx);
struct Sys_power : cppux::abi::library_component<Sys_power> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "power";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 11> methods = {{
    {"percent", "(...)->any", false},
    {"state", "(...)->any", false},
    {"time_remaining", "(...)->any", false},
    {"profile", "(...)->any", false},
    {"set_profile", "(...)->any", false},
    {"thermal", "(...)->any", false},
    {"suspend_allowed", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"power","L2","device","power",{"linux", "macos", "windows", "mobile"},{}};
  int on_load() { cppux_sys_register_power(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_power)
CPPUX_EXPORT_SYNC(percent)
CPPUX_EXPORT_SYNC(state)
CPPUX_EXPORT_SYNC(time_remaining)
CPPUX_EXPORT_SYNC(profile)
CPPUX_EXPORT_SYNC(set_profile)
CPPUX_EXPORT_SYNC(thermal)
CPPUX_EXPORT_SYNC(suspend_allowed)
