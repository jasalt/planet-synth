// Window test for the plugin, as a host would use it: embeds two instances in
// X11, Cocoa or Win32 windows, drags in one of them, copies its state to the other, resizes, hides, closes and reopens. Plays both, with automation, all the time.
//   clap-gui-host plugin.clap
#include "host/drag.hpp"
#include "host/idle.hpp"

#include <clap/clap.h>

#ifdef __APPLE__ // compiled as Objective-C++ with ARC
  #import <Cocoa/Cocoa.h>
  #include <OpenGL/gl3.h>
#elif !defined(_WIN32)
  #include <X11/Xlib.h>
  #include <X11/Xutil.h>
#endif
#include "dl.hpp"
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{
#ifdef __APPLE__
  constexpr char const *window_api = CLAP_WINDOW_API_COCOA;
  using Window = NSView *;
#elif defined(_WIN32)
  constexpr char const *window_api = CLAP_WINDOW_API_WIN32;
  using Window = HWND;
#else
  constexpr char const *window_api = CLAP_WINDOW_API_X11;
  Display *display;
#endif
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
    clap_plugin_params_t const *params{};
    std::vector<clap_event_param_value_t> automation; // for the next block
    // From the plugin: 'b'egin, 'v'alue or 'e'nd, and the parameter.
    struct sent { char what; clap_id id; double x; };
    std::vector<sent> edits;
    int flushes{ 0 }, dirty{ 0 };
    std::vector<float> sound;
    Window parent{};
  };
  clap_id next_timer = 1;
  bool offer_timers = true;
  instance &of(clap_host_t const *h) { return *static_cast<instance *>(h->host_data); }
  bool timer_add(clap_host_t const *h, uint32_t, clap_id *id)
  {
    of(h).timers.insert(*id = next_timer++);
    return true;
  }
  bool timer_remove(clap_host_t const *h, clap_id id) { return of(h).timers.erase(id) == 1; }
  clap_host_timer_support_t const timer_support = { timer_add, timer_remove };
  void rescan(clap_host_t const *, clap_param_rescan_flags) {}
  void clear(clap_host_t const *, clap_id, clap_param_clear_flags) {}
  void request_flush(clap_host_t const *h) { ++of(h).flushes; }
  clap_host_params_t const host_params = { rescan, clear, request_flush };

  // One block of 800 samples.
  void play(instance &i)
  {
    std::vector<float> l(800), r(800);
    float *channels[2] = { l.data(), r.data() };
    clap_audio_buffer_t buffer{};
    buffer.data32 = channels;
    buffer.channel_count = 2;
    clap_input_events_t const in = {
      &i, [](clap_input_events_t const *e) { return uint32_t(static_cast<instance *>(e->ctx)->automation.size()); },
      [](clap_input_events_t const *e, uint32_t k) -> clap_event_header_t const * {
        return &static_cast<instance *>(e->ctx)->automation[k].header;
      }
    };
    clap_output_events_t const out = { &i, [](clap_output_events_t const *e, clap_event_header_t const *h) {
                                        auto &to = static_cast<instance *>(e->ctx)->edits;
                                        if(h->type == CLAP_EVENT_PARAM_VALUE)
                                        {
                                          auto const *v = reinterpret_cast<clap_event_param_value_t const *>(h);
                                          to.push_back({ 'v', v->param_id, v->value });
                                        }
                                        else
                                          to.push_back({ h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN ? 'b' : 'e',
                                                         reinterpret_cast<clap_event_param_gesture_t const *>(h)->param_id, 0 });
                                        return true;
                                      } };
    clap_process_t p{};
    p.frames_count = 800;
    p.audio_outputs = &buffer;
    p.audio_outputs_count = 1;
    p.in_events = &in;
    p.out_events = &out;
    i.plugin->process(i.plugin, &p);
    i.automation.clear();
    i.sound.insert(i.sound.end(), l.begin(), l.end());
  }
  void note(instance &i, int key)
  {
    clap_event_note_t const n{ { sizeof n, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 }, -1, 0, 0, int16_t(key), 0.8 };
    clap_input_events_t const in = { const_cast<clap_event_note_t *>(&n), [](clap_input_events_t const *) { return 1u; },
                                     [](clap_input_events_t const *e, uint32_t) { return static_cast<clap_event_header_t const *>(e->ctx); } };
    clap_output_events_t const out = { nullptr, [](clap_output_events_t const *, clap_event_header_t const *) { return true; } };
    i.params->flush(i.plugin, &in, &out);
  }
  void automate(instance &i, clap_id id, double x)
  {
    i.automation.push_back({ { sizeof(clap_event_param_value_t), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 },
                             id, nullptr, -1, -1, -1, -1, x });
  }
  double value(instance const &i, clap_id id)
  {
    double x = NAN;
    i.params->get_value(i.plugin, id, &x);
    return x;
  }
  // One whole gesture for this parameter, ending at its current value.
  bool gesture(instance const &i, clap_id id)
  {
    std::string order;
    double last = NAN;
    for(auto const &e : i.edits)
      if(e.id == id)
      {
        order += e.what;
        if(e.what == 'v') last = e.x;
      }
    return order.size() > 2 && order == "b" + std::string(order.size() - 2, 'v') + "e" && last == value(i, id);
  }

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
    std::string_view view(from);
    clap_istream_t const s = { &view, [](clap_istream_t const *in, void *data, uint64_t n) {
                                auto &rest = *static_cast<std::string_view *>(in->ctx);
                                n = std::min<uint64_t>({ n, 5, rest.size() });
                                std::memcpy(data, rest.data(), n);
                                rest.remove_prefix(n);
                                return int64_t(n);
                              } };
    return i.state->load(i.plugin, &s);
  }

  void const *extension(clap_host_t const *, char const *id)
  {
    static clap_host_state_t const state{ [](clap_host_t const *h) { ++of(h).dirty; } };
    if(!std::strcmp(id, CLAP_EXT_STATE)) return &state;
    if(!std::strcmp(id, CLAP_EXT_PARAMS)) return &host_params;
    return std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) || !offer_timers ? nullptr : &timer_support;
  }
  void nothing(clap_host_t const *) {}

  // The host's main loop.
  void run(std::vector<instance *> const &all, int ms)
  {
    for(int t = 0; t < ms; t += 16)
    {
      for(auto *i : all) play(*i);
      for(auto *i : all)
        for(clap_id const id : std::set<clap_id>(i->timers)) i->ticks->on_timer(i->plugin, id);
#ifdef __APPLE__
      @autoreleasepool
      {
        while(NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])
          [NSApp sendEvent:e];
      }
#elif defined(_WIN32)
      for(MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);)
      {
        TranslateMessage(&m);
        DispatchMessageW(&m);
      }
