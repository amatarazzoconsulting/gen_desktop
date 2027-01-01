// AUTO-GENERATED facade for lib::time (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_time(cppux::sys::facade& fx);
struct Sys_time : cppux::abi::library_component<Sys_time> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "time";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 13> methods = {{
    {"now", "(...)->any", false},
    {"parts", "(...)->any", false},
    {"date", "(...)->any", false},
    {"monotonic", "(...)->any", false},
    {"timezone", "(...)->any", false},
    {"format", "(...)->any", false},
    {"parse", "(...)->any", false},
    {"sleep", "(...)->any cb(any,string)", true},
    {"timer", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"time","L0","foundation","",{"linux", "windows", "macos", "mobile"},{"sleep"}};
  int on_load() { cppux_sys_register_time(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_time)
CPPUX_EXPORT_SYNC(now)
CPPUX_EXPORT_SYNC(parts)
CPPUX_EXPORT_SYNC(date)
CPPUX_EXPORT_SYNC(monotonic)
CPPUX_EXPORT_SYNC(timezone)
CPPUX_EXPORT_SYNC(format)
CPPUX_EXPORT_SYNC(parse)
CPPUX_EXPORT_ASYNC(sleep)
CPPUX_EXPORT_SYNC(timer)
