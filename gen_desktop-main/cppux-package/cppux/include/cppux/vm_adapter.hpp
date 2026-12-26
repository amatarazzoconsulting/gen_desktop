#pragma once
#include "plugin.h"
#include <memory>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <type_traits>

// C++20 adapter contract for a VM host. A VM is compatible when it exposes:
//   register_native(module, name, fn, plugin_state) -> bool/int (or void)
//   unregister_native(module, name) -> bool/int (or void)
//   publish_surface(handle, width, height, rgba_bytes, stride) -> bool/int (or void)
// No VM implementation details are assumed by CPPUX itself.
namespace cppux::vm_plugin {
namespace detail {
template<class VM> struct state { VM* vm; };
template<class R> int result_code(R&& r) { if constexpr(std::is_void_v<std::remove_reference_t<R>>) return 1; else return static_cast<bool>(r)?1:0; }
template<class VM> int register_native(void* u,const char* m,const char* n,cppux_vm_native_fn_v1 f,void* p){
  auto* s=static_cast<state<VM>*>(u);
  if constexpr(requires(VM& v){ v.register_native(std::string_view(m),std::string_view(n),f,p); }) {
    if constexpr(std::is_void_v<decltype(s->vm->register_native(std::string_view(m),std::string_view(n),f,p))>) { s->vm->register_native(std::string_view(m),std::string_view(n),f,p); return 1; }
    else return result_code(s->vm->register_native(std::string_view(m),std::string_view(n),f,p));
  } else return 0;
}
template<class VM> int unregister_native(void* u,const char* m,const char* n){
  auto* s=static_cast<state<VM>*>(u);
  if constexpr(requires(VM& v){ v.unregister_native(std::string_view(m),std::string_view(n)); }) {
    if constexpr(std::is_void_v<decltype(s->vm->unregister_native(std::string_view(m),std::string_view(n)))>) { s->vm->unregister_native(std::string_view(m),std::string_view(n)); return 1; }
    else return result_code(s->vm->unregister_native(std::string_view(m),std::string_view(n)));
  } else return 0;
}
template<class VM> int publish_surface(void* u,void* h,int w,int he,const uint8_t* px,size_t stride){
  auto* s=static_cast<state<VM>*>(u);
  if constexpr(requires(VM& v){ v.publish_surface(h,w,he,px,stride); }) {
    if constexpr(std::is_void_v<decltype(s->vm->publish_surface(h,w,he,px,stride))>) { s->vm->publish_surface(h,w,he,px,stride); return 1; }
    else return result_code(s->vm->publish_surface(h,w,he,px,stride));
  } else return 0;
}
template<class VM> void log(void* u,int,const char* msg){auto*s=static_cast<state<VM>*>(u);if constexpr(requires(VM&v){v.log(std::string_view(msg));})s->vm->log(std::string_view(msg));}
template<class VM> struct registry { inline static std::mutex mutex; inline static std::unordered_map<VM*,std::unique_ptr<state<VM>>> states; };
}
template<class VM> bool attach(VM& vm){
  constexpr bool compatible = requires(VM& v, std::string_view m,std::string_view n,cppux_vm_native_fn_v1 f,void*p,void*h,int w,int he,const uint8_t*b,size_t z){v.register_native(m,n,f,p);v.unregister_native(m,n);v.publish_surface(h,w,he,b,z);};
  if constexpr(!compatible) return false;
  else {
    auto& reg=detail::registry<VM>::states;std::lock_guard<std::mutex> lk(detail::registry<VM>::mutex);
    if(reg.count(&vm))return true;
    auto st=std::make_unique<detail::state<VM>>();st->vm=&vm;
    cppux_vm_host_api_v1 host{CPPUX_VM_PLUGIN_ABI,st.get(),&detail::register_native<VM>,&detail::unregister_native<VM>,&detail::publish_surface<VM>,&detail::log<VM>};
    if(!cppux_vm_plugin_init(&host))return false;
    reg.emplace(&vm,std::move(st));return true;
  }
}
template<class VM> void detach(VM& vm){
  auto& reg=detail::registry<VM>::states;std::lock_guard<std::mutex> lk(detail::registry<VM>::mutex);
  auto i=reg.find(&vm);if(i==reg.end())return;cppux_vm_plugin_shutdown(i->second.get());reg.erase(i);
}
} // namespace cppux::vm_plugin
