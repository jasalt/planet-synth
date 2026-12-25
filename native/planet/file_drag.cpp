// See file_drag.hpp. https://www.freedesktop.org/wiki/Specifications/XDND/
// macOS: file_drag_mac.mm.
#ifdef __linux__
#include "planet/file_drag.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>

#include <algorithm>
#include <atomic>
#include <chrono>

namespace planet
{
  namespace
  {
    using clock = std::chrono::steady_clock;

    std::string file_uri(std::string const &path)
    {
      std::string out = "file://";
      for(unsigned char const c : path)
      {
        bool const plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '/' || c == '-' || c == '_' || c == '.' || c == '~';
        constexpr char hex[] = "0123456789ABCDEF";
        if(plain) out += char(c);
        else (((out += '%') += hex[c >> 4]) += hex[c & 15]);
      }
      return out;
    }

    // A target can close at any time, and Xlib's default error handler ends the
    // process. While one of these exists, errors on `ours` are ignored; others
    // go to the handler that was there.
    thread_local Display *ours = nullptr;
    std::atomic<XErrorHandler> others{ nullptr };
    int on_error(Display *d, XErrorEvent *e)
    {
      if(d == ours) return 0;
      XErrorHandler const f = others;
      return f && f != &on_error ? f(d, e) : 0;
    }
    struct quiet
    {
      Display *d;
      explicit quiet(Display *d) : d(d)
      {
        ours = d;
        XErrorHandler const before = XSetErrorHandler(&on_error);
        if(before != &on_error) others = before;
      }
      ~quiet()
      {
        XSync(d, False);
        XSetErrorHandler(others);
        ours = nullptr;
      }
    };
  }

  struct file_drag::session
  {
    Display *d{ nullptr };
    Window root{}, self{}, from{};
    std::string uri;
    Atom aware, proxy, enter, position, status, leave, drop, finished, selection, copy, list, targets, stamp;
    Cursor yes{}, no{};

    enum { moving, released, dropping } phase{ moving };
    Window target{}, inbox{}; // inbox: where the target's messages go
    int version{ 0 };
    bool accepts{ false }, waiting{ false }; // waiting for XdndStatus
    int x{ 0 }, y{ 0 }, sent_x{ 0 }, sent_y{ 0 };
    bool sent{ false };
    clock::time_point deadline;

    ~session()
    {
      if(!d) return;
      {
        quiet const q(d);
        if(phase != dropping) go(None, None, 0);
        XUndefineCursor(d, from);
        if(yes) XFreeCursor(d, yes);
        if(no) XFreeCursor(d, no);
        if(self) XDestroyWindow(d, self);
      }
      XCloseDisplay(d);
    }

    bool start(std::string const &path, Window source)
    {
      d = XOpenDisplay(nullptr);
      if(!d) return false;
      quiet const q(d);
      from = source;
      uri = file_uri(path) + "\r\n";
      root = DefaultRootWindow(d);
      auto atom = [&](char const *name) { return XInternAtom(d, name, False); };
      aware = atom("XdndAware");
      proxy = atom("XdndProxy");
      enter = atom("XdndEnter");
      position = atom("XdndPosition");
      status = atom("XdndStatus");
      leave = atom("XdndLeave");
      drop = atom("XdndDrop");
      finished = atom("XdndFinished");
      selection = atom("XdndSelection");
      copy = atom("XdndActionCopy");
      list = atom("text/uri-list");
      targets = atom("TARGETS");
      stamp = atom("PLANET_TIME");
      self = XCreateSimpleWindow(d, root, -10, -10, 1, 1, 0, 0, 0); // never shown
      XSelectInput(d, self, PropertyChangeMask);
      yes = XCreateFontCursor(d, XC_hand2);
      no = XCreateFontCursor(d, XC_X_cursor);
      XDefineCursor(d, from, no);
      XSetSelectionOwner(d, selection, self, time());
      return XGetSelectionOwner(d, selection) == self;
    }

    // The X server's time. Targets may refuse CurrentTime.
    Time time()
    {
      XChangeProperty(d, self, stamp, XA_INTEGER, 32, PropModeAppend, nullptr, 0);
      XEvent e;
      XWindowEvent(d, self, PropertyChangeMask, &e);
      return e.xproperty.time;
    }

    // A property that holds one number.
    bool number(Window w, Atom name, Atom type, unsigned long &out)
    {
      Atom got;
      int format;
      unsigned long n = 0, rest;
      unsigned char *data = nullptr;
      bool const ok = XGetWindowProperty(d, w, name, 0, 1, False, type, &got, &format, &n, &rest, &data) == Success &&
                      got == type && format == 32 && n == 1;
      if(ok) out = *reinterpret_cast<unsigned long *>(data);
      if(data) XFree(data);
      return ok;
    }

