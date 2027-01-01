// sensors — linux/mobile: IIO sysfs · windows: Sensor API (guarded) · macos: pending.
// read/watch need the `sensors` grant (motion/location are privacy-sensitive); list is open.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#include <thread>
#include <atomic>
#if defined(CXSYS_WINDOWS) && defined(CX_HAVE_SENSORSAPI)
#include <windows.h>
#include <sensorsapi.h>
#include <sensors.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
#if defined(CXSYS_HAVE_POSIX) && !defined(CXSYS_MACOS)
std::string iio_root(){ return "/sys/bus/iio/devices"; }
std::vector<std::string> iio_devices(){ std::vector<std::string> out; std::error_code ec;
  for(auto& e:fs::directory_iterator(iio_root(),ec)){ auto n=e.path().filename().string();
    if(starts(n,"iio:device")) out.push_back(n); }
  return out; }
std::vector<std::string> channels(const std::string& dev){ std::vector<std::string> out; std::error_code ec;
  for(auto& e:fs::directory_iterator(iio_root()+"/"+dev,ec)){ auto n=e.path().filename().string();
    if(starts(n,"in_")&&n.size()>7&&n.substr(n.size()-4)=="_raw") out.push_back(n.substr(3,n.size()-7)); }
  return out; }
double scale_for(const std::string& base,const std::string& ch){
  double s=atof(sysfs(base+"/in_"+ch+"_scale","").c_str());
  if(s==0) { auto u=ch.substr(0,ch.find('_')); s=atof(sysfs(base+"/in_"+u+"_scale","").c_str()); }
  return s==0?1.0:s; }
value read_channels(const std::string& dev){ std::string base=iio_root()+"/"+dev; value o=value::record({});
  for(auto& ch:channels(dev)){ double raw=atof(sysfs(base+"/in_"+ch+"_raw","0").c_str());
    double off=atof(sysfs(base+"/in_"+ch+"_offset","0").c_str());
    o.set(ch,value((raw+off)*scale_for(base,ch))); }
  return o; }
struct watch_box{ std::atomic<bool> cancel{false}; std::thread th;
  ~watch_box(){ cancel=true; if(th.joinable()) th.join(); } };
value do_watch(const std::string& dev,event_sink fn,int interval){
  auto box=std::make_shared<watch_box>();
  box->th=std::thread([box,dev,fn,interval]{ while(!box->cancel){
      fn(read_channels(dev));
      for(int t=0;t<interval&&!box->cancel;t+=20) std::this_thread::sleep_for(std::chrono::milliseconds(20)); } });
  return ok({{"handle",value::box(box)}});
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="list"){ value out=value::array();
    for(auto& d:iio_devices()){ value ch=value::array(); for(auto& c:channels(d)) ch.push(value(c));
      out.push(rec({{"id",value(d)},{"name",value(sysfs(iio_root()+"/"+d+"/name",d.c_str()))},{"channels",ch}})); }
    return out; }
  if(m=="read"){ if(!granted("sensors")) return require_grant("sensors",m);
    if(n<1) return invalid("read: (id[, channel])"); std::string dev=a[0].as_str();
    if(!fs::exists(iio_root()+"/"+dev)) return notfound("sensor "+dev);
    if(n>1){ std::string base=iio_root()+"/"+dev, ch=a[1].as_str();
      double raw=atof(sysfs(base+"/in_"+ch+"_raw","0").c_str()), off=atof(sysfs(base+"/in_"+ch+"_offset","0").c_str());
      return value((raw+off)*scale_for(base,ch)); }
    return read_channels(dev); }
  if(m=="watch"){ if(!granted("sensors")) return require_grant("sensors",m);
    if(n<2) return invalid("watch: (id, callback_handle[, interval_ms])");
    auto* sink=as_sink(a[1]); if(!sink) return invalid("watch: callback handle required");
    std::string dev=a[0].as_str(); if(!fs::exists(iio_root()+"/"+dev)) return notfound("sensor "+dev);
    int interval=n>2?int(a[2].as_num(200)):200; if(interval<20) interval=20;
    return do_watch(dev,*sink,interval); }
  return unsupported(m);
}
bool probe(){ return !iio_devices().empty(); }
const char* id(){ return "IIO"; }
#elif defined(CXSYS_WINDOWS) && defined(CX_HAVE_SENSORSAPI)
value call(std::string_view m,const value* a,size_t n){
  if(m=="list"){ value out=value::array(); ISensorManager* mgr=nullptr;
    if(FAILED(CoCreateInstance(CLSID_SensorManager,nullptr,CLSCTX_INPROC_SERVER,IID_ISensorManager,(void**)&mgr))) return ioerr("SensorManager");
    ISensorCollection* col=nullptr; mgr->GetSensorsByCategory(SENSOR_CATEGORY_ALL,&col);
    if(col){ ULONG cnt=0; col->GetCount(&cnt);
      for(ULONG i=0;i<cnt;++i){ ISensor* s=nullptr; col->GetAt(i,&s); if(!s) continue;
        PROPVARIANT pv; PropVariantInit(&pv); s->GetProperty(SENSOR_PROPERTY_FRIENDLY_NAME,&pv);
        char name[256]={0}; if(pv.vt==VT_LPWSTR) WideCharToMultiByte(CP_UTF8,0,pv.bstrVal,-1,name,sizeof name,nullptr,nullptr);
        PropVariantClear(&pv); out.push(rec({{"name",value(name)}})); s->Release(); }
      col->Release(); }
    mgr->Release(); return out; }
  if(m=="read"||m=="watch"){ if(!granted("sensors")) return require_grant("sensors",m);
    return unsupported(std::string(m)+": Sensor API data report wiring pending"); }
  return unsupported(m);
}
bool probe(){ ISensorManager* mgr=nullptr;
  HRESULT hr=CoCreateInstance(CLSID_SensorManager,nullptr,CLSCTX_INPROC_SERVER,IID_ISensorManager,(void**)&mgr);
  if(SUCCEEDED(hr)){ mgr->Release(); return true; } return false; }
const char* id(){ return "Sensor API"; }
#else
value call(std::string_view m,const value*,size_t){ return unsupported(std::string(m)+": no sensor backend on this platform (CoreMotion is iOS-only; macOS SMS pending)"); }
bool probe(){ return false; }
const char* id(){ return "none"; }
#endif
} // namespace
void cppux_sys_register_sensors(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"grant",value(granted("sensors"))},{"watch",value("polling")}});}});
}
