// telephony — linux + mobile only, ModemManager via mmcli. No modem -> probe false,
// every call typed `unsupported:` (the brief's canonical example). dial/sms_send need
// the `telephony` grant. windows/macos are excluded by the catalog.
#include <cppux/abi/syslib.hpp>
#if defined(CXSYS_HAVE_POSIX) && !defined(CXSYS_MACOS)
using namespace cppux::abi; using namespace cppux::sys;
namespace {
std::string g_modem;
std::string modem(){ if(!g_modem.empty()) return g_modem;
  auto r=run_argv({"mmcli","-L"},true,4000); if(!r.get("ok").as_bool()) return "";
  auto s=r.get("stdout").as_str(); auto p=s.find("/Modem/"); if(p==std::string::npos) return "";
  size_t e=p+7; while(e<s.size()&&isdigit((unsigned char)s[e]))++e;
  g_modem=s.substr(p+7,e-(p+7)); return g_modem; }
value kv(){ std::string idx=modem(); if(idx.empty()) return unsupported("no telephony backend on this platform");
  auto r=run_argv({"mmcli","-m",idx,"--output-keyvalue"},true,5000);
  if(!r.get("ok").as_bool()) return ioerr("mmcli: "+r.get("stderr").as_str());
  value o=value::record({});
  for(auto& line:split(r.get("stdout").as_str(),'\n')){ auto c=line.find(':');
    if(c==std::string::npos) continue; o.set(trim(line.substr(0,c)),value(trim(line.substr(c+1)))); }
  return o; }
std::string extract_path(const std::string& out,const std::string& kind){
  auto p=out.find(kind); if(p==std::string::npos) return "";
  size_t e=p; while(e<out.size()&&!isspace((unsigned char)out[e])&&out[e]!='"')++e;
  return out.substr(p,e-p); }
value call(std::string_view m,const value* a,size_t n){
  std::string idx=modem();
  if(idx.empty()) return unsupported("no telephony backend on this platform");
  if(m=="signal"){ value o=kv(); return o.get("modem.generic.signal-quality.value"); }
  if(m=="state"){ value o=kv(); return o.get("modem.generic.state"); }
  if(m=="data_state"){ value o=kv(); auto st=o.get("modem.generic.state").as_str();
    return value(st=="connected"?"connected":"disconnected"); }
  if(m=="dial"){ if(!granted("telephony")) return require_grant("telephony",m);
    if(n<1) return invalid("dial: (number)");
    auto r=run_argv({"mmcli","-m",idx,"--voice-create-call=number="+a[0].as_str()},true,8000);
    if(!r.get("ok").as_bool()) return ioerr("dial: "+r.get("stderr").as_str());
    std::string callp=extract_path(r.get("stdout").as_str(),"/org/freedesktop/ModemManager1/Call/");
    if(callp.empty()) return ioerr("dial: no call path");
    auto s=run_argv({"mmcli","-m",idx,"--voice-start="+callp},true,8000);
    return s.get("ok").as_bool()?ok({{"call",value(callp)}}):ioerr("voice-start: "+s.get("stderr").as_str()); }
  if(m=="sms_send"){ if(!granted("telephony")) return require_grant("telephony",m);
    if(n<2) return invalid("sms_send: (number, text)");
    auto r=run_argv({"mmcli","-m",idx,"--messaging-create-sms=number="+a[0].as_str()+",text="+a[1].as_str()},true,8000);
    if(!r.get("ok").as_bool()) return ioerr("sms create: "+r.get("stderr").as_str());
    std::string smsp=extract_path(r.get("stdout").as_str(),"/org/freedesktop/ModemManager1/SMS/");
    if(smsp.empty()) return ioerr("sms: no path");
    auto s=run_argv({"mmcli","-s",smsp,"--send"},true,15000);
    return s.get("ok").as_bool()?ok({{"sms",value(smsp)}}):ioerr("sms send: "+s.get("stderr").as_str()); }
  if(m=="answer"){ auto r=run_argv({"mmcli","-m",idx,"--voice-list-calls"},true,5000);
    std::string callp=extract_path(r.get("stdout").as_str(),"/org/freedesktop/ModemManager1/Call/");
    if(callp.empty()) return notfound("no incoming call");
    auto s=run_argv({"mmcli","-m",idx,"--voice-accept-call="+callp},true,8000);
    return s.get("ok").as_bool()?ok():ioerr("accept: "+s.get("stderr").as_str()); }
  if(m=="hangup"){ auto r=run_argv({"mmcli","-m",idx,"--voice-list-calls"},true,5000);
    std::string callp=extract_path(r.get("stdout").as_str(),"/org/freedesktop/ModemManager1/Call/");
    if(callp.empty()) return ok();
    auto s=run_argv({"mmcli","-m",idx,"--voice-hangup-call="+callp},true,8000);
    return s.get("ok").as_bool()?ok():ioerr("hangup: "+s.get("stderr").as_str()); }
  if(m=="dtmf"){ if(n<1) return invalid("dtmf: (tone)");
    auto r=run_argv({"mmcli","-m",idx,"--voice-list-calls"},true,5000);
    std::string callp=extract_path(r.get("stdout").as_str(),"/org/freedesktop/ModemManager1/Call/");
    if(callp.empty()) return notfound("no active call");
    auto s=run_argv({"mmcli","-m",idx,"--voice-send-dtmf="+a[0].as_str()},true,5000);
    return s.get("ok").as_bool()?ok():ioerr("dtmf: "+s.get("stderr").as_str()); }
  return unsupported(m);
}
bool probe(){ return !modem().empty(); }
const char* id(){ return "ModemManager"; }
} // namespace
void cppux_sys_register_telephony(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"grant",value(granted("telephony"))},{"transport",value("mmcli")}});}});
}
#else
void cppux_sys_register_telephony(cppux::sys::facade& fx){ (void)fx; }  // excluded platform
#endif
