// camera — macOS AVFoundation device enumeration and RGBA frame capture.
#include <cppux/abi/syslib.hpp>
#import <AVFoundation/AVFoundation.h>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <dispatch/dispatch.h>
#include <mutex>
#include <vector>

using namespace cppux::abi;
using namespace cppux::sys;

struct capture_state {
  std::mutex mutex;
  std::condition_variable changed;
  std::vector<uint8_t> rgba;
  size_t width=0, height=0;
  uint64_t sequence=0;
  bool running=false;
};

@interface CxCameraDelegate : NSObject<AVCaptureVideoDataOutputSampleBufferDelegate> {
@public
  capture_state* state;
}
@end

@implementation CxCameraDelegate
- (void)captureOutput:(AVCaptureOutput*)output
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
           fromConnection:(AVCaptureConnection*)connection {
  (void)output;
  (void)connection;
  CVImageBufferRef image=CMSampleBufferGetImageBuffer(sampleBuffer);
  if(!image) return;
  if(CVPixelBufferLockBaseAddress(image,kCVPixelBufferLock_ReadOnly)!=kCVReturnSuccess) return;
  const size_t width=CVPixelBufferGetWidth(image);
  const size_t height=CVPixelBufferGetHeight(image);
  const size_t stride=CVPixelBufferGetBytesPerRow(image);
  const auto* source=static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(image));
  if(source&&width&&height&&stride>=width*4){
    std::vector<uint8_t> rgba(width*height*4);
    for(size_t y=0;y<height;++y){
      const uint8_t* row=source+y*stride;
      for(size_t x=0;x<width;++x){
        const size_t from=x*4,to=(y*width+x)*4;
        rgba[to]=row[from+2];
        rgba[to+1]=row[from+1];
        rgba[to+2]=row[from];
        rgba[to+3]=row[from+3];
      }
    }
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->rgba=std::move(rgba);
      state->width=width;
      state->height=height;
      ++state->sequence;
    }
    state->changed.notify_all();
  }
  CVPixelBufferUnlockBaseAddress(image,kCVPixelBufferLock_ReadOnly);
}
@end

namespace {
struct camera {
  capture_state capture;
  AVCaptureSession* session=nil;
  AVCaptureVideoDataOutput* output=nil;
  CxCameraDelegate* delegate=nil;
  dispatch_queue_t queue=nullptr;

  void close(){
    {
      std::lock_guard<std::mutex> lock(capture.mutex);
      capture.running=false;
    }
    capture.changed.notify_all();
    if(session&&session.isRunning) [session stopRunning];
    if(output) [output setSampleBufferDelegate:nil queue:nil];
    if(queue) dispatch_sync(queue, ^{});
    if(session){ [session release]; session=nil; }
    if(output){ [output release]; output=nil; }
    if(delegate){ [delegate release]; delegate=nil; }
    if(queue){ dispatch_release(queue); queue=nullptr; }
  }

