// cppux/abi/component.hpp - standard abstract component template (CPPUX 1.0).
#pragma once
#include <cppux/value.hpp>
#include <cppux/plugin_sdk.h>
#include <string_view>
#include <string>
#include <array>
#include <vector>
#include <memory>
#include <atomic>
namespace cppux::abi {
struct method_sig { std::string_view name, signature; bool is_async; };
template<class Derived>
class component {
public:
  // Lazy accessors: Derived is incomplete while the CRTP base instantiates.
  static constexpr std::string_view kind() { return Derived::kind_name; }
  static constexpr std::string_view id()   { return Derived::name; }
  static constexpr std::string_view ver()  { return Derived::version; }
  static constexpr auto& methods()         { return Derived::methods; }
  int  load()   { return self().on_load(); }
  int  init()   { return self().on_init(); }
  void start()  { self().on_start(); }
  void stop()   { self().on_stop(); }
  void unload() { self().on_unload(); }
  value call(std::string_view m, const value* a, size_t n) {
    if (m == "available") return value(self().probe());
    if (m == "caps")      return self().capabilities();
    if (m == "backend")   return value(self().backend_name());
    if (m == "version")   return value(std::string(Derived::version));
    return self().invoke(m, a, n);
  }
  void call_async(std::string_view m, const value* a, size_t n, resume_fn r) {
    self().invoke_async(m, a, n, std::move(r));
  }
  value available() { return value(self().probe()); }   // R5
  value caps()      { return self().capabilities(); }
  static value unsupported(std::string_view m) {        // R4
    return value::record({{"ok", value(false)},
                          {"err", value("unsupported: " + std::string(m))}});
  }
  static std::string describe_json() {
    const auto& ms = methods();
    std::string s = "{";
    for (size_t i = 0; i < ms.size(); ++i) {
      if (i) s += ',';
      s += '"' + std::string(ms[i].name) + "\":\"" +
           value::json_escape(ms[i].signature) + '"';
    }
    return s + '}';
  }
protected:
  int  on_load() { return 0; }  int  on_init() { return 0; }
  void on_start() {}            void on_stop() {}             void on_unload() {}
  bool probe() { return true; }
  std::string backend_name() { return "none"; }
  value capabilities() { return value::record({}); }
private:
  Derived& self() { return static_cast<Derived&>(*this); }
};
template<class D> class plugin_component  : public component<D> {};
template<class D> class service_component : public component<D> {};
template<class D> class widget_component  : public component<D> {};
template<class D> class source_component  : public component<D> {};
template<class D> class library_component : public component<D> {};
} // namespace cppux::abi

#define CPPUX_EXPORT_COMPONENT(Type)                                                \
  static Type g_instance;                                                           \
  extern "C" CX_API cx_plugin_info cppux_plugin_abi(void) {                         \
    static const std::string desc = Type::describe_json();                          \
    static const std::string nm(Type::name), vr(Type::version);                     \
    cx_plugin_info i; i.abi = CX_ABI_VERSION; i.name = nm.c_str();                  \
    i.version = vr.c_str(); i.describe_json = desc.c_str(); return i;               \
  }                                                                                 \
  extern "C" CX_API int  cx_component_load(void)  { return g_instance.load(); }     \
  extern "C" CX_API int  cx_component_init(void)  { return g_instance.init(); }     \
  extern "C" CX_API void cx_component_start(void) { g_instance.start(); }           \
  extern "C" CX_API void cx_component_stop(void)  { g_instance.stop(); }            \
  extern "C" CX_API cx_pod cx_available(const cx_pod*, size_t) {                    \
    return cppux::abi::marshal(g_instance.available());                                  \
  }                                                                                 \
  extern "C" CX_API cx_pod cx_caps(const cx_pod*, size_t) {                         \
    return cppux::abi::marshal(g_instance.caps());                                       \
  }                                                                                 \
  extern "C" CX_API cx_pod cx_backend(const cx_pod*, size_t) {                      \
    return cppux::abi::marshal(cppux::abi::value(g_instance.backend_name()));                 \
  }                                                                                 \
  extern "C" CX_API cx_pod cx_version(const cx_pod*, size_t) {                      \
    return cppux::abi::marshal(cppux::abi::value(std::string(Type::version)));                \
  }

#define CPPUX_EXPORT_SYNC(NAME)                                                     \
  extern "C" CX_API cx_pod cx_##NAME(const cx_pod* a, size_t n) {                   \
    try {                                                                           \
      std::vector<cppux::abi::value> v; v.reserve(n);                                    \
      for (size_t i = 0; i < n; ++i) v.push_back(cppux::abi::unmarshal(a[i]));           \
      return cppux::abi::marshal(g_instance.call(#NAME, v.data(), n));                   \
    } catch (const std::exception& e) {                                             \
      return cx_fail((std::string("io: ") + e.what()).c_str());                     \
    } catch (...) { return cx_fail("io: unknown exception"); }                      \
  }

/* Async: copy args before threading; cb exactly once; the bridge trampoline
 * posts the completion to the UI loop. Errors travel as the err string. */
#define CPPUX_EXPORT_ASYNC(NAME)                                                    \
  extern "C" CX_API void cx_##NAME(const cx_pod* a, size_t n,                       \
                                   cx_callback cb, void* ctx) {                     \
    auto once = std::make_shared<std::atomic<bool>>(false);                         \
    cppux::abi::resume_fn r = [cb, ctx, once](cppux::abi::value res, std::string err) {       \
      if (once->exchange(true)) return;                                             \
      cb(ctx, cppux::abi::marshal(res), err.empty() ? nullptr : err.c_str());            \
    };                                                                              \
    try {                                                                           \
      std::vector<cppux::abi::value> v; v.reserve(n);                                    \
      for (size_t i = 0; i < n; ++i) v.push_back(cppux::abi::unmarshal(a[i]));           \
      g_instance.call_async(#NAME, v.data(), n, std::move(r));                      \
    } catch (const std::exception& e) {                                             \
      r(cppux::abi::value::null(), std::string("io: ") + e.what());                      \
    } catch (...) { r(cppux::abi::value::null(), "io: unknown exception"); }             \
  }
