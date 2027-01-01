// clipboard — windows: OLE/Win32 · macos: NSPasteboard (backend_mac.mm) ·
// linux: X11 selection backend (wl-data-device pending). Honest probe: no display -> unavailable.
#include <cppux/abi/syslib.hpp>
#include <thread>
#include <atomic>
#if defined(CXSYS_MACOS)
void cppux_sys_register_clipboard_mac(cppux::sys::facade&);
void cppux_sys_register_clipboard(cppux::sys::facade& fx){ cppux_sys_register_clipboard_mac(fx); }
#else
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#elif defined(CX_HAVE_X11)
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#endif
using namespace cppux::abi; using namespace cppux::sys;
namespace {
#if defined(CXSYS_WINDOWS)
value read_text(){ if(!OpenClipboard(nullptr)) return ioerr("OpenClipboard");
  HANDLE h=GetClipboardData(CF_UNICODETEXT); value r;
  if(h){ wchar_t* p=(wchar_t*)GlobalLock(h); if(p){ r=value(narrow(p)); GlobalUnlock(h); } }
  else r=notfound("clipboard text"); CloseClipboard(); return r; }
value write_text(const std::string& s){ if(!OpenClipboard(nullptr)) return ioerr("OpenClipboard");
  EmptyClipboard(); std::wstring w=widen(s); HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE,(w.size()+1)*2);
  if(!h){ CloseClipboard(); return ioerr("GlobalAlloc"); }
  memcpy(GlobalLock(h),w.c_str(),(w.size()+1)*2); GlobalUnlock(h);
  SetClipboardData(CF_UNICODETEXT,h); CloseClipboard(); return ok(); }
value formats(){ if(!OpenClipboard(nullptr)) return ioerr("OpenClipboard"); value out=value::array();
  UINT f=0; while((f=EnumClipboardFormats(f))!=0){ char name[128];
    if(GetClipboardFormatNameA(f,name,sizeof name)) out.push(value(name));
    else out.push(value(f==CF_UNICODETEXT?"text":f==CF_DIB?"image":std::to_string(f))); }
  CloseClipboard(); return out; }
value read_image(){ if(!OpenClipboard(nullptr)) return ioerr("OpenClipboard");
  HANDLE h=GetClipboardData(CF_DIB); if(!h){ CloseClipboard(); return notfound("clipboard image"); }
  auto* bi=(BITMAPINFO*)GlobalLock(h); value r;
  if(bi&&bi->bmiHeader.biBitCount==32&&bi->bmiHeader.biCompression==BI_RGB){
    int w=bi->bmiHeader.biWidth, hh=abs(bi->bmiHeader.biHeight); bool topdown=bi->bmiHeader.biHeight<0;
    auto* px=(uint8_t*)(bi+1); value data=value::array();
    for(int y=0;y<hh;++y){ int sy=topdown?y:hh-1-y; for(int x=0;x<w;++x){ auto* p=px+(size_t(sy*w)+x)*4;
      data.push(value(double(p[2])));data.push(value(double(p[1])));data.push(value(double(p[0])));data.push(value(double(p[3]))); } }
    r=rec({{"width",value(double(w))},{"height",value(double(hh))},{"data",data}});
  } else r=unsupported("read_image: only 32bpp BI_RGB DIB supported");
  GlobalUnlock(h); CloseClipboard(); return r; }
