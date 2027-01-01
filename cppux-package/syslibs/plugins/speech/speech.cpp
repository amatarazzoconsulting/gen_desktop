// AUTO-GENERATED facade for lib::speech (L3 data) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_speech(cppux::sys::facade& fx);
struct Sys_speech : cppux::abi::library_component<Sys_speech> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "speech";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 11> methods = {{
    {"wake_word", "(...)->any", false},
    {"listen", "(...)->any", false},
    {"stop_listening", "(...)->any", false},
    {"speak", "(...)->any cb(any,string)", true},
    {"stop_speaking", "(...)->any", false},
    {"barge_in", "(...)->any", false},
    {"voices", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"speech","L3","data","speech",{"linux", "macos"},{"speak"}};
  int on_load() { cppux_sys_register_speech(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_speech)
CPPUX_EXPORT_SYNC(wake_word)
CPPUX_EXPORT_SYNC(listen)
CPPUX_EXPORT_SYNC(stop_listening)
CPPUX_EXPORT_ASYNC(speak)
CPPUX_EXPORT_SYNC(stop_speaking)
CPPUX_EXPORT_SYNC(barge_in)
CPPUX_EXPORT_SYNC(voices)
