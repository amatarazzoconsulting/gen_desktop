// haptics — macOS CoreHaptics backend.
#include <cppux/abi/syslib.hpp>
#import <CoreHaptics/CoreHaptics.h>
using namespace cppux::abi; using namespace cppux::sys;
namespace {
CHHapticEngine* g_engine=nil;
bool ensure_engine(){
  if(g_engine) return true;
  if(!CHHapticEngine.capabilitiesForHardware.supportsHaptics) return false;
  NSError* err=nil;
  g_engine=[[CHHapticEngine alloc] initAndReturnError:&err];
  if(!g_engine) return false;
  [g_engine startWithCompletionHandler:^(NSError* e){}];
  return true;
}
CHHapticEvent* ev(float intensity,float sharpness,double t,double dur){
  return [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
    parameters:@[[[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:intensity],
                 [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:sharpness]]
    relativeTime:t duration:dur];
}
value play(float intensity,float sharpness,double dur){
  if(!ensure_engine()) return unsupported("haptics: no haptics-capable hardware");
  NSError* err=nil;
  CHHapticPattern* pat=[[CHHapticPattern alloc] initWithEvents:@[ev(intensity,sharpness,0,dur)] parameters:@[] error:&err];
  if(!pat) return ioerr("haptic pattern");
  id<CHHapticPatternPlayer> p=[g_engine createPlayerWithPattern:pat error:&err];
  if(!p) return ioerr("haptic player");
  [p startAtTime:0 error:&err]; return ok();
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="tap") return play(0.5f,0.5f,0.06);
  if(m=="impact"){ float s=n?float(a[0].as_num(0.8)):0.8f; return play(s,0.6f,0.12); }
  if(m=="pattern"){ if(n<1||!a[0].is_arr()) return invalid("pattern: [{intensity,sharpness,ms},...]");
    if(!ensure_engine()) return unsupported("haptics: no hardware");
    NSMutableArray* evs=[NSMutableArray array]; double t=0;
    for(auto& step:a[0].as_arr()){ double dur=step.get("ms").as_num(100)/1000.0;
      [evs addObject:ev(float(step.get("intensity").as_num(0.5)),float(step.get("sharpness").as_num(0.5)),t,dur)]; t+=dur; }
    NSError* err=nil; CHHapticPattern* pat=[[CHHapticPattern alloc] initWithEvents:evs parameters:@[] error:&err];
    if(!pat) return ioerr("pattern"); id<CHHapticPatternPlayer> p=[g_engine createPlayerWithPattern:pat error:&err];
    if(!p) return ioerr("player"); [p startAtTime:0 error:&err]; return ok(); }
  if(m=="cancel"){ if(g_engine){ [g_engine stopWithCompletionHandler:^(NSError* e){}]; g_engine=nil; } return ok(); }
  return unsupported(m);
}
bool probe(){ return CHHapticEngine.capabilitiesForHardware.supportsHaptics; }
} // namespace
void cppux_sys_register_haptics_mac(cppux::sys::facade& fx){
  fx.add({"CoreHaptics",probe,call,nullptr,[]{return rec({{"hardware",value(probe())}});}});
}
