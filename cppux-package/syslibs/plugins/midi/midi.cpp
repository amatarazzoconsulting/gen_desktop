// AUTO-GENERATED facade for lib::midi (L3 media) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_midi(cppux::sys::facade& fx);
struct Sys_midi : cppux::abi::library_component<Sys_midi> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "midi";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 13> methods = {{
    {"ports", "(...)->any", false},
    {"open", "(...)->any", false},
    {"send", "(...)->any", false},
    {"note_on", "(...)->any", false},
    {"note_off", "(...)->any", false},
    {"cc", "(...)->any", false},
    {"pitch_bend", "(...)->any", false},
    {"clock", "(...)->any", false},
    {"learn", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"midi","L3","media","midi",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_midi(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::value capabilities() { return fx.caps(); }
  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::value* a, size_t n, cppux::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_midi)
CPPUX_EXPORT_SYNC(ports)
CPPUX_EXPORT_SYNC(open)
CPPUX_EXPORT_SYNC(send)
CPPUX_EXPORT_SYNC(note_on)
CPPUX_EXPORT_SYNC(note_off)
CPPUX_EXPORT_SYNC(cc)
CPPUX_EXPORT_SYNC(pitch_bend)
CPPUX_EXPORT_SYNC(clock)
CPPUX_EXPORT_SYNC(learn)
