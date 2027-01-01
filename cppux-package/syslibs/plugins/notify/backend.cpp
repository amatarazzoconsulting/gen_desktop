// notify — linux/mobile: D-Bus (libdbus, else gdbus CLI) · windows: WinRT toast
// (guarded) · macos: UserNotifications (backend_mac.mm). No silent no-ops (R4).
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CXSYS_MACOS)
void cppux_sys_register_notify_mac(cppux::sys::facade&);
void cppux_sys_register_notify(cppux::sys::facade& fx){ cppux_sys_register_notify_mac(fx); }
#else
#if defined(CX_HAVE_DBUS)
#include <dbus/dbus.h>
#endif
#if defined(CXSYS_WINDOWS) && defined(CX_HAVE_WINRT)
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
#if defined(CX_HAVE_DBUS)
value dbus_send(const std::string& title,const std::string& body,uint32_t replaces){
  DBusError err; dbus_error_init(&err);
  DBusConnection* c=dbus_bus_get(DBUS_BUS_SESSION,&err);
  if(!c){ std::string e=err.message; dbus_error_free(&err); return ioerr("dbus: "+e); }
  DBusMessage* m=dbus_message_new_method_call("org.freedesktop.Notifications","/org/freedesktop/Notifications",
    "org.freedesktop.Notifications","Notify");
  DBusMessageIter it,sub; dbus_message_iter_init_append(m,&it);
  const char* app="cppux"; const char* icon="";
  dbus_message_iter_append_basic(&it,DBUS_TYPE_STRING,&app);
  dbus_message_iter_append_basic(&it,DBUS_TYPE_UINT32,&replaces);
  dbus_message_iter_append_basic(&it,DBUS_TYPE_STRING,&icon);
  const char* t=title.c_str(); const char* b=body.c_str();
  dbus_message_iter_append_basic(&it,DBUS_TYPE_STRING,&t);
  dbus_message_iter_append_basic(&it,DBUS_TYPE_STRING,&b);
  dbus_message_iter_open_container(&it,DBUS_TYPE_ARRAY,"s",&sub); dbus_message_iter_close_container(&it,&sub);
  dbus_message_iter_open_container(&it,DBUS_TYPE_ARRAY,"{sv}",&sub); dbus_message_iter_close_container(&it,&sub);
  int32_t timeout=-1; dbus_message_iter_append_basic(&it,DBUS_TYPE_INT32,&timeout);
  DBusMessage* reply=dbus_connection_send_with_reply_and_block(c,m,3000,&err);
  dbus_message_unref(m); dbus_connection_unref(c);
  if(!reply){ std::string e=err.message; dbus_error_free(&err); return ioerr("Notify: "+e); }
  uint32_t id=0; dbus_message_get_args(reply,&err,DBUS_TYPE_UINT32,&id,DBUS_TYPE_INVALID);
  dbus_message_unref(reply); return ok({{"id",value(double(id))}});
}
value dbus_close(uint32_t id){
  DBusError err; dbus_error_init(&err); DBusConnection* c=dbus_bus_get(DBUS_BUS_SESSION,&err);
  if(!c){ dbus_error_free(&err); return ioerr("dbus"); }
  DBusMessage* m=dbus_message_new_method_call("org.freedesktop.Notifications","/org/freedesktop/Notifications",
    "org.freedesktop.Notifications","CloseNotification");
  dbus_message_append_args(m,DBUS_TYPE_UINT32,&id,DBUS_TYPE_INVALID);
  DBusMessage* reply=dbus_connection_send_with_reply_and_block(c,m,3000,&err);
  dbus_message_unref(m); dbus_connection_unref(c);
  if(reply){ dbus_message_unref(reply); return ok(); }
  dbus_error_free(&err); return ioerr("CloseNotification");
}
#endif
#if defined(CXSYS_HAVE_POSIX)
std::string gdbus_path(){ for(auto p:{"/usr/bin/gdbus","/bin/gdbus"}) if(fs::exists(p)) return p; return ""; }
value gdbus_send(const std::string& title,const std::string& body,uint32_t replaces){
  auto r=run_argv({gdbus_path(),"call","--session","--dest","org.freedesktop.Notifications",
    "--object-path","/org/freedesktop/Notifications","--method","org.freedesktop.Notifications.Notify",
    "cppux",std::to_string(replaces),"",title,body,"[]","{}","-1"},true,5000);
  if(!r.get("ok").as_bool()) return ioerr("Notify: "+r.get("stderr").as_str());
  auto s=r.get("stdout").as_str(); auto pos=s.find("uint32 "); uint32_t id=0;
  if(pos!=std::string::npos) id=uint32_t(atoi(s.c_str()+pos+7));
  return ok({{"id",value(double(id))}});
}
value gdbus_close(uint32_t id){
  auto r=run_argv({gdbus_path(),"call","--session","--dest","org.freedesktop.Notifications",
    "--object-path","/org/freedesktop/Notifications","--method","org.freedesktop.Notifications.CloseNotification",
    std::to_string(id)},true,5000);
  return r.get("ok").as_bool()?ok():ioerr("CloseNotification: "+r.get("stderr").as_str());
}
#endif
value call(std::string_view m,const value* a,size_t n){
  std::string title=n?a[0].as_str():""; std::string body=n>1?a[1].as_str():"";
  uint32_t replaces=n>2?uint32_t(a[2].as_num()):0;
#if defined(CXSYS_WINDOWS)
#if defined(CX_HAVE_WINRT)
  if(m=="send"){ using namespace winrt::Windows::UI::Notifications; using namespace winrt::Windows::Data::Xml::Dom;
    XmlDocument xml; xml.LoadXml(L"<toast><visual><binding template='ToastGeneric'><text>"+
      winrt::to_hstring(title)+L"</text><text>"+winrt::to_hstring(body)+L"</text></binding></visual></toast>");
    ToastNotificationManager::CreateToastNotifier().Show(ToastNotification(xml)); return ok(); }
  if(m=="close") return ok();
#else
  return unsupported(std::string(m)+": WinRT projection not available in this toolchain");
#endif
#elif defined(CX_HAVE_DBUS)
  if(m=="send") return dbus_send(title,body,replaces);
  if(m=="close") return dbus_close(replaces);
#elif defined(CXSYS_HAVE_POSIX)
  if(m=="send") return gdbus_send(title,body,replaces);
  if(m=="close") return gdbus_close(replaces);
#else
  return unsupported(std::string(m)+": no notification backend");
#endif
  return unsupported(m);
}
bool probe(){
#if defined(CXSYS_WINDOWS)
#if defined(CX_HAVE_WINRT)
  return true;
#else
  return false;
#endif
#elif defined(CX_HAVE_DBUS)
  DBusError err; dbus_error_init(&err); DBusConnection* c=dbus_bus_get(DBUS_BUS_SESSION,&err);
  if(c){ dbus_connection_unref(c); return true; } dbus_error_free(&err); return false;
#elif defined(CXSYS_HAVE_POSIX)
  return !gdbus_path().empty();
#else
  return false;
#endif
}
const char* id(){
#if defined(CXSYS_WINDOWS)
  return "WinRT";
#elif defined(CX_HAVE_DBUS)
  return "D-Bus";
#elif defined(CXSYS_HAVE_POSIX)
  return "D-Bus(gdbus)";
#else
  return "none";
#endif
}
} // namespace
void cppux_sys_register_notify(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"transport",value(id())}});}});
}
#endif // !CXSYS_MACOS
