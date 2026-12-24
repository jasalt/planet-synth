// Helpers for the window tests, such as synthetic mouse input.
#pragma once

#include <cstdint>

namespace planet::test
{
  // Drags the left button vertically in X11 window `target`.
  bool drag(std::uintptr_t target, int x, int y0, int y1);
  bool same_file(char const *a, char const *b); // both exist, with equal contents
}
