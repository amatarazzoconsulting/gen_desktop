// fs — std::filesystem core everywhere; watch: inotify (linux/mobile),
// ReadDirectoryChangesW (windows), FSEvents (macos). Writes need the fs.write grant.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#elif defined(CXSYS_MACOS)
#include <CoreServices/CoreServices.h>
#include <pwd.h>
#include <unistd.h>
#else
#include <sys/inotify.h>
#include <poll.h>
#include <unistd.h>
#include <pwd.h>
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
value ec_fail(const std::error_code& ec,const std::string& w){
  if(ec==std::errc::no_such_file_or_directory||ec==std::errc::not_a_directory) return notfound(w+": "+ec.message());
  if(ec==std::errc::permission_denied) return denied(w+": "+ec.message());
  return ioerr(w+": "+ec.message());
}
std::string P(const value* a,size_t n,size_t i=0){ return i<n?a[i].as_str():""; }
struct watch_box{
  std::atomic<bool> cancel{false}; std::thread th;
#if defined(CXSYS_WINDOWS)
  HANDLE dir=INVALID_HANDLE_VALUE;
  HANDLE event=nullptr;
#elif defined(CXSYS_MACOS)
  FSEventStreamRef stream=nullptr;
#else
  int fd=-1;
#endif
  ~watch_box(){ cancel=true;
#if defined(CXSYS_WINDOWS)
    if(dir!=INVALID_HANDLE_VALUE) CancelIoEx(dir,nullptr);
#endif
    if(th.joinable()) th.join();
#if defined(CXSYS_WINDOWS)
    if(event) CloseHandle(event);
    if(dir!=INVALID_HANDLE_VALUE) CloseHandle(dir);
#elif defined(CXSYS_MACOS)
    if(stream){FSEventStreamInvalidate(stream);FSEventStreamRelease(stream);}
#else
    if(fd>=0) close(fd);
#endif
  }
};
value do_watch(const std::string& path,event_sink fn){
  auto box=std::make_shared<watch_box>();
#if defined(CXSYS_WINDOWS)
  box->dir=CreateFileW(widen(path).c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
    nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
  if(box->dir==INVALID_HANDLE_VALUE) return ioerr("watch: CreateFile "+path);
  box->event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  if(!box->event) return ioerr("watch: CreateEvent");
  box->th=std::thread([watch=box.get(),path,fn]{
    alignas(DWORD) char buf[4096];
    OVERLAPPED ov{};
    ov.hEvent=watch->event;
    while(!watch->cancel){
      ResetEvent(ov.hEvent);
      const BOOL requested=ReadDirectoryChangesW(
        watch->dir,buf,sizeof buf,TRUE,
        FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|
        FILE_NOTIFY_CHANGE_LAST_WRITE|FILE_NOTIFY_CHANGE_SIZE,
        nullptr,&ov,nullptr);
      if(!requested&&GetLastError()!=ERROR_IO_PENDING) break;
      DWORD wait=WAIT_TIMEOUT;
      while(wait==WAIT_TIMEOUT&&!watch->cancel) wait=WaitForSingleObject(ov.hEvent,200);
      if(watch->cancel){
        CancelIoEx(watch->dir,&ov);
        WaitForSingleObject(ov.hEvent,INFINITE);
        break;
      }
      if(wait!=WAIT_OBJECT_0) break;
      DWORD got=0;
      if(!GetOverlappedResult(watch->dir,&ov,&got,FALSE)){
        const DWORD error=GetLastError();
        if(error==ERROR_NOTIFY_ENUM_DIR){
          fn(rec({{"event",value("rescan")},{"path",value(path)}}));
          continue;
        }
        if(error==ERROR_OPERATION_ABORTED&&watch->cancel) break;
        break;
      }
      auto* ni=reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buf);
      for(;;){
        std::string name=narrow(std::wstring(ni->FileName,ni->FileNameLength/2));
        const char* event=ni->Action==FILE_ACTION_ADDED?"create":
          ni->Action==FILE_ACTION_REMOVED?"delete":
          ni->Action==FILE_ACTION_MODIFIED?"modify":"rename";
        fn(rec({{"event",value(event)},{"path",value(path+"\\"+name)}}));
        if(!ni->NextEntryOffset) break;
        ni=reinterpret_cast<FILE_NOTIFY_INFORMATION*>(
          reinterpret_cast<char*>(ni)+ni->NextEntryOffset);
      }
    }
  });
#elif defined(CXSYS_MACOS)
  CFStringRef cfpath=CFStringCreateWithCString(nullptr,path.c_str(),kCFStringEncodingUTF8);
  CFArrayRef paths=CFArrayCreate(nullptr,(const void**)&cfpath,1,&kCFTypeArrayCallBacks);
  auto* fnheap=new event_sink(fn);
  FSEventStreamContext ctx{0,fnheap,nullptr,[](const void* p){
    delete static_cast<const event_sink*>(p);
  },nullptr};
  box->stream=FSEventStreamCreate(nullptr,[](ConstFSEventStreamRef,void* info,size_t num,void* paths_,const FSEventStreamEventFlags*,const FSEventStreamEventId*){
      auto* sink=static_cast<event_sink*>(info); char** ps=static_cast<char**>(paths_);
      for(size_t i=0;i<num;++i)(*sink)(rec({{"event",value("modify")},{"path",value(ps[i])}})); },
    &ctx,paths,kFSEventStreamEventIdSinceNow,0.2,kFSEventStreamCreateFlagNone);
  CFRelease(paths); CFRelease(cfpath);
  if(!box->stream) return ioerr("watch: FSEventStreamCreate");
  box->th=std::thread([watch=box.get()]{ auto* loop=CFRunLoopGetCurrent();
    FSEventStreamScheduleWithRunLoop(watch->stream,loop,kCFRunLoopDefaultMode);
    if(!FSEventStreamStart(watch->stream)) return;
    while(!watch->cancel) CFRunLoopRunInMode(kCFRunLoopDefaultMode,0.2,true);
    FSEventStreamStop(watch->stream); });
#else
  box->fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
  if(box->fd<0) return errno_fail("inotify_init1");
  if(inotify_add_watch(box->fd,path.c_str(),IN_CREATE|IN_DELETE|IN_MODIFY|IN_MOVED_FROM|IN_MOVED_TO|IN_CLOSE_WRITE)<0){
    close(box->fd); box->fd=-1; return errno_fail("inotify_add_watch "+path); }
  box->th=std::thread([watch=box.get(),path,fn]{ alignas(inotify_event) char buf[4096];
    while(!watch->cancel){ pollfd pf{watch->fd,POLLIN,0}; int pr=poll(&pf,1,200); if(pr<=0) continue;
      ssize_t k=read(watch->fd,buf,sizeof buf); if(k<=0) continue;
      for(char* p=buf;p<buf+k;){ auto* ev=reinterpret_cast<inotify_event*>(p);
        const char* name=ev->mask&IN_CREATE?"create":ev->mask&(IN_DELETE|IN_MOVED_FROM)?"delete":ev->mask&IN_MOVED_TO?"rename":"modify";
        fn(rec({{"event",value(name)},{"path",value(path+"/"+(ev->len?ev->name:""))}}));
        p+=sizeof(inotify_event)+ev->len; } } });
#endif
  return ok({{"handle",value::box(box)}});
}
value call(std::string_view m,const value* a,size_t n){
  std::error_code ec;
  if(m=="home"){
#if defined(CXSYS_WINDOWS)
    return value(env("USERPROFILE","C:\\"));
#else
    const char* h=std::getenv("HOME"); if(h&&*h) return value(h);
    if(passwd* pw=getpwuid(getuid())) return value(pw->pw_dir); return value("/");
#endif
  }
  if(m=="temp_dir"){ auto p=fs::temp_directory_path(ec); return ec?ec_fail(ec,"temp_dir"):value(p.string()); }
  if(m=="volumes"){ value out=value::array();
#if defined(CXSYS_WINDOWS)
    wchar_t buf[512]; GetLogicalDriveStringsW(512,buf);
    for(wchar_t* p=buf;*p;p+=wcslen(p)+1) out.push(value(narrow(p)));
#elif defined(CXSYS_MACOS)
    out.push(value("/")); for(auto& e:fs::directory_iterator("/Volumes",ec)) out.push(value(e.path().string()));
#else
    std::string mounts; read_file("/proc/mounts",mounts);
    for(auto& line:split(mounts,'\n')){ auto f=split(line,' '); if(f.size()>=2&&starts(f[0],"/dev/")) out.push(value(f[1])); }
#endif
    return out; }
  if(m=="usage"){ auto sp=fs::space(P(a,n),ec); if(ec) return ec_fail(ec,"usage "+P(a,n));
    return rec({{"capacity",value(double(sp.capacity))},{"free",value(double(sp.free))},{"available",value(double(sp.available))}}); }
  if(m=="exists") return value(fs::exists(P(a,n),ec));
  if(m=="stat"){ std::string p=P(a,n); auto st=fs::status(p,ec); if(ec) return ec_fail(ec,"stat "+p);
    bool ex=fs::exists(st),dir=fs::is_directory(st); auto sz=ex&&!dir?fs::file_size(p,ec):0;
    auto mt=ex?fs::last_write_time(p,ec):fs::file_time_type{};
    double mtime=std::chrono::duration<double>(mt.time_since_epoch()).count();
    return rec({{"exists",value(ex)},{"dir",value(dir)},{"size",value(double(sz))},{"mtime",value(mtime)}}); }
  if(m=="list"){ std::string p=P(a,n); value out=value::array(); fs::directory_iterator it(p,ec),end;
    if(ec) return ec_fail(ec,"list "+p);
    for(;it!=end;it.increment(ec)){ if(ec) return ec_fail(ec,"list "+p);
      out.push(rec({{"name",value(it->path().filename().string())},{"dir",value(it->is_directory())}})); }
    return out; }
  if(m=="read_text"){ std::string s; if(!read_file(P(a,n),s)) return errno_fail("read_text "+P(a,n)); return value(s); }
  if(m=="read_bytes"){ std::string s; if(!read_file(P(a,n),s)) return errno_fail("read_bytes "+P(a,n));
    value out=value::array(); for(unsigned char c:s) out.push(value(double(c))); return out; }
  if(m=="write_text"||m=="write_bytes"){ if(!granted("fs.write")) return require_grant("fs.write",m);
    if(n<2) return invalid(std::string(m)+": (path, data)"); std::string data;
    if(m=="write_bytes"){ for(auto& e:a[1].as_arr()) data+=char(int(e.as_num())&0xFF); } else data=a[1].as_str();
    if(!write_file(P(a,n),data)) return errno_fail(std::string(m)+" "+P(a,n));
    return ok({{"written",value(double(data.size()))}}); }
  if(m=="mkdir"){ if(!granted("fs.write")) return require_grant("fs.write",m);
    fs::create_directories(P(a,n),ec); return ec?ec_fail(ec,"mkdir "+P(a,n)):ok(); }
  if(m=="remove"){ if(!granted("fs.write")) return require_grant("fs.write",m);
    bool rec=n>1&&a[1].as_bool(); auto removed=rec?fs::remove_all(P(a,n),ec):fs::remove(P(a,n),ec);
    return ec?ec_fail(ec,"remove "+P(a,n)):ok({{"removed",value(double(removed))}}); }
  if(m=="rename"){ if(!granted("fs.write")) return require_grant("fs.write",m);
    if(n<2) return invalid("rename: (from, to)"); fs::rename(P(a,n,0),P(a,n,1),ec); return ec?ec_fail(ec,"rename"):ok(); }
  if(m=="copy"){ if(!granted("fs.write")) return require_grant("fs.write",m);
    if(n<2) return invalid("copy: (from, to[, overwrite])");
    auto opt=(n>2&&a[2].as_bool())?fs::copy_options::overwrite_existing:fs::copy_options::none;
    fs::copy(P(a,n,0),P(a,n,1),opt|fs::copy_options::recursive,ec); return ec?ec_fail(ec,"copy"):ok(); }
  if(m=="watch"){ if(n<2) return invalid("watch: (path, callback_handle)");
    auto* sink=as_sink(a[1]); if(!sink) return invalid("watch: callback handle required");
    return do_watch(P(a,n),*sink); }
  return unsupported(m);
}
const char* backend_id(){
#if defined(CXSYS_WINDOWS)
  return "RDCW";
#elif defined(CXSYS_MACOS)
  return "FSEvents";
#else
  return "inotify";
#endif
}
} // namespace
void cppux_sys_register_fs(cppux::sys::facade& fx){
  fx.add({backend_id(),[]{return true;},call,nullptr,[]{return rec({{"watch",value(backend_id())},{"write_grant",value(granted("fs.write"))}});}});
}
