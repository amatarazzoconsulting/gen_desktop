// AUTO-GENERATED facade for lib::math (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_math(cppux::sys::facade& fx);
struct Sys_math : cppux::abi::library_component<Sys_math> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "math";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 31> methods = {{
    {"sqrt", "(...)->any", false},
    {"pow", "(...)->any", false},
    {"abs", "(...)->any", false},
    {"floor", "(...)->any", false},
    {"ceil", "(...)->any", false},
    {"round", "(...)->any", false},
    {"trunc", "(...)->any", false},
    {"sign", "(...)->any", false},
    {"sin", "(...)->any", false},
    {"cos", "(...)->any", false},
    {"tan", "(...)->any", false},
    {"asin", "(...)->any", false},
    {"acos", "(...)->any", false},
    {"atan", "(...)->any", false},
    {"atan2", "(...)->any", false},
    {"log", "(...)->any", false},
    {"log10", "(...)->any", false},
    {"exp", "(...)->any", false},
    {"hypot", "(...)->any", false},
    {"fmod", "(...)->any", false},
    {"min", "(...)->any", false},
    {"max", "(...)->any", false},
    {"clamp", "(...)->any", false},
    {"lerp", "(...)->any", false},
    {"random", "(...)->any", false},
    {"seed", "(...)->any", false},
    {"is_nan", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"math","L0","foundation","",{"linux", "windows", "macos", "mobile"},{}};
  int on_load() { cppux_sys_register_math(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_math)
CPPUX_EXPORT_SYNC(sqrt)
CPPUX_EXPORT_SYNC(pow)
CPPUX_EXPORT_SYNC(abs)
CPPUX_EXPORT_SYNC(floor)
CPPUX_EXPORT_SYNC(ceil)
CPPUX_EXPORT_SYNC(round)
CPPUX_EXPORT_SYNC(trunc)
CPPUX_EXPORT_SYNC(sign)
CPPUX_EXPORT_SYNC(sin)
CPPUX_EXPORT_SYNC(cos)
CPPUX_EXPORT_SYNC(tan)
CPPUX_EXPORT_SYNC(asin)
CPPUX_EXPORT_SYNC(acos)
CPPUX_EXPORT_SYNC(atan)
CPPUX_EXPORT_SYNC(atan2)
CPPUX_EXPORT_SYNC(log)
CPPUX_EXPORT_SYNC(log10)
CPPUX_EXPORT_SYNC(exp)
CPPUX_EXPORT_SYNC(hypot)
CPPUX_EXPORT_SYNC(fmod)
CPPUX_EXPORT_SYNC(min)
CPPUX_EXPORT_SYNC(max)
CPPUX_EXPORT_SYNC(clamp)
CPPUX_EXPORT_SYNC(lerp)
CPPUX_EXPORT_SYNC(random)
CPPUX_EXPORT_SYNC(seed)
CPPUX_EXPORT_SYNC(is_nan)
