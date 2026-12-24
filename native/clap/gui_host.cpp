// Window test for the plugin, as a host would use it: embeds two instances in
// X11 windows, drags in one of them, copies its state to the other, resizes, hides, closes and reopens.
//   clap-gui-host plugin.clap
#include "host/drag.hpp"

#include <clap/clap.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
  Display *display;
  int failed = 0;
  void check(bool ok, char const *what)
  {
    if(ok) return;
    ++failed;
    std::printf("FAILED: %s\n", what);
  }

  struct instance
  {
    clap_host_t host{};
    clap_plugin_t const *plugin{};
    clap_plugin_gui_t const *gui{};
    clap_plugin_timer_support_t const *ticks{};
    clap_plugin_state_t const *state{};
    std::set<clap_id> timers;
    int dirty{ 0 };
    Window parent{};
  };
  clap_id next_timer = 1;
  instance &of(clap_host_t const *h) { return *static_cast<instance *>(h->host_data); }
  bool timer_add(clap_host_t const *h, uint32_t, clap_id *id)
  {
    of(h).timers.insert(*id = next_timer++);
    return true;
  }
  bool timer_remove(clap_host_t const *h, clap_id id) { return of(h).timers.erase(id) == 1; }
  clap_host_timer_support_t const timer_support = { timer_add, timer_remove };
  void mark_dirty(clap_host_t const *h) { ++of(h).dirty; }
  clap_host_state_t const host_state = { mark_dirty };

  // Streams that move at most 5 bytes at a time, as hosts may.
  bool save(instance const &i, std::string &to)
  {
    clap_ostream_t const s = { &to, [](clap_ostream_t const *o, void const *data, uint64_t n) {
                                n = std::min<uint64_t>(n, 5);
                                static_cast<std::string *>(o->ctx)->append(static_cast<char const *>(data), n);
                                return int64_t(n);
                              } };
    return i.state->save(i.plugin, &s);
  }
  bool load(instance const &i, std::string from)
  {
    clap_istream_t const s = { &from, [](clap_istream_t const *in, void *data, uint64_t n) {
                                auto &rest = *static_cast<std::string *>(in->ctx);
                                n = std::min<uint64_t>({ n, 5, rest.size() });
                                std::memcpy(data, rest.data(), n);
                                rest.erase(0, n);
                                return int64_t(n);
                              } };
    return i.state->load(i.plugin, &s);
  }

  void const *extension(clap_host_t const *, char const *id)
  {
    if(!std::strcmp(id, CLAP_EXT_STATE)) return &host_state;
    return std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) ? nullptr : &timer_support;
  }
  void nothing(clap_host_t const *) {}

  // The host's main loop.
  void run(std::vector<instance *> const &all, int ms)
  {
    for(int t = 0; t < ms; t += 16)
    {
      for(auto *i : all)
        for(clap_id const id : std::set<clap_id>(i->timers)) i->ticks->on_timer(i->plugin, id);
      while(XPending(display))
      {
        XEvent e;
        XNextEvent(display, &e);
      }
      usleep(16000);
    }
  }

  void create(instance &i, clap_plugin_factory_t const *factory)
  {
    i.host = { CLAP_VERSION_INIT, &i, "planet-synth gui host", "", "", "1", extension, nothing, nothing, nothing };
    i.plugin = factory->create_plugin(factory, &i.host, factory->get_plugin_descriptor(factory, 0)->id);
    check(i.plugin && i.plugin->init(i.plugin), "create");
    i.gui = static_cast<clap_plugin_gui_t const *>(i.plugin->get_extension(i.plugin, CLAP_EXT_GUI));
    i.ticks = static_cast<clap_plugin_timer_support_t const *>(i.plugin->get_extension(i.plugin, CLAP_EXT_TIMER_SUPPORT));
    i.state = static_cast<clap_plugin_state_t const *>(i.plugin->get_extension(i.plugin, CLAP_EXT_STATE));
  }
  bool open(instance &i)
  {
    uint32_t w = 0, h = 0;
    if(!i.gui->is_api_supported(i.plugin, CLAP_WINDOW_API_X11, false)) return false;
    if(!i.gui->create(i.plugin, CLAP_WINDOW_API_X11, false) || !i.gui->get_size(i.plugin, &w, &h)) return false;
    i.parent = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, w, h, 0, 0, 0);
    // Not placed by the window manager: XGetImage fails for windows that are
    // partly off the screen.
    XSetWindowAttributes unmanaged{};
    unmanaged.override_redirect = True;
    XChangeWindowAttributes(display, i.parent, CWOverrideRedirect, &unmanaged);
    XMapWindow(display, i.parent);
    XSync(display, False);
    clap_window_t cw{};
    cw.api = CLAP_WINDOW_API_X11;
    cw.x11 = i.parent;
    return i.gui->set_parent(i.plugin, &cw) && i.gui->show(i.plugin);
  }
  void close(instance &i)
  {
    i.gui->destroy(i.plugin);
    check(i.timers.empty(), "timer removed on close");
    XDestroyWindow(display, i.parent);
    XSync(display, False);
  }

  Window child(instance const &i)
  {
    Window root, parent, *list = nullptr, found = 0;
    unsigned n = 0;
    if(XQueryTree(display, i.parent, &root, &parent, &list, &n) && n == 1) found = list[0];
    if(list) XFree(list);
    return found;
  }
  std::vector<unsigned long> pixels(instance const &i)
  {
    std::vector<unsigned long> out;
    Window const w = child(i);
    XWindowAttributes a{};
    if(!w || !XGetWindowAttributes(display, w, &a) || a.map_state != IsViewable) return out;
    XImage *m = XGetImage(display, w, 0, 0, unsigned(a.width), unsigned(a.height), AllPlanes, ZPixmap);
    if(!m) return out;
    for(int y = 0; y < a.height; y += 2)
      for(int x = 0; x < a.width; x += 2) out.push_back(XGetPixel(m, x, y) & 0xFFFFFF);
    XDestroyImage(m);
    return out;
  }
  bool drawn(std::vector<unsigned long> const &p)
  {
    return std::set<unsigned long>(p.begin(), p.end()).size() > 20;
  }
  // The part below the terrain view: the controls. 960 x 600: from y = 440.
  std::vector<unsigned long> knob(instance const &i)
  {
    auto const p = pixels(i);
    return p.size() == 480 * 300 ? std::vector(p.begin() + 480 * 220, p.end()) : std::vector<unsigned long>{};
  }
}

