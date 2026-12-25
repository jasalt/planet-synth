#pragma once

namespace planet
{
  // Sleeps. On the main thread of macOS this also runs the window, as AppKit
  // allows windows only there: a program with a window must keep calling this.
  void idle(double seconds);
  // The same until the window has drawn this many frames, or is closed.
  void idle_frames(int count);
}
