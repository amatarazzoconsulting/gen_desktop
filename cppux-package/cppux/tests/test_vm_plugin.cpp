#include "cppux/plugin.h"
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#if defined(_WIN32)
# include <windows.h>
#else
# include <dlfcn.h>
#endif
struct host_state { std::map<std::string,std::pair<cppux_vm_native_fn_v1,void*>> fns; int w=0,h=0; int fail_after=-1; bool reenter_publish=false; bool reenter_ok=false; std::vector<uint8_t> pixels; };
static int regfn(void* u,const char* m,const char* n,cppux_vm_native_fn_v1 f,void* p){auto*s=static_cast<host_state*>(u);if(s->fail_after>=0&&int(s->fns.size())>=s->fail_after)return 0;s->fns[std::string(m)+"."+n]={f,p};return 1;}
static int unregfn(void* u,const char* m,const char* n){return static_cast<host_state*>(u)->fns.erase(std::string(m)+"."+n)?1:0;}
static int publish(void* u,void* handle,int w,int h,const uint8_t* p,size_t stride){auto*s=static_cast<host_state*>(u);s->w=w;s->h=h;s->pixels.resize(size_t(w)*h*4);for(int y=0;y<h;++y)std::memcpy(s->pixels.data()+size_t(y)*w*4,p+size_t(y)*stride,size_t(w)*4);if(s->reenter_publish){auto i=s->fns.find("cppux.canvas.hit_test");assert(i!=s->fns.end());cppux_vm_value_v1 a[3]{};a[0].type=CPPUX_VM_VALUE_HANDLE;a[0].as.handle=handle;a[1].type=a[2].type=CPPUX_VM_VALUE_NUMBER;a[1].as.number=0;a[2].as.number=0;cppux_vm_value_v1 result{};s->reenter_ok=i->second.first(i->second.second,a,3,&result)!=0;}return 1;}
static cppux_vm_value_v1 number(double x){cppux_vm_value_v1 v{};v.type=CPPUX_VM_VALUE_NUMBER;v.as.number=x;return v;}
static cppux_vm_value_v1 handle(void* x){cppux_vm_value_v1 v{};v.type=CPPUX_VM_VALUE_HANDLE;v.as.handle=x;return v;}
static int invoke(host_state&s,const char*n,std::vector<cppux_vm_value_v1>a,cppux_vm_value_v1&r){auto i=s.fns.find(std::string("cppux.canvas.")+n);assert(i!=s.fns.end());return i->second.first(i->second.second,a.data(),a.size(),&r);}
int main(int argc,char**argv){assert(argc==2);void* lib=nullptr;
#if defined(_WIN32)
 lib=LoadLibraryA(argv[1]);assert(lib);auto info=(const cppux_plugin_info_v1*(*)())GetProcAddress((HMODULE)lib,"cppux_vm_plugin_info");auto init=(int(*)(const cppux_vm_host_api_v1*))GetProcAddress((HMODULE)lib,"cppux_vm_plugin_init");auto shutdown=(void(*)(void*))GetProcAddress((HMODULE)lib,"cppux_vm_plugin_shutdown");
#else
 lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(lib);auto info=(const cppux_plugin_info_v1*(*)())dlsym(lib,"cppux_vm_plugin_info");auto init=(int(*)(const cppux_vm_host_api_v1*))dlsym(lib,"cppux_vm_plugin_init");auto shutdown=(void(*)(void*))dlsym(lib,"cppux_vm_plugin_shutdown");
#endif
 assert(info&&init&&shutdown&&info()->abi_version==CPPUX_VM_PLUGIN_ABI);assert(std::strcmp(info()->version,"4.1.0")==0);host_state state;cppux_vm_host_api_v1 host{CPPUX_VM_PLUGIN_ABI,&state,regfn,unregfn,publish,nullptr};assert(init(&host));assert(!init(&host));assert(state.fns.size()==46);
 cppux_vm_value_v1 r{};assert(!invoke(state,"create",{number(0),number(24)},r));assert(invoke(state,"create",{number(32),number(24)},r));assert(r.type==CPPUX_VM_VALUE_HANDLE);auto h=r.as.handle;
 assert(invoke(state,"begin",{handle(h)},r));
 assert(invoke(state,"rect",{handle(h),number(1),number(1),number(12),number(12),number(1),number(0),number(0)},r));
 assert(invoke(state,"circle",{handle(h),number(20),number(12),number(5),number(0),number(1),number(0)},r));
 assert(invoke(state,"line",{handle(h),number(0),number(22),number(31),number(22),number(1),number(1),number(1),number(1)},r));
 assert(invoke(state,"path_begin",{handle(h)},r));
 assert(invoke(state,"move_to",{handle(h),number(2),number(2)},r));
 assert(invoke(state,"line_to",{handle(h),number(12),number(2)},r));
 assert(invoke(state,"quad_to",{handle(h),number(15),number(8),number(12),number(14)},r));
 assert(invoke(state,"cubic_to",{handle(h),number(10),number(16),number(4),number(16),number(2),number(14)},r));
 assert(invoke(state,"arc",{handle(h),number(8),number(8),number(4),number(0),number(1)},r));
 assert(invoke(state,"close",{handle(h)},r));
 assert(invoke(state,"path_begin",{handle(h)},r));
 assert(invoke(state,"path_ellipse",{handle(h),number(16),number(12),number(5),number(3),number(0)},r));
 assert(invoke(state,"solid_brush",{handle(h),number(0),number(0),number(1),number(1)},r));
 assert(invoke(state,"fill_brush",{handle(h)},r));
 assert(invoke(state,"stroke_brush",{handle(h),number(1)},r));
 assert(invoke(state,"path_begin",{handle(h)},r));
 assert(invoke(state,"path_rounded_rect",{handle(h),number(1),number(1),number(8),number(8),number(2)},r));
 assert(invoke(state,"fill",{handle(h),number(1),number(1),number(0),number(1)},r));
 assert(invoke(state,"stroke",{handle(h),number(1),number(1),number(1),number(1)},r));
 assert(invoke(state,"path_begin",{handle(h)},r));
 assert(invoke(state,"move_to",{handle(h),number(0),number(0)},r));
 assert(invoke(state,"line_to",{handle(h),number(32),number(0)},r));
 assert(invoke(state,"line_to",{handle(h),number(32),number(24)},r));
 assert(invoke(state,"line_to",{handle(h),number(0),number(24)},r));
 assert(invoke(state,"close",{handle(h)},r));
 assert(invoke(state,"linear_gradient",{handle(h),number(0),number(0),number(32),number(0),number(1),number(0),number(0),number(0),number(0),number(1)},r));
 assert(invoke(state,"fill_brush",{handle(h)},r));
 assert(invoke(state,"opacity",{handle(h),number(.75)},r));
 assert(invoke(state,"translate",{handle(h),number(1),number(1)},r));
 assert(invoke(state,"rotate",{handle(h),number(.1)},r));
 assert(invoke(state,"scale",{handle(h),number(1),number(1)},r));
 cppux_vm_value_v1 str{};str.type=CPPUX_VM_VALUE_STRING;str.as.string="CPPUX";
 assert(invoke(state,"text",{handle(h),str,number(1),number(12),number(8),number(1),number(1),number(1)},r));
 assert(invoke(state,"radial_gradient",{handle(h),number(0),number(0),number(0),number(16),number(12),number(8),number(0),number(0),number(0),number(1),number(1),number(1)},r));assert(invoke(state,"fill_brush",{handle(h)},r));
 assert(invoke(state,"conic_gradient",{handle(h),number(16),number(12),number(0),number(1),number(0),number(0),number(0),number(0),number(1)},r));assert(invoke(state,"fill_brush",{handle(h)},r));
 assert(invoke(state,"rounded_rect",{handle(h),number(1),number(1),number(8),number(8),number(2),number(1),number(0),number(1),number(1)},r));
 assert(invoke(state,"stroke_rect",{handle(h),number(1),number(1),number(8),number(8),number(1),number(1),number(1),number(1),number(1)},r));
 assert(invoke(state,"save",{handle(h)},r));assert(invoke(state,"translate",{handle(h),number(1),number(1)},r));
 assert(invoke(state,"rotate",{handle(h),number(.1)},r));assert(invoke(state,"scale",{handle(h),number(1),number(1)},r));
 assert(invoke(state,"restore",{handle(h)},r));assert(invoke(state,"reset_transform",{handle(h)},r));
 assert(invoke(state,"blend",{handle(h),number(1)},r));
 assert(invoke(state,"shadow",{handle(h),number(1),number(1),number(2),number(0),number(0),number(0),number(.5)},r));
 assert(invoke(state,"clear_shadow",{handle(h)},r));
 assert(invoke(state,"opacity",{handle(h),number(1)},r));
 assert(invoke(state,"blend",{handle(h),number(0)},r));
 cppux_vm_value_v1 image{};image.type=CPPUX_VM_VALUE_STRING;image.as.string="/wAA/w==";
 cppux_vm_value_v1 white_image{};white_image.type=CPPUX_VM_VALUE_STRING;white_image.as.string="/////w==";
 cppux_vm_value_v1 bad_image{};bad_image.type=CPPUX_VM_VALUE_STRING;bad_image.as.string="not-base64";
 assert(!invoke(state,"image_rgba",{handle(h),bad_image,number(1),number(1),number(0),number(0),number(1),number(1)},r));
 assert(!invoke(state,"image_rgba",{handle(h),image,number(4097),number(1),number(0),number(0),number(1),number(1)},r));
 assert(invoke(state,"image_rgba",{handle(h),image,number(1),number(1),number(2),number(0),number(1),number(1)},r));
 assert(invoke(state,"icon_rgba",{handle(h),white_image,number(1),number(1),number(3),number(0),number(1),number(1),number(0),number(1),number(0)},r));
 assert(invoke(state,"clip",{handle(h)},r));
 cppux_vm_value_v1 hitstr{};hitstr.type=CPPUX_VM_VALUE_STRING;hitstr.as.string="hotspot";
 assert(invoke(state,"hit",{handle(h),hitstr},r));
 assert(invoke(state,"hit_test",{handle(h),number(8),number(8)},r));assert(r.type==CPPUX_VM_VALUE_STRING&&std::strcmp(r.as.string,"hotspot")==0);
 assert(invoke(state,"invalidate",{handle(h)},r));
 assert(invoke(state,"push_layer",{handle(h),number(0),number(0),number(32),number(24),number(.8)},r));
 assert(invoke(state,"pop_layer",{handle(h)},r));
 assert(invoke(state,"clear",{handle(h),number(0),number(0),number(1),number(1)},r));
 state.reenter_publish=true;assert(invoke(state,"present",{handle(h)},r));assert(state.reenter_ok);assert(state.w==32&&state.h==24&&state.pixels.size()==32u*24u*4u);
 assert(state.pixels[8]>240&&state.pixels[9]<10&&state.pixels[10]<10);
 assert(state.pixels[12]<10&&state.pixels[13]>240&&state.pixels[14]<10);
 bool ink=false;for(auto v:state.pixels)if(v){ink=true;break;}assert(ink);
 assert(invoke(state,"destroy",{handle(h)},r));assert(!invoke(state,"destroy",{handle(h)},r));shutdown(&state);assert(state.fns.empty());
 host_state failed;failed.fail_after=5;cppux_vm_host_api_v1 bad{CPPUX_VM_PLUGIN_ABI,&failed,regfn,unregfn,publish,nullptr};assert(!init(&bad));assert(failed.fns.empty());
#if defined(_WIN32)
 FreeLibrary((HMODULE)lib);
#else
 dlclose(lib);
#endif
}
