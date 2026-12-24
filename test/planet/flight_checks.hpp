#pragma once
#include "planet/engine_checks.hpp"
#include "planet/flight.hpp"

namespace planet::test
{
  // A flight with a held chord, changing parameters every 10 ms.
  inline std::vector<float> fly_offline(map const &m, int buffer)
  {
    auto const e = std::make_unique<engine>();
    auto const f = std::make_unique<flight>(*e);
    f->offline = true;
    f->start(m);
    for(int n : { 45, 52, 60 }) e->note_on(n, 0.8f);
    std::vector<float> out(48000 * 3);
    int const step = 480;
    for(int at = 0; at < int(out.size()); at += step)
    {
      float const t = float(at) / float(out.size());
      e->set(longitude, 285 + 10 * t);
      e->set(heading, 80 + 40 * t);
      e->set(morph, t);
      if(at == step * 150) e->set(tilt, 0.5f);
      if(at == step * 200) e->set(align, 1);
      // Buffers cross neither the parameter changes nor the end.
      for(int i = 0; i < step; i += buffer) f->render(out.data() + at + i, std::min(buffer, step - i));
    }
    return out;
  }

  inline int flight_checks(map const &mars)
  {
    result check;
    auto const a = fly_offline(mars, 64), again = fly_offline(mars, 64);
    check(a == again, "offline flight is repeatable");
    for(int const size : { 1, 256, 1024 })
    {
      auto const b = fly_offline(mars, size);
      float d = 0;
      for(std::size_t i = 0; i < a.size(); ++i) d = std::max(d, std::fabs(a[i] - b[i]));
      check(d < 1e-5f, "buffer size does not matter", d);
    }
    check(peak(a) > 0.02f && peak(a) <= 1, "flight is audible", peak(a));

    // The bank for a change starts one tick later, on the sample.
    auto const e = std::make_unique<engine>();
    auto const f = std::make_unique<flight>(*e);
    f->offline = true;
    f->start(mars);
    bank const *first = e->playing();
    std::vector<float> x(1600);
    e->set(longitude, 300);
    f->render(x.data(), 1600);
    check(e->playing() == first && !e->fading(), "still the old bank before the tick");
    f->render(x.data(), 1);
    check(e->fading(), "the new bank starts at the tick");
    f->render(x.data(), 1599);
    check(e->playing() != first && !e->fading() && e->playing()->from.longitude == 300, "and has faded in before the next");
    long const n = f->builds;
    for(int i = 0; i < 10; ++i) f->render(x.data(), 1600);
    e->set(morph, 1);
    for(int i = 0; i < 10; ++i) f->render(x.data(), 1600);
    check(f->builds == n, "no rebuild without a table change");
    std::printf("rebuild: %.1f ms, longest %.1f ms\n", f->build_ms.load(), f->max_build_ms.load());
    std::fflush(stdout);
    f->start(mars);
    check(e->playing() && f->running(), "starts again");
    f->stop();
    check(!f->running() && !e->playing(), "stops");
    f->render(x.data(), 1600);
    check(peak(x) == 0, "silent without a map");
    return check.failed;
  }
}
