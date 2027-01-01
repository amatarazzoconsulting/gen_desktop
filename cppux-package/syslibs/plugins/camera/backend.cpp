// camera — linux/mobile: V4L2 mmap capture · macOS: AVFoundation · Windows: Media Foundation.
// open/frame need the `camera` grant. `available` is the universal probe (deduped).
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CXSYS_MACOS)
void cppux_sys_register_camera_mac(cppux::sys::facade&);
void cppux_sys_register_camera(cppux::sys::facade& fx){ cppux_sys_register_camera_mac(fx); }
#elif defined(CXSYS_WINDOWS)
void cppux_sys_register_camera_win(cppux::sys::facade&);
void cppux_sys_register_camera(cppux::sys::facade& fx){ cppux_sys_register_camera_win(fx); }
#elif defined(CXSYS_HAVE_POSIX)
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
struct buf{ void* start; size_t len; };
struct cam{ int fd=-1; std::vector<buf> bufs; int w=0,h=0; bool streaming=false;
  ~cam(){ if(fd<0) return; if(streaming){ v4l2_buf_type t=V4L2_BUF_TYPE_VIDEO_CAPTURE; ioctl(fd,VIDIOC_STREAMOFF,&t); }
    for(auto& b:bufs) if(b.start&&b.start!=MAP_FAILED) munmap(b.start,b.len); close(fd); } };
cam* H(const value& v){ return v.is_handle()?static_cast<cam*>(v.handle_ptr().get()):nullptr; }
std::vector<std::string> video_nodes(){ std::vector<std::string> out; std::error_code ec;
  for(auto& e:fs::directory_iterator("/dev",ec)) if(starts(e.path().filename().string(),"video")) out.push_back(e.path().string());
  return out; }
value devices(){ value out=value::array();
  for(auto& p:video_nodes()){ int fd=open(p.c_str(),O_RDWR); if(fd<0) continue;
    v4l2_capability cap{}; if(ioctl(fd,VIDIOC_QUERYCAP,&cap)==0 && (cap.capabilities&V4L2_CAP_VIDEO_CAPTURE))
      out.push(rec({{"path",value(p)},{"name",value((const char*)cap.card)}}));
    close(fd); }
  return out; }
