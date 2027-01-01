// AUTO-GENERATED facade for lib::fs (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_fs(cppux::sys::facade& fx);
struct Sys_fs : cppux::abi::library_component<Sys_fs> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "fs";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 20> methods = {{
    {"volumes", "(...)->any", false},
    {"usage", "(...)->any", false},
    {"list", "(...)->any", false},
    {"stat", "(...)->any", false},
    {"exists", "(...)->any", false},
    {"read_text", "(...)->any", false},
    {"write_text", "(...)->any", false},
    {"read_bytes", "(...)->any", false},
    {"write_bytes", "(...)->any", false},
    {"mkdir", "(...)->any", false},
    {"remove", "(...)->any", false},
    {"rename", "(...)->any", false},
    {"copy", "(...)->any", false},
    {"watch", "(...)->any", false},
    {"home", "(...)->any", false},
    {"temp_dir", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"fs","L0","foundation","fs.write",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_fs(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_fs)
CPPUX_EXPORT_SYNC(volumes)
CPPUX_EXPORT_SYNC(usage)
CPPUX_EXPORT_SYNC(list)
CPPUX_EXPORT_SYNC(stat)
CPPUX_EXPORT_SYNC(exists)
CPPUX_EXPORT_SYNC(read_text)
CPPUX_EXPORT_SYNC(write_text)
CPPUX_EXPORT_SYNC(read_bytes)
CPPUX_EXPORT_SYNC(write_bytes)
CPPUX_EXPORT_SYNC(mkdir)
CPPUX_EXPORT_SYNC(remove)
CPPUX_EXPORT_SYNC(rename)
CPPUX_EXPORT_SYNC(copy)
CPPUX_EXPORT_SYNC(watch)
CPPUX_EXPORT_SYNC(home)
CPPUX_EXPORT_SYNC(temp_dir)
