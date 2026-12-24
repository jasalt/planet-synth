// Checks for the C++ tests called from test/planet/*_test.jank.
#pragma once

#include <cstdio>

namespace planet::test
{
  struct result
  {
    int failed{ 0 };
    void operator()(bool ok, char const *what, double got = 0)
    {
      if(ok) return;
      ++failed;
      std::printf("FAILED: %s (got %g)\n", what, got);
      std::fflush(stdout);
    }
  };
}
