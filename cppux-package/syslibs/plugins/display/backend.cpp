// display — linux: DRM sysfs connectors · windows: EnumDisplay · macos: CoreGraphics.
// set_rotation is typed `unsupported:` where it needs a compositor / private API.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#elif defined(CXSYS_MACOS)
#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
#if defined(CXSYS_WINDOWS)
BOOL CALLBACK mon_cb(HMONITOR h, HDC, LPRECT, LPARAM lp){
  auto* out=reinterpret_cast<value*>(lp); MONITORINFOEXW mi{}; mi.cbSize=sizeof mi;
  if(GetMonitorInfoW(h,&mi)){
    DEVMODEW dm{}; dm.dmSize=sizeof dm; EnumDisplaySettingsW(mi.szDevice,ENUM_CURRENT_SETTINGS,&dm);
    out->push(rec({{"name",value(narrow(mi.szDevice))},
      {"x",value(double(mi.rcMonitor.left))},{"y",value(double(mi.rcMonitor.top))},
      {"width",value(double(mi.rcMonitor.right-mi.rcMonitor.left))},
      {"height",value(double(mi.rcMonitor.bottom-mi.rcMonitor.top))},
      {"primary",value((mi.dwFlags&MONITORINFOF_PRIMARY)!=0)},
      {"refresh",value(double(dm.dmDisplayFrequency))}}));
  }
  return TRUE;
}
value monitors(){ value out=value::array(); EnumDisplayMonitors(nullptr,nullptr,mon_cb,reinterpret_cast<LPARAM>(&out)); return out; }
value primary(){ for(auto& m:monitors().as_arr()) if(m.get("primary").as_bool()) return m; return notfound("primary display"); }
value set_rotation(double deg){
  int d=int(deg); DWORD o=d==90?DMDO_90:d==180?DMDO_180:d==270?DMDO_270:DMDO_DEFAULT;
  DEVMODEW dm{}; dm.dmSize=sizeof dm; dm.dmFields=DM_DISPLAYORIENTATION; dm.dmDisplayOrientation=o;
  LONG r=ChangeDisplaySettingsExW(nullptr,&dm,nullptr,CDS_RESET,nullptr);
  return r==DISP_CHANGE_SUCCESSFUL?ok():ioerr("ChangeDisplaySettingsEx");
}
#elif defined(CXSYS_MACOS)
value monitors(){ value out=value::array(); uint32_t n=0; CGGetActiveDisplayList(0,nullptr,&n);
  std::vector<CGDirectDisplayID> ids(n); CGGetActiveDisplayList(n,ids.data(),&n);
  for(uint32_t i=0;i<n;++i){ CGRect b=CGDisplayBounds(ids[i]);
    out.push(rec({{"id",value(double(ids[i]))},{"x",value(b.origin.x)},{"y",value(b.origin.y)},
      {"width",value(b.size.width)},{"height",value(b.size.height)},
      {"primary",value(CGDisplayIsMain(ids[i])!=0)}})); }
  return out; }
value primary(){ for(auto& m:monitors().as_arr()) if(m.get("primary").as_bool()) return m; return notfound("primary display"); }
float get_brightness(){ io_service_t s=IOServiceGetMatchingService(kIOMasterPortDefault,IOServiceMatching("IODisplayConnect"));
  float level=-1; if(s){ IODisplayGetFloatParameter(s,0,CFSTR(kIODisplayBrightnessKey),&level); IOObjectRelease(s); } return level; }
value set_brightness(float v){ io_service_t s=IOServiceGetMatchingService(kIOMasterPortDefault,IOServiceMatching("IODisplayConnect"));
  if(!s) return ioerr("IODisplayConnect"); kern_return_t r=IODisplaySetFloatParameter(s,0,CFSTR(kIODisplayBrightnessKey),v);
  IOObjectRelease(s); return r==KERN_SUCCESS?ok():ioerr("IODisplaySetFloatParameter"); }
#else
std::vector<std::string> connectors(){ std::vector<std::string> out; std::error_code ec;
  for(auto& e:fs::directory_iterator("/sys/class/drm",ec)){ auto n=e.path().filename().string();
    if(n.find("card")!=0||n.find('-',4)==std::string::npos) continue;
    if(sysfs(e.path().string()+"/status")=="connected") out.push_back(e.path().string()); }
  return out; }
value monitors(){ value out=value::array(); bool first=true;
  for(auto& c:connectors()){ std::string mode=sysfs(c+"/modes"); std::string firstline=mode.substr(0,mode.find('\n'));
    int w=0,h=0; sscanf(firstline.c_str(),"%dx%d",&w,&h);
    out.push(rec({{"name",value(fs::path(c).filename().string())},{"width",value(double(w))},{"height",value(double(h))},
      {"primary",value(first)}})); first=false; }
  return out; }
value primary(){ for(auto& m:monitors().as_arr()) if(m.get("primary").as_bool()) return m; return notfound("primary display"); }
std::string backlight(){ std::error_code ec; for(auto& e:fs::directory_iterator("/sys/class/backlight",ec)) return e.path().string(); return ""; }
#endif
value call(std::string_view m,const value* a,size_t n){
  if(m=="monitors") return monitors();
  if(m=="primary") return primary();
  if(m=="set_rotation"){
#if defined(CXSYS_WINDOWS)
    return set_rotation(n?a[0].as_num():0);
#else
    return unsupported("set_rotation: needs compositor (wl-output) / private API on this platform");
#endif
  }
  if(m=="brightness"){
#if defined(CXSYS_WINDOWS)
    return unsupported("brightness: WMI monitor backend not wired");
#elif defined(CXSYS_MACOS)
    float b=get_brightness(); return b<0?ioerr("brightness"):value(double(b*100.0));
#else
    std::string bl=backlight(); if(bl.empty()) return unsupported("brightness: no backlight device");
    double mx=atof(sysfs(bl+"/max_brightness","100").c_str()), cur=atof(sysfs(bl+"/brightness","0").c_str());
    return value(mx>0?cur/mx*100.0:0.0);
#endif
  }
  if(m=="set_brightness"){ if(n<1) return invalid("set_brightness: (percent)");
#if defined(CXSYS_WINDOWS)
    return unsupported("set_brightness: WMI monitor backend not wired");
#elif defined(CXSYS_MACOS)
    return set_brightness(float(a[0].as_num()/100.0));
#else
    std::string bl=backlight(); if(bl.empty()) return unsupported("set_brightness: no backlight device");
    double mx=atof(sysfs(bl+"/max_brightness","100").c_str()); int v=int(a[0].as_num()/100.0*mx);
    if(!write_file(bl+"/brightness",std::to_string(v))) return errno_fail("set_brightness");
    return ok();
#endif
  }
  return unsupported(m);
}
bool probe(){
#if defined(CXSYS_WINDOWS)||defined(CXSYS_MACOS)
  return true;
#else
  return !connectors().empty();
#endif
}
const char* id(){
#if defined(CXSYS_WINDOWS)
  return "EnumDisplay";
#elif defined(CXSYS_MACOS)
  return "CoreGraphics";
#else
  return "DRM/wl-output";
#endif
}
} // namespace
void cppux_sys_register_display(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"set_rotation",value(
#if defined(CXSYS_WINDOWS)
    true
#else
    false
#endif
  )}});}});
}
