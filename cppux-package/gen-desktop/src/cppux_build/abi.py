"""Standard abstract C++ component template + stable C ABI shim."""
from __future__ import annotations
import json
from pathlib import Path

COMPONENT_HPP = r'''// cppux/abi/component.hpp - standard abstract component template (CPPUX 1.0)
#pragma once
#include <cppux/value.hpp>
#include <cppux/plugin_sdk.h>
#include <string_view>
#include <array>
#include <vector>
#include <string>

namespace cppux::abi {
struct method_sig { std::string_view name, signature; bool is_async; };

template<class Derived>
class component {
public:
  static constexpr auto kind    = Derived::kind_name;
  static constexpr auto id      = Derived::name;
  static constexpr auto ver     = Derived::version;
  static constexpr auto methods = Derived::methods;
  int  load()   { return self().on_load(); }
  int  init()   { return self().on_init(); }
  void start()  { self().on_start(); }
  void stop()   { self().on_stop(); }
  void unload() { self().on_unload(); }
  value call(std::string_view m, const value* a, size_t n) { return self().invoke(m,a,n); }
  void  call_async(std::string_view m, const value* a, size_t n, resume_fn r) {
    self().invoke_async(m,a,n,std::move(r));
  }
  // R5: negotiable capability. Unsupported operations must return a typed failure.
  value available() { return value(self().probe()); }
  value caps()      { return self().capabilities(); }
  static value unsupported(std::string_view m) {
    return value::record({{"ok", value(false)},
                          {"err", value("unsupported: " + std::string(m))}});
  }
  static std::string describe_json() {
    std::string s = "{";
    for (size_t i=0;i<methods.size();++i) {
      if (i) s += ',';
      s += '"'+std::string(methods[i].name)+"\":\""+std::string(methods[i].signature)+'"';
    }
    return s + '}';
  }
protected:
  int on_load(){return 0;} int on_init(){return 0;}
  void on_start(){} void on_stop(){} void on_unload(){}
  bool probe(){return true;}
  value capabilities(){return value::record({});}
private:
  Derived& self(){ return static_cast<Derived&>(*this); }
};

template<class D> class plugin_component  : public component<D> {};
template<class D> class service_component : public component<D> {};
template<class D> class widget_component  : public component<D> {};
template<class D> class source_component  : public component<D> {};
template<class D> class library_component : public component<D> {};

#define CPPUX_EXPORT_COMPONENT(Type)                                              \
  static Type g_instance;                                                         \
  extern "C" cx_plugin_info cppux_plugin_abi(void) {                              \
    static std::string desc = Type::describe_json();                              \
    static std::string nm(Type::name), vr(Type::version);                         \
    return { CX_ABI_VERSION, nm.c_str(), vr.c_str(), desc.c_str() };              \
  }                                                                               \
  extern "C" int cx_component_load(void){ return g_instance.load(); }             \
  extern "C" int cx_component_init(void){ return g_instance.init(); }             \
  extern "C" void cx_component_start(void){ g_instance.start(); }                 \
  extern "C" void cx_component_stop(void){ g_instance.stop(); }                   \
  extern "C" cx_pod cx_available(const cx_pod*, size_t){                          \
    return cppux::marshal(g_instance.available()); }                              \
  extern "C" cx_pod cx_caps(const cx_pod*, size_t){                               \
    return cppux::marshal(g_instance.caps()); }

#define CPPUX_EXPORT_SYNC(NAME)                                                   \
  extern "C" cx_pod cx_##NAME(const cx_pod* a, size_t n) {                        \
    std::vector<cppux::value> v;                                                  \
    for (size_t i=0;i<n;++i) v.push_back(cppux::unmarshal(a[i]));                 \
    return cppux::marshal(g_instance.call(#NAME, v.data(), n));                   \
  }

#define CPPUX_EXPORT_ASYNC(NAME)                                                  \
  extern "C" void cx_##NAME(const cx_pod* a, size_t n, cx_callback cb, void* ctx){\
    std::vector<cppux::value> v;                                                  \
    for (size_t i=0;i<n;++i) v.push_back(cppux::unmarshal(a[i]));                 \
    g_instance.call_async(#NAME, v.data(), n,                                     \
      [cb,ctx](cppux::value r, std::string e){                                    \
        cb(ctx, cppux::marshal(r), e.empty()?nullptr:e.c_str()); });              \
  }
} // namespace
'''

