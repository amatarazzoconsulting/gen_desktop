// AUTO-GENERATED facade for lib::sensors (L2 device) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_sensors(cppux::sys::facade& fx);
struct Sys_sensors : cppux::abi::library_component<Sys_sensors> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "sensors";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 7> methods = {{
    {"list", "(...)->any", false},
    {"read", "(...)->any", false},
    {"watch", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"sensors","L2","device","sensors",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_sensors(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_sensors)
CPPUX_EXPORT_SYNC(list)
CPPUX_EXPORT_SYNC(read)
CPPUX_EXPORT_SYNC(watch)
