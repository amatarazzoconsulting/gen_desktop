// notify — macOS UserNotifications backend. First send requests authorization
// (bounded 2s wait); the grant is cached by the system afterwards.
#include <cppux/abi/syslib.hpp>
#import <UserNotifications/UserNotifications.h>
using namespace cppux::abi; using namespace cppux::sys;
namespace {
value call(std::string_view m,const value* a,size_t n){
  UNUserNotificationCenter* c=[UNUserNotificationCenter currentNotificationCenter];
  if(m=="send"){
    dispatch_semaphore_t sem=dispatch_semaphore_create(0);
    __block BOOL granted=NO;
    [c requestAuthorizationWithOptions:UNAuthorizationOptionAlert|UNAuthorizationOptionSound
      completionHandler:^(BOOL g,NSError* e){ granted=g; dispatch_semaphore_signal(sem); }];
    dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC));
    if(!granted) return denied("notifications not authorized");
    UNMutableNotificationContent* content=[UNMutableNotificationContent new];
    content.title=[NSString stringWithUTF8String:(n?a[0].as_str():"").c_str()];
    if(n>1) content.body=[NSString stringWithUTF8String:a[1].as_str().c_str()];
    NSString* ident=[NSString stringWithFormat:@"cppux-%u",(n>2?uint32_t(a[2].as_num()):0)];
    UNTimeIntervalNotificationTrigger* trig=[UNTimeIntervalNotificationTrigger triggerWithTimeInterval:0.1 repeats:NO];
    UNNotificationRequest* req=[UNNotificationRequest requestWithIdentifier:ident content:content trigger:trig];
    [c addNotificationRequest:req withCompletionHandler:^(NSError* e){}];
    return ok({{"id",value(ident.UTF8String)}});
  }
  if(m=="close"){ NSString* ident=[NSString stringWithFormat:@"cppux-%u",(n?uint32_t(a[0].as_num()):0)];
    [c removeDeliveredNotificationsWithIdentifiers:@[ident]];
    [c removePendingNotificationRequestsWithIdentifiers:@[ident]]; return ok(); }
  return unsupported(m);
}
} // namespace
void cppux_sys_register_notify_mac(cppux::sys::facade& fx){
  fx.add({"UserNotifications",[]{return true;},call,nullptr,[]{return rec({{"authorization",value("requested on first send")}});}});
}
