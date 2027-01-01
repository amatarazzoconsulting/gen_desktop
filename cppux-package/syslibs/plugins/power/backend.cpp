// power — linux/mobile: sysfs power_supply · windows: GetSystemPowerStatus · macos: IOPowerSources.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#elif defined(CXSYS_MACOS)
#include <IOKit/ps/IOPowerSources.h>
#include <IOKit/ps/IOPSKeys.h>
#include <CoreFoundation/CoreFoundation.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
#if defined(CXSYS_HAVE_POSIX)&&!defined(CXSYS_MACOS)
std::string bat_dir(){ std::error_code ec;
  for(auto& e:fs::directory_iterator("/sys/class/power_supply",ec))
    if(sysfs(e.path().string()+"/type")=="Battery") return e.path().string();
  return ""; }
#endif
value call(std::string_view m,const value* a,size_t n){
#if defined(CXSYS_WINDOWS)
  SYSTEM_POWER_STATUS sp{}; GetSystemPowerStatus(&sp);
  if(m=="percent") return sp.BatteryLifePercent==255?value(-1.0):value(double(sp.BatteryLifePercent));
  if(m=="state") return value(sp.ACLineStatus==1?"charging":sp.BatteryFlag&8?"charging":"discharging");
  if(m=="time_remaining") return sp.BatteryLifeTime==0xFFFFFFFF?value(-1.0):value(double(sp.BatteryLifeTime));
  if(m=="profile") return value("balanced");
  if(m=="set_profile") return unsupported("set_profile: Windows overlay scheme not wired");
  if(m=="thermal") return unsupported("thermal: no Windows thermal zone backend");
  if(m=="suspend_allowed") return value(true);
#elif defined(CXSYS_MACOS)
  CFTypeRef blob=IOPSCopyPowerSourcesInfo(); CFArrayRef list=IOPSCopyPowerSourcesList(blob);
  double pct=-1,tleft=-1; std::string state="unknown";
  if(list&&CFArrayGetCount(list)>0){
    CFDictionaryRef d=IOPSGetPowerSourceDescription(blob,CFArrayGetValueAtIndex(list,0));
    CFNumberRef cur=(CFNumberRef)CFDictionaryGetValue(d,CFSTR(kIOPSCurrentCapacityKey));
    CFNumberRef max=(CFNumberRef)CFDictionaryGetValue(d,CFSTR(kIOPSMaxCapacityKey));
    int c=0,mx=100; if(cur)CFNumberGetValue(cur,kCFNumberIntType,&c); if(max)CFNumberGetValue(max,kCFNumberIntType,&mx);
    pct=mx?100.0*c/mx:0;
    CFStringRef ps=(CFStringRef)CFDictionaryGetValue(d,CFSTR(kIOPSPowerSourceStateKey));
    state=(ps&&CFStringCompare(ps,CFSTR(kIOPSACPowerValue),0)==kCFCompareEqualTo)?"charging":"discharging";
    CFNumberRef tt=(CFNumberRef)CFDictionaryGetValue(d,CFSTR(kIOPSTimeToEmptyKey));
    int t=-1; if(tt)CFNumberGetValue(tt,kCFNumberIntType,&t); tleft=t;
  }
  if(list)CFRelease(list); if(blob)CFRelease(blob);
  if(m=="percent") return value(pct);
  if(m=="state") return value(state);
  if(m=="time_remaining") return value(tleft);
  if(m=="profile") return value("balanced");
  if(m=="set_profile") return unsupported("set_profile: macOS power profile not wired");
  if(m=="thermal") return unsupported("thermal: no macOS thermal backend");
  if(m=="suspend_allowed") return value(true);
#else
  std::string b=bat_dir();
  if(m=="percent"){ if(b.empty()) return value(-1.0); return value(atof(sysfs(b+"/capacity","-1").c_str())); }
  if(m=="state"){ if(b.empty()) return value("ac"); std::string s=sysfs(b+"/status","Unknown");
    for(auto& c:s) c=char(tolower(c)); return value(s); }
  if(m=="time_remaining"){ if(b.empty()) return value(-1.0);
    double en=atof(sysfs(b+"/energy_now","0").c_str()), pw=atof(sysfs(b+"/power_now","0").c_str());
    return pw>0?value(en/pw*3600.0):value(-1.0); }
  if(m=="profile") return value(sysfs("/sys/firmware/acpi/platform_profile","balanced"));
  if(m=="set_profile"){ if(!granted("power")) return require_grant("power",m);
    if(n<1) return invalid("set_profile: (profile)");
    if(!write_file("/sys/firmware/acpi/platform_profile",a[0].as_str())) return errno_fail("set_profile");
    return ok(); }
  if(m=="thermal"){ double mx=0; std::error_code ec;
    for(auto& e:fs::directory_iterator("/sys/class/thermal",ec))
      if(starts(e.path().filename().string(),"thermal_zone")){
        double t=atof(sysfs(e.path().string()+"/temp","0").c_str())/1000.0; if(t>mx)mx=t; }
    return value(mx); }
  if(m=="suspend_allowed") return value(true);
#endif
  return unsupported(m);
}
bool probe(){
#if defined(CXSYS_WINDOWS)||defined(CXSYS_MACOS)
  return true;
#else
  return !bat_dir().empty()||fs::exists("/sys/firmware/acpi/platform_profile")||fs::exists("/sys/class/thermal");
#endif
}
const char* backend_id(){
#if defined(CXSYS_WINDOWS)
  return "GetSystemPowerStatus";
#elif defined(CXSYS_MACOS)
  return "IOPowerSources";
#else
  return "sysfs/PMIC";
#endif
}
} // namespace
void cppux_sys_register_power(cppux::sys::facade& fx){
  fx.add({backend_id(),probe,call,nullptr,[]{return rec({{"set_profile",value(
#if defined(CXSYS_HAVE_POSIX)&&!defined(CXSYS_MACOS)
    true
#else
    false
#endif
  )}});}});
}
