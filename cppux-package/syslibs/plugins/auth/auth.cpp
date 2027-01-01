// AUTO-GENERATED facade for lib::auth (L1 desktop) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_auth(cppux::sys::facade& fx);
struct Sys_auth : cppux::abi::library_component<Sys_auth> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "auth";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 9> methods = {{
    {"pam", "(...)->any cb(any,string)", true},
    {"verify_pin", "(...)->any cb(any,string)", true},
    {"biometric", "(...)->any cb(any,string)", true},
    {"session_valid", "(...)->any", false},
    {"enroll", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"auth","L1","desktop","biometrics",{"linux", "windows", "macos", "mobile"},{"biometric", "pam", "verify_pin"}};
  int on_load() { cppux_sys_register_auth(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_auth)
CPPUX_EXPORT_ASYNC(pam)
CPPUX_EXPORT_ASYNC(verify_pin)
CPPUX_EXPORT_ASYNC(biometric)
CPPUX_EXPORT_SYNC(session_valid)
CPPUX_EXPORT_SYNC(enroll)