value write_image(const value& img){ int w=int(img.get("width").as_num()), height=int(img.get("height").as_num());
  if(w<=0||height<=0) return invalid("write_image: {width,height,data RGBA}");
  const auto& src=img.get("data").as_arr();
  if(size_t(w)>SIZE_MAX/size_t(height)/4||src.size()<size_t(w)*size_t(height)*4)
    return invalid("write_image: RGBA data length does not match dimensions");
  size_t pxsz=size_t(w)*size_t(height)*4;
  if(pxsz>MAXDWORD||pxsz>SIZE_MAX-sizeof(BITMAPINFOHEADER))
    return invalid("write_image: image is too large for CF_DIB");
  HGLOBAL bitmap=GlobalAlloc(GMEM_MOVEABLE,sizeof(BITMAPINFOHEADER)+pxsz);
  if(!bitmap) return ioerr("GlobalAlloc"); auto* bi=(BITMAPINFOHEADER*)GlobalLock(bitmap);
  if(!bi){ GlobalFree(bitmap); return ioerr("GlobalLock"); }
  bi->biSize=sizeof(BITMAPINFOHEADER); bi->biWidth=w; bi->biHeight=height; bi->biPlanes=1; bi->biBitCount=32;
  bi->biCompression=BI_RGB; bi->biSizeImage=DWORD(pxsz); bi->biXPelsPerMeter=bi->biYPelsPerMeter=0; bi->biClrUsed=bi->biClrImportant=0;
  auto* px=(uint8_t*)(bi+1);
  for(int y=0;y<height;++y){ int dy=height-1-y; for(int x=0;x<w;++x){ size_t si=(size_t(y)*size_t(w)+size_t(x))*4, di=(size_t(dy)*size_t(w)+size_t(x))*4;
    px[di]=uint8_t(src[si+2].as_num());px[di+1]=uint8_t(src[si+1].as_num());px[di+2]=uint8_t(src[si].as_num());px[di+3]=uint8_t(src[si+3].as_num()); } }
  GlobalUnlock(bitmap); if(!OpenClipboard(nullptr)){ GlobalFree(bitmap); return ioerr("OpenClipboard"); }
  EmptyClipboard(); if(!SetClipboardData(CF_DIB,bitmap)){ GlobalFree(bitmap); CloseClipboard(); return ioerr("SetClipboardData"); }
  CloseClipboard(); return ok(); }
value call(std::string_view m,const value* a,size_t n){
  if(m=="read_text") return read_text();
  if(m=="write_text"){ if(n<1) return invalid("write_text: (text)"); return write_text(a[0].as_str()); }
  if(m=="formats") return formats();
  if(m=="read_image") return read_image();
  if(m=="write_image"){ if(n<1) return invalid("write_image: ({width,height,data})"); return write_image(a[0]); }
  return unsupported(m);
}
bool probe(){ return true; }
const char* id(){ return "OLE"; }
#elif defined(CX_HAVE_X11)
// X11 selection backend: a server thread owns CLIPBOARD and answers SelectionRequest;
// reads use a separate connection with XConvertSelection + SelectionNotify wait.
struct srv { Display* d=nullptr; Window w=0; std::thread th; std::atomic<bool> stop{false};
  std::string text; std::string png; };
