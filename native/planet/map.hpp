// Read-only elevation map in plain latitude/longitude degrees. The map does not
// own its samples, so one copy can serve every plugin instance.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace planet
{
  struct map
  {
    std::int16_t const *data{ nullptr }; // metres; north to south, west to east
    int rows{ 0 }, cols{ 0 };
    double north{ 0 }, west{ 0 }; // outer edges of the first pixel
    double per_degree{ 1 };

    bool periodic{ false }; // whole Earth, in Web Mercator degrees

    explicit operator bool() const { return data != nullptr; }

    // Height in metres, interpolated between pixel centres. Positions outside
    // the map read its nearest edge.
    float at(double lat, double lon) const
    {
      double const y = std::clamp((north - lat) * per_degree - 0.5, 0.0, double(rows - 1));
      if(periodic) lon -= 360 * std::floor((lon - west) / 360);
      double const x = std::clamp((lon - west) * per_degree - 0.5, 0.0, double(cols - 1));
      int const r = std::min(int(y), rows - 2), c = std::min(int(x), cols - 2);
      float const fy = float(y - r), fx = float(x - c);
      std::int16_t const *p = data + std::size_t(r) * cols + c;
      float const a = p[0] + (p[1] - p[0]) * fx;
      float const b = p[cols] + (p[cols + 1] - p[cols]) * fx;
      return a + (b - a) * fy;
    }
  };

  constexpr std::uint32_t mars_id = 1, earth_id = 2; // saved with projects; never reuse a number
  constexpr int mars_rows = 4096, mars_cols = 7680;

  // The crop written by scripts/fetch-map: 24S-8N, 270-330E.
  inline map mars(std::int16_t const *data) { return { data, mars_rows, mars_cols, 8, 270, 128 }; }

  // The same crop after halve(), as the plugin embeds it.
  inline map mars_half(std::int16_t const *data) { return { data, mars_rows / 2, mars_cols / 2, 8, 270, 64 }; }

  // Half the resolution, each pixel the mean of 2 x 2. `store` holds the samples.
  inline map halve(map const &m, std::vector<std::int16_t> &store)
  {
    int const rows = m.rows / 2, cols = m.cols / 2;
    store.resize(std::size_t(rows) * cols);
    for(int r = 0; r < rows; ++r)
      for(int c = 0; c < cols; ++c)
      {
        std::int16_t const *p = m.data + std::size_t(2 * r) * m.cols + 2 * c;
        store[std::size_t(r) * cols + c] =
          std::int16_t(std::lround((p[0] + p[1] + p[m.cols] + p[m.cols + 1]) / 4.0));
      }
    return { store.data(), rows, cols, m.north, m.west, m.per_degree / 2 };
  }
}
