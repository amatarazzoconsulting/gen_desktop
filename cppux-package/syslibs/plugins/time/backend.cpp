// time — chrono everywhere; QPC monotonic (Windows), mach absolute time (macOS).
#include <cppux/abi/syslib.hpp>
#include <ctime>
#include <chrono>
#include <thread>
#include <sstream>
#include <iomanip>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#elif defined(CXSYS_MACOS)
#include <mach/mach_time.h>
#endif
using namespace cppux::abi; using namespace cppux::sys;
namespace {
double wall(){ return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double mono(){
#if defined(CXSYS_WINDOWS)
  static LARGE_INTEGER f=[]{LARGE_INTEGER x;QueryPerformanceFrequency(&x);return x;}();
  LARGE_INTEGER c;QueryPerformanceCounter(&c); return double(c.QuadPart)/double(f.QuadPart);
#elif defined(CXSYS_MACOS)
  static mach_timebase_info_data_t tb=[]{mach_timebase_info_data_t t;mach_timebase_info(&t);return t;}();
  return double(mach_absolute_time())*tb.numer/tb.denom/1e9;
#else
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}
std::tm local_tm(double ts){ std::time_t t=static_cast<std::time_t>(ts); std::tm out{};
#if defined(CXSYS_WINDOWS)
  localtime_s(&out,&t);
#else
  localtime_r(&t,&out);
#endif
  return out; }
value parts_of(double ts){ std::tm tm=local_tm(ts);
  return rec({{"year",value(tm.tm_year+1900)},{"month",value(tm.tm_mon+1)},{"day",value(tm.tm_mday)},
    {"hour",value(tm.tm_hour)},{"minute",value(tm.tm_min)},{"second",value(tm.tm_sec)},
    {"weekday",value(tm.tm_wday)},{"yearday",value(tm.tm_yday+1)},{"dst",value(tm.tm_isdst>0)}}); }
struct timer_box{ std::atomic<bool> cancel{false}; std::thread th;
  ~timer_box(){ cancel=true; if(th.joinable()) th.join(); } };
value call(std::string_view m,const value* a,size_t n){
  if(m=="now") return value(wall());
  if(m=="monotonic") return value(mono());
  if(m=="parts") return parts_of(n?a[0].as_num():wall());
  if(m=="date"){ if(n<3) return invalid("date: (year, month, day[, hour, min, sec])");
    std::tm tm{}; tm.tm_year=int(a[0].as_num())-1900; tm.tm_mon=int(a[1].as_num())-1; tm.tm_mday=int(a[2].as_num());
    if(n>3) tm.tm_hour=int(a[3].as_num()); if(n>4) tm.tm_min=int(a[4].as_num()); if(n>5) tm.tm_sec=int(a[5].as_num());
    tm.tm_isdst=-1; std::time_t t=std::mktime(&tm); if(t==-1) return invalid("date: out of range"); return value(double(t)); }
  if(m=="timezone"){
#if defined(CXSYS_WINDOWS)
    TIME_ZONE_INFORMATION tzi{}; DWORD rc=GetTimeZoneInformation(&tzi); bool dst=rc==TIME_ZONE_ID_DAYLIGHT;
    long bias=tzi.Bias+(dst?tzi.DaylightBias:tzi.StandardBias);
    return rec({{"name",value(narrow(dst?tzi.DaylightName:tzi.StandardName))},{"offset_minutes",value(double(-bias))},{"dst",value(dst)}});
#else
    std::tm tm=local_tm(wall()); char name[64]={0}; std::strftime(name,sizeof name,"%Z",&tm);
    return rec({{"name",value(name)},{"offset_minutes",value(double(tm.tm_gmtoff/60))},{"dst",value(tm.tm_isdst>0)}});
#endif
  }
  if(m=="format"){ std::string fmt=n&&a[0].is_str()?a[0].as_str():"%Y-%m-%dT%H:%M:%S";
    double ts=n>1?a[1].as_num():wall(); std::tm tm=local_tm(ts); char buf[256];
    size_t k=std::strftime(buf,sizeof buf,fmt.c_str(),&tm); if(!k) return invalid("format: bad format or buffer");
    return value(std::string(buf,k)); }
  if(m=="parse"){ if(!n||!a[0].is_str()) return invalid("parse: (text[, fmt])");
    std::string fmt=n>1&&a[1].is_str()?a[1].as_str():"%Y-%m-%dT%H:%M:%S"; std::tm tm{}; tm.tm_isdst=-1;
#if defined(CXSYS_HAVE_POSIX)
    if(!strptime(a[0].as_str().c_str(),fmt.c_str(),&tm)) return invalid("parse: no match");
#else
    std::istringstream ss(a[0].as_str()); ss>>std::get_time(&tm,fmt.c_str()); if(ss.fail()) return invalid("parse: no match");
#endif
    std::time_t t=std::mktime(&tm); if(t==-1) return invalid("parse: out of range"); return value(double(t)); }
  if(m=="sleep"){ double ms=n?a[0].as_num():0; if(ms<0) return invalid("sleep: negative");
    std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<long long>(ms))); return ok({{"slept_ms",value(ms)}}); }
  if(m=="timer"){ if(n<2) return invalid("timer: (ms, callback_handle[, repeat_ms])");
    auto* sink=as_sink(a[1]); if(!sink) return invalid("timer: callback handle required");
    double ms=a[0].as_num(),rep=n>2?a[2].as_num():0; if(ms<0) return invalid("timer: negative");
    auto box=std::make_shared<timer_box>(); auto fn=*sink;
    box->th=std::thread([box,ms,rep,fn]{ for(;;){
      auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(static_cast<long long>(ms));
      while(std::chrono::steady_clock::now()<end){ if(box->cancel) return; std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
      if(box->cancel) return; fn(value(wall())); if(rep<=0) return; } });
    return ok({{"handle",value::box(box)}}); }
  return unsupported(m);
}
const char* backend_id(){
#if defined(CXSYS_WINDOWS)
  return "QPC";
#elif defined(CXSYS_MACOS)
  return "mach time";
#else
  return "chrono/tzdb";
#endif
}
} // namespace
void cppux_sys_register_time(cppux::sys::facade& fx){
  fx.add({backend_id(),[]{return true;},call,nullptr,[]{return rec({{"monotonic",value(backend_id())},{"tz",value("localtime; IANA tzdb when toolchain provides it")}});}});
}
