// See drag.hpp; drag() for macOS is in mac.mm. In the library because Xlib's macros (None, Status) would
// break later JIT compiles.
#include "host/drag.hpp"

#ifdef __linux__
  #include <X11/Xlib.h>
  #include <unistd.h>
#elif defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

#include <algorithm>
#include <fstream>
#include <iterator>

namespace planet::test
{
#ifdef __linux__
  bool drag(std::uintptr_t target, int x0, int y0, int x1, int y1)
  {
    Display *d = XOpenDisplay(nullptr);
    if(!d) return false;
    auto send = [&](int type, int x, int y, unsigned state) {
      XEvent e{};
      e.type = type;
      if(type == MotionNotify)
      {
        e.xmotion.window = target; e.xmotion.root = DefaultRootWindow(d);
        e.xmotion.x = x; e.xmotion.y = y; e.xmotion.state = state; e.xmotion.same_screen = True;
      }
      else
      {
        e.xbutton.window = target; e.xbutton.root = DefaultRootWindow(d);
        e.xbutton.x = x; e.xbutton.y = y; e.xbutton.button = Button1; e.xbutton.state = state; e.xbutton.same_screen = True;
      }
      XSendEvent(d, target, False, NoEventMask, &e);
      XFlush(d);
      usleep(40000);
    };
    send(MotionNotify, x0, y0, 0);
    send(ButtonPress, x0, y0, 0);
    for(int i = 1; i <= 5; ++i) send(MotionNotify, x0 + (x1 - x0) * i / 5, y0 + (y1 - y0) * i / 5, Button1Mask);
    send(ButtonRelease, x1, y1, Button1Mask);
    XCloseDisplay(d);
    return true;
  }
#elif defined(_WIN32)
  bool drag(std::uintptr_t target, int x0, int y0, int x1, int y1)
  {
    bool ok = true;
    auto send = [&](UINT type, int x, int y, WPARAM keys) {
      ok = PostMessageW(reinterpret_cast<HWND>(target), type, keys, MAKELPARAM(x, y)) && ok;
      Sleep(40);
    };
    send(WM_MOUSEMOVE, x0, y0, 0);
    send(WM_LBUTTONDOWN, x0, y0, MK_LBUTTON);
    for(int i = 1; i <= 5; ++i) send(WM_MOUSEMOVE, x0 + (x1 - x0) * i / 5, y0 + (y1 - y0) * i / 5, MK_LBUTTON);
    send(WM_LBUTTONUP, x1, y1, 0);
    return ok;
  }
#endif

  bool same_file(char const *a, char const *b)
  {
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    using it = std::istreambuf_iterator<char>;
    return x && y && std::equal(it(x), it(), it(y), it());
  }
}
