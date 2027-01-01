// AUTO-GENERATED facade for lib::crypto (L1 data) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_crypto(cppux::sys::facade& fx);
struct Sys_crypto : cppux::abi::library_component<Sys_crypto> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "crypto";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 11> methods = {{
    {"derive", "(...)->any", false},
    {"encrypt", "(...)->any cb(any,string)", true},
    {"decrypt", "(...)->any cb(any,string)", true},
    {"hash", "(...)->any", false},
    {"random_bytes", "(...)->any", false},
    {"sign", "(...)->any", false},
    {"verify", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"crypto","L1","data","crypto",{"linux", "windows", "macos", "mobile"},{"decrypt", "encrypt"}};
  int on_load() { cppux_sys_register_crypto(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_crypto)
CPPUX_EXPORT_SYNC(derive)
CPPUX_EXPORT_ASYNC(encrypt)
CPPUX_EXPORT_ASYNC(decrypt)
CPPUX_EXPORT_SYNC(hash)
CPPUX_EXPORT_SYNC(random_bytes)
CPPUX_EXPORT_SYNC(sign)
CPPUX_EXPORT_SYNC(verify)
