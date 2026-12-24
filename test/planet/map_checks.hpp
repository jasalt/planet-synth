#pragma once
#include "planet/map.hpp"
#include "planet/test.hpp"

namespace planet::test
{
  // Exact source pixels are checked against `m`, the loaded Mars crop.
  inline int map_checks(map const &m)
  {
    result check;
    auto px = [&](int r, int c) { return float(m.data[r * m.cols + c]); };
    auto at = [&](int r, int c) { return m.at(8 - (r + 0.5) / 128, 270 + (c + 0.5) / 128); };
    for(int r : { 0, 1, 1023, 1024, 2240, 4094, 4095 })
      for(int c : { 0, 1, 2176, 7678, 7679 })
        check(std::fabs(at(r, c) - px(r, c)) < 0.01f, "pixel centre", at(r, c));
    // Halfway across the seam between the two source tiles.
    check(std::fabs(m.at(0, 270 + 2176.5 / 128) - (px(1023, 2176) + px(1024, 2176)) / 2) < 0.01f, "equator");
    check(m.at(50, 0) == px(0, 0) && m.at(-90, 400) == px(4095, 7679), "outside reads the edge");
    std::vector<std::int16_t> store;
    map const h = halve(m, store);
    double worst = 0;
    for(int i = 0; i < 1000; ++i)
    {
      double const lat = -16 + 0.016 * i, lon = 278 + 0.044 * i;
      worst = std::max(worst, std::fabs(double(h.at(lat, lon)) - m.at(lat, lon)));
    }
    check(h.rows == 2048 && h.cols == 3840 && worst < 1500, "half resolution follows the map", worst);
    double sum = 0;
    for(int i = 0; i < 1000; ++i) sum += h.at(-16 + 0.016 * i, 300) - m.at(-16 + 0.016 * i, 300);
    check(std::fabs(sum / 1000) < 5, "half resolution is not shifted", sum / 1000);
    return check.failed;
  }
}
