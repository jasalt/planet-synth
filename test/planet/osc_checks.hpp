#pragma once
#include "planet/scan_checks.hpp"

namespace planet::test
{
  inline int osc_checks(map const &mars)
  {
    result check;
    scanner s;
    auto const e = std::make_unique<engine>();
    e->set(attack, 0.001f);
    // Largest component that is not a harmonic of the note, relative to the
    // loudest harmonic. The frequencies fit the FFT exactly.
    auto alias_db = [&](bank const &b, double hz, double sr) {
      int const n = 1 << 16;
      e->reset();
      e->sample_rate = float(sr);
      e->play(&b);
      while(e->fading()) run(*e, 64);
      double const bin = std::round(hz * n / sr);
      e->note_on(69, 1);
      e->voices[0].phase = 0;
      std::vector<float> x(n);
      // Drive the voice directly at an exact frequency.
      float morphs[64], p[param_count], mix[64]{};
      std::fill(morphs, morphs + 64, 0.5f);
      for(int i = 0; i < param_count; ++i) p[i] = e->get(i);
      block const k{ float(sr), p, morphs, &b, nullptr, mix };
      voice v;
      v.state = voice::held;
      v.velocity = 1;
      v.env = 1;
      v.hz = float(bin * sr / n);
      for(int i = 0; i < n; i += 64) terrain_voice(v, k, x.data() + i, 64);
      fft const f(n);
      std::vector<fft::cplx> z(x.begin(), x.end());
      // Blackman window: phase is a float ratio, so allow for tiny drift.
      for(int i = 0; i < n; ++i)
        z[i] *= float(0.42 - 0.5 * std::cos(2 * M_PI * i / n) + 0.08 * std::cos(4 * M_PI * i / n));
      f.forward(z.data());
      double tone = 0, other = 0;
      for(int i = 4; i < n / 2; ++i)
      {
        double const near = std::fabs(i - std::round(i / bin) * bin);
        (near <= 4 ? tone : other) = std::max(near <= 4 ? tone : other, double(std::abs(z[i])));
      }
      return 20 * std::log10(other / tone);
    };
    double worst = -200;
    bank b, c;
    for(float const tilt : { 0.0f, 1.0f })
    {
      s.scan(mars, { .width = 12, .tilt = tilt }, b);
      for(double const sr : { 44100.0, 48000.0, 96000.0 })
        for(double const hz : { 27.5, 55.0, 110.3, 261.6, 440.0, 1046.5, 2093.0, 4186.0, 8000.0, 12543.0 })
        {
          double const db = alias_db(b, hz, sr);
          worst = std::max(worst, db);
          if(db > -60) std::printf("  tilt %g, %g Hz at %g: %.1f dB\n", tilt, hz, sr, db);
        }
    }
    std::printf("worst alias %.1f dB\n", worst);
    std::fflush(stdout);
    check(worst <= -60, "aliasing at most -60 dB", worst);

    // Pitch, from a bank with one harmonic.
    made_map const waves([](double, double lon) { return 1000 * std::sin(2 * M_PI * lon / 8); });
    s.scan(waves.m, { .latitude = -8, .longitude = 300, .heading = 0 }, b);
    e->reset();
    e->sample_rate = 48000;
    e->play(&b);
    while(e->fading()) run(*e, 64);
    e->note_on(57, 1);
    run(*e, 4800);
    double const f = hz(run(*e, 48000), 48000);
    check(std::fabs(f - 220) < 0.3, "A3 is 220 Hz", f);

    // Crossfade between two different places, and a Morph jump, with no step
    // larger than the sound itself makes.
    s.scan(mars, { .longitude = 285 }, b);
    s.scan(mars, { .latitude = -13, .longitude = 300 }, c);
    e->play(&b);
    while(e->fading()) run(*e, 64);
    float const still = max_step(run(*e, 9600));
    e->play(&c);
    check(e->fading(), "crossfade starts");
    auto x = run(*e, 960 + 64);
    check(!e->fading() && e->playing() == &c, "crossfade ends");
    float const moving = max_step(run(*e, 9600));
    check(max_step(x) < 1.5f * std::max(still, moving), "no click in a crossfade", max_step(x));
    e->set(morph, 1);
    x = run(*e, 4800);
    check(max_step(x) < 2.0f * std::max(still, max_step(run(*e, 9600))), "no click when Morph jumps", max_step(x));

    // Eight copies of one note at full velocity, the worst case.
    float top = 0;
    for(double const lon : { 280.0, 289.0, 300.0, 315.0 })
    {
      s.scan(mars, { .longitude = lon, .length = 10 }, b);
      e->play(&b);
      while(e->fading()) run(*e, 64);
      e->reset();
      for(int i = 0; i < 8; ++i)
      {
        e->note_on(45, 1);
        e->voices[i].note = 100 + i; // so the next note-on takes a new voice
      }
      for(auto &v : e->voices) v.note = 45;
      for(int m = 0; m <= 10; ++m)
      {
        e->set(morph, m / 10.0f);
        top = std::max(top, peak(run(*e, 9600)));
      }
    }
    std::printf("8 voices in phase peak at %.2f\n", top);
    std::fflush(stdout);
    check(top <= 1 && top > 0.5f, "8 voices do not clip", top);
    return check.failed;
  }
}