int main(int argc, char **argv)
{
  if(argc < 2) return 2;
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  display = XOpenDisplay(nullptr);
  void *so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if(!display || !so)
  {
    std::printf("FAILED: %s\n", display ? dlerror() : "no display");
    return 1;
  }
  auto const *entry = static_cast<clap_plugin_entry_t const *>(dlsym(so, "clap_entry"));
  entry->init(argv[1]);
  auto const *factory = static_cast<clap_plugin_factory_t const *>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  {
    instance a, b;
    create(a, factory);
    create(b, factory);
    bool const ok = a.gui && b.gui && a.state && b.state && open(a) && open(b);
    check(ok, "two windows open");
    if(!ok) return 1;
    run({ &a, &b }, 600);
    check(drawn(pixels(a)) && drawn(pixels(b)), "both windows show the UI");

    // The Morph knob is centred on (526, 536). End above the controls, as they
    // light up under the pointer.
    auto const a0 = knob(a), b0 = knob(b);
    check(planet::test::drag(child(a), 526, 536, 526, 420), "mouse events sent");
    run({ &a, &b }, 400);
    check(!a0.empty() && knob(a) != a0, "the knob follows a drag");
    check(!b0.empty() && knob(b) == b0, "the other instance does not");

    // Cloning.
    check(a.dirty > 0 && b.dirty == 0, "only the changed instance reports unsaved changes");
    std::string saved, again;
    check(save(a, saved), "save");
    check(!load(b, saved.substr(0, saved.size() - 1)) && !load(b, "") && !load(b, "x" + saved), "damaged state is refused");
    run({ &a, &b }, 100);
    check(knob(b) == b0, "and changes nothing");
    // Format 1 had no map ID and scanner version after the 12-byte header.
    std::string old = saved, moved = saved;
    old[4] = 1;
    old.erase(12, 8);
    moved[12] = 99;
    check(!load(b, moved), "state for another map is refused");
    check(load(b, old) && save(b, again) && saved == again, "format 1 still loads");
    again.clear();
    check(load(b, saved) && save(b, again) && saved == again, "state survives load and save");
    run({ &a, &b }, 100);
    check(knob(b) == knob(a), "the clone shows the same knob");

    check(a.gui->set_size(a.plugin, 800, 480), "resize");
    XResizeWindow(display, a.parent, 800, 480);
    run({ &a, &b }, 300);
    check(pixels(a).size() == 400 * 240 && drawn(pixels(a)), "draws at the new size");
    a.gui->hide(a.plugin);
    run({ &a, &b }, 100);
    check(pixels(a).empty() && drawn(pixels(b)), "hides alone");
    a.gui->show(a.plugin);
    run({ &a, &b }, 200);
    check(drawn(pixels(a)), "shows again");
    for(int k = 0; k < 3; ++k)
    {
      close(a);
      run({ &b }, 100);
      check(drawn(pixels(b)), "the other window keeps working");
      check(open(a), "reopen");
      run({ &a, &b }, 200);
      check(drawn(pixels(a)), "draws after reopening");
    }
    close(b);
    b.plugin->destroy(b.plugin);
    run({ &a }, 100);
    check(drawn(pixels(a)), "survives the other instance");
    // Removing the plugin with its window open.
    a.plugin->destroy(a.plugin);
    check(a.timers.empty(), "timer removed on destroy");
  }
  entry->deinit();
  XCloseDisplay(display);
  std::printf(failed ? "%d checks failed\n" : "gui ok\n", failed);
  return failed != 0;
}
