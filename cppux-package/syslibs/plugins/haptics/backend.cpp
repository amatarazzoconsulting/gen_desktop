// haptics — linux/mobile: evdev FF rumble · windows: XInput gamepad rumble ·
// macos: CoreHaptics (backend_mac.mm). `available` is the universal probe (deduped).
#include <cppux/abi/syslib.hpp>
#include <thread>
#include <atomic>
#if defined(CXSYS_MACOS)
void cppux_sys_register_haptics_mac(cppux::sys::facade&);
void cppux_sys_register_haptics(cppux::sys::facade& fx){ cppux_sys_register_haptics_mac(fx); }
#else
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#include <xinput.h>
#elif defined(CXSYS_HAVE_POSIX)
#include <linux/input.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#endif
using namespace cppux::abi; using namespace cppux::sys;
namespace {
#if defined(CXSYS_WINDOWS)
bool pad_connected(){ XINPUT_STATE st; return XInputGetState(0,&st)==ERROR_SUCCESS; }
value rumble(double strong,double weak,int ms){
  XINPUT_VIBRATION v{}; v.wLeftMotorSpeed=WORD(strong*65535); v.wRightMotorSpeed=WORD(weak*65535);
  if(XInputSetState(0,&v)!=ERROR_SUCCESS) return ioerr("XInputSetState");
  std::thread([ms]{ std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    XINPUT_VIBRATION off{}; XInputSetState(0,&off); }).detach();
  return ok();
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="tap") return rumble(0.0,0.5,60);
  if(m=="impact"){ double s=n?a[0].as_num(0.8):0.8; return rumble(s,s,120); }
  if(m=="pattern"){ if(n<1||!a[0].is_arr()) return invalid("pattern: [{strong,weak,ms},...]");
    for(auto& step:a[0].as_arr()){ rumble(step.get("strong").as_num(0.5),step.get("weak").as_num(0.5),int(step.get("ms").as_num(100)));
      std::this_thread::sleep_for(std::chrono::milliseconds(int(step.get("ms").as_num(100)))); }
    return ok(); }
  if(m=="cancel"){ XINPUT_VIBRATION off{}; XInputSetState(0,&off); return ok(); }
  return unsupported(m);
}
bool probe(){ return pad_connected(); }
const char* id(){ return "XInput rumble"; }
#elif defined(CXSYS_HAVE_POSIX)
int ff_fd=-1; int ff_effect_id=-1;
int find_ff(){ if(ff_fd>=0) return ff_fd;
  DIR* d=opendir("/dev/input"); if(!d) return -1;
  while(dirent* e=readdir(d)){ if(!starts(e->d_name,"event")) continue;
    std::string p=std::string("/dev/input/")+e->d_name; int fd=open(p.c_str(),O_RDWR);
    if(fd<0) continue;
    unsigned long ff_bits[FF_MAX/8/sizeof(unsigned long)+1]={0};
    if(ioctl(fd,EVIOCGBIT(EV_FF,sizeof ff_bits),ff_bits)>=0 && (ff_bits[FF_RUMBLE/8/sizeof(unsigned long)]&(1UL<<(FF_RUMBLE%(8*sizeof(unsigned long)))))){
      ff_fd=fd; closedir(d); return fd; }
    close(fd); }
  closedir(d); return -1; }
value play(double strong,double weak,int ms){
  int fd=find_ff(); if(fd<0) return ioerr("no FF rumble device");
  ff_effect eff{}; eff.type=FF_RUMBLE; eff.id=-1;
  eff.u.rumble.strong_magnitude=uint16_t(strong*65535); eff.u.rumble.weak_magnitude=uint16_t(weak*65535);
  eff.replay.length=ms; eff.replay.delay=0;
  if(ioctl(fd,EVIOCSFF,&eff)<0) return errno_fail("EVIOCSFF");
  input_event ev{}; ev.type=EV_FF; ev.code=eff.id; ev.value=1;
  if(write(fd,&ev,sizeof ev)<0) return errno_fail("play");
  ff_effect_id=eff.id; return ok();
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="tap") return play(0.0,0.5,60);
  if(m=="impact"){ double s=n?a[0].as_num(0.8):0.8; return play(s,s,120); }
  if(m=="pattern"){ if(n<1||!a[0].is_arr()) return invalid("pattern: [{strong,weak,ms},...]");
    for(auto& step:a[0].as_arr()){ play(step.get("strong").as_num(0.5),step.get("weak").as_num(0.5),int(step.get("ms").as_num(100)));
      std::this_thread::sleep_for(std::chrono::milliseconds(int(step.get("ms").as_num(100)))); }
    return ok(); }
  if(m=="cancel"){ int fd=find_ff(); if(fd<0) return ok();
    if(ff_effect_id>=0){ input_event ev{}; ev.type=EV_FF; ev.code=ff_effect_id; ev.value=0; write(fd,&ev,sizeof ev);
      ioctl(fd,EVIOCRMFF,ff_effect_id); ff_effect_id=-1; }
    return ok(); }
  return unsupported(m);
}
bool probe(){ return find_ff()>=0; }
const char* id(){ return "evdev ff"; }
#else
value call(std::string_view m,const value*,size_t){ return unsupported(std::string(m)+": no haptics backend"); }
bool probe(){ return false; }
const char* id(){ return "none"; }
#endif
} // namespace
void cppux_sys_register_haptics(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"backend",value(id())}});}});
}
#endif // !CXSYS_MACOS
