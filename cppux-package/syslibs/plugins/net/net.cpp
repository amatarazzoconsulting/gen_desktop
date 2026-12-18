// AUTO-GENERATED facade for lib::net (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_net(cppux::sys::facade& fx);
struct Sys_net : cppux::abi::library_component<Sys_net> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "net";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 12> methods = {{
    {"status", "(...)->any", false},
    {"online", "(...)->any", false},
    {"metered", "(...)->any", false},
    {"interfaces", "(...)->any", false},
    {"wireless_state", "(...)->any", false},
    {"networks", "(...)->any", false},
    {"connect", "(...)->any cb(any,string)", true},
    {"disconnect", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"net","L0","foundation","net.connect",{"linux", "windows", "macos", "mobile"},{"connect"}};
  int on_load() { cppux_sys_register_net(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::value capabilities() { return fx.caps(); }
  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::value* a, size_t n, cppux::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_net)
CPPUX_EXPORT_SYNC(status)
CPPUX_EXPORT_SYNC(online)
CPPUX_EXPORT_SYNC(metered)
CPPUX_EXPORT_SYNC(interfaces)
CPPUX_EXPORT_SYNC(wireless_state)
CPPUX_EXPORT_SYNC(networks)
CPPUX_EXPORT_ASYNC(connect)
CPPUX_EXPORT_SYNC(disconnect)
