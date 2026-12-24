// The terrain view: ridgelines in perspective, drawn into a small pixel buffer.
// Each line is one row of the wavetable, from the rear edge (Morph 0, nearest)
// to the front (Morph 1). Land beside the scanned strip is drawn darker, and
// the row that Morph plays has the accent colour.
#pragma once

#include "planet/palette.hpp"
#include "planet/scan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace planet
{
  struct picture
  {
    int columns{ 640 }, lines{ 280 };
    std::vector<std::uint32_t> pixels;
    std::vector<int> top; // working memory: highest line drawn so far per column
    std::vector<float> heights;
  };

  // Draws the land under `s` into `out`.
  using view_fn = void (*)(picture &out, map const &m, strip const &s, float morph, palette const &c);

  // a to b by t (0..1), brightness times `light`.
  inline std::uint32_t mix_colour(std::uint32_t a, std::uint32_t b, float t, float light = 1)
  {
    std::uint32_t out = 0xFF000000u;
    for(int s = 0; s < 24; s += 8)
    {
      float const x = float(a >> s & 255), y = float(b >> s & 255);
      out |= std::uint32_t(std::clamp((x + (y - x) * t) * light, 0.0f, 255.0f)) << s;
    }
    return out;
  }
  inline std::uint32_t land_colour(palette const &c, float metres, float light)
  {
    float const x = std::clamp((metres + 5000) / 10000, 0.0f, 0.9999f) * 4;
    return mix_colour(c.land[int(x)], c.land[int(x) + 1], x - std::floor(x), light);
  }

  // The whole map from above, north up, lit from the west.
  inline void draw_overview(picture &out, map const &m, palette const &c)
  {
    int const w = out.columns, h = out.lines;
    double const step = m.cols / m.per_degree / w; // degrees per pixel
    out.pixels.resize(std::size_t(w) * h);
    for(int y = 0; y < h; ++y)
    {
      float before = 0;
      for(int x = -1; x < w; ++x)
      {
        float v = 0;
        for(int k = 0; k < 16; ++k)
          v += m.at(m.north - (y + (k / 4 + 0.5) / 4) * step, m.west + (x + (k % 4 + 0.5) / 4) * step) / 16;
        if(x >= 0) out.pixels[std::size_t(y) * w + x] = land_colour(c, v, std::clamp(0.7f + (v - before) / 1500, 0.35f, 1.2f));
        before = v;
      }
    }
  }

  // How much further away the front row is than the rear one.
  constexpr float view_depth = 1.7f;

  // Where the row at y (0..1, rear to front) stands, as a share of the height.
  inline float ridge_base(float y) { return 0.12f + 0.68f / (1 + view_depth * y); }

  inline void draw_ridges(picture &out, map const &m, strip const &s, float morph, palette const &c)
  {
    int const w = out.columns, h = out.lines;
    out.pixels.resize(std::size_t(w) * h);
    out.top.assign(w, h);
    out.heights.resize(std::size_t(rows) * w);
    float low = 1e9f, high = -1e9f;
    for(int r = 0; r < rows; ++r)
    {
      double const y = r / double(rows - 1), z = 1 + view_depth * y;
      double lat0, lon0, lat1, lon1;
      locate(s, 0.5 - 0.55 * z, y, lat0, lon0);
      locate(s, 0.5 + 0.55 * z, y, lat1, lon1);
      for(int x = 0; x < w; ++x)
      {
        double const t = (x + 0.5) / w;
        float const v = m.at(lat0 + (lat1 - lat0) * t, lon0 + (lon1 - lon0) * t);
        out.heights[std::size_t(r) * w + x] = v;
        low = std::min(low, v);
        high = std::max(high, v);
      }
    }
    for(int y = 0; y < h; ++y)
      std::fill_n(out.pixels.begin() + std::size_t(y) * w, w, mix_colour(c.background, c.sky, float(y) / h));

    // Plains stay flat: relief below 1500 m does not fill the picture.
    float const middle = (low + high) / 2, scale = 0.36f * h / std::max(high - low, 1500.0f);
    int const played = int(std::lround(std::clamp(morph, 0.0f, 1.0f) * (rows - 1)));
    // From the nearest row back, drawing only what rises above earlier rows.
    for(int r = 0; r < rows; ++r)
    {
      float const y = r / float(rows - 1), z = 1 + view_depth * y;
      float const base = h * ridge_base(y), haze = 0.35f * y;
      float const *v = out.heights.data() + std::size_t(r) * w;
      int last = 0;
      for(int x = 0; x < w; ++x)
      {
        int const at = std::clamp(int(base - (v[x] - middle) * scale / z), 0, h - 1);
        bool const inside = std::fabs((x + 0.5f) / w - 0.5f) * 1.1f * z <= 0.5f;
        float const slope = (v[std::min(x + 1, w - 1)] - v[std::max(x - 1, 0)]) * scale;
        float const light = (inside ? 1.0f : 0.4f) * std::clamp(1 + 0.25f * slope, 0.5f, 1.5f);
        auto put = [&](int row, std::uint32_t colour) { out.pixels[std::size_t(row) * w + x] = colour; };
        // The ground between the row before and this one.
        std::uint32_t const ground = mix_colour(land_colour(c, v[x], 0.5f * light), c.sky, haze);
        for(int k = at; k < out.top[x]; ++k) put(k, ground);
        // The line, joined to its neighbour on the left.
        std::uint32_t const line = r == played && inside ? c.accent : mix_colour(land_colour(c, v[x], light), c.sky, haze);
        int const to = x ? std::clamp(last, at - 24, at + 24) : at;
        for(int k = std::min(at, to); k <= std::max(at, to) && k < out.top[x]; ++k) put(k, line);
        last = at;
        out.top[x] = std::min(out.top[x], at);
      }
    }
  }
}
