// The standalone app's one engine and map. They live in libplanet.so, so code
// compiled at the REPL works on the same instances.
#pragma once

#include "planet/engine.hpp"
#include "planet/map.hpp"

namespace planet::live
{
  engine &synth();

  // Loads the file written by scripts/fetch-map. Later calls do nothing.
  bool load_map(char const *path);
  map const &world(); // false until loaded
  char const *error();

  void attach(); // play synth() through the running audio driver
}
