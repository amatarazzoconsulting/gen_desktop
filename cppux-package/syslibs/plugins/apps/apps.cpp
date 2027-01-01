// AUTO-GENERATED facade for lib::apps (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_apps(cppux::sys::facade& fx);
struct Sys_apps : cppux::abi::library_component<Sys_apps> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "apps";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 12> methods = {{
    {"list", "(...)->any", false},
    {"launch", "(...)->any", false},
    {"recent", "(...)->any", false},
    {"categories", "(...)->any", false},
    {"running", "(...)->any", false},
    {"terminate", "(...)->any", false},
    {"info", "(...)->any", false},
    {"back", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"apps","L0","foundation","",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_apps(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_apps)
CPPUX_EXPORT_SYNC(list)
CPPUX_EXPORT_SYNC(launch)
CPPUX_EXPORT_SYNC(recent)
CPPUX_EXPORT_SYNC(categories)
CPPUX_EXPORT_SYNC(running)
CPPUX_EXPORT_SYNC(terminate)
CPPUX_EXPORT_SYNC(info)
CPPUX_EXPORT_SYNC(back)
