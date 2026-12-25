// The part of window.cpp that needs AppKit. Compiled with ARC.
#include <cstdint>

#import <Cocoa/Cocoa.h>

namespace planet
{
  // Pugl hides only windows of its own, not views in a host's window.
  void set_view_hidden(std::uintptr_t view, bool hidden)
  {
    ((__bridge NSView *)reinterpret_cast<void *>(view)).hidden = hidden;
  }

  // Calls f(user) about 60 times per second on the main thread, also while the
  // host tracks the mouse. Returns the timer, for stop_timer.
  void *start_timer(void (*f)(void *), void *user)
  {
    NSTimer *const t = [NSTimer timerWithTimeInterval:0.016 repeats:YES block:^(NSTimer *) { f(user); }];
    [NSRunLoop.mainRunLoop addTimer:t forMode:NSRunLoopCommonModes];
    return (void *)CFBridgingRetain(t);
  }
  void stop_timer(void *timer) { [(NSTimer *)CFBridgingRelease(timer) invalidate]; }
}
