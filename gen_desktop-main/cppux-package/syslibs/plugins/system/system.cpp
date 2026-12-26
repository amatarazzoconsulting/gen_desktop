// AUTO-GENERATED facade for lib::system (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_system(cppux::sys::facade& fx);
struct Sys_system : cppux::abi::library_component<Sys_system> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "system";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 15> methods = {{
    {"os_info", "(...)->any", false},
    {"computer", "(...)->any", false},
    {"hostname", "(...)->any", false},
    {"uptime", "(...)->any", false},
    {"env", "(...)->any", false},
    {"cpu_percent", "(...)->any", false},
    {"memory", "(...)->any", false},
    {"tasks", "(...)->any", false},
    {"spawn", "(...)->any", false},
    {"run", "(...)->any cb(any,string)", true},
    {"detach", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"system","L0","foundation","system.run",{"linux", "windows", "macos", "mobile"},{"run"}};
  int on_load() { cppux_sys_register_system(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_system)
CPPUX_EXPORT_SYNC(os_info)
CPPUX_EXPORT_SYNC(computer)
CPPUX_EXPORT_SYNC(hostname)
CPPUX_EXPORT_SYNC(uptime)
CPPUX_EXPORT_SYNC(env)
CPPUX_EXPORT_SYNC(cpu_percent)
CPPUX_EXPORT_SYNC(memory)
CPPUX_EXPORT_SYNC(tasks)
CPPUX_EXPORT_SYNC(spawn)
CPPUX_EXPORT_ASYNC(run)
CPPUX_EXPORT_SYNC(detach)
