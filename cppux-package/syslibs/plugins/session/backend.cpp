// session — linux: logind · windows: Win32 · macos: launchd/CGSession.
// current_user/single_instance are portable; lock/logout/idle use the OS session API.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#include <map>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#else
#include <pwd.h>
#include <unistd.h>
#include <sys/file.h>
#include <fcntl.h>
#endif
#if defined(CXSYS_MACOS)
#include <CoreGraphics/CoreGraphics.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
value current_user(){
#if defined(CXSYS_WINDOWS)
  wchar_t buf[256]; DWORD sz=256; GetUserNameW(buf,&sz);
  return rec({{"name",value(narrow(std::wstring(buf,sz?sz-1:0)))},{"home",value(env("USERPROFILE"))}});
#else
  passwd* pw=getpwuid(getuid()); if(!pw) return ioerr("getpwuid");
  return rec({{"name",value(pw->pw_name)},{"uid",value(double(pw->pw_uid))},
              {"home",value(pw->pw_dir)},{"shell",value(pw->pw_shell)}});
#endif
}
value do_lock(){
#if defined(CXSYS_WINDOWS)
  return LockWorkStation()?ok():ioerr("LockWorkStation");
#elif defined(CXSYS_MACOS)
  return spawn_detached({"/System/Library/CoreServices/Menu Extras/User.menu/Contents/Resources/CGSession","-suspend"});
#else
  auto r=run_argv({"loginctl","lock-session"},true,5000);
  if(r.get("ok").as_bool()) return ok();
  return run_argv({"xdg-screensaver","lock"},true,5000);
#endif
}
value do_logout(){
#if defined(CXSYS_WINDOWS)
  return ExitWindowsEx(EWX_LOGOFF,0)?ok():ioerr("ExitWindowsEx");
#elif defined(CXSYS_MACOS)
  return run_argv({"osascript","-e","tell application \"System Events\" to log out"},true,10000);
#else
  std::string sid=env("XDG_SESSION_ID");
  if(!sid.empty()) return run_argv({"loginctl","terminate-session",sid},true,10000);
  return run_argv({"loginctl","terminate-user",std::to_string(getuid())},true,10000);
#endif
}
value autostart(const value* a,size_t n){
  if(n<2) return invalid("autostart: (name, command[, enable])");
  std::string name=a[0].as_str(), cmd=a[1].as_str(); bool enable=n<3||a[2].as_bool();
#if defined(CXSYS_WINDOWS)
  HKEY k; if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,nullptr,0,KEY_SET_VALUE,nullptr,&k,nullptr)!=ERROR_SUCCESS) return ioerr("RegCreateKey");
  std::wstring wn=widen(name); LSTATUS st;
  if(enable){ std::wstring wc=widen(cmd); st=RegSetValueExW(k,wn.c_str(),0,REG_SZ,reinterpret_cast<const BYTE*>(wc.c_str()),DWORD((wc.size()+1)*2)); }
  else st=RegDeleteValueW(k,wn.c_str());
  RegCloseKey(k); return st==ERROR_SUCCESS?ok():ioerr("RegSetValue/Delete");
#else
  std::string home=env("HOME",".");
#if defined(CXSYS_MACOS)
  std::string path=home+"/Library/LaunchAgents/org.cppux."+name+".plist";
  if(!enable){ std::error_code ec; fs::remove(path,ec); return ok(); }
  std::string args; for(auto& tok:split(cmd,' ')) args+="    <string>"+tok+"</string>\n";
  std::string plist="<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict>\n  <key>Label</key><string>org.cppux."+name+"</string>\n  <key>ProgramArguments</key><array>\n"+args+"  </array>\n  <key>RunAtLoad</key><true/>\n</dict></plist>\n";
  fs::create_directories(home+"/Library/LaunchAgents");
  return write_file(path,plist)?ok():errno_fail("autostart "+path);
