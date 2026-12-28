#pragma once
#include "planet/engine.hpp"
#include "planet/test.hpp"
#include <memory>
#include <vector>

namespace planet::test
{
  inline std::vector<float> run(engine &e, int n)
  {
    std::vector<float> x(n);
    e.render(x.data(), n);
    return x;
  }
  inline double hz(std::vector<float> const &x, double sr)
  {
    int first = -1, last = 0, n = 0;
    for(int i = 1; i < int(x.size()); ++i)
      if(x[i - 1] < 0 && x[i] >= 0) { if(first < 0) first = i; else ++n; last = i; }
    return n ? n * sr / (last - first) : 0;
  }
  inline float peak(std::vector<float> const &x)
  {
    float p = 0;
    for(float v : x) p = std::max(p, std::fabs(v));
    return p;
  }
  inline float max_step(std::vector<float> const &x)
  {
    float p = 0;
    for(std::size_t i = 1; i < x.size(); ++i) p = std::max(p, std::fabs(x[i] - x[i - 1]));
    return p;
  }
  inline bool playing(engine const &e, int note)
  {
    for(auto const &v : e.voices)
      if(v.state == voice::held && v.note == note && v.next_note < 0) return true;
    return false;
  }

  inline int engine_checks()
  {
    result check;
    auto const e = std::make_unique<engine>();
    e->voice_code = &test_tone;
    check(peak(run(*e, 4800)) == 0, "silent without notes");
    e->note_on(69, 1);
    run(*e, 4800);
    auto x = run(*e, 48000);
    check(std::fabs(hz(x, 48000) - 440) < 0.5, "A4 is 440 Hz", hz(x, 48000));
    check(std::fabs(peak(x) - 0.5 / 4) < 1e-3, "level and headroom", peak(x));
    e->pitch_bend(1);
    check(std::fabs(hz(run(*e, 48000), 48000) - 493.88) < 0.6, "full bend is +2 semitones");
    e->pitch_bend(-1);
    check(std::fabs(hz(run(*e, 48000), 48000) - 392.0) < 0.6, "full bend down is -2 semitones");
    e->pitch_bend(0);
    e->note_off(69);
    run(*e, 48000);
    check(e->active() == 0, "release ends", e->active());
    e->note_on(60, 0.5f);
    e->note_on(60, 0);
    check(!playing(*e, 60), "velocity 0 is note-off");

    // Stealing: oldest released first, then oldest held, without a click.
    e->reset();
    e->set(release, 5);
    for(int i = 0; i < 8; ++i) e->note_on(48 + i, 1);
    run(*e, 4800);
    e->note_off(51);
    run(*e, 480);
    e->note_off(49);
    run(*e, 480);
    e->note_on(70, 1);
    x = run(*e, 4800);
    check(playing(*e, 70) && e->active() == 8, "steals a voice");
    bool released_49 = false;
    for(auto const &v : e->voices) released_49 |= v.note == 49 && v.state == voice::released;
    check(released_49, "takes the oldest released voice first");
    float const step = max_step(x);
    check(step < 0.06f, "no click when stealing", step);
    e->note_on(71, 1);
    run(*e, 480);
    check(playing(*e, 48) && playing(*e, 71), "then the other released voice");
    e->note_on(72, 1);
    run(*e, 480);
    check(!playing(*e, 48) && playing(*e, 50), "then the oldest held voice");
    e->note_on(73, 1);
    e->note_off(73);
    run(*e, 4800);
    check(!playing(*e, 73), "note-off during the steal fade is kept");

    // Eight full notes stay in range, and the sound is the same twice at any
    // block size.
    auto render = [&](int size) {
      engine &s = *e;
      s.reset();
      s.set(release, 0.1f);
      s.set(level, 0.5f);
      std::vector<float> all;
      for(int i = 0; i < 8; ++i) s.note_on(40 + 5 * i, 1);
      std::vector<float> b(size);
      while(all.size() < 48000) { s.render(b.data(), size); all.insert(all.end(), b.begin(), b.end()); }
      all.resize(48000);
      return all;
    };
    auto const a = render(64), b = render(64), c = render(1000);
    check(peak(a) <= 1, "8 full voices do not clip", peak(a));
    check(a == b, "repeatable");
    float d = 0;
    for(int i = 0; i < 48000; ++i) d = std::max(d, std::fabs(a[i] - c[i]));
    check(d < 1e-6f, "block size does not matter", d);

    // A stolen voice restarts inside a block, while Morph moves and banks
    // crossfade. One sample per block has no offsets to get wrong.
    bank low, high;
    for(int o = 0; o < octaves; ++o)
      for(int r = 0; r < rows; ++r)
        for(int i = 0; i < points; ++i)
        {
          float const x = std::sin(6.2831853f * i / points), amount = float(r) / (rows - 1);
          low.cycle(o, r)[i] = x * amount;
          high.cycle(o, r)[i] = -x * (1 - amount);
        }
    auto steal = [&](int size) {
      auto const s = std::make_unique<engine>();
      s->set(attack, 0.001f);
      s->play(&low);
      for(int i = 0; i < 8; ++i) s->note_on(40 + i, 1);
      for(int i = 0; i < 640; i += size) run(*s, size);
      s->set(morph, 1);
      s->play(&high);
      s->note_on(70, 1);
      std::vector<float> all;
      while(all.size() < 1280)
      {
        auto const part = run(*s, size);
        all.insert(all.end(), part.begin(), part.end());
      }
      return all;
    };
    auto const whole = steal(64), single = steal(1);
    d = 0;
    for(std::size_t i = 0; i < whole.size(); ++i) d = std::max(d, std::fabs(whole[i] - single[i]));
    check(d < 1e-6f, "a restart inside a block keeps Morph and the crossfade in place", d);

    e->set(heading, 370);
    check(e->get(heading) == 10, "heading wraps", e->get(heading));
    e->set(heading, -90);
    check(e->get(heading) == 270, "heading wraps below 0", e->get(heading));
    e->set(heading, 360);
    check(e->get(heading) == 360, "the top of a range is allowed", e->get(heading));
    e->set(width, 99);
    check(e->get(width) == 12, "values stay in range", e->get(width));
    e->set(align, 0.7f);
    check(e->get(align) == 1, "steps are whole", e->get(align));
    e->set(level, NAN);
    check(e->get(level) == 0.5f, "NaN is ignored", e->get(level));
    return check.failed;
  }
}
