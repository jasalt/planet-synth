// See mac.hpp and drag.hpp. Compiled with ARC.
#include "host/mac.hpp"
#include "host/drag.hpp"
#include "host/idle.hpp"

#import <Cocoa/Cocoa.h>

namespace planet::mac
{
  bool on_main_thread() { return NSThread.isMainThread; }

  void events(double seconds)
  {
    @autoreleasepool
    {
      NSDate *const until = [NSDate dateWithTimeIntervalSinceNow:seconds];
      if(!NSApp) // no window so far
      {
        [NSThread sleepUntilDate:until];
        return;
      }
      while(NSEvent *const e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES])
        [NSApp sendEvent:e];
    }
  }
}

namespace planet::test
{
  bool drag(std::uintptr_t target, int x0, int y0, int x1, int y1)
  {
    NSView *const view = (__bridge NSView *)reinterpret_cast<void *>(target);
    if(!view.window || !NSThread.isMainThread) return false;
    auto event = [&](NSEventType type, int x, int y) {
      return [NSEvent mouseEventWithType:type
                                location:[view convertPoint:NSMakePoint(x, y) toView:nil]
                           modifierFlags:0
                               timestamp:NSProcessInfo.processInfo.systemUptime
                            windowNumber:view.window.windowNumber
                                 context:nil
                             eventNumber:0
                              clickCount:1
                                pressure:1];
    };
    [view mouseMoved:event(NSEventTypeMouseMoved, x0, y0)];
    idle_frames(3);
    [view mouseDown:event(NSEventTypeLeftMouseDown, x0, y0)];
    idle_frames(3);
    for(int i = 1; i <= 5; ++i)
    {
      [view mouseDragged:event(NSEventTypeLeftMouseDragged, x0 + (x1 - x0) * i / 5, y0 + (y1 - y0) * i / 5)];
      idle_frames(3);
    }
    [view mouseUp:event(NSEventTypeLeftMouseUp, x1, y1)];
    idle_frames(3);
    return true;
  }
}
