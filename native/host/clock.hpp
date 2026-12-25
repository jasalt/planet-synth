#pragma once
#include <chrono>

namespace planet
{
  // Seconds since some fixed moment, for timing from Cljn.
  inline double clock_seconds()
  {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
}
