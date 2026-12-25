// What a window shows and controls. One per app or plugin instance.
#pragma once

#include "planet/engine.hpp"
#include "planet/flight.hpp"
#include "planet/view.hpp"

#include <atomic>
#include <string>

namespace planet
{
  // A user's edit in the window: begin, any number of values, end.
  struct edit
  {
    enum kind : int { begin, value, end } what;
    int param;
    float x;
  };

  struct model
  {
    engine &synth;
    flight &flying;
    map const &world; // may be empty; must not change while a window is open
    // Replaceable while the window is open.
    std::atomic<view_fn> view_code{ &draw_ridges };
    std::atomic<palette const *> mars_look{ &mars_colours }, earth_look{ &earth_colours };
    // Belongs to the window's thread.
    picture terrain, overview{ 240, 128, {}, {}, {} };
    palette const *overview_colours{ nullptr }; // that it was drawn with
    std::string notice; // about the last export
    double notice_until{ 0 }; // in ImGui's time
    bool dragging_out{ false };
    // Told about edits, on the window's thread. Plugins pass them to the host.
    void (*report)(void *user, edit e){ nullptr };
    void *user{ nullptr };
    void (*dirty)(void *){};
    void changed() { if(dirty) dirty(user); }
    void travel(destination d)
    {
      auto before = flying.place();
      flying.visit(d);
      if(before != flying.place()) changed();
    }
    bool editing[param_count]{};

    void begin(int i)
    {
      if(!editing[i] && report) report(user, { edit::begin, i, 0 });
      editing[i] = true;
    }
    void change(int i, float x)
    {
      float const before = synth.get(i);
      synth.set(i, x);
      if(float const now = synth.get(i); now != before && report) report(user, { edit::value, i, now });
    }
    void end(int i)
    {
      if(editing[i] && report) report(user, { edit::end, i, 0 });
      editing[i] = false;
    }
    // For a window that closes during a drag.
    void end_all()
    {
      for(int i = 0; i < param_count; ++i) end(i);
    }

    // Where each parameter's control was drawn, for tests.
    std::atomic<int> control_x[param_count]{}, control_y[param_count]{};

    model(flight &flying, map const &world) : synth(flying.synth), flying(flying), world(world) {}
  };
}
