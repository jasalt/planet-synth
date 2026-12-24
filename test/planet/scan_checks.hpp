#pragma once
#include "planet/engine_checks.hpp"
#include "planet/scan.hpp"
#include <chrono>
#include <functional>

namespace planet::test
{
  // A small map whose height is f(lat, lon), covering 24S-8N, 270-330E.
  struct made_map
  {
    std::vector<std::int16_t> px;
    map m;
    explicit made_map(std::function<double(double, double)> f) : px(1024 * 1920)
    {
      m = { px.data(), 1024, 1920, 8, 270, 32 };
      for(int r = 0; r < 1024; ++r)
        for(int c = 0; c < 1920; ++c)
          px[r * 1920 + c] = std::int16_t(std::lround(f(8 - (r + 0.5) / 32, 270 + (c + 0.5) / 32)));
    }
  };
  inline float rms(float const *x, int n)
  {
    double e = 0;
    for(int i = 0; i < n; ++i) e += double(x[i]) * x[i];
    return float(std::sqrt(e / n));
  }
  inline double distance(float const *a, float const *b)
  {
    double e = 0;
    for(int i = 0; i < points; ++i) e += (a[i] - b[i]) * double(a[i] - b[i]);
    return std::sqrt(e / points);
  }
  // Mean squared harmonic levels of row r in octave o, index = harmonic.
  inline std::vector<double> levels(bank const &b, int o, int r)
  {
    fft const f(points);
    std::vector<fft::cplx> x(b.cycle(o, r), b.cycle(o, r) + points);
    f.forward(x.data());
    std::vector<double> out(points / 2);
    for(int k = 0; k < points / 2; ++k) out[k] = 2.0 * std::abs(x[k]) / points;
    return out;
  }

  inline int scan_checks(map const &mars)
  {
    result check;
    double lat, lon;
    locate({ .latitude = -9, .longitude = 300, .heading = 0, .width = 8, .length = 4 }, 1, 1, lat, lon);
    check(std::fabs(lat + 7) < 1e-9 && std::fabs(lon - 304) < 1e-9, "north: ahead is north, right is east");
    locate({ .latitude = -9, .longitude = 300, .heading = 90, .width = 8, .length = 4 }, 1, 1, lat, lon);
    check(std::fabs(lat + 13) < 1e-9 && std::fabs(lon - 302) < 1e-9, "east: ahead is east, right is south");

    scanner s;
    bank b, c;
    // A height that rises to the east only: flying north, each row is a pure
    // ramp, which the slope removal must flatten completely.
    made_map const ramp([](double, double lon) { return (lon - 300) * 1000; });
    s.scan(ramp.m, { .latitude = -8, .longitude = 300, .heading = 0 }, b);
    check(rms(b.cycle(0, 20), points) < 0.01f, "a plain slope is silent", rms(b.cycle(0, 20), points));

    // Eight waves across the strip become harmonic 8, for any heading.
    for(double const heading : { 0.0, 30.0, 90.0, 215.0 })
    {
      double const h = heading * M_PI / 180;
      made_map const waves([h](double lat, double lon) {
        double const right = (lon - 300) * std::cos(h) - (lat + 8) * std::sin(h);
        return 1000 * std::sin(2 * M_PI * right);
      });
      s.scan(waves.m, { .latitude = -8, .longitude = 300, .heading = heading, .width = 8 }, b);
      auto const l = levels(b, 0, 33);
      double rest = 0;
      for(int k = 1; k < 600; ++k) if(k != 8) rest = std::max(rest, l[k]);
      check(l[8] > 0.34 && rest < 0.02, "waves become harmonic 8", heading);
    }

    // Phase: a pattern that drifts sideways along the strip lines up again.
    made_map const drift([](double lat, double lon) {
      double const x = (lon - 300 + (lat + 8) * 0.7) / 8;
      return 800 * std::sin(2 * M_PI * x) + 500 * std::sin(6 * M_PI * x + 1);
    });
    strip d{ .latitude = -8, .longitude = 300, .heading = 0 };
    s.scan(drift.m, d, b);
    check(distance(b.cycle(0, 0), b.cycle(0, 63)) > 0.1, "raw rows drift apart");
    for(auto const a : { alignment::fundamental, alignment::best_match })
    {
      d.align = a;
      s.scan(drift.m, d, b);
      double const x = distance(b.cycle(0, 0), b.cycle(0, 63));
      check(x < 0.03, "aligned rows match", x);
    }

    // Gain: hills to the north, plains to the south.
    made_map const hills([](double lat, double lon) { return (lat > -8 ? 800 : 5) * std::sin(2 * M_PI * lon); });
    strip g{ .latitude = -8, .longitude = 300, .heading = 0 };
    s.scan(hills.m, g, b);
    g.gain = gain_mode::per_bank;
    s.scan(hills.m, g, c);
    float const quiet = rms(b.cycle(0, 5), points), loud = rms(b.cycle(0, 60), points);
    check(std::fabs(loud - 0.25f) < 0.01f, "relief reaches full level", loud);
    check(quiet > 0.005f && quiet < 0.03f, "plains stay quiet per row", quiet);
    check(rms(c.cycle(0, 5), points) < quiet / 5, "per bank keeps the full difference");
    made_map const flat([](double, double) { return 1234; });
    s.scan(flat.m, g, b);
    check(rms(b.data.data(), int(b.data.size())) < 1e-6f, "flat ground is silent");

    // Real terrain.
    for(double const width : { 1.0, 8.0, 12.0 })
      for(float const tilt : { -1.0f, 0.0f, 1.0f })
      {
        strip const m{ .width = width, .length = 10, .tilt = tilt };
        s.scan(mars, m, b);
        s.scan(mars, m, c);
        check(b.data == c.data, "same strip, same bank");
        float top = 0;
        bool finite = true;
        for(float const x : b.data) { finite &= std::isfinite(x); top = std::max(top, std::fabs(x)); }
        check(finite && top <= 1.0f, "bank peaks below 1", top);
        for(int o = 0; o < octaves; ++o)
        {
          auto const l = levels(b, o, 31);
          double over = 0;
          for(int k = std::max(1, top_harmonic >> o) + 1; k < points / 2; ++k) over = std::max(over, l[k]);
          check(over < 1e-6, "octave table is band-limited", over);
          check(l[0] < 1e-6, "no DC", l[0]);
        }
        // The step from the last sample to the first is like any other step.
        float seam = 0, inside = 0;
        for(int r = 0; r < rows; ++r)
        {
          float const *x = b.cycle(0, r);
          seam = std::max(seam, std::fabs(x[0] - x[points - 1]));
          for(int i = 1; i < points; ++i) inside = std::max(inside, std::fabs(x[i] - x[i - 1]));
        }
        check(seam <= inside * 1.05f, "loop seam", seam / inside);
      }

    auto const t0 = std::chrono::steady_clock::now();
    for(int i = 0; i < 20; ++i)
      s.scan(mars, { .longitude = 285.0 + i, .tilt = 0.3f, .align = alignment::best_match }, b);
    double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20;
    std::printf("scan takes %.1f ms\n", ms);
    std::fflush(stdout);
    check(ms < 33, "scan fits a 30 Hz tick", ms);
    return check.failed;
  }
}
