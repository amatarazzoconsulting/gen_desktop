#include "cppux/vm_adapter.hpp"
#include <cassert>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
struct mock_vm {
  std::map<std::string,std::pair<cppux_vm_native_fn_v1,void*>> f;
  int w=0,h=0;std::vector<uint8_t> rgba;
  bool register_native(std::string_view m,std::string_view n,cppux_vm_native_fn_v1 fn,void* p){f[std::string(m)+"."+std::string(n)]={fn,p};return true;}
  bool unregister_native(std::string_view m,std::string_view n){return f.erase(std::string(m)+"."+std::string(n))>0;}
  bool publish_surface(void*,int W,int H,const uint8_t* p,size_t stride){w=W;h=H;rgba.resize(size_t(W)*H*4);for(int y=0;y<H;++y)std::copy(p+size_t(y)*stride,p+size_t(y)*stride+size_t(W)*4,rgba.begin()+size_t(y)*W*4);return true;}
};
static cppux_vm_value_v1 n(double x){cppux_vm_value_v1 v{};v.type=CPPUX_VM_VALUE_NUMBER;v.as.number=x;return v;}
static cppux_vm_value_v1 h(void*x){cppux_vm_value_v1 v{};v.type=CPPUX_VM_VALUE_HANDLE;v.as.handle=x;return v;}
int main(){mock_vm vm;assert(cppux::vm_plugin::attach(vm));assert(vm.f.size()==46);auto call=[&](const char* name,std::vector<cppux_vm_value_v1>a,cppux_vm_value_v1&r){auto i=vm.f.find(std::string("cppux.canvas.")+name);assert(i!=vm.f.end());return i->second.first(i->second.second,a.data(),a.size(),&r);};cppux_vm_value_v1 r{};assert(call("create",{n(16),n(16)},r));auto* canvas=r.as.handle;assert(call("rect",{h(canvas),n(0),n(0),n(8),n(8),n(1),n(0),n(0)},r));assert(call("present",{h(canvas)},r));assert(vm.w==16&&vm.h==16&&!vm.rgba.empty());cppux::vm_plugin::detach(vm);assert(vm.f.empty());}
