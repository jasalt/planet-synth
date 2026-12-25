// File dragging on macOS; see file_drag.hpp. Compiled with ARC.
#include "planet/file_drag.hpp"

#import <Cocoa/Cocoa.h>

@interface PlanetFileDragSource : NSObject <NSDraggingSource>
@property planet::file_drag::state state;
@property(strong) PlanetFileDragSource *alive; // itself, until the drag has ended
@end

@implementation PlanetFileDragSource
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context
{
  return context == NSDraggingContextOutsideApplication ? NSDragOperationCopy : NSDragOperationNone;
}
- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation
{
  self.state = operation == NSDragOperationNone ? planet::file_drag::state::cancelled : planet::file_drag::state::dropped;
  self.alive = nil;
}
@end

namespace planet
{
  struct file_drag::session
  {
    PlanetFileDragSource *source;
  };

  file_drag::file_drag() = default;
  file_drag::~file_drag() = default;
  file_drag::state file_drag::now() const { return result; }

  bool file_drag::begin(std::string const &path, std::uintptr_t from)
  {
    result = state::failed;
    NSView *const view = (__bridge NSView *)reinterpret_cast<void *>(from);
    NSString *const name = [NSString stringWithUTF8String:path.c_str()];
    if(!view.window || !name) return false;
    NSPoint const at = view.window.mouseLocationOutsideOfEventStream;
    NSEvent *const event = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged
                                              location:at
                                         modifierFlags:0
                                             timestamp:NSProcessInfo.processInfo.systemUptime
                                          windowNumber:view.window.windowNumber
                                               context:nil
                                           eventNumber:0
                                            clickCount:1
                                              pressure:1];
    NSDraggingItem *const item = [[NSDraggingItem alloc] initWithPasteboardWriter:[NSURL fileURLWithPath:name]];
    NSPoint const here = [view convertPoint:at fromView:nil];
    [item setDraggingFrame:NSMakeRect(here.x - 16, here.y - 16, 32, 32)
                  contents:[NSWorkspace.sharedWorkspace iconForFile:name]];
    PlanetFileDragSource *const source = [PlanetFileDragSource new];
    source.state = state::dragging;
    source.alive = source;
    if(![view beginDraggingSessionWithItems:@[ item ] event:event source:source])
    {
      source.alive = nil;
      return false;
    }
    live = std::make_unique<session>(session{ source });
    result = state::dragging;
    return true;
  }

  // AppKit can't end a drag early. It goes on, but its result is ignored.
  void file_drag::cancel()
  {
    if(live) result = state::cancelled;
    live.reset();
  }

  void file_drag::poll()
  {
    if(!live) return;
    result = live->source.state;
    if(result != state::dragging) live.reset();
  }
}
