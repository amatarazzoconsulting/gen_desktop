// AUTO-GENERATED facade for lib::vault (L1 data) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_vault(cppux::sys::facade& fx);
struct Sys_vault : cppux::abi::library_component<Sys_vault> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "vault";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 15> methods = {{
    {"search", "(...)->any cb(any,string)", true},
    {"read", "(...)->any cb(any,string)", true},
    {"write", "(...)->any cb(any,string)", true},
    {"stat", "(...)->any", false},
    {"list", "(...)->any", false},
    {"hydrate", "(...)->any cb(any,string)", true},
    {"evict", "(...)->any", false},
    {"pin", "(...)->any", false},
    {"unpin", "(...)->any", false},
    {"sync", "(...)->any cb(any,string)", true},
    {"index_status", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"vault","L1","data","vault.write",{"linux", "windows", "macos", "mobile"},{"hydrate", "read", "search", "sync", "write"}};
  int on_load() { cppux_sys_register_vault(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_vault)
CPPUX_EXPORT_ASYNC(search)
CPPUX_EXPORT_ASYNC(read)
CPPUX_EXPORT_ASYNC(write)
CPPUX_EXPORT_SYNC(stat)
CPPUX_EXPORT_SYNC(list)
CPPUX_EXPORT_ASYNC(hydrate)
CPPUX_EXPORT_SYNC(evict)
CPPUX_EXPORT_SYNC(pin)
CPPUX_EXPORT_SYNC(unpin)
CPPUX_EXPORT_ASYNC(sync)
CPPUX_EXPORT_SYNC(index_status)
