// Test for the VST3, as a host would use it: plays a note, opens the window,
// checks that it draws, resizes it, closes it and opens it again. Then restores
// the saved state in a second instance. Built by scripts/validate-vst3.
//   vst3-gui-host plugin.vst3
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/plugprovider.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
  #include <windows.h>
#else
  #include <X11/Xlib.h>
  #include <X11/Xutil.h>
#endif

using namespace Steinberg;

void *moduleHandle = nullptr; // for the SDK

namespace
{
  int failed = 0;
  void check(bool ok, char const *what)
  {
    if(ok) return;
    ++failed;
    std::printf("FAILED: %s\n", what);
  }
  using clock = std::chrono::steady_clock;

  // The host's side of the window. On Linux it also runs the plugin's timers.
  struct frame : IPlugFrame
#ifndef _WIN32
    , Linux::IRunLoop
#endif
  {
    tresult PLUGIN_API resizeView(IPlugView *, ViewRect *) override { return kResultTrue; }
    tresult PLUGIN_API queryInterface(TUID const id, void **to) override
    {
#ifndef _WIN32
      if(FUnknownPrivate::iidEqual(id, Linux::IRunLoop::iid))
      {
        *to = static_cast<Linux::IRunLoop *>(this);
        return kResultTrue;
      }
#endif
      QUERY_INTERFACE(id, to, FUnknown::iid, IPlugFrame)
      QUERY_INTERFACE(id, to, IPlugFrame::iid, IPlugFrame)
      *to = nullptr;
      return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
#ifndef _WIN32
    struct timer { Linux::ITimerHandler *what; std::chrono::milliseconds every; clock::time_point next; };
    std::vector<timer> timers;
    tresult PLUGIN_API registerEventHandler(Linux::IEventHandler *, Linux::FileDescriptor) override { return kResultTrue; }
    tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler *) override { return kResultTrue; }
    tresult PLUGIN_API registerTimer(Linux::ITimerHandler *h, Linux::TimerInterval ms) override
    {
      timers.push_back({ h, std::chrono::milliseconds(ms), clock::now() });
      return kResultTrue;
    }
    tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler *h) override
    {
      std::erase_if(timers, [&](timer const &t) { return t.what == h; });
      return kResultTrue;
    }
    void run()
    {
      auto const now = clock::now();
      for(auto const &t : std::vector<timer>(timers))
        for(auto &live : timers)
          if(live.what == t.what && live.next <= now)
          {
            live.next = now + live.every;
            t.what->onTimer();
            break;
          }
    }
#else
    void run()
    {
      for(MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);)
      {
        TranslateMessage(&m);
        DispatchMessageW(&m);
      }
    }
#endif
  } host_frame;

#ifdef _WIN32
  using window = HWND;
  window open_window(int w, int h)
  {
    return CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, w, h, nullptr,
                           nullptr, nullptr, nullptr);
  }
  void close_window(window w) { DestroyWindow(w); }
  auto const type = kPlatformTypeHWND;
  int colours(window parent)
  {
    RECT r{};
    GetClientRect(parent, &r);
    BITMAPINFO info{};
    info.bmiHeader = { sizeof info.bmiHeader, r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void *bits = nullptr;
    HDC const dc = CreateCompatibleDC(nullptr);
    HBITMAP const bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ const before = SelectObject(dc, bitmap);
    std::set<unsigned> all;
    if(PrintWindow(parent, dc, 2)) // PW_RENDERFULLCONTENT
    {
      GdiFlush();
      for(int i = 0; i < r.right * r.bottom; i += 7) all.insert(static_cast<unsigned const *>(bits)[i] & 0xFFFFFF);
    }
    SelectObject(dc, before);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return int(all.size());
  }
#else
  Display *display;
  using window = Window;
  window open_window(int w, int h)
  {
    XSetWindowAttributes unmanaged{};
    unmanaged.override_redirect = True;
    window const x = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, w, h, 0, 0, 0);
    XChangeWindowAttributes(display, x, CWOverrideRedirect, &unmanaged);
    XMapWindow(display, x);
    XSync(display, False);
    return x;
  }
  void close_window(window w)
  {
    XDestroyWindow(display, w);
    XSync(display, False);
  }
  auto const type = kPlatformTypeX11EmbedWindowID;
  int colours(window parent)
  {
    Window root, up, *list = nullptr;
    unsigned count = 0;
    XQueryTree(display, parent, &root, &up, &list, &count);
    std::set<unsigned long> all;
    XWindowAttributes a{};
    if(count && XGetWindowAttributes(display, list[0], &a))
      if(XImage *const i = XGetImage(display, list[0], 0, 0, a.width, a.height, AllPlanes, ZPixmap))
      {
        for(int y = 0; y < a.height; y += 2)
          for(int x = 0; x < a.width; x += 3) all.insert(XGetPixel(i, x, y) & 0xFFFFFF);
        XDestroyImage(i);
      }
    if(list) XFree(list);
    return int(all.size());
  }
