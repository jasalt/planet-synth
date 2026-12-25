// The parts of the standalone app that need AppKit. Main thread only.
#pragma once

namespace planet::mac
{
  bool on_main_thread(); // any thread
  void events(double seconds); // handles events, for when no window is open
}
