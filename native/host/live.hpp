// The standalone app's one engine and map. They live in libplanet.so, so code
// compiled at the REPL works on the same instances.
#pragma once

#include "planet/engine.hpp"
#include "planet/map.hpp"
#include "planet/window.hpp"

namespace planet::live
{
  engine &synth();

  // Loads the file written by scripts/fetch-map. Later calls do nothing.
  bool load_map(char const *path);
  map const &world(); // false until loaded
  char const *error();

  void attach(); // play synth() through the running audio driver

  // The window has its own thread. ui_code draws it and can be replaced at any
  // time.
  extern std::atomic<draw_fn> ui_code;
  bool open_window(); // waits until it is open; see error()
  void close_window();
  bool window_open();
  long window_frames();
  std::uintptr_t window_id(); // X11
  char const *window_renderer();
  bool screenshot(char const *path); // BMP of the next frame
}
