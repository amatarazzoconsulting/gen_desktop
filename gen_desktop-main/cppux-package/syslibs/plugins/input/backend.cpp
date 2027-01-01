// input — linux/mobile: /proc enumeration (+X11 warp) · windows: RawInput · macos: IOKit HID.
// gestures / pointer_enable need a compositor/libinput event stream -> typed pending.
#include <cppux/abi/syslib.hpp>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#elif defined(CXSYS_MACOS)
#include <IOKit/hid/IOHIDManager.h>
#include <Carbon/Carbon.h>
#include <CoreGraphics/CoreGraphics.h>
#else
#include <unistd.h>
#endif
#if defined(CX_HAVE_X11)
#include <X11/Xlib.h>
#endif
using namespace cppux::abi; using namespace cppux::sys;
namespace {
value devices(){
#if defined(CXSYS_WINDOWS)
  value out=value::array(); UINT n=0; GetRawInputDeviceList(nullptr,&n,sizeof(RAWINPUTDEVICELIST));
  std::vector<RAWINPUTDEVICELIST> list(n); GetRawInputDeviceList(list.data(),&n,sizeof(RAWINPUTDEVICELIST));
  for(auto& d:list){ wchar_t name[256]; UINT sz=256;
    GetRawInputDeviceInfoW(d.hDevice,RIDI_DEVICENAME,name,&sz);
    const char* t=d.dwType==RIM_TYPEMOUSE?"mouse":d.dwType==RIM_TYPEKEYBOARD?"keyboard":"hid";
    out.push(rec({{"type",value(t)},{"name",value(narrow(std::wstring(name,sz?sz-1:0)))}})); }
  return out;
#elif defined(CXSYS_MACOS)
  value out=value::array(); IOHIDManagerRef mgr=IOHIDManagerCreate(kCFAllocatorDefault,kIOHIDOptionsTypeNone);
  IOHIDManagerSetDeviceMatching(mgr,nullptr); IOHIDManagerOpen(mgr,kIOHIDOptionsTypeNone);
  CFSetRef set=IOHIDManagerCopyDevices(mgr);
  if(set){ CFIndex n=CFSetGetCount(set); std::vector<const void*> vals(n); CFSetGetValues(set,vals.data());
    for(CFIndex i=0;i<n;++i){ IOHIDDeviceRef dev=(IOHIDDeviceRef)vals[i];
      CFStringRef prod=(CFStringRef)IOHIDDeviceGetProperty(dev,CFSTR(kIOHIDProductKey));
      char name[256]={0}; if(prod) CFStringGetCString(prod,name,sizeof name,kCFStringEncodingUTF8);
      out.push(rec({{"name",value(name)}})); }
    CFRelease(set); }
  CFRelease(mgr); return out;
#else
  std::string s; if(!read_file("/proc/bus/input/devices",s)) return ioerr("read /proc/bus/input/devices");
  value out=value::array(); std::string name,handlers;
  for(auto& line:split(s,'\n')){
    if(starts(line,"N: Name=")){ name=line.substr(8); if(name.size()>=2&&name.front()=='"') name=name.substr(1,name.size()-2); }
    else if(starts(line,"H: Handlers=")) handlers=line.substr(12);
    else if(line.empty()&&!name.empty()){ out.push(rec({{"name",value(name)},{"handlers",value(trim(handlers))}})); name.clear(); handlers.clear(); }
  }
  if(!name.empty()) out.push(rec({{"name",value(name)},{"handlers",value(trim(handlers))}}));
  return out;
#endif
}
value keyboard_layout(){
#if defined(CXSYS_WINDOWS)
  wchar_t buf[KL_NAMELENGTH]; GetKeyboardLayoutNameW(buf); return value(narrow(buf));
#elif defined(CXSYS_MACOS)
  TISInputSourceRef src=TISCopyCurrentKeyboardLayoutInputSource();
  CFStringRef id=(CFStringRef)TISGetInputSourceProperty(src,kTISPropertyInputSourceID);
  char b[256]={0}; if(id) CFStringGetCString(id,b,sizeof b,kCFStringEncodingUTF8);
  CFRelease(src); return value(b);
#else
  auto r=run_argv({"setxkbmap","-query"},true,3000);
  if(r.get("ok").as_bool()) for(auto& line:split(r.get("stdout").as_str(),'\n'))
    if(starts(line,"layout:")) return value(trim(line.substr(7)));
  std::string l=env("XKB_DEFAULT_LAYOUT"); if(!l.empty()) return value(l);
  return unsupported("keyboard_layout: no X11/setxkbmap");
#endif
}
value pointer_warp(double x,double y){
#if defined(CXSYS_WINDOWS)
  return SetCursorPos(int(x),int(y))?ok():ioerr("SetCursorPos");
#elif defined(CXSYS_MACOS)
  CGWarpMouseCursorPosition(CGPointMake(x,y)); CGAssociateMouseAndMouseCursorPosition(true); return cppux::sys::ok();
#elif defined(CX_HAVE_X11)
  Display* d=XOpenDisplay(nullptr); if(!d) return ioerr("XOpenDisplay");
  XWarpPointer(d,None,DefaultRootWindow(d),0,0,0,0,int(x),int(y)); XFlush(d); XCloseDisplay(d); return ok();
#else
  return unsupported("pointer_warp: no X11 backend built");
#endif
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="devices") return devices();
  if(m=="keyboard_layout") return keyboard_layout();
  if(m=="pointer_warp"){ if(n<2) return invalid("pointer_warp: (x, y)"); return pointer_warp(a[0].as_num(),a[1].as_num()); }
  if(m=="gestures") return unsupported("gestures: compositor/libinput gesture stream not wired");
  if(m=="pointer_enable") return unsupported("pointer_enable: libinput sendevents not wired");
  return unsupported(m);
}
bool probe(){
#if defined(CXSYS_WINDOWS)||defined(CXSYS_MACOS)
  return true;
#else
  std::string s; return read_file("/proc/bus/input/devices",s);
#endif
}
const char* id(){
#if defined(CXSYS_WINDOWS)
  return "RawInput";
#elif defined(CXSYS_MACOS)
  return "IOKit HID";
#else
  return "procfs/libinput";
#endif
}
} // namespace
void cppux_sys_register_input(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"gestures",value(false)},{"pointer_enable",value(false)},
    {"pointer_warp",value(
#if defined(CXSYS_WINDOWS)||defined(CXSYS_MACOS)||defined(CX_HAVE_X11)
      true
#else
      false
#endif
    )}});}});
}
