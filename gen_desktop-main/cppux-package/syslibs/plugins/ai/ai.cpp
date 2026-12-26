// AUTO-GENERATED facade for lib::ai (L3 data) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_ai(cppux::sys::facade& fx);
struct Sys_ai : cppux::abi::library_component<Sys_ai> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "ai";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 14> methods = {{
    {"send", "(...)->any cb(any,string)", true},
    {"edit", "(...)->any cb(any,string)", true},
    {"confirm", "(...)->any cb(any,string)", true},
    {"cancel", "(...)->any", false},
    {"enable", "(...)->any", false},
    {"enabled", "(...)->any", false},
    {"on_text", "(...)->any", false},
    {"on_ui", "(...)->any", false},
    {"on_citation", "(...)->any", false},
    {"on_tool", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"ai","L3","data","ai",{"linux", "macos"},{"confirm", "edit", "send"}};
  int on_load() { cppux_sys_register_ai(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_ai)
CPPUX_EXPORT_ASYNC(send)
CPPUX_EXPORT_ASYNC(edit)
CPPUX_EXPORT_ASYNC(confirm)
CPPUX_EXPORT_SYNC(cancel)
CPPUX_EXPORT_SYNC(enable)
CPPUX_EXPORT_SYNC(enabled)
CPPUX_EXPORT_SYNC(on_text)
CPPUX_EXPORT_SYNC(on_ui)
CPPUX_EXPORT_SYNC(on_citation)
CPPUX_EXPORT_SYNC(on_tool)