#else
  std::string dir=home+"/.config/autostart"; std::string path=dir+"/"+name+".desktop";
  if(!enable){ std::error_code ec; fs::remove(path,ec); return ok(); }
  fs::create_directories(dir);
  std::string entry="[Desktop Entry]\nType=Application\nName="+name+"\nExec="+cmd+"\nX-GNOME-Autostart-enabled=true\n";
  return write_file(path,entry)?ok():errno_fail("autostart "+path);
#endif
#endif
}
#if defined(CXSYS_WINDOWS)
std::map<std::string,HANDLE> g_mutex;
#else
std::map<std::string,int> g_locks;
#endif
value single_instance(const std::string& name){
#if defined(CXSYS_WINDOWS)
  if(g_mutex.count(name)) return ok({{"acquired",value(true)}});
  HANDLE h=CreateMutexW(nullptr,TRUE,widen("cppux-"+name).c_str());
  bool acquired=GetLastError()!=ERROR_ALREADY_EXISTS;
  if(acquired) g_mutex[name]=h; else CloseHandle(h);
  return ok({{"acquired",value(acquired)}});
#else
  if(g_locks.count(name)) return ok({{"acquired",value(true)}});
  std::string dir=env("HOME",".")+"/.cache/cppux"; std::error_code ec; fs::create_directories(dir,ec);
  int fd=open((dir+"/"+name+".lock").c_str(),O_CREAT|O_RDWR,0600);
  if(fd<0) return errno_fail("single_instance open");
  bool acquired=flock(fd,LOCK_EX|LOCK_NB)==0;
  if(acquired) g_locks[name]=fd; else close(fd);
  return ok({{"acquired",value(acquired)}});
#endif
}
value idle(){
#if defined(CXSYS_WINDOWS)
  LASTINPUTINFO li{}; li.cbSize=sizeof li; if(!GetLastInputInfo(&li)) return ioerr("GetLastInputInfo");
  return value(double(GetTickCount()-li.dwTime)/1000.0);
#elif defined(CXSYS_MACOS)
  return value(CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState,static_cast<CGEventType>(~0u)));
#else
  std::string sid=env("XDG_SESSION_ID");
  if(sid.empty()) return unsupported("idle: no loginctl session (XDG_SESSION_ID unset)");
  auto r=run_argv({"loginctl","show-session",sid,"-p","IdleHint","-p","IdleSinceHintMonotonic","--value"},true,4000);
  if(!r.get("ok").as_bool()) return unsupported("idle: logind unavailable");
  auto lines=split(trim(r.get("stdout").as_str()),'\n');
  if(lines.size()<2) return ioerr("idle: bad logind reply");
  if(trim(lines[0])!="yes") return value(0.0);
  double hint=atof(trim(lines[1]).c_str());
  double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count()*1e6;
  return value(hint>0?(now-hint)/1e6:0.0);
#endif
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="current_user") return current_user();
  if(m=="lock") return do_lock();
  if(m=="logout") return do_logout();
  if(m=="autostart") return autostart(a,n);
  if(m=="single_instance"){ if(n<1) return invalid("single_instance: (name)"); return single_instance(a[0].as_str()); }
  if(m=="idle") return idle();
  if(m=="start") return unsupported("start: session start is owned by the display manager");
  if(m=="tray") return unsupported("tray: provided by the desktop shell (ui.toast_host)");
  return unsupported(m);
}
const char* id(){
#if defined(CXSYS_WINDOWS)
  return "Win32";
#elif defined(CXSYS_MACOS)
  return "launchd";
#else
  return "logind";
#endif
}
} // namespace
void cppux_sys_register_session(cppux::sys::facade& fx){
  fx.add({id(),[]{return true;},call,nullptr,[]{return rec({
    {"start",value(false)},{"tray",value(false)},
    {"idle",value(
#if defined(CXSYS_WINDOWS)||defined(CXSYS_MACOS)
      "native"
#else
      "logind IdleSinceHintMonotonic"
#endif
    )}});}});
}
