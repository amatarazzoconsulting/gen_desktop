// vision — on-device runtime loader (NPU on mobile). Forwards to a separately installed
// runtime lib (CPPUX_VISION_RUNTIME) + model (CPPUX_VISION_MODEL). Absent -> probe false,
// typed `unsupported:`. enroll/match need the `biometrics` grant.
// Runtime C ABI (documented):
//   int cxv_count();
//   int cxv_enroll(const char* id, const unsigned char* rgba, int w, int h);
//   int cxv_match(const unsigned char* rgba, int w, int h, char* id_out, int cap, double* score);
//   int cxv_detect(const unsigned char* rgba, int w, int h, double* boxes, int max);
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#else
#include <dlfcn.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
struct rt{ void* lib=nullptr;
  int(*count)()=nullptr;
  int(*enroll)(const char*,const unsigned char*,int,int)=nullptr;
  int(*match)(const unsigned char*,int,int,char*,int,double*)=nullptr;
  int(*detect)(const unsigned char*,int,int,double*,int)=nullptr; };
rt g_rt; bool g_tried=false;
bool load_rt(){ if(g_tried) return g_rt.lib!=nullptr; g_tried=true;
  std::string libp=env("CPPUX_VISION_RUNTIME"), model=env("CPPUX_VISION_MODEL");
  if(libp.empty()||model.empty()||!fs::exists(model)) return false;
#if defined(CXSYS_WINDOWS)
  HMODULE h=LoadLibraryA(libp.c_str()); if(!h) return false; g_rt.lib=h;
  g_rt.count=(int(*)())GetProcAddress(h,"cxv_count");
  g_rt.enroll=(int(*)(const char*,const unsigned char*,int,int))GetProcAddress(h,"cxv_enroll");
  g_rt.match=(int(*)(const unsigned char*,int,int,char*,int,double*))GetProcAddress(h,"cxv_match");
  g_rt.detect=(int(*)(const unsigned char*,int,int,double*,int))GetProcAddress(h,"cxv_detect");
#else
  void* h=dlopen(libp.c_str(),RTLD_NOW|RTLD_LOCAL); if(!h) return false; g_rt.lib=h;
  g_rt.count=(int(*)())dlsym(h,"cxv_count");
  g_rt.enroll=(int(*)(const char*,const unsigned char*,int,int))dlsym(h,"cxv_enroll");
  g_rt.match=(int(*)(const unsigned char*,int,int,char*,int,double*))dlsym(h,"cxv_match");
  g_rt.detect=(int(*)(const unsigned char*,int,int,double*,int))dlsym(h,"cxv_detect");
#endif
  return g_rt.count&&g_rt.enroll&&g_rt.match&&g_rt.detect; }
std::vector<uint8_t> img_bytes(const value& v,int& w,int& h){
  w=int(v.get("width").as_num()); h=int(v.get("height").as_num()); std::vector<uint8_t> b;
  for(auto& e:v.get("data").as_arr()) b.push_back(uint8_t(e.as_num())); return b; }
value call(std::string_view m,const value* a,size_t n){
  if(!load_rt()) return unsupported(std::string(m)+": vision runtime not installed");
  if(m=="count") return value(double(g_rt.count()));
  if(m=="enroll"){ if(!granted("biometrics")) return require_grant("biometrics",m);
    if(n<2) return invalid("enroll: (id, {width,height,data})"); int w,h; auto b=img_bytes(a[1],w,h);
    int r=g_rt.enroll(a[0].as_str().c_str(),b.data(),w,h);
    return r==0?ok():ioerr("enroll failed"); }
  if(m=="match"){ if(!granted("biometrics")) return require_grant("biometrics",m);
    if(n<1) return invalid("match: ({width,height,data})"); int w,h; auto b=img_bytes(a[0],w,h);
    char id[256]={0}; double score=0; int r=g_rt.match(b.data(),w,h,id,sizeof id,&score);
    if(r!=0) return notfound("no match");
    return ok({{"id",value(id)},{"score",value(score)}}); }
  if(m=="detect"){ if(n<1) return invalid("detect: ({width,height,data})"); int w,h; auto b=img_bytes(a[0],w,h);
    double boxes[64*4]; int k=g_rt.detect(b.data(),w,h,boxes,64);
    value out=value::array(); for(int i=0;i<k;++i) out.push(rec({{"x",value(boxes[i*4])},{"y",value(boxes[i*4+1])},
      {"w",value(boxes[i*4+2])},{"h",value(boxes[i*4+3])}}));
    return out; }
  return unsupported(m);
}
bool probe(){ return load_rt(); }
} // namespace
void cppux_sys_register_vision(cppux::sys::facade& fx){
  fx.add({"on-device runtime",probe,call,nullptr,[]{return rec({{"biometrics_grant",value(granted("biometrics"))},
    {"runtime",value(env("CPPUX_VISION_RUNTIME","(unset)"))}});}});
}
