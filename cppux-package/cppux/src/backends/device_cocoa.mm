#ifdef CPPUX_HAS_COCOA
#include "cppux/backend/device.h"
#import <Cocoa/Cocoa.h>
#include <deque>

@interface CPPUXView : NSView
@property(nonatomic) std::deque<cppux::serialized_event>* queue;
@property(nonatomic) uint8_t* pixels;
@property(nonatomic) int pw, ph;
@end

@implementation CPPUXView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)drawRect:(NSRect)r {
  if (!self.pixels) return;
  CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
  CGDataProviderRef dp = CGDataProviderCreateWithData(nullptr, self.pixels,
                            size_t(self.pw)*self.ph*4, nullptr);
  CGImageRef img = CGImageCreate(self.pw, self.ph, 8, 32, self.pw*4, cs,
      kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst, dp, nullptr, false,
      kCGRenderingIntentDefault);
  CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
  CGContextDrawImage(ctx, CGRectMake(0,0,self.pw,self.ph), img);
  CGImageRelease(img); CGDataProviderRelease(dp); CGColorSpaceRelease(cs);
}
- (void)push:(cppux::event_type)t { cppux::serialized_event e{}; e.type=t; self.queue->push_back(e); }
- (cppux::serialized_event)mouseEvent:(NSEvent*)ev type:(cppux::event_type)t {
  cppux::serialized_event e{}; e.type=t;
  NSPoint p = [self convertPoint:[ev locationInWindow] fromView:nil];
  e.mouse_x=p.x; e.mouse_y=p.y; e.button=1;
  e.shift=([ev modifierFlags]&NSEventModifierFlagShift)!=0;
  e.ctrl =([ev modifierFlags]&NSEventModifierFlagControl)!=0;
  e.alt  =([ev modifierFlags]&NSEventModifierFlagOption)!=0;
  e.meta =([ev modifierFlags]&NSEventModifierFlagCommand)!=0;
  return e;
}
- (void)mouseDown:(NSEvent*)e  { self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_down]); }
- (void)mouseUp:(NSEvent*)e    { self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_up]);
                                 self.queue->push_back([self mouseEvent:e type:cppux::event_type::click]); }
- (void)mouseMoved:(NSEvent*)e { self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_move]); }
- (void)mouseDragged:(NSEvent*)e{ self.queue->push_back([self mouseEvent:e type:cppux::event_type::mouse_move]); }
- (void)scrollWheel:(NSEvent*)e{ cppux::serialized_event s{}; s.type=cppux::event_type::wheel;
                                 s.wheel_delta=[e scrollingDeltaY]; self.queue->push_back(s); }
- (void)keyDown:(NSEvent*)ev {
  cppux::serialized_event e{}; e.type=cppux::event_type::key_down;
  e.key_code = [ev keyCode]==53 ? uint16_t(cppux::key::escape) : 0;
  self.queue->push_back(e);
  NSString* s = [ev characters];
  if (s.length) { cppux::serialized_event c{}; c.type=cppux::event_type::key_press;
                  c.character = [s characterAtIndex:0]; self.queue->push_back(c); }
}
@end

namespace cppux {
namespace {
class cocoa_window : public device_window {
  NSWindow* win_=nil; CPPUXView* view_=nil;
  int w_,h_; std::vector<uint8_t> px_; std::deque<serialized_event> q_; bool open_=true;
  double scale_=1.0;
  class cs : public surface {
    cocoa_window* o_;
  public: explicit cs(cocoa_window* o):o_(o){}
    int width() const override{return o_->w_;} int height() const override{return o_->h_;}
    int stride() const override{return o_->w_*4;} uint8_t* pixels() override{return o_->px_.data();}
  } surf_{this};
public:
  cocoa_window(const window_desc& d): w_(d.width),h_(d.height),px_(size_t(w_)*h_*4,0xFF) {
    @autoreleasepool {
      [NSApplication sharedApplication];
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
      NSRect r = NSMakeRect(0,0,w_,h_);
      win_ = [[NSWindow alloc] initWithContentRect:r
                styleMask:(NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|
                           NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable)
                backing:NSBackingStoreBuffered defer:NO];
      [win_ setTitle:[NSString stringWithUTF8String:d.title.c_str()]];
      [win_ center];
      view_ = [[CPPUXView alloc] initWithFrame:r];
      view_.queue=&q_; view_.pixels=px_.data(); view_.pw=w_; view_.ph=h_;
      [win_ setContentView:view_];
      [win_ setAcceptsMouseMovedEvents:YES];
      [win_ makeFirstResponder:view_];
      scale_ = [[win_ screen] backingScaleFactor];
      if (d.visible) { [win_ makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES]; }
    }
  }
  surface* get_surface() override {return &surf_;}
  void present(const rect*) override { [view_ setNeedsDisplay:YES]; [view_ displayIfNeeded]; }
  void set_title(const std::string& t) override {
    [win_ setTitle:[NSString stringWithUTF8String:t.c_str()]]; }
  void resize(int w,int h) override {
    w_=w;h_=h; px_.assign(size_t(w)*h*4,0xFF);
    view_.pixels=px_.data(); view_.pw=w; view_.ph=h;
    [win_ setContentSize:NSMakeSize(w,h)];
  }
  void show(bool v) override { if(v)[win_ makeKeyAndOrderFront:nil]; else [win_ orderOut:nil]; }
  double dpi_scale() const override {return scale_;}
  void* native_handle() const override {return (__bridge void*)win_;}
  bool pump(std::deque<serialized_event>& out) override {
    @autoreleasepool {
      for (;;) {
        NSEvent* ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                        untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (!ev) break;
        [NSApp sendEvent:ev];
      }
    }
    if (![win_ isVisible]) open_=false;
    out.insert(out.end(),q_.begin(),q_.end()); q_.clear();
    return open_;
  }
};
class cocoa_device : public device_backend {
public:
  std::string name() const override {return "cocoa";}
  std::unique_ptr<device_window> create_window(const window_desc& d) override {
    return std::make_unique<cocoa_window>(d);
  }
};
} // anon
void register_backend_cocoa_device() {
  device_registry::instance().add({
    "cocoa", 90, []{ return true; },
    []{ return std::make_unique<cocoa_device>(); },
    "macOS AppKit window (native, no desktop manager)"
  });
}
} // namespace cppux
#endif
