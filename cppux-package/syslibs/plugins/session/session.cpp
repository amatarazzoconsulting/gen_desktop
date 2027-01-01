// AUTO-GENERATED facade for lib::session (L1 desktop) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_session(cppux::sys::facade& fx);
struct Sys_session : cppux::abi::library_component<Sys_session> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "session";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 12> methods = {{
    {"current_user", "(...)->any", false},
    {"start", "(...)->any", false},
    {"lock", "(...)->any", false},
    {"logout", "(...)->any", false},
    {"tray", "(...)->any", false},
    {"autostart", "(...)->any", false},
    {"single_instance", "(...)->any", false},
    {"idle", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"session","L1","desktop","",{"linux", "windows", "macos"},{}};
  int on_load() { cppux_sys_register_session(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_session)
CPPUX_EXPORT_SYNC(current_user)
CPPUX_EXPORT_SYNC(start)
CPPUX_EXPORT_SYNC(lock)
CPPUX_EXPORT_SYNC(logout)
CPPUX_EXPORT_SYNC(tray)
CPPUX_EXPORT_SYNC(autostart)
CPPUX_EXPORT_SYNC(single_instance)
CPPUX_EXPORT_SYNC(idle)