#else
      while(XPending(display))
      {
        XEvent e;
        XNextEvent(display, &e);
      }
#endif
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
    i.params = static_cast<clap_plugin_params_t const *>(i.plugin->get_extension(i.plugin, CLAP_EXT_PARAMS));
    check(i.plugin->activate(i.plugin, 48000, 1, 800) && i.plugin->start_processing(i.plugin), "activate");
  }
  bool open(instance &i, int x)
  {
    uint32_t w = 0, h = 0;
    if(!i.gui->is_api_supported(i.plugin, window_api, false)) return false;
    if(!i.gui->create(i.plugin, window_api, false) || !i.gui->get_size(i.plugin, &w, &h)) return false;
    clap_window_t cw{};
    cw.api = window_api;
#ifdef __APPLE__
    NSWindow *const top = [[NSWindow alloc] initWithContentRect:NSMakeRect(x, 100, w, h)
                                                      styleMask:NSWindowStyleMaskBorderless
                                                        backing:NSBackingStoreBuffered
                                                          defer:NO];
    top.releasedWhenClosed = NO;
    i.parent = top.contentView;
    [top orderFront:nil];
    cw.cocoa = (__bridge void *)i.parent;
#elif defined(_WIN32)
    i.parent = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, x, 0, int(w), int(h),
                               nullptr, nullptr, nullptr, nullptr);
    cw.win32 = i.parent;
