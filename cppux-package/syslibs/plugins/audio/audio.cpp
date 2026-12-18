// AUTO-GENERATED facade for lib::audio (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_audio(cppux::sys::facade& fx);
struct Sys_audio : cppux::abi::library_component<Sys_audio> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "audio";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 10> methods = {{
    {"play", "(...)->any", false},
    {"stop", "(...)->any", false},
    {"volume", "(...)->any", false},
    {"set_volume", "(...)->any", false},
    {"devices", "(...)->any", false},
    {"output_device", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"audio","L0","foundation","",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_audio(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::value capabilities() { return fx.caps(); }
  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::value* a, size_t n, cppux::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_audio)
CPPUX_EXPORT_SYNC(play)
CPPUX_EXPORT_SYNC(stop)
CPPUX_EXPORT_SYNC(volume)
CPPUX_EXPORT_SYNC(set_volume)
CPPUX_EXPORT_SYNC(devices)
CPPUX_EXPORT_SYNC(output_device)
