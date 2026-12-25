// See live.hpp.
#include "host/live.hpp"

#include "host/audio.hpp"
#include "host/midi.hpp"
#include "planet/ui.hpp"

#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace planet::live
{
  namespace
  {
    // Never destroyed: the audio and worker threads may outlive static objects
    // when the process exits.
    engine &the_engine = *new engine;
    flight &the_flight = *new flight(the_engine);
    std::vector<std::int16_t> &samples = *new std::vector<std::int16_t>;
    map the_map;
    model &the_model = *new model(the_flight, the_map);
    std::string last_error;
  }

  void source(float *out, int n)
  {
    the_engine.sample_rate = float(audio::sample_rate());
    for(midi::event e; midi::take(e);)
    {
      if(e.kind == midi::note_on) the_engine.note_on(e.a, float(e.b) / 127.0f);
      else if(e.kind == midi::note_off) the_engine.note_off(e.a);
      else if(e.kind == midi::pitch_bend) the_engine.pitch_bend(float(e.a) / 8192.0f);
      else if(e.kind == midi::cc && e.a == 123) the_engine.all_notes_off();
    }
    the_flight.render(out, n);
  }

  engine &synth() { return the_engine; }
  model &shown() { return the_model; }
  int control_x(int i) { return the_model.control_x[i]; }
  int control_y(int i) { return the_model.control_y[i]; }
  std::string export_wt()
  {
    exported const e = export_wavetable(the_model);
    if(!e.error.empty()) last_error = e.error;
    return e.path;
  }
  bool has_waveform()
  {
    float y[flight::shape_points];
    if(!the_flight.waveform(the_engine.get(morph), y)) return false;
    auto const [low, high] = std::minmax_element(y, y + flight::shape_points);
    return *high - *low > 0.01f;
  }
  flight &flying() { return the_flight; }
  map const &world() { return the_map; }
  char const *error() { return last_error.c_str(); }
  void attach()
  {
    // The first time, nothing renders yet, so the flight can start.
    if(!the_flight.running()) the_flight.start(the_map);
    // When the process exits, stop the worker before its code is unloaded, and
    // the audio thread before that, as it uses the flight.
    static std::once_flag once;
    std::call_once(once, [] {
      std::atexit([] {
        audio::stop();
        the_flight.stop();
        the_flight.tiles.shutdown();
      });
    });
    audio::set_source(&source);
  }

  bool load_map(char const *path)
  {
    if(the_map) return true;
    std::FILE *f = std::fopen(path, "rb");
    if(!f)
    {
      last_error = std::string("can't open ") + path + "; run scripts/fetch-map";
      return false;
    }
    samples.resize(std::size_t(mars_rows) * mars_cols);
    std::size_t const got = std::fread(samples.data(), 2, samples.size(), f);
    bool const more = std::fgetc(f) != EOF;
    std::fclose(f);
    if(got != samples.size() || more)
    {
      last_error = std::string(path) + " has the wrong size; run scripts/fetch-map --force";
      return false;
    }
    the_map = mars(samples.data());
    return true;
  }

  // ---- code compiled at the REPL ----
  std::atomic<draw_fn> ui_code{ &draw_ui };

  namespace
  {
    std::mutex kept_gate; // for the REPL's threads
    std::map<std::pair<slot, int>, void (*)()> kept;

    template <class F>
    F find(slot s, int id, F builtin)
    {
      if(id == 0) return builtin;
      std::lock_guard const lock(kept_gate);
      auto const at = kept.find({ s, id });
      return at == kept.end() ? nullptr : reinterpret_cast<F>(at->second);
    }
    template <class F>
    bool install(std::atomic<F> &where, F f)
    {
      if(f) where.store(f);
      return f != nullptr;
    }
  }

  void keep(slot s, int id, void (*f)())
  {
    std::lock_guard const lock(kept_gate);
    kept[{ s, id }] = f;
  }
  scan_fn kept_scanner(int id) { return find<scan_fn>(slot::scanner, id, &scan_strip); }
  voice_fn kept_voice(int id) { return find<voice_fn>(slot::voice, id, &terrain_voice); }
  bool use(slot s, int id)
  {
    switch(s)
    {
      case slot::scanner: return install(the_flight.code, kept_scanner(id));
      case slot::voice: return install(the_engine.voice_code, kept_voice(id));
      case slot::ui: return install(ui_code, find<draw_fn>(s, id, &draw_ui));
      case slot::view: return install(the_model.view_code, find<view_fn>(s, id, &draw_ridges));
    }
    return false;
  }

  // ---- window ----

  namespace
  {
    // Control calls come from the REPL, one at a time; `gate` guards the rest.
    std::mutex control, gate;
    std::condition_variable changed;
    std::thread ui;
    std::atomic<bool> stop{ false }, opened{ false };
    std::atomic<long> frames{ 0 };
    std::atomic<std::uintptr_t> id{ 0 };
    std::string renderer, wanted; // screenshot path
    bool started{ false }, saved{ false };

    bool save(window const &w, std::string const &path)
    {
      std::FILE *f = std::fopen(path.c_str(), "wb");
      if(!f) return false;
      int const pad = (4 - w.width * 3 % 4) % 4;
      std::uint32_t const head[] = { 54u + std::uint32_t((w.width * 3 + pad) * w.height), 0, 54, 40, std::uint32_t(w.width),
                                     std::uint32_t(w.height), 1u | 24u << 16, 0, 0, 0, 0, 0, 0 };
      std::fputs("BM", f);
      std::fwrite(head, 4, 13, f);
      for(int y = 0; y < w.height; ++y)
      {
        std::uint8_t const *p = w.captured.data() + std::size_t(y) * w.width * 3;
        for(int x = 0; x < w.width; ++x, p += 3)
          for(int c : { p[2], p[1], p[0] }) std::fputc(c, f);
        for(int i = 0; i < pad; ++i) std::fputc(0, f);
      }
      return std::fclose(f) == 0;
    }

    void run_window()
    {
      window w(the_model, ui_code);
      bool const ok = w.open("Planet Synth", 960, 600);
      if(ok)
      {
        w.show();
        for(int i = 0; i < 60 && !w.frames; ++i) w.update(1 / 60.0);
        // If the process exits with the window open, close it before Mesa frees
        // its tables. Exit handlers run in reverse order and Mesa adds its own
        // up to the first frame, so add ours after that.
        static std::once_flag once;
        std::call_once(once, [] { std::atexit([] { close_window(); }); });
      }
      {
        std::lock_guard const lock(gate);
        started = true;
        opened = ok;
        renderer = w.renderer;
        id = w.native();
        if(!ok) last_error = std::string("can't open a window: ") + w.error();
      }
      changed.notify_all();
      std::string path;
      while(ok && !stop && !w.wants_close())
      {
        {
          std::lock_guard const lock(gate);
          if(path.empty() && !wanted.empty())
          {
            path = wanted;
            w.captured.clear();
            w.capture = true;
          }
        }
        w.update(1 / 60.0);
        frames = w.frames;
        if(!path.empty() && !w.capture)
        {
          bool const good = save(w, path);
          std::lock_guard const lock(gate);
          path.clear();
          wanted.clear();
          saved = good;
          changed.notify_all();
        }
      }
      w.close();
      std::lock_guard const lock(gate);
      opened = false;
      id = 0;
      wanted.clear();
      changed.notify_all();
    }
  }

  bool open_window()
  {
    std::lock_guard const one(control);
    if(opened) return true;
    if(ui.joinable()) ui.join(); // closed by the user
    stop = false;
    started = false;
    frames = 0;
    ui = std::thread(run_window);
    std::unique_lock lock(gate);
    changed.wait(lock, [] { return started; });
    return opened;
  }
  void close_window()
  {
    std::lock_guard const one(control);
    stop = true;
    if(ui.joinable()) ui.join();
  }
  bool window_open() { return opened; }
  long window_frames() { return frames; }
  std::uintptr_t window_id() { return id; }
  char const *window_renderer() { return renderer.c_str(); }
  bool screenshot(char const *path)
  {
    std::lock_guard const one(control);
    std::unique_lock lock(gate);
    if(!opened) return false;
    saved = false;
    wanted = path;
    changed.wait_for(lock, std::chrono::seconds(3), [] { return wanted.empty(); });
    wanted.clear();
    return saved;
  }
}