#endif

  struct instance
  {
    IPtr<Vst::PlugProvider> provider;
    IPtr<Vst::IComponent> component;
    IPtr<Vst::IEditController> controller;
    FUnknownPtr<Vst::IAudioProcessor> audio{ nullptr };
    double loudest = 0;

    instance(VST3::Hosting::PluginFactory const &factory, VST3::Hosting::ClassInfo const &info)
      : provider(owned(new Vst::PlugProvider(factory, info)))
    {
      check(provider->initialize(), "create");
      component = provider->getComponentPtr();
      controller = provider->getControllerPtr();
      audio = component;
      Vst::ProcessSetup setup{ Vst::kRealtime, Vst::kSample32, 800, 48000 };
      check(audio && audio->setupProcessing(setup) == kResultOk, "set up");
      component->activateBus(Vst::kAudio, Vst::kOutput, 0, true);
      component->activateBus(Vst::kEvent, Vst::kInput, 0, true);
      check(component->setActive(true) == kResultOk, "activate");
      audio->setProcessing(true);
    }
    ~instance()
    {
      audio->setProcessing(false);
      component->setActive(false);
    }
    void play(int key = -1, Vst::ParamID id = 0, double value = -1)
    {
      Vst::HostProcessData data;
      data.prepare(*component, 800, Vst::kSample32);
      data.numSamples = 800;
      Vst::EventList events;
      Vst::ParameterChanges in, out;
      if(key >= 0)
      {
        Vst::Event e{};
        e.type = Vst::Event::kNoteOnEvent;
        e.noteOn = { 0, int16(key), 0, 0.8f, 0, -1 };
        events.addEvent(e);
      }
      if(value >= 0)
      {
        int32 i = 0;
        in.addParameterData(id, i)->addPoint(0, value, i);
      }
      data.inputEvents = &events;
      data.inputParameterChanges = &in;
      data.outputParameterChanges = &out;
      check(audio->process(data) == kResultOk, "process");
      for(int i = 0; i < 800; ++i) loudest = std::max(loudest, std::abs(double(data.outputs[0].channelBuffers32[0][i])));
    }
    void run(int ms)
    {
      for(auto const end = clock::now() + std::chrono::milliseconds(ms); clock::now() < end;)
      {
        play();
        host_frame.run();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    }
  };
}

int main(int argc, char **argv)
{
  if(argc < 2) return 2;
#ifndef _WIN32
  if(!(display = XOpenDisplay(nullptr))) return std::puts("no display"), 2;
#endif
  std::string error;
  auto module = VST3::Hosting::Module::create(argv[1], error);
  if(!module) return std::printf("%s\n", error.c_str()), 1;
  auto app = owned(new Vst::HostApplication);
  Vst::PluginContextFactory::instance().setPluginContext(app);
  {
    auto const factory = module->getFactory();
    auto const info = factory.classInfos().at(0);
    instance one(factory, info), two(factory, info);
    one.play(57);
    one.run(500);
    std::printf("loudest %.3f\n", one.loudest);
    check(one.loudest > 0.01, "a note is heard");

    for(int time = 0; time < 2; ++time)
    {
      auto view = owned(one.controller->createView(Vst::ViewType::kEditor));
      check(view && view->isPlatformTypeSupported(type) == kResultTrue, "has a window");
      if(!view) break;
      ViewRect r{};
      check(view->getSize(&r) == kResultTrue && r.getWidth() >= 800 && r.getHeight() >= 480, "size");
      view->setFrame(&host_frame);
      window const w = open_window(r.getWidth(), r.getHeight());
      check(view->attached(reinterpret_cast<void *>(w), type) == kResultTrue, "attach");
      one.run(1500);
      int const n = colours(w);
      std::printf("window %d x %d, %d colours\n", int(r.getWidth()), int(r.getHeight()), n);
      check(n > 100, "the window shows the terrain");
      ViewRect big(0, 0, 1000, 700);
      check(view->checkSizeConstraint(&big) == kResultTrue && view->onSize(&big) == kResultTrue, "resize");
      one.run(300);
      check(view->removed() == kResultTrue, "remove");
      view->setFrame(nullptr);
      view = nullptr;
      close_window(w);
      one.run(200);
    }

    // The first parameter that the host can automate.
    Vst::ParameterInfo p{};
    for(int32 i = 0; i < one.controller->getParameterCount(); ++i)
      if(one.controller->getParameterInfo(i, p) == kResultOk && p.flags & Vst::ParameterInfo::kCanAutomate) break;
    one.play(-1, p.id, 0.25);
    one.run(100);
    MemoryStream state;
    check(one.component->getState(&state) == kResultOk, "save");
    state.seek(0, IBStream::kIBSeekSet, nullptr);
    check(two.component->setState(&state) == kResultOk, "load");
    state.seek(0, IBStream::kIBSeekSet, nullptr);
    two.controller->setComponentState(&state);
    double const x = two.controller->getParamNormalized(p.id);
    std::printf("restored %.4f\n", x);
    check(std::abs(x - 0.25) < 0.001, "an automated value survives saving");
  }
  Vst::PluginContextFactory::instance().setPluginContext(nullptr);
  module = nullptr;
  std::puts(failed ? "vst3 gui failed" : "vst3 gui ok");
  return failed != 0;
}
