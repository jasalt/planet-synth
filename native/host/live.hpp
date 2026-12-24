// The standalone app's one engine and map. They live in libplanet.so, so code
// compiled at the REPL works on the same instances.
#pragma once

#include "planet/engine.hpp"
#include "planet/flight.hpp"
#include "planet/map.hpp"
#include "planet/model.hpp"
#include "planet/window.hpp"

namespace planet::live
{
  engine &synth();
  flight &flying(); // rebuilds synth()'s wavetable

  // Loads the file written by scripts/fetch-map. Later calls do nothing.
  bool load_map(char const *path);
  map const &world(); // false until loaded
  char const *error();

  // Play synth() on the audio driver, and start the flight if the map is loaded.
  void attach();
  // The audio callback, for tests that render without a driver.
  void source(float *out, int n);

  // The window has its own thread. Load the map before opening it. ui_code
  // draws it and can be replaced at any time.
  model &shown();
  int control_x(int param); // where the window shows a parameter, for tests
  int control_y(int param);
  bool has_waveform(); // a cycle that is not flat is ready to show
  extern std::atomic<draw_fn> ui_code;
  bool open_window(); // waits until it is open; see error()
  void close_window();
  bool window_open();
  long window_frames();
  std::uintptr_t window_id(); // X11
  char const *window_renderer();
  bool screenshot(char const *path); // BMP of the next frame
}
