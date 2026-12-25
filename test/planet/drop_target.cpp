// Drags from a point in an X11 window to a window of its own, with the real
// pointer (XTest), and prints what arrives.
//   drop-target window x y take|refuse|escape|close
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char **argv)
{
  if(argc != 5) return 2;
  Display *d = XOpenDisplay(nullptr);
  if(!d) return 1;
  Window const from = std::strtoul(argv[1], nullptr, 10), root = DefaultRootWindow(d);
  std::string const how = argv[4];
  auto atom = [&](char const *name) { return XInternAtom(d, name, False); };
  XSetWindowAttributes a{};
  a.override_redirect = True;
  a.event_mask = StructureNotifyMask;
  Window self = XCreateWindow(d, root, 100, 700, 300, 200, 0, CopyFromParent, InputOutput, CopyFromParent,
                              CWOverrideRedirect | CWEventMask, &a);
  Atom const version = 5;
  XChangeProperty(d, self, atom("XdndAware"), XA_ATOM, 32, PropModeReplace, reinterpret_cast<unsigned char const *>(&version), 1);
  XMapRaised(d, self);
  XSync(d, False);

  int x, y;
  Window child;
  XTranslateCoordinates(d, from, root, std::atoi(argv[2]), std::atoi(argv[3]), &x, &y, &child);
  auto move = [&](int to_x, int to_y) {
    XTestFakeMotionEvent(d, -1, to_x, to_y, 0);
    XSync(d, False);
    usleep(100000);
  };
  move(x, y);
  XTestFakeButtonEvent(d, 1, True, 0);
  XSync(d, False);
  usleep(100000);
  for(int i = 1; i <= 4; ++i) move(x + (250 - x) * i / 4, y + (800 - y) * i / 4);

  Window source = 0;
  bool released = false, over = false;
  auto reply = [&](char const *type, long flags, long action) {
    XEvent e{};
    e.xclient.type = ClientMessage;
    e.xclient.window = source;
    e.xclient.message_type = atom(type);
    e.xclient.format = 32;
    e.xclient.data.l[0] = long(self);
    e.xclient.data.l[1] = flags;
    e.xclient.data.l[*type && type[4] == 'S' ? 4 : 2] = action;
    XSendEvent(d, source, False, NoEventMask, &e);
    XSync(d, False);
  };
  auto release = [&] {
    if(!released) XTestFakeButtonEvent(d, 1, False, 0);
    XSync(d, False);
    released = true;
  };
  for(int waited = 0; !over && waited < 400;)
  {
    if(!XPending(d))
    {
      usleep(10000);
      ++waited;
      continue;
    }
    XEvent e;
    XNextEvent(d, &e);
    if(e.type == SelectionNotify)
    {
      Atom type;
      int format;
      unsigned long n = 0, rest;
      unsigned char *data = nullptr;
      XGetWindowProperty(d, self, e.xselection.property, 0, 10000, True, AnyPropertyType, &type, &format, &n, &rest, &data);
      std::fwrite(data, 1, n, stdout);
      reply("XdndFinished", 1, long(atom("XdndActionCopy")));
      std::puts("finished 1");
      over = true;
    }
    if(e.type != ClientMessage) continue;
    Atom const type = e.xclient.message_type;
    if(type == atom("XdndEnter"))
    {
      source = Window(e.xclient.data.l[0]);
      if(Atom(e.xclient.data.l[2]) != atom("text/uri-list")) std::puts("no uri-list");
    }
    if(type == atom("XdndPosition"))
    {
      if(how == "close")
      {
        XDestroyWindow(d, self);
        XSync(d, False);
        usleep(200000);
        std::puts("closed");
        over = true;
        break;
      }
      reply("XdndStatus", how != "refuse", how != "refuse" ? long(atom("XdndActionCopy")) : 0);
      if(how == "escape")
      {
        int const key = XKeysymToKeycode(d, XK_Escape);
        XTestFakeKeyEvent(d, key, True, 0);
        XSync(d, False);
        usleep(200000);
        XTestFakeKeyEvent(d, key, False, 0);
        XSync(d, False);
      }
      else release();
    }
    if(type == atom("XdndLeave"))
    {
      std::puts(how == "refuse" ? "refused" : "left");
      over = true;
    }
    if(type == atom("XdndDrop"))
      XConvertSelection(d, atom("XdndSelection"), atom("text/uri-list"), atom("DATA"), self, Time(e.xclient.data.l[2]));
  }
  if(!over) std::puts("nothing arrived");
  release();
  usleep(100000);
  XCloseDisplay(d);
  return !over;
}
