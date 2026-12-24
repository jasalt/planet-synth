// Synthetic mouse input for the window tests.
#pragma once

#include <cstdint>

namespace planet::test
{
  // Drags the left button vertically in X11 window `target`.
  bool drag(std::uintptr_t target, int x, int y0, int y1);
}
