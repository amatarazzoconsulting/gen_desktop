// AUTO-GENERATED facade for lib::telephony (L2 device) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_telephony(cppux::sys::facade& fx);
struct Sys_telephony : cppux::abi::library_component<Sys_telephony> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "telephony";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 12> methods = {{
    {"signal", "(...)->any", false},
    {"state", "(...)->any", false},
    {"dial", "(...)->any cb(any,string)", true},
    {"answer", "(...)->any", false},
    {"hangup", "(...)->any", false},
    {"dtmf", "(...)->any", false},
    {"sms_send", "(...)->any cb(any,string)", true},
    {"data_state", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"telephony","L2","device","telephony",{"linux", "mobile"},{"dial", "sms_send"}};
  int on_load() { cppux_sys_register_telephony(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_telephony)
CPPUX_EXPORT_SYNC(signal)
CPPUX_EXPORT_SYNC(state)
CPPUX_EXPORT_ASYNC(dial)
CPPUX_EXPORT_SYNC(answer)
CPPUX_EXPORT_SYNC(hangup)
CPPUX_EXPORT_SYNC(dtmf)
CPPUX_EXPORT_ASYNC(sms_send)
CPPUX_EXPORT_SYNC(data_state)