#else
    i.parent = XCreateSimpleWindow(display, DefaultRootWindow(display), x, 0, w, h, 0, 0, 0);
    // Not placed by the window manager: XGetImage fails for windows that are
    // partly off the screen.
    XSetWindowAttributes unmanaged{};
    unmanaged.override_redirect = True;
    XChangeWindowAttributes(display, i.parent, CWOverrideRedirect, &unmanaged);
    XMapWindow(display, i.parent);
    XSync(display, False);
    cw.x11 = i.parent;
#endif
    return i.gui->set_parent(i.plugin, &cw) && i.gui->show(i.plugin);
  }
  void close(instance &i)
  {
    i.gui->destroy(i.plugin);
    check(i.timers.empty(), "timer removed on close");
#ifdef __APPLE__
    [i.parent.window close];
    i.parent = nil;
#elif defined(_WIN32)
    DestroyWindow(i.parent);
#else
    XDestroyWindow(display, i.parent);
    XSync(display, False);
#endif
  }

#ifdef __APPLE__
  std::uintptr_t child(instance const &i)
  {
    return i.parent.subviews.count == 1 ? reinterpret_cast<std::uintptr_t>((__bridge void *)i.parent.subviews[0]) : 0;
  }
  // Every second point, from what the plugin's OpenGL view shows.
  std::vector<unsigned long> pixels(instance const &i)
  {
    std::vector<unsigned long> out;
    NSView *const w = i.parent.subviews.count == 1 ? i.parent.subviews[0] : nil;
    if(!w || w.isHiddenOrHasHiddenAncestor || !w.window.isVisible) return out;
    NSOpenGLView *gl = nil;
    for(NSView *v in w.subviews)
      if([v isKindOfClass:NSOpenGLView.class]) gl = (NSOpenGLView *)v;
    if(!gl) return out;
    int const scale = int(w.window.backingScaleFactor), wide = int(w.bounds.size.width) * scale, high = int(w.bounds.size.height) * scale;
    std::vector<std::uint32_t> all(std::size_t(wide) * high);
    [gl.openGLContext makeCurrentContext];
    glReadBuffer(GL_FRONT);
    glReadPixels(0, 0, wide, high, GL_RGBA, GL_UNSIGNED_BYTE, all.data());
    glReadBuffer(GL_BACK);
    [NSOpenGLContext clearCurrentContext];
    for(int y = 0; y < high; y += 2 * scale)
      for(int x = 0; x < wide; x += 2 * scale) out.push_back(all[std::size_t(high - 1 - y) * wide + x] & 0xFFFFFF);
    return out;
  }
