// Parameter values: allowed range, knob position and text. The same for the
// engine, the UI and plugin hosts.
#pragma once

#include "planet/params.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace planet
{
  // The nearest allowed value of parameter i. x must be finite.
  inline float allowed(int i, float x)
  {
    param_info const &p = param_table[i];
    if(p.shape == scale::steps) x = std::round(x);
    if(p.shape == scale::wrap && (x < p.low || x > p.high))
    {
      float const span = p.high - p.low;
      x -= span * std::floor((x - p.low) / span);
    }
    return std::clamp(x, p.low, p.high);
  }

  // Knob position 0..1 of a value, and back. In double, so that a float value
  // survives the round trip.
  inline double knob_position(param_info const &p, double v)
  {
    double const low = p.low, high = p.high;
    return p.shape == scale::log ? std::log(v / low) / std::log(high / low) : (v - low) / (high - low);
  }
  inline double knob_value(param_info const &p, double x)
  {
    double const low = p.low, high = p.high;
    return p.shape == scale::log ? low * std::exp(x * std::log(high / low)) : low + (high - low) * x;
  }

  // Such as "-9.5°", "300 ms" or "On".
  inline void value_text(param_info const &p, double v, char *out, std::size_t size)
  {
    if(p.shape == scale::steps)
    {
      std::snprintf(out, size, "%s", p.steps[std::clamp(int(std::lround(v)), 0, int(p.high))]);
      return;
    }
    bool const seconds = !std::strcmp(p.unit, "s");
    if(seconds && v < 0.9995) std::snprintf(out, size, "%.0f ms", v * 1000);
    else if(seconds) std::snprintf(out, size, "%.1f s", v);
    // Adding 0 turns -0 into 0.
    else if(*p.unit) std::snprintf(out, size, "%.1f%s", std::round(v * 10) / 10 + 0.0, p.unit);
    else std::snprintf(out, size, "%.2f", std::round(v * 100) / 100 + 0.0);
  }
  // Reads what value_text writes; the unit may be left out. False if it is not
  // a value.
  inline bool text_value(param_info const &p, char const *text, double &v)
  {
    if(p.shape == scale::steps)
      for(int k = 0; k <= int(p.high); ++k)
        if(!std::strcmp(text, p.steps[k]))
        {
          v = k;
          return true;
        }
    char *end = nullptr;
    v = std::strtod(text, &end);
    if(end == text || !std::isfinite(v)) return false;
    while(*end == ' ') ++end;
    if(!std::strcmp(p.unit, "s") && !std::strncmp(end, "ms", 2)) v /= 1000;
    return true;
  }
}
