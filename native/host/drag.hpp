// Helpers for the window tests, such as synthetic mouse input.
#pragma once

#include <cstdint>

namespace planet::test
{
  // Drags with the left button in `target`, an X11 window, NSView or HWND. On macOS,
  // call it from the main thread.
  bool drag(std::uintptr_t target, int x0, int y0, int x1, int y1);
  bool same_file(char const *a, char const *b); // both exist, with equal contents
}