    // The outermost window under the pointer that takes drops. None over the
    // window where the drag began, even if a host's window around it does.
    void find(Window &w, Window &to, int &v)
    {
      w = to = None;
      v = 0;
      Window at = root, child = None;
      int px, py;
      while(XTranslateCoordinates(d, root, at, x, y, &px, &py, &child) && child != None)
      {
        at = child;
        if(at == from)
        {
          w = to = None;
          return;
        }
        if(w != None) continue;
        unsigned long p = None, same = None, theirs = 0;
        Window const box = number(at, proxy, XA_WINDOW, p) && number(p, proxy, XA_WINDOW, same) && same == p ? p : at;
        if(!number(box, aware, XA_ATOM, theirs) || theirs < 3) continue;
        w = at;
        to = box;
        v = int(std::min(theirs, 5ul));
      }
    }

    void send(Atom type, long b = 0, long c = 0, long e3 = 0, long e4 = 0)
    {
      XEvent e{};
      e.xclient.type = ClientMessage;
      e.xclient.window = target;
      e.xclient.message_type = type;
      e.xclient.format = 32;
      long const l[] = { long(self), b, c, e3, e4 };
      std::copy_n(l, 5, e.xclient.data.l);
      XSendEvent(d, inbox, False, NoEventMask, &e);
    }

    void go(Window w, Window to, int v)
    {
      if(target != None) send(leave);
      target = w;
      inbox = to;
      version = v;
      accepts = waiting = sent = false;
      if(target != None) send(enter, long(version) << 24, long(list));
    }

    void tell_position()
    {
      if(target == None || waiting || (sent && sent_x == x && sent_y == y)) return;
      send(position, 0, long(x) << 16 | (y & 0xFFFF), long(time()), long(copy));
      sent_x = x;
      sent_y = y;
      sent = waiting = true;
    }

    void answer(XSelectionRequestEvent const &r)
    {
      XEvent e{};
      e.xselection.type = SelectionNotify;
      e.xselection.requestor = r.requestor;
      e.xselection.selection = r.selection;
      e.xselection.target = r.target;
      e.xselection.time = r.time;
      Atom const to = r.property != None ? r.property : r.target;
      if(r.target == list)
      {
        XChangeProperty(d, r.requestor, to, list, 8, PropModeReplace,
                        reinterpret_cast<unsigned char const *>(uri.data()), int(uri.size()));
        e.xselection.property = to;
      }
      else if(r.target == targets)
      {
        Atom const all[] = { targets, list };
        XChangeProperty(d, r.requestor, to, XA_ATOM, 32, PropModeReplace, reinterpret_cast<unsigned char const *>(all), 2);
        e.xselection.property = to;
      }
      XSendEvent(d, r.requestor, False, NoEventMask, &e);
    }

    bool escape()
    {
      char keys[32];
      XQueryKeymap(d, keys);
      int const k = XKeysymToKeycode(d, XK_Escape);
      return k && (keys[k / 8] >> (k % 8) & 1);
    }

    state poll()
    {
      quiet const q(d);
      while(XPending(d))
      {
        XEvent e;
        XNextEvent(d, &e);
        if(e.type == SelectionRequest) answer(e.xselectionrequest);
        if(e.type != ClientMessage || target == None || Window(e.xclient.data.l[0]) != target) continue;
        if(e.xclient.message_type == status)
        {
          waiting = false;
          accepts = e.xclient.data.l[1] & 1;
        }
        if(e.xclient.message_type == finished && phase == dropping)
          return version < 5 || (e.xclient.data.l[1] & 1) ? state::dropped : state::failed;
      }
      if(phase == dropping) return clock::now() < deadline ? state::dragging : state::failed;
      if(phase == moving)
      {
        Window r, c;
        int wx, wy;
        unsigned buttons = 0;
        bool const here = XQueryPointer(d, root, &r, &c, &x, &y, &wx, &wy, &buttons);
        if(!here || escape()) return state::cancelled;
        Window w, to;
        int v;
        find(w, to, v);
        if(w != target) go(w, to, v);
        if(!(buttons & Button1Mask))
        {
          phase = released;
          deadline = clock::now() + std::chrono::seconds(2);
        }
        XDefineCursor(d, from, accepts ? yes : no);
      }
      // The target must have answered for the place of the drop.
      tell_position();
      if(phase == moving) return state::dragging;
      if(target == None) return state::cancelled;
      if(waiting) return clock::now() < deadline ? state::dragging : state::cancelled;
      if(!accepts) return state::cancelled;
      send(drop, 0, long(time()));
      phase = dropping;
      deadline = clock::now() + std::chrono::seconds(10);
      return state::dragging;
    }
  };

  file_drag::file_drag() = default;
  file_drag::~file_drag() = default;
  file_drag::state file_drag::now() const { return result; }

  bool file_drag::begin(std::string const &path, std::uintptr_t from)
  {
    live = std::make_unique<session>();
    result = live->start(path, Window(from)) ? state::dragging : state::failed;
    if(result == state::failed) live.reset();
    return result == state::dragging;
  }

  void file_drag::cancel()
  {
    if(live) result = state::cancelled;
    live.reset();
  }

  void file_drag::poll()
  {
    if(!live) return;
    result = live->poll();
    if(result != state::dragging) live.reset();
  }
}
#endif
