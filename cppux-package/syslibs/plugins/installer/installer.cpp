// AUTO-GENERATED facade for lib::installer (L1 desktop) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_installer(cppux::sys::facade& fx);
struct Sys_installer : cppux::abi::library_component<Sys_installer> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "installer";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 12> methods = {{
    {"search", "(...)->any cb(any,string)", true},
    {"info", "(...)->any", false},
    {"install", "(...)->any cb(any,string)", true},
    {"remove", "(...)->any cb(any,string)", true},
    {"update", "(...)->any cb(any,string)", true},
    {"download", "(...)->any cb(any,string)", true},
    {"list", "(...)->any", false},
    {"channels", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"installer","L1","desktop","policy",{"linux", "windows", "macos", "mobile"},{"download", "install", "remove", "search", "update"}};
  int on_load() { cppux_sys_register_installer(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_installer)
CPPUX_EXPORT_ASYNC(search)
CPPUX_EXPORT_SYNC(info)
CPPUX_EXPORT_ASYNC(install)
CPPUX_EXPORT_ASYNC(remove)
CPPUX_EXPORT_ASYNC(update)
CPPUX_EXPORT_ASYNC(download)
CPPUX_EXPORT_SYNC(list)
CPPUX_EXPORT_SYNC(channels)