  ~camera(){ close(); }
};

camera* handle(const value& v){
  return v.is_handle()?static_cast<camera*>(v.handle_ptr().get()):nullptr;
}

value devices(){
  value out=value::array();
  for(AVCaptureDevice* device in [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo]){
    const char* device_id=device.uniqueID.UTF8String;
    const char* name=device.localizedName.UTF8String;
    out.push(rec({{"id",value(device_id?device_id:"")},
                  {"name",value(name?name:"")}}));
  }
  return out;
}

value request_camera_access(){
  AVAuthorizationStatus status=[AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
  if(status==AVAuthorizationStatusAuthorized) return ok();
  if(status==AVAuthorizationStatusDenied||status==AVAuthorizationStatusRestricted)
    return denied("camera: macOS camera access is denied or restricted");

  struct permission_wait {
    std::mutex mutex;
    std::condition_variable changed;
    bool done=false;
    bool granted=false;
  };
  auto wait=std::make_shared<permission_wait>();
  [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                           completionHandler:^(BOOL granted){
    {
      std::lock_guard<std::mutex> lock(wait->mutex);
      wait->granted=granted;
      wait->done=true;
    }
    wait->changed.notify_one();
  }];
  std::unique_lock<std::mutex> lock(wait->mutex);
  if(!wait->changed.wait_for(lock,std::chrono::seconds(60),[&]{return wait->done;}))
    return timeout("camera: waiting for macOS camera permission");
  return wait->granted?ok():denied("camera: macOS camera access was not granted");
}

NSString* session_preset(int width,int height){
  if(width>=1280&&height>=720) return AVCaptureSessionPreset1280x720;
  return AVCaptureSessionPreset640x480;
}

value open_camera(const std::string& device_id,int width,int height){
  value access=request_camera_access();
  if(!access.get("ok").as_bool()) return access;

  AVCaptureDevice* device=nil;
  for(AVCaptureDevice* candidate in [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo]){
    const char* uid=candidate.uniqueID.UTF8String;
    if(device_id.empty()||(uid&&device_id==uid)){ device=candidate; break; }
  }
  if(!device) return notfound("camera: device "+device_id);

  NSError* error=nil;
  AVCaptureDeviceInput* input=[AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
  if(!input) return denied(std::string("camera: ")+(error.localizedDescription.UTF8String?
    error.localizedDescription.UTF8String:"cannot create capture input"));

  auto capture=std::make_shared<camera>();
  capture->session=[[AVCaptureSession alloc] init];
  [capture->session beginConfiguration];
  NSString* preset=session_preset(width,height);
  if([capture->session canSetSessionPreset:preset])
    capture->session.sessionPreset=preset;
  else if([capture->session canSetSessionPreset:AVCaptureSessionPresetHigh])
    capture->session.sessionPreset=AVCaptureSessionPresetHigh;
  else if([capture->session canSetSessionPreset:AVCaptureSessionPresetMedium])
    capture->session.sessionPreset=AVCaptureSessionPresetMedium;
  else{
    [capture->session commitConfiguration];
    return unsupported("camera: no supported AVFoundation capture preset");
  }

  if(![capture->session canAddInput:input]){
    [capture->session commitConfiguration];
    return ioerr("camera: AVFoundation cannot add the selected input");
  }
  [capture->session addInput:input];
  capture->output=[[AVCaptureVideoDataOutput alloc] init];
  capture->output.alwaysDiscardsLateVideoFrames=YES;
  capture->output.videoSettings=@{(id)kCVPixelBufferPixelFormatTypeKey:
    @(kCVPixelFormatType_32BGRA)};
  if(![capture->session canAddOutput:capture->output]){
    [capture->session commitConfiguration];
    return ioerr("camera: AVFoundation cannot add video output");
  }
  capture->delegate=[[CxCameraDelegate alloc] init];
  capture->delegate->state=&capture->capture;
  capture->queue=dispatch_queue_create("com.cppux.camera.capture",DISPATCH_QUEUE_SERIAL);
  if(!capture->queue){
    [capture->session commitConfiguration];
    return ioerr("camera: cannot create capture queue");
  }
  [capture->output setSampleBufferDelegate:capture->delegate queue:capture->queue];
  [capture->session addOutput:capture->output];
  [capture->session commitConfiguration];
  [capture->session startRunning];
  if(!capture->session.isRunning) return ioerr("camera: AVFoundation capture session failed to start");
  {
    std::lock_guard<std::mutex> lock(capture->capture.mutex);
    capture->capture.running=true;
  }

  CMVideoDimensions dimensions=CMVideoFormatDescriptionGetDimensions(device.activeFormat.formatDescription);
  int actual_width=dimensions.width>0?dimensions.width:width;
  int actual_height=dimensions.height>0?dimensions.height:height;
  return ok({{"handle",value::box(capture)},
             {"width",value(double(actual_width))},
             {"height",value(double(actual_height))}});
}

value frame(camera* capture){
  std::unique_lock<std::mutex> lock(capture->capture.mutex);
  if(!capture->capture.changed.wait_for(lock,std::chrono::seconds(5),[&]{
       return capture->capture.sequence>0||!capture->capture.running;
     }))
    return timeout("camera: waiting for captured frame");
  if(capture->capture.sequence==0) return ioerr("camera: capture session is not running");
  const size_t width=capture->capture.width,height=capture->capture.height;
  std::vector<uint8_t> rgba=capture->capture.rgba;
  lock.unlock();
  value data=value::array();
  for(uint8_t byte:rgba) data.push(value(double(byte)));
  return rec({{"width",value(double(width))},
              {"height",value(double(height))},
              {"data",data}});
}

value call(std::string_view method,const value* args,size_t count){
  @autoreleasepool {
    if(method=="devices") return devices();
    if(method=="open"){
      if(!granted("camera")) return require_grant("camera",method);
      if(count<1) return invalid("open: (device_id[, width, height])");
      int width=count>1?int(args[1].as_num(640)):640;
      int height=count>2?int(args[2].as_num(480)):480;
      if(width<=0||height<=0||width>8192||height>8192)
        return invalid("open: width and height must be between 1 and 8192");
      return open_camera(args[0].as_str(),width,height);
    }
    if(method=="frame"){
      if(!granted("camera")) return require_grant("camera",method);
      if(count<1) return invalid("frame: (handle)");
      camera* capture=handle(args[0]);
      return capture?frame(capture):invalid("frame: bad handle");
    }
    if(method=="close"){
      if(count<1) return invalid("close: (handle)");
      if(camera* capture=handle(args[0])) capture->close();
      return ok();
    }
    return unsupported(method);
  }
}

bool probe(){
  @autoreleasepool {
    return [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo].count>0;
  }
}
} // namespace

void cppux_sys_register_camera_mac(cppux::sys::facade& fx){
  fx.add({"AVFoundation",probe,call,nullptr,[]{return rec({
    {"capture",value("AVFoundation video data output")},
    {"format",value("BGRA->RGBA")},
    {"grant",value(granted("camera"))}
  });}});
}
