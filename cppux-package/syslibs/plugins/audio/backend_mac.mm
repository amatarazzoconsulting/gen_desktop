// audio — macOS AVAudioPlayer playback with CoreAudio output enumeration.
#include <cppux/abi/syslib.hpp>
#import <AVFoundation/AVFoundation.h>
#include <CoreAudio/CoreAudio.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

using namespace cppux::abi;
using namespace cppux::sys;
namespace fs=std::filesystem;

namespace {
std::mutex audio_mutex;
AVAudioPlayer* player=nil;
double volume=100;
std::string output="default";

std::string cf_string(CFStringRef string){
  if(!string) return {};
  CFIndex capacity=CFStringGetMaximumSizeForEncoding(
    CFStringGetLength(string),kCFStringEncodingUTF8)+1;
  std::vector<char> buffer(static_cast<size_t>(capacity),'\0');
  if(!CFStringGetCString(string,buffer.data(),capacity,kCFStringEncodingUTF8)) return {};
  return buffer.data();
}

OSStatus default_output_device(AudioDeviceID* device){
  AudioObjectPropertyAddress address{
    kAudioHardwarePropertyDefaultOutputDevice,
    kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain
  };
  UInt32 size=sizeof(*device);
  return AudioObjectGetPropertyData(kAudioObjectSystemObject,&address,0,nullptr,
                                    &size,device);
}

value devices(){
  AudioObjectPropertyAddress address{
    kAudioHardwarePropertyDevices,
    kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain
  };
  UInt32 size=0;
  OSStatus status=AudioObjectGetPropertyDataSize(
    kAudioObjectSystemObject,&address,0,nullptr,&size);
  if(status!=noErr) return ioerr("CoreAudio device enumeration failed ("+std::to_string(status)+")");
  if(size%sizeof(AudioDeviceID)!=0) return ioerr("CoreAudio returned an invalid device list");
  std::vector<AudioDeviceID> ids(size/sizeof(AudioDeviceID));
  if(size){
    status=AudioObjectGetPropertyData(kAudioObjectSystemObject,&address,0,nullptr,&size,ids.data());
    if(status!=noErr) return ioerr("CoreAudio device query failed ("+std::to_string(status)+")");
  }

  value result=value::array();
  for(AudioDeviceID id:ids){
    AudioObjectPropertyAddress streams{
      kAudioDevicePropertyStreams,
      kAudioDevicePropertyScopeOutput,
      kAudioObjectPropertyElementMain
    };
    UInt32 stream_size=0;
    if(AudioObjectGetPropertyDataSize(id,&streams,0,nullptr,&stream_size)!=noErr||stream_size==0)
      continue;

    auto read_property=[&](AudioObjectPropertySelector selector){
      AudioObjectPropertyAddress property{
        selector,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain
      };
      CFStringRef text=nullptr;
      UInt32 text_size=sizeof(text);
      if(AudioObjectGetPropertyData(id,&property,0,nullptr,&text_size,&text)!=noErr||!text)
        return std::string{};
      std::string converted=cf_string(text);
      CFRelease(text);
      return converted;
    };
    std::string uid=read_property(kAudioDevicePropertyDeviceUID);
    std::string name=read_property(kAudioObjectPropertyName);
    if(!uid.empty()) result.push(rec({{"id",value(uid)},{"name",value(name)}}));
  }
  return result;
}

void release_player(){
  if(player){ [player stop]; [player release]; player=nil; }
}

value call(std::string_view method,const value* args,size_t count){
  @autoreleasepool {
    std::lock_guard<std::mutex> lock(audio_mutex);
    if(method=="available") return value([]{
      AudioDeviceID id=kAudioObjectUnknown;
      return default_output_device(&id)==noErr&&id!=kAudioObjectUnknown;
    }());
    if(method=="devices") return devices();
    if(method=="volume") return value(volume);
    if(method=="set_volume"){
      if(count<1||!args[0].is_num()) return invalid("set_volume(0..100)");
      double requested=args[0].as_num();
      if(requested<0||requested>100) return invalid("volume must be between 0 and 100");
      volume=std::lround(requested);
      if(player) player.volume=float(volume/100.0);
      return value(volume);
    }
    if(method=="output_device"){
      if(count==0) return value(output);
      if(!args[0].is_str()||args[0].as_str().empty()) return invalid("output_device(name)");
      if(args[0].as_str()!="default")
        return unsupported("AVAudioPlayer can only use the system default output device");
      output="default";
      return value(output);
    }
    if(method=="stop"){ release_player(); return ok(); }
    if(method=="play"){
      if(count<1||!args[0].is_str()||args[0].as_str().empty()) return invalid("play(path)");
      const std::string path=args[0].as_str();
      std::error_code ec;
      if(!fs::is_regular_file(path,ec)) return notfound("audio file "+path);
      NSString* native_path=[NSString stringWithUTF8String:path.c_str()];
      if(!native_path) return invalid("play: path is not valid UTF-8");
      NSURL* url=[NSURL fileURLWithPath:native_path];
      NSError* error=nil;
      AVAudioPlayer* next=[[AVAudioPlayer alloc] initWithContentsOfURL:url error:&error];
      if(!next){
        const char* description=error.localizedDescription.UTF8String;
        return ioerr(std::string("AVAudioPlayer: ")+(description?description:"cannot open audio file"));
      }
      next.volume=float(volume/100.0);
      if(![next prepareToPlay]){
        const char* description=error.localizedDescription.UTF8String;
        [next release];
        return ioerr(std::string("AVAudioPlayer: ")+(description?description:"audio file could not be prepared"));
      }
      release_player();
      if(![next play]){
        const char* description=error.localizedDescription.UTF8String;
        [next release];
        return ioerr(std::string("AVAudioPlayer: ")+(description?description:"playback could not start"));
      }
      player=next;
      return ok({{"player",value("AVAudioPlayer")},{"volume",value(volume)}});
    }
    return unsupported(method);
  }
}

bool probe(){
  @autoreleasepool {
    AudioDeviceID id=kAudioObjectUnknown;
    return default_output_device(&id)==noErr&&id!=kAudioObjectUnknown;
  }
}
} // namespace

void cppux_sys_register_audio_mac(cppux::sys::facade& fx){
  fx.add({"AVAudioPlayer/CoreAudio",probe,call,nullptr,[]{return rec({
    {"formats",value("AVAudioPlayer-supported local audio formats")},
    {"volume",value("per-stream software gain")},
    {"named_devices",value(false)},
    {"system_volume_control",value(false)}
  });}});
}
