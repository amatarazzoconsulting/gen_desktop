// system — spawn/run/detach obey the `system.run` allow-list and `shell` grant.
#include <cppux/abi/syslib.hpp>
#include <cstdio>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#include <tlhelp32.h>
#elif defined(CXSYS_HAVE_POSIX)
#include <unistd.h>
#include <pwd.h>
#include <sys/utsname.h>
#include <dirent.h>
#if defined(CXSYS_MACOS)
#include <sys/sysctl.h>
#include <mach/mach.h>
#include <libproc.h>
#else
#include <sys/sysinfo.h>
#endif
extern char** environ;
#endif
using namespace cppux::abi; using namespace cppux::sys;
namespace {
std::vector<std::string> arg_vector(const value* a,size_t n){
  std::vector<std::string> v;
  if(n&&a[0].is_arr()){ for(auto& e:a[0].as_arr()) v.push_back(e.as_str()); }
  else if(n&&a[0].is_str()){ if(!granted("shell")) return {};
#if defined(CXSYS_WINDOWS)
    v={"cmd.exe","/c",a[0].as_str()};
#else
    v={"/bin/sh","-c",a[0].as_str()};
#endif
  }
  return v;
}
#if defined(CXSYS_WINDOWS)
value os_info(){ OSVERSIONINFOW vi{}; vi.dwOSVersionInfoSize=sizeof vi;
  using F=LONG(WINAPI*)(OSVERSIONINFOW*);
  if(auto nt=GetModuleHandleW(L"ntdll.dll")) if(auto fn=(F)GetProcAddress(nt,"RtlGetVersion")) fn(&vi);
  return rec({{"system",value("Windows")},{"release",value(std::to_string(vi.dwMajorVersion)+"."+std::to_string(vi.dwMinorVersion))},
    {"version",value(std::to_string(vi.dwBuildNumber))},{"machine",value("x86_64")},{"platform",value("windows")}}); }
std::string hostname(){ wchar_t b[256]; DWORD sz=256; GetComputerNameExW(ComputerNameDnsHostname,b,&sz); return narrow(std::wstring(b,sz)); }
value memory(){ MEMORYSTATUSEX ms{}; ms.dwLength=sizeof ms; GlobalMemoryStatusEx(&ms);
  double t=double(ms.ullTotalPhys),av=double(ms.ullAvailPhys);
  return rec({{"total",value(t)},{"available",value(av)},{"used",value(t-av)},{"percent",value(t?100.0*(t-av)/t:0.0)}}); }
double cpu_percent(){ static ULONGLONG pi=0,pk=0,pu=0; FILETIME i,k,u; GetSystemTimes(&i,&k,&u);
  auto cv=[](FILETIME f){return (ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime;};
  ULONGLONG ci=cv(i),ck=cv(k),cu=cv(u); double pct=0;
  if(pi){ ULONGLONG idle=ci-pi,total=(ck-pk)+(cu-pu); pct=total?100.0*double(total-idle)/double(total):0; }
  pi=ci;pk=ck;pu=cu; return pct; }
value tasks(){ value out=value::array(); HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
  if(snap==INVALID_HANDLE_VALUE) return ioerr("CreateToolhelp32Snapshot");
  PROCESSENTRY32W pe{}; pe.dwSize=sizeof pe;
  if(Process32FirstW(snap,&pe)) do{ out.push(rec({{"pid",value(double(pe.th32ProcessID))},{"name",value(narrow(pe.szExeFile))}})); }while(Process32NextW(snap,&pe));
  CloseHandle(snap); return out; }
value env_all(){ value r=value::record({}); LPWCH e=GetEnvironmentStringsW();
  for(LPWCH p=e;*p;){ std::wstring s(p); p+=s.size()+1; auto eq=s.find(L'=');
    if(eq!=std::wstring::npos&&eq>0) r.set(narrow(s.substr(0,eq)),value(narrow(s.substr(eq+1)))); }
  FreeEnvironmentStringsW(e); return r; }
#elif defined(CXSYS_HAVE_POSIX)
value os_info(){ utsname u{}; uname(&u); std::string pretty;
#if defined(CXSYS_MACOS)
  char buf[64]; size_t sz=sizeof buf;
  if(sysctlbyname("kern.osproductversion",buf,&sz,nullptr,0)==0) pretty.assign(buf,sz?sz-1:0);
#else
  std::string osr; if(read_file("/etc/os-release",osr)) for(auto& line:split(osr,'\n'))
    if(starts(line,"PRETTY_NAME=")){ pretty=trim(line.substr(12)); if(pretty.size()>=2&&pretty.front()=='"') pretty=pretty.substr(1,pretty.size()-2); }
#endif
  return rec({{"system",value(u.sysname)},{"release",value(u.release)},{"version",value(u.version)},
    {"machine",value(u.machine)},{"pretty",value(pretty)},
    {"platform",value(
#if defined(CXSYS_MACOS)
      "macos"
#elif defined(CXSYS_MOBILE)
      "mobile"
#else
      "linux"
#endif
    )}}); }
std::string hostname(){ char h[256]={0}; gethostname(h,sizeof h-1); return h; }
value memory(){
#if defined(CXSYS_MACOS)
  int64_t total=0; size_t sz=sizeof total; sysctlbyname("hw.memsize",&total,&sz,nullptr,0);
  vm_statistics64_data_t vm{}; mach_msg_type_number_t cnt=HOST_VM_INFO64_COUNT;
  host_statistics64(mach_host_self(),HOST_VM_INFO64,(host_info64_t)&vm,&cnt);
  double avail=double(vm.free_count+vm.inactive_count)*vm_page_size;
#else
  struct sysinfo si{}; sysinfo(&si);
  double total=double(si.totalram)*si.mem_unit, avail=double(si.freeram+si.bufferram)*si.mem_unit;
#endif
  return rec({{"total",value(total)},{"available",value(avail)},{"used",value(total-avail)},{"percent",value(total?100.0*(total-avail)/total:0.0)}}); }
double cpu_percent(){
#if defined(CXSYS_MACOS)
  static unsigned long long prev[4]={0,0,0,0};
  host_cpu_load_info_data_t li{}; mach_msg_type_number_t cnt=HOST_CPU_LOAD_INFO_COUNT;
  if(host_statistics(mach_host_self(),HOST_CPU_LOAD_INFO,(host_info_t)&li,&cnt)!=KERN_SUCCESS) return 0;
  unsigned long long cur[4]={li.cpu_ticks[CPU_STATE_USER],li.cpu_ticks[CPU_STATE_SYSTEM],li.cpu_ticks[CPU_STATE_IDLE],li.cpu_ticks[CPU_STATE_NICE]};
  unsigned long long busy=(cur[0]-prev[0])+(cur[1]-prev[1])+(cur[3]-prev[3]),tot=busy+(cur[2]-prev[2]);
  double pct=(prev[2]&&tot)?100.0*double(busy)/double(tot):0.0; for(int i=0;i<4;++i) prev[i]=cur[i]; return pct;
#else
  static unsigned long long prev_idle=0,prev_total=0;
  std::string s; if(!read_file("/proc/stat",s)) return 0;
  auto line=s.substr(0,s.find('\n')); unsigned long long u,ni,sy,id,io,irq,sirq,st;
  if(sscanf(line.c_str(),"cpu %llu %llu %llu %llu %llu %llu %llu %llu",&u,&ni,&sy,&id,&io,&irq,&sirq,&st)<4) return 0;
  unsigned long long idle=id+io,total=u+ni+sy+id+io+irq+sirq+st; double pct=0;
  if(prev_total){ unsigned long long dt=total-prev_total,di=idle-prev_idle; pct=dt?100.0*double(dt-di)/double(dt):0; }
  prev_idle=idle; prev_total=total; return pct;
#endif
}
value tasks(){ value out=value::array();
#if defined(CXSYS_MACOS)
  int n=proc_listallpids(nullptr,0); std::vector<pid_t> pids(n>0?n:1024);
  n=proc_listallpids(pids.data(),int(pids.size()*sizeof(pid_t)));
  for(int i=0;i<n;++i){ char name[256]={0}; proc_name(pids[i],name,sizeof name);
    out.push(rec({{"pid",value(double(pids[i]))},{"name",value(name)}})); }
#else
  DIR* d=opendir("/proc"); if(!d) return ioerr("opendir /proc");
  while(dirent* e=readdir(d)){ bool num=e->d_name[0]!='\0';
    for(const char* c=e->d_name;*c;++c) if(*c<'0'||*c>'9'){num=false;break;}
    if(!num) continue; std::string comm; read_file(std::string("/proc/")+e->d_name+"/comm",comm);
    out.push(rec({{"pid",value(double(atof(e->d_name)))},{"name",value(trim(comm))}})); }
  closedir(d);
#endif
  return out; }
value env_all(){ value r=value::record({});
  for(char** e=environ;*e;++e){ std::string s(*e); auto eq=s.find('='); if(eq!=std::string::npos) r.set(s.substr(0,eq),value(s.substr(eq+1))); }
  return r; }
#endif
value call(std::string_view m,const value* a,size_t n){
  if(m=="os_info") return os_info();
  if(m=="computer"||m=="hostname") return value(hostname());
  if(m=="uptime"){
#if defined(CXSYS_WINDOWS)
    return value(double(GetTickCount64())/1000.0);
#elif defined(CXSYS_MACOS)
    timeval bt{}; size_t sz=sizeof bt; sysctlbyname("kern.boottime",&bt,&sz,nullptr,0);
    return value(double(time(nullptr)-bt.tv_sec));
#else
    return value(atof(sysfs("/proc/uptime","0").c_str()));
#endif
  }
  if(m=="env"){ if(n&&a[0].is_str()) return value(env(a[0].as_str().c_str())); return env_all(); }
  if(m=="cpu_percent") return value(cpu_percent());
  if(m=="memory") return memory();
  if(m=="tasks") return tasks();
  if(m=="spawn"||m=="run"||m=="detach"){
    if(!granted("system.run")) return require_grant("system.run",m);
    auto argv=arg_vector(a,n); if(argv.empty()) return invalid(std::string(m)+": argv array (or shell string with the shell grant)");
    int tmo=n>1?int(a[1].as_num(60000)):60000;
#if defined(CXSYS_WINDOWS)
    return win_run_argv(argv,m=="run",tmo);
#elif defined(TARGET_OS_IPHONE)&&TARGET_OS_IPHONE
    return denied(std::string(m)+": sandboxed on iOS");
#else
    return m=="run"?run_argv(argv,true,tmo):spawn_detached(argv);
#endif
  }
  return unsupported(m);
}
const char* backend_id(){
#if defined(CXSYS_WINDOWS)
  return "Win32";
#elif defined(CXSYS_MACOS)
  return "posix/sysctl";
#elif defined(CXSYS_MOBILE)
  return "posix";
#else
  return "posix/procfs";
#endif
}
} // namespace
void cppux_sys_register_system(cppux::sys::facade& fx){
  fx.add({backend_id(),[]{return true;},call,nullptr,[]{return rec({{"shell_grant",value(granted("shell"))},{"run_grant",value(granted("system.run"))},{"cpu_sampling",value("delta between calls (non-blocking)")}});}});
}
