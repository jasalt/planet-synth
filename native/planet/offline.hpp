// Offline rendering for listening tests: one engine, banks rebuilt on a fixed
// tick, WAV and picture output. Single-threaded; not used by the plugin.
#pragma once

#include "planet/flight.hpp"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace planet::offline
{
  constexpr int rate = 48000, tick = 1600; // 30 Hz

  struct session
  {
    engine synth;
    scanner scan;
    scan_fn code{ &scan_strip }; // change it only between renders
    bank banks[2];
    int current{ 0 };
    std::int16_t const *scanned{ nullptr }; // map data behind the current bank
    std::vector<float> out;
    std::vector<std::size_t> changes; // sample positions where a bank started

    void begin()
    {
      synth.reset();
      synth.silence();
      synth.sample_rate = rate;
      out.clear();
      changes.clear();
    }
    bank &spare()
    {
      settle();
      return banks[1 - current];
    }
    void use_spare()
    {
      current = 1 - current;
      // With nothing sounding there is nothing to fade from.
      if(synth.active() == 0) synth.silence();
      synth.play(&banks[current]);
      changes.push_back(out.size());
    }
    void fly(map const &m, strip const &s)
    {
      if(synth.playing() && scanned == m.data && banks[current].from == s) return;
      code(scan, m, s, spare());
      scanned = m.data;
      use_spare();
    }
    void render(int n)
    {
      out.resize(out.size() + n);
      synth.render(out.data() + out.size() - n, n);
    }

  private:
    void settle()
    {
      while(synth.fading()) render(max_block);
    }
  };

  inline session &it()
  {
    static auto const s = std::make_unique<session>();
    return *s;
  }

  // A band-limited saw in every row, at the scanner's RMS level.
  inline void saw(bank &b)
  {
    for(int o = 0; o < octaves; ++o)
    {
      double sum = 0;
      std::vector<float> x(points);
      for(int i = 0; i < points; ++i)
      {
        double v = 0;
        for(int k = 1; k <= std::max(1, top_harmonic >> o); ++k) v += std::sin(2 * M_PI * ((long(i) * k) % points) / points) / k;
        x[i] = float(v);
      }
      for(int k = 1; k <= top_harmonic; ++k) sum += 0.5 / (double(k) * k);
      for(int r = 0; r < rows; ++r)
        for(int i = 0; i < points; ++i) b.cycle(o, r)[i] = x[i] * float(0.25 / std::sqrt(sum));
    }
    b.from = strip{ .width = 0 };
  }

  // Compact results for the checks and the settings file.
  inline double peak()
  {
    float p = 0;
    for(float const x : it().out) p = std::isfinite(x) ? std::max(p, std::fabs(x)) : 1e9f;
    return p;
  }
  inline double level_db(double from, double to)
  {
    auto const &x = it().out;
    std::size_t const a = std::min(x.size(), std::size_t(from * rate)), b = std::min(x.size(), std::size_t(to * rate));
    double e = 1e-20;
    for(std::size_t i = a; i < b; ++i) e += double(x[i]) * x[i];
    return b > a ? 10 * std::log10(e / double(b - a)) : -200;
  }
  // Largest sample-to-sample step inside bank crossfades, relative to the
  // largest within 50 ms after each fade. Clicks give values well above 1.
  inline double fade_step()
  {
    auto const &x = it().out;
    double worst = 0;
    auto largest = [&](std::size_t a, std::size_t n) {
      float m = 0;
      for(std::size_t i = std::max<std::size_t>(a, 1); i < std::min(x.size(), a + n); ++i) m = std::max(m, std::fabs(x[i] - x[i - 1]));
      return m;
    };
    for(std::size_t const c : it().changes)
    {
      if(c < 2400) continue;
      float const around = std::max(largest(c - 2400, 2400), largest(c + 1024, 2400));
      if(around > 1e-4f) worst = std::max(worst, double(largest(c, 1024) / around));
    }
    return worst;
  }
  inline double checksum()
  {
    std::uint32_t h = 2166136261u;
    for(float const x : it().out)
    {
      std::uint32_t u;
      static_assert(sizeof u == sizeof x);
      __builtin_memcpy(&u, &x, 4);
      h = (h ^ u) * 16777619u;
    }
    return h;
  }

  inline void put(std::FILE *f, std::uint32_t v, int bytes)
  {
    for(int i = 0; i < bytes; ++i) std::fputc(int(v >> (8 * i)) & 255, f);
  }

  // 24-bit mono.
  inline bool write_wav(std::string const &path)
  {
    auto const &x = it().out;
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if(!f) return false;
    std::uint32_t const n = std::uint32_t(x.size() * 3);
    std::fputs("RIFF", f); put(f, 36 + n + n % 2, 4); std::fputs("WAVEfmt ", f);
    put(f, 16, 4); put(f, 1, 2); put(f, 1, 2); put(f, rate, 4); put(f, rate * 3, 4); put(f, 3, 2); put(f, 24, 2);
    std::fputs("data", f); put(f, n, 4);
    for(float const v : x) put(f, std::uint32_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 8388607.0f)), 3);
    if(n % 2) std::fputc(0, f);
    return std::fclose(f) == 0;
  }

  // The playing bank as stacked waveforms, front row at the bottom. BMP.
  inline bool write_picture(std::string const &path)
  {
    int const w = 768, h = 560;
    std::vector<std::uint8_t> px(w * h, 12);
    bank const &b = it().banks[it().current];
    for(int r = 0; r < rows; ++r)
      for(int x = 0, last = 0; x < w; ++x)
      {
        int const base = 60 + r * (h - 110) / (rows - 1);
        int const y = std::clamp(base - int(b.cycle(0, r)[x * points / w] * 60), 0, h - 1);
        // Rows are drawn back to front, each hiding what is behind it.
        for(int k = y; k < std::min(h, base + 60); ++k) px[k * w + x] = 12;
        int const a = x ? std::min(y, last) : y, z = x ? std::max(y, last) : y;
        for(int k = a; k <= z; ++k) px[k * w + x] = std::uint8_t(90 + 165 * r / (rows - 1));
        last = y;
      }
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if(!f) return false;
    std::fputs("BM", f); put(f, 54 + w * h * 3, 4); put(f, 0, 4); put(f, 54, 4);
    put(f, 40, 4); put(f, w, 4); put(f, h, 4); put(f, 1, 2); put(f, 24, 2);
    for(int i = 0; i < 6; ++i) put(f, 0, 4);
    for(int y = h - 1; y >= 0; --y)
      for(int x = 0; x < w; ++x)
      {
        int const v = px[y * w + x];
        std::fputc(v / 3, f); std::fputc(v * 5 / 8, f); std::fputc(v, f);
      }
    return std::fclose(f) == 0;
  }

  // ---- calls from ClojureNative ----
  inline void use_scanner(scan_fn f) { it().code = f; }
  inline map const &half(map const &m)
  {
    static std::vector<std::int16_t> store;
    static map const h = halve(m, store);
    return h;
  }
  inline void fly(map const &m, bool half_size, double lat, double lon, double heading, double width,
                  double length, double tilt, int align, bool per_bank)
  {
    it().fly(half_size ? half(m) : m,
             { lat, lon, heading, width, length, float(tilt), alignment(align),
               per_bank ? gain_mode::per_bank : gain_mode::per_row });
  }
  // On Earth, with only the embedded terrain.
  inline void fly_earth(destination d, double heading, double width, double length, double tilt, int align, bool per_bank)
  {
    it().fly(earth_tiles::select(d, nullptr),
             project(d, { 0, 0, heading, width, length, float(tilt), alignment(align),
                          per_bank ? gain_mode::per_bank : gain_mode::per_row }));
  }
}
