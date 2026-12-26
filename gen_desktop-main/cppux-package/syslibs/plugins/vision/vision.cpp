// AUTO-GENERATED facade for lib::vision (L2 media) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_vision(cppux::sys::facade& fx);
struct Sys_vision : cppux::abi::library_component<Sys_vision> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "vision";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 8> methods = {{
    {"count", "(...)->any", false},
    {"enroll", "(...)->any", false},
    {"match", "(...)->any cb(any,string)", true},
    {"detect", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"vision","L2","media","biometrics",{"linux", "windows", "macos", "mobile"},{"match"}};
  int on_load() { cppux_sys_register_vision(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_vision)
CPPUX_EXPORT_SYNC(count)
CPPUX_EXPORT_SYNC(enroll)
CPPUX_EXPORT_ASYNC(match)
CPPUX_EXPORT_SYNC(detect)