value do_open(const std::string& path,int w,int h){
  int fd=open(path.c_str(),O_RDWR); if(fd<0) return errno_fail("open "+path);
  v4l2_format fmt{}; fmt.type=V4L2_BUF_TYPE_VIDEO_CAPTURE;
  fmt.fmt.pix.width=w; fmt.fmt.pix.height=h; fmt.fmt.pix.pixelformat=V4L2_PIX_FMT_YUYV; fmt.fmt.pix.field=V4L2_FIELD_NONE;
  if(ioctl(fd,VIDIOC_S_FMT,&fmt)<0){ close(fd); return errno_fail("VIDIOC_S_FMT"); }
  w=fmt.fmt.pix.width; h=fmt.fmt.pix.height;
  v4l2_requestbuffers req{}; req.count=4; req.type=V4L2_BUF_TYPE_VIDEO_CAPTURE; req.memory=V4L2_MEMORY_MMAP;
  if(ioctl(fd,VIDIOC_REQBUFS,&req)<0){ close(fd); return errno_fail("VIDIOC_REQBUFS"); }
  auto c=std::make_shared<cam>(); c->fd=fd; c->w=w; c->h=h;
  for(uint32_t i=0;i<req.count;++i){ v4l2_buffer b{}; b.type=req.type; b.memory=V4L2_MEMORY_MMAP; b.index=i;
    if(ioctl(fd,VIDIOC_QUERYBUF,&b)<0){ return errno_fail("VIDIOC_QUERYBUF"); }
    void* st=mmap(nullptr,b.length,PROT_READ|PROT_WRITE,MAP_SHARED,fd,b.m.offset);
    c->bufs.push_back({st,b.length});
    if(ioctl(fd,VIDIOC_QBUF,&b)<0) return errno_fail("VIDIOC_QBUF"); }
  v4l2_buf_type t=V4L2_BUF_TYPE_VIDEO_CAPTURE;
  if(ioctl(fd,VIDIOC_STREAMON,&t)<0) return errno_fail("VIDIOC_STREAMON");
  c->streaming=true; return ok({{"handle",value::box(c)},{"width",value(double(w))},{"height",value(double(h))}});
}
value frame(cam* c){ v4l2_buffer b{}; b.type=V4L2_BUF_TYPE_VIDEO_CAPTURE; b.memory=V4L2_MEMORY_MMAP;
  if(ioctl(c->fd,VIDIOC_DQBUF,&b)<0) return errno_fail("VIDIOC_DQBUF");
  auto* yuyv=(const uint8_t*)c->bufs[b.index].start; int w=c->w,h=c->h;
  std::vector<uint8_t> rgba(size_t(w*h)*4);
  auto clamp=[](int v){ return v<0?0:v>255?255:v; };
  for(int y=0;y<h;++y) for(int x=0;x<w;x+=2){ size_t i=(size_t(y*w)+x)*2;
    int Y0=yuyv[i],U=yuyv[i+1],Y1=yuyv[i+2],V=yuyv[i+3];
    for(int k=0;k<2;++k){ int Y=k?Y1:Y0; int C=Y-16,D=U-128,E=V-128;
      int R=clamp((298*C+409*E+128)>>8),G=clamp((298*C-100*D-208*E+128)>>8),B=clamp((298*C+516*D+128)>>8);
      size_t o=(size_t(y*w)+x+k)*4; rgba[o]=uint8_t(R);rgba[o+1]=uint8_t(G);rgba[o+2]=uint8_t(B);rgba[o+3]=255; } }
  value arr=value::array(); for(auto v:rgba) arr.push(value(double(v)));
  ioctl(c->fd,VIDIOC_QBUF,&b);
  return rec({{"width",value(double(w))},{"height",value(double(h))},{"data",arr}});
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="devices") return devices();
  if(m=="open"){ if(!granted("camera")) return require_grant("camera",m);
    if(n<1) return invalid("open: (path[, w, h])");
    int w=n>1?int(a[1].as_num(640)):640, h=n>2?int(a[2].as_num(480)):480;
    return do_open(a[0].as_str(),w,h); }
  if(m=="frame"){ if(!granted("camera")) return require_grant("camera",m);
    if(n<1) return invalid("frame: (handle)"); cam* c=H(a[0]); if(!c) return invalid("frame: bad handle");
    return frame(c); }
  if(m=="close"){ if(n<1) return invalid("close: (handle)"); cam* c=H(a[0]); if(!c) return ok();
    if(c->fd>=0){ if(c->streaming){ v4l2_buf_type t=V4L2_BUF_TYPE_VIDEO_CAPTURE; ioctl(c->fd,VIDIOC_STREAMOFF,&t); c->streaming=false; }
      for(auto& b:c->bufs) if(b.start&&b.start!=MAP_FAILED){ munmap(b.start,b.len); b.start=nullptr; }
      close(c->fd); c->fd=-1; }
    return ok(); }
  return unsupported(m);
}
bool probe(){ for(auto& p:video_nodes()){ int fd=open(p.c_str(),O_RDWR); if(fd<0) continue;
    v4l2_capability cap{}; bool okc=ioctl(fd,VIDIOC_QUERYCAP,&cap)==0&&(cap.capabilities&V4L2_CAP_VIDEO_CAPTURE); close(fd); if(okc) return true; }
  return false; }
const char* id(){ return "V4L2"; }
} // namespace
void cppux_sys_register_camera(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"grant",value(granted("camera"))},{"format",value("YUYV->RGBA")}});}});
}
#else
void cppux_sys_register_camera(cppux::sys::facade& fx){ (void)fx; }  // MediaFoundation pending
#endif
