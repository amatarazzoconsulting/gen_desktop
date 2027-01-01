// auth — macOS LocalAuthentication biometric path (PIN/session_valid stay in backend.cpp).
#include <cppux/abi/syslib.hpp>
#import <LocalAuthentication/LocalAuthentication.h>
using namespace cppux::abi; using namespace cppux::sys;
cppux::abi::value cppux_auth_biometric_mac(){
  LAContext* ctx=[LAContext new];
  NSError* err=nil;
  if(![ctx canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&err])
    return unsupported("biometric: "+std::string(err.localizedDescription.UTF8String ?: "unavailable"));
  dispatch_semaphore_t sem=dispatch_semaphore_create(0);
  __block BOOL okFlag=NO; __block NSString* msg=nil;
  [ctx evaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
    localizedReason:@"Authenticate to continue"
    reply:^(BOOL success,NSError* e){ okFlag=success; if(e) msg=e.localizedDescription; dispatch_semaphore_signal(sem); }];
  dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC));
  if(okFlag) return ok();
  return denied("biometric: "+std::string(msg.UTF8String ?: "failed"));
}
