// What a window shows and controls. One per app or plugin instance.
#pragma once

#include "planet/engine.hpp"
#include "planet/flight.hpp"
#include "planet/view.hpp"

#include <atomic>

namespace planet
{
  struct model
  {
    engine &synth;
    map const &world; // may be empty; must not change while a window is open
    // Replaceable while the window is open.
    std::atomic<view_fn> view_code{ &draw_ridges };
    std::atomic<palette const *> colours{ &mars_colours };
    // Belongs to the window's thread.
    picture terrain;

    model(engine &synth, map const &world) : synth(synth), world(world) {}
  };
}