KIND_BASE = {"plugin":"plugin_component","service":"service_component",
             "widget":"widget_component","source":"source_component","library":"library_component"}


def emit_abi_header(gen: Path):
    d = gen / "abi"; d.mkdir(parents=True, exist_ok=True)
    (d / "component.hpp").write_text(COMPONENT_HPP)


def scaffold_component(name, kind, sigs, out: Path, level="L3", platforms=None):
    base = KIND_BASE.get(kind, "plugin_component")
    root = out / name; root.mkdir(parents=True, exist_ok=True)
    entries = "\n".join(f'    {{"{s["name"]}", "{s["signature"]}", {str(bool(s.get("async"))).lower()}}},'
                        for s in sigs) or '    // {"method","(number)->number",false},'
    dispatch = "\n".join(f'    if (m == "{s["name"]}") return unsupported(m);  // TODO'
                         for s in sigs)
    exports = "\n".join((f'CPPUX_EXPORT_ASYNC({s["name"]})' if s.get("async")
                         else f'CPPUX_EXPORT_SYNC({s["name"]})') for s in sigs)
    cls = name.replace("-", "_").capitalize()
    (root / f"{name}.cpp").write_text(f'''// {name} - {kind} component using the standard abstract C++ template.
// Mandate: identical API on every platform; unsupported calls return a typed failure.
#include <cppux/abi/component.hpp>

struct {cls} : cppux::abi::{base}<{cls}> {{
  static constexpr std::string_view kind_name = "{kind}";
  static constexpr std::string_view name = "{name}";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, {max(len(sigs),1)}> methods = {{{{
{entries}
  }}}};
  int on_load() {{ return 0; }}
  int on_init() {{ return 0; }}
  bool probe() {{ return true; }}
  cppux::value invoke(std::string_view m, const cppux::value* a, size_t n) {{
{dispatch}
    return unsupported(m);
  }}
  void invoke_async(std::string_view m, const cppux::value* a, size_t n, cppux::resume_fn r) {{
    r(cppux::value::null(), "unsupported: " + std::string(m));
  }}
}};

CPPUX_EXPORT_COMPONENT({cls})
{exports}
''')
    (root / f"{name}.cxmanifest").write_text(json.dumps(
        {"name": name, "abi": 1, "kind": kind, "level": level,
         "platforms": platforms or ["linux","windows","macos","mobile"],
         "entry_points": {s["name"]: s["signature"] for s in sigs}}, indent=2))
    (root / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.16)
project({name} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
add_library({name} SHARED {name}.cpp)
target_link_libraries({name} PRIVATE cppux)
''')
    return root


def consumer_bridge(spec):
    methods = []
    for sig in spec.signatures:
        ps = ", ".join(f"cppux::value {p}" for p in sig.params)
        args = ", ".join(sig.params)
        if sig.callback:
            methods.append(f'''  cppux::awaitable<cppux::value> {sig.name}({ps}) {{
    return cppux::host::make_awaitable(lib_, "cx_{sig.name}", {args});
  }}''')
        else:
            methods.append(f'''  cppux::value {sig.name}({ps}) {{
    return cppux::host::call_sync(lib_, "cx_{sig.name}", {args});
  }}''')
    desc = json.dumps({s.name: (f"({','.join(s.params)})->{s.ret}" +
                                (f" cb({','.join(s.cb_params)})" if s.callback else ""))
                       for s in spec.signatures})
    binds = "\n".join(f'    require_symbol<void*>("cx_{s.name}");' for s in spec.signatures)
    return f'''// AUTO-GENERATED consumer bridge for '{spec.name}' ({spec.source})
#pragma once
#include <cppux/plugin.h>
#include <cppux/host.hpp>
namespace cppux::imports {{
class {spec.name}_t : public cppux::plugin_base {{
public:
  static constexpr uint32_t k_abi = 1;
  void load() override {{
    open_library("{spec.name}");
    auto info = require_symbol<cx_plugin_info()>("cppux_plugin_abi");
    if (info.abi != k_abi) fail("E403", "ABI mismatch");
    verify_signatures(info.describe_json, R"({desc})");
{binds}
    require_symbol<void*>("cx_available");
    require_symbol<void*>("cx_caps");
    if (auto p = try_symbol<int(*)()>("cx_component_init")) p();
  }}
  cppux::dynlib& lib() {{ return lib_; }}
{chr(10).join(methods)}
}};
static {spec.name}_t {spec.name};
}}
'''
