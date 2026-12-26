// camera — macOS AVFoundation device enumeration; capture pipeline pending (honest).
#include <cppux/abi/syslib.hpp>
#import <AVFoundation/AVFoundation.h>
using namespace cppux::abi; using namespace cppux::sys;
namespace {
value devices(){ value out=value::array();
  NSArray<AVCaptureDevice*>* devs=[AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo];
  for(AVCaptureDevice* d in devs) out.push(rec({{"id",value(d.uniqueID.UTF8String)},{"name",value(d.localizedName.UTF8String)}}));
  return out; }
value call(std::string_view m,const value* a,size_t n){
  if(m=="devices") return devices();
  if(m=="open"||m=="frame"||m=="close"){ if(!granted("camera")) return require_grant("camera",m);
    return unsupported(std::string(m)+": AVFoundation capture pipeline pending"); }
  return unsupported(m);
}
bool probe(){ return [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo].count>0; }
} // namespace
void cppux_sys_register_camera_mac(cppux::sys::facade& fx){
  fx.add({"AVFoundation",probe,call,nullptr,[]{return rec({{"capture",value("pending")},{"grant",value(granted("camera"))}});}});
}
