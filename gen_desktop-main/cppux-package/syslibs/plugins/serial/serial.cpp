// AUTO-GENERATED facade for lib::serial (L3 industrial) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_serial(cppux::sys::facade& fx);
struct Sys_serial : cppux::abi::library_component<Sys_serial> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "serial";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 14> methods = {{
    {"ports", "(...)->any", false},
    {"open", "(...)->any", false},
    {"write", "(...)->any", false},
    {"read", "(...)->any cb(any,string)", true},
    {"close", "(...)->any", false},
    {"modbus_tcp", "(...)->any", false},
    {"read_registers", "(...)->any cb(any,string)", true},
    {"write_register", "(...)->any cb(any,string)", true},
    {"can_open", "(...)->any", false},
    {"can_send", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"serial","L3","industrial","serial",{"linux", "windows", "mobile"},{"read", "read_registers", "write_register"}};
  int on_load() { cppux_sys_register_serial(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_serial)
CPPUX_EXPORT_SYNC(ports)
CPPUX_EXPORT_SYNC(open)
CPPUX_EXPORT_SYNC(write)
CPPUX_EXPORT_ASYNC(read)
CPPUX_EXPORT_SYNC(close)
CPPUX_EXPORT_SYNC(modbus_tcp)
CPPUX_EXPORT_ASYNC(read_registers)
CPPUX_EXPORT_ASYNC(write_register)
CPPUX_EXPORT_SYNC(can_open)
CPPUX_EXPORT_SYNC(can_send)
