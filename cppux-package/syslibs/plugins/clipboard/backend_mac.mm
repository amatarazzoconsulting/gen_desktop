// clipboard — macOS NSPasteboard backend.
#include <cppux/abi/syslib.hpp>
#import <AppKit/AppKit.h>
using namespace cppux::abi; using namespace cppux::sys;
namespace {
std::string ns2s(NSString* s){ return s ? std::string([s UTF8String]) : ""; }
value call(std::string_view m,const value* a,size_t n){
  NSPasteboard* pb=[NSPasteboard generalPasteboard];
  if(m=="read_text"){ NSString* s=[pb stringForType:NSPasteboardTypeString];
    if(!s) return notfound("clipboard text"); return value(ns2s(s)); }
  if(m=="write_text"){ if(n<1) return invalid("write_text: (text)");
    [pb clearContents]; [pb setString:[NSString stringWithUTF8String:a[0].as_str().c_str()] forType:NSPasteboardTypeString]; return ok(); }
  if(m=="formats"){ value out=value::array(); for(NSString* t in pb.types) out.push(value(ns2s(t))); return out; }
  if(m=="read_image"){ NSData* d=[pb dataForType:NSPasteboardTypeTIFF]; if(!d) return notfound("clipboard image");
    NSBitmapImageRep* rep=[NSBitmapImageRep imageRepWithData:d]; if(!rep) return ioerr("image decode");
    int w=(int)rep.pixelsWide,h=(int)rep.pixelsHigh;
    NSBitmapImageRep* rgba=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h
      bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w*4 bitsPerPixel:32];
    [NSGraphicsContext saveGraphicsState];
    [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithBitmapImageRep:rgba]];
    [rep drawInRect:NSMakeRect(0,0,w,h)];
    [NSGraphicsContext restoreGraphicsState];
    unsigned char* px=rgba.bitmapData; value data=value::array();
    for(int i=0;i<w*h*4;++i) data.push(value(double(px[i])));
    return rec({{"width",value(double(w))},{"height",value(double(h))},{"data",data}}); }
  if(m=="write_image"){ if(n<1) return invalid("write_image: ({width,height,data})");
    int w=int(a[0].get("width").as_num()),h=int(a[0].get("height").as_num());
    auto& src=a[0].get("data").as_arr(); if(w<=0||h<=0||(int)src.size()<w*h*4) return invalid("write_image: bad RGBA");
    std::vector<unsigned char> px(w*h*4); for(int i=0;i<w*h*4;++i) px[i]=uint8_t(src[i].as_num());
    NSBitmapImageRep* rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h
      bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w*4 bitsPerPixel:32];
    memcpy(rep.bitmapData,px.data(),px.size());
    NSImage* img=[[NSImage alloc] initWithSize:NSMakeSize(w,h)]; [img addRepresentation:rep];
    [pb clearContents]; [pb writeObjects:@[img]]; return ok(); }
  return unsupported(m);
}
} // namespace
void cppux_sys_register_clipboard_mac(cppux::sys::facade& fx){
  fx.add({"NSPasteboard",[]{return true;},call,nullptr,[]{return rec({{"types",value("text/image/tiff")}});}});
}