#elif defined(_WIN32)
  std::uintptr_t child(instance const &i) { return reinterpret_cast<std::uintptr_t>(GetWindow(i.parent, GW_CHILD)); }
  // Of the parent, which the child covers. PrintWindow also reads covered windows.
  std::vector<unsigned long> pixels(instance const &i)
  {
    std::vector<unsigned long> out;
    HWND const w = reinterpret_cast<HWND>(child(i));
    RECT r{};
    if(!w || !IsWindowVisible(w) || !GetClientRect(w, &r) || !r.right || !r.bottom) return out;
    BITMAPINFO info{};
    info.bmiHeader = { sizeof info.bmiHeader, r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void *bits = nullptr;
    HDC const dc = CreateCompatibleDC(nullptr);
    HBITMAP const bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ const before = SelectObject(dc, bitmap);
    if(PrintWindow(i.parent, dc, 2)) // PW_RENDERFULLCONTENT
    {
      GdiFlush();
      auto const *all = static_cast<std::uint32_t const *>(bits);
      for(int y = 0; y < r.bottom; y += 2)
        for(int x = 0; x < r.right; x += 2) out.push_back(all[y * r.right + x] & 0xFFFFFF);
    }
    SelectObject(dc, before);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return out;
  }
#else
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
#endif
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

// For host/mac.mm: events sent by drag() wait for run().
void planet::idle(double seconds) { usleep(useconds_t(seconds * 1e6)); }
void planet::idle_frames(int count) { idle(count / 60.0); }

int main(int argc, char **argv)
{
  if(argc < 2) return 2;
  // macOS and Windows only: the plugin then needs a timer of its own.
  offer_timers = argc < 3 || std::strcmp(argv[2], "--no-timers");
#ifdef _WIN32 // has no line buffering
  std::setvbuf(stdout, nullptr, _IONBF, 0);
#else
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
#endif
#ifdef __APPLE__
  [NSApplication sharedApplication];
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  [NSApp finishLaunching];
  bool const display = NSScreen.mainScreen != nil;
  // dlopen doesn't take bundles.
  std::string const binary = std::string(argv[1]) + "/Contents/MacOS/planet-synth";
  void *so = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
#elif defined(_WIN32)
  bool const display = true;
  void *so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
#else
  display = XOpenDisplay(nullptr);
  void *so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
#endif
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
    // Side by side if they fit: without a compositor, XGetImage can't read a
    // covered window. This also checks a parent that isn't at 0,0.
#ifndef __linux__
    int const beside = 100; // covered windows can be read
#else
    int const beside = DisplayWidth(display, DefaultScreen(display)) >= 1920 ? 960 : 0;
#endif
    create(a, factory);
    create(b, factory);
    if(argc > 2 && !std::strcmp(argv[2], "--no-opengl")) // where it is missing
    {
      bool const refused = a.gui && !open(a, 0) && !open(a, 0) && !open(b, 0);
      check(refused, "without OpenGL 3.3 the window fails to open, again and again");
      std::puts(refused ? "no-opengl ok" : "no-opengl FAILED");
      return !refused;
    }
    bool const ok = a.gui && b.gui && a.state && b.state && open(a, 0) && open(b, beside);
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
    check(gesture(a, 6) && a.edits.size() == std::size_t(std::count_if(a.edits.begin(), a.edits.end(), [](auto &e) { return e.id == 6; })),
          "the drag reaches the host as one Morph gesture");
    check(a.flushes > 0 && b.edits.empty(), "only the changed instance reports edits");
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

    // Flying by mouse: over the terrain, then the overview.
    a.edits.clear();
    planet::test::drag(child(a), 400, 200, 460, 260);
    run({ &a, &b }, 100);
    check(gesture(a, 1) && gesture(a, 2), "dragging the terrain sends latitude and longitude gestures");
    a.edits.clear();
    planet::test::drag(child(a), 100, 500, 150, 520);
    run({ &a, &b }, 100);
    check(gesture(a, 1) && gesture(a, 2), "so does the overview");

    // Automation from the host.
    auto const here = pixels(b);
    b.edits.clear();
    automate(b, 2, 310);
    run({ &a, &b }, 100);
    check(value(b, 2) == 310 && pixels(b) != here, "host automation updates the window");
    check(b.edits.empty(), "and is not sent back");

#ifdef __APPLE__ // the drop target is an X11 program
    std::puts("SKIPPED on macOS: dragging the wavetable out");
#else
    // Dragging the wavetable out, with a real pointer and a window to drop on.
    a.edits.clear();
#ifdef _WIN32
    SetWindowPos(a.parent, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    std::remove("target/clap-drop.txt");
    std::string const drop = "start /b cmd /c \"target\\drop-target.exe " + std::to_string(child(a)) + " 880 104 take > target\\clap-drop.txt\"";
#else
    std::string const drop = "(target/drop-target " + std::to_string(child(a)) + " 880 104 take; echo done) > target/clap-drop.txt &";
#endif
    check(std::system(drop.c_str()) == 0, "drop target started");
    std::string dropped;
    for(int k = 0; k < 100 && dropped.find("done") == std::string::npos; ++k)
    {
      run({ &a, &b }, 100);
      std::ifstream f("target/clap-drop.txt");
      dropped.assign(std::istreambuf_iterator<char>(f), {});
    }
#ifdef _WIN32
    SetWindowPos(a.parent, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    if(dropped.find(".wt\r\n") == std::string::npos) std::printf("drop: %s\n", dropped.c_str());
    check(dropped.find(":\\") == 1 && dropped.find(".wt\r\n") != std::string::npos, "the wavetable can be dragged out");
#else
    check(dropped.starts_with("file:///") && dropped.find(".wt\r\nfinished 1") != std::string::npos, "the wavetable can be dragged out");
#endif
    check(a.edits.empty(), "without flying");

#endif
    a.edits.clear();
    planet::test::drag(child(a), 35, 18, 35, 18);
    run({ &a, &b }, 200);
    planet::test::drag(child(a), 400, 200, 425, 250);
    run({ &a, &b }, 150);
    std::string earth, clone;
    check(a.dirty >= 2 && a.edits.empty(), "Earth navigation is local and marks state dirty");
    check(save(a, earth) && earth[4] == 3 && earth[12] == 2, "Earth preset saved");
    check(!load(b, earth.substr(0, earth.size()-1)), "reject truncated Earth state");
    check(load(b, earth) && save(b, clone) && clone == earth, "Earth clone");
    if(argc > 2 && !std::strcmp(argv[2], "--live"))
    {
      planet::test::drag(child(a), 510, 18, 510, 18);
      for(int k = 0; k < 60 && earth.size() < 1000000; ++k)
      {
        run({ &a, &b }, 250);
        earth.clear();
        save(a, earth);
      }
      clone.clear();
      check(earth.size() > 1000000 && load(b, earth) && save(b, clone) && clone == earth, "S3 terrain survives cloning");
    }
    check(load(b, saved), "return to Mars");
    automate(b, 2, 310);
    run({ &a, &b }, 150);

    check(a.gui->set_size(a.plugin, 800, 480), "resize");
#ifdef __APPLE__
    [a.parent.window setContentSize:NSMakeSize(800, 480)];
#elif defined(_WIN32)
    SetWindowPos(a.parent, nullptr, 0, 0, 800, 480, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#else
    XResizeWindow(display, a.parent, 800, 480);
#endif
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
      check(open(a, 0), "reopen");
      run({ &a, &b }, 200);
      check(drawn(pixels(a)), "draws after reopening");
    }
    close(b);

    // Closed window: sound and flight go on. A held note at a fixed place
    // repeats itself; flying must change it.
    auto loudest = [](std::vector<float> const &x) {
      float m = 0;
      for(float v : x) m = std::max(m, std::fabs(v));
      return m;
    };
    note(b, 57);
    run({ &a, &b }, 200);
    b.sound.clear();
    run({ &a, &b }, 100);
    auto const still = b.sound;
    for(int k = 0; k < 20; ++k)
    {
      automate(b, 2, 310 - k * 0.5);
      run({ &a, &b }, 16);
    }
    run({ &a, &b }, 100);
    b.sound.clear();
    run({ &a, &b }, 100);
    check(loudest(still) > 0.005f && loudest(b.sound) > 0.005f, "sounds with the window closed");
    check(value(b, 2) == 300.5 && std::fabs(loudest(b.sound) - loudest(still)) > 1e-4f, "and flies on");
    b.plugin->destroy(b.plugin);
    run({ &a }, 100);
    check(drawn(pixels(a)), "survives the other instance");
    // Removing the plugin with its window open.
    a.plugin->destroy(a.plugin);
    check(a.timers.empty(), "timer removed on destroy");
  }
  entry->deinit();
#ifdef __linux__
  XCloseDisplay(display);
#endif
  std::printf(failed ? "%d checks failed\n" : "gui ok\n", failed);
  return failed != 0;
}