srv* g_srv=nullptr;
void serve(srv* S){
  Atom CLIP=XInternAtom(S->d,"CLIPBOARD",False), UTF8=XInternAtom(S->d,"UTF8_STRING",False),
       TARGETS=XInternAtom(S->d,"TARGETS",False), PNG=XInternAtom(S->d,"image/png",False);
  while(!S->stop){
    while(XPending(S->d)){ XEvent e; XNextEvent(S->d,&e);
      if(e.type==SelectionRequest){ XSelectionRequestEvent* q=&e.xselectionrequest;
        XSelectionEvent resp{}; resp.type=SelectionNotify; resp.display=q->display; resp.requestor=q->requestor;
        resp.selection=q->selection; resp.target=q->target; resp.time=q->time; resp.property=None;
        if(q->target==TARGETS){ Atom ts[]={TARGETS,UTF8,XA_STRING,PNG};
          XChangeProperty(S->d,q->requestor,q->property,XA_ATOM,32,PropModeReplace,(unsigned char*)ts,4); resp.property=q->property; }
        else if(q->target==UTF8||q->target==XA_STRING){ XChangeProperty(S->d,q->requestor,q->property,q->target,8,PropModeReplace,(unsigned char*)S->text.data(),int(S->text.size())); resp.property=q->property; }
        else if(q->target==PNG&&!S->png.empty()){ XChangeProperty(S->d,q->requestor,q->property,PNG,8,PropModeReplace,(unsigned char*)S->png.data(),int(S->png.size())); resp.property=q->property; }
        XSendEvent(S->d,q->requestor,False,0,reinterpret_cast<XEvent*>(&resp)); XFlush(S->d); }
      else if(e.type==SelectionClear){ S->stop=true; } }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
}
bool ensure_srv(){
  if(g_srv&&!g_srv->stop) return true;
  Display* d=XOpenDisplay(nullptr); if(!d) return false;
  auto* S=new srv; S->d=d; S->w=XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,1,1,0,0,0);
  Atom CLIP=XInternAtom(d,"CLIPBOARD",False);
  XSetSelectionOwner(d,CLIP,S->w,CurrentTime); XFlush(d);
  if(XGetSelectionOwner(d,CLIP)!=S->w){ XCloseDisplay(d); delete S; return false; }
  S->th=std::thread([S]{ serve(S); }); g_srv=S; return true;
}
value xread(const char* target_name){
  Display* d=XOpenDisplay(nullptr); if(!d) return ioerr("XOpenDisplay");
  Atom target=XInternAtom(d,target_name,False);
  Window w=XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,1,1,0,0,0);
  Atom CLIP=XInternAtom(d,"CLIPBOARD",False), PROP=XInternAtom(d,"CPPUX_CLIP",False);
  XConvertSelection(d,CLIP,target,PROP,w,CurrentTime); XFlush(d);
  value r; bool got=false;
  for(int i=0;i<100&&!got;++i){ while(XPending(d)){ XEvent e; XNextEvent(d,&e);
      if(e.type==SelectionNotify&&e.xselection.property!=None){ got=true; break; } }
    if(!got) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
  if(got){ Atom type; int fmt; unsigned long n,extra; unsigned char* data=nullptr;
    if(XGetWindowProperty(d,w,PROP,0,0x1FFFFFFF,True,AnyPropertyType,&type,&fmt,&n,&extra,&data)==Success&&data){
      if(target==XInternAtom(d,"TARGETS",False)){ value out=value::array(); Atom* as=(Atom*)data;
        for(unsigned long i=0;i<n;++i){ char* nm=XGetAtomName(d,as[i]); out.push(value(nm?nm:"")); if(nm)XFree(nm); } r=out; }
      else r=value(std::string((char*)data,n));
      XFree(data); } }
  else r=timeout("clipboard read");
  XDestroyWindow(d,w); XCloseDisplay(d); return r;
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="read_text") return xread("UTF8_STRING");
  if(m=="formats") return xread("TARGETS");
  if(m=="read_image") return xread("image/png");
  if(m=="write_text"){ if(n<1) return invalid("write_text: (text)"); if(!ensure_srv()) return ioerr("clipboard: cannot own CLIPBOARD");
    g_srv->text=a[0].as_str(); return ok(); }
  if(m=="write_image"){ if(n<1) return invalid("write_image: (png_bytes)"); if(!ensure_srv()) return ioerr("clipboard: cannot own CLIPBOARD");
    std::string png; for(auto& e:a[0].as_arr()) png+=char(int(e.as_num())&0xFF); g_srv->png=png; return ok(); }
  return unsupported(m);
}
bool probe(){ const char* disp=std::getenv("DISPLAY"); if(!disp||!*disp) return false;
  Display* d=XOpenDisplay(nullptr); if(!d) return false; XCloseDisplay(d); return true; }
const char* id(){ return "x11-selection"; }
#else
value call(std::string_view m,const value*,size_t){ return unsupported(std::string(m)+": wl-data-device backend pending (no X11 built)"); }
bool probe(){ return false; }
const char* id(){ return "none"; }
#endif
} // namespace
void cppux_sys_register_clipboard(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"backend_note",value(
#if defined(CXSYS_WINDOWS)
    "OLE CF_UNICODETEXT/CF_DIB"
#elif defined(CX_HAVE_X11)
    "X11 selection; wl-data-device pending"
#else
    "wl-data-device pending"
#endif
  )}});}});
}
#endif // !CXSYS_MACOS
