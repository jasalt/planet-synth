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
    flight &flying;
    map const &world; // may be empty; must not change while a window is open
    // Replaceable while the window is open.
    std::atomic<view_fn> view_code{ &draw_ridges };
    std::atomic<palette const *> colours{ &mars_colours };
    // Belongs to the window's thread.
    picture terrain, overview{ 240, 128, {}, {}, {} };
    palette const *overview_colours{ nullptr }; // that it was drawn with
    // Where each parameter's control was drawn, for tests.
    std::atomic<int> control_x[param_count]{}, control_y[param_count]{};

    model(flight &flying, map const &world) : synth(flying.synth), flying(flying), world(world) {}
  };
}
