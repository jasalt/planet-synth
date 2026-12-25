#pragma once
#include "planet/scan.hpp"
#include <atomic>
#include <memory>

namespace planet
{
  // Where Earth can be visited. Web Mercator has no poles, and higher zoom
  // levels can lose the seabed.
  constexpr int max_latitude = 85, min_zoom = 3, max_zoom = 10;

  struct destination
  {
    float lat = 36.1f, lon = -112.1f;
    int zoom = 8;
    bool operator==(destination const &) const = default;
  };

  // Mercator northing, in the same units as longitude. The scan and drag
  // geometry stays Cartesian; only the controls show geographic latitude.
  inline double northing(double lat) { return std::asinh(std::tan(lat * M_PI / 180)) * 180 / M_PI; }
  inline double geographic(double y) { return std::atan(std::sinh(y * M_PI / 180)) * 180 / M_PI; }
  inline double span(int z) { return 360.0 / (1 << z); }
  inline strip project(destination d, strip s)
  {
    s.latitude = northing(d.lat);
    s.longitude = d.lon;
    s.width *= span(d.zoom) / 16;
    s.length *= span(d.zoom) / 16;
    return s;
  }

  struct patch
  {
    int z, x, y;
    std::vector<std::int16_t> pixels;
    map view() const
    {
      double const step = span(z);
      return { pixels.data(), 768, 768, 180 - (y - 1) * step, (x - 1) * step - 180, 256 / step };
    }
  };

  map globe();
  // One owner per flight. Only the atomic revision is read on the audio thread.
  class earth_tiles
  {
    struct loader;
    std::unique_ptr<loader> impl;
  public:
    earth_tiles();
    ~earth_tiles();
    std::atomic<unsigned> revision{ 0 };
    std::atomic<bool> online{ false };
    std::atomic<int> loaded{ 0 };
    std::atomic<bool> failed{ false };
    void request(destination d);
    void shutdown();
    void restore(std::shared_ptr<patch const> p);
    std::shared_ptr<patch const> current();
    static map select(destination d, std::shared_ptr<patch const> const &p);
  };
}
