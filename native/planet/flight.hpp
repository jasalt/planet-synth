// Live flight: rebuilds the wavetable while the synth plays.
//
// On a fixed tick, counted in samples, the audio thread compares the table
// parameters with the last ones it asked for. If they changed, a worker thread
// scans a new bank, which starts at the next tick with a crossfade. While the
// worker is busy no new job is given, so values in between are skipped.
//
// One flight per synth. render() belongs to the audio thread and never
// allocates or locks. It waits for the worker only when `offline` is set, so
// that offline renders do not depend on timing.
#pragma once

#include "planet/engine.hpp"
#include "planet/earth.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <mutex>
#include <thread>

#ifdef __linux__
  #include <linux/futex.h>
  #include <sys/syscall.h>
#endif
#ifdef _WIN32
  #include "planet/win.hpp"
#endif
#ifdef __EMSCRIPTEN__
  #include <emscripten/threading.h>
#endif
#include <unistd.h>

namespace planet
{
  constexpr double ticks_per_second = 30;
  static_assert(bank_fade < 1 / ticks_per_second); // so a fade has ended by the next tick

  // Builds `out` from the map. Runs on the worker thread.
  using scan_fn = void (*)(scanner &work, map const &m, strip const &s, bank &out);
  inline void scan_strip(scanner &work, map const &m, strip const &s, bank &out) { work.scan(m, s, out); }

  inline strip strip_of(engine const &e)
  {
    return { e.get(latitude), e.get(longitude), e.get(heading), e.get(width), e.get(length), e.get(tilt),
             e.get(align) > 0.5f ? alignment::best_match : alignment::off, gain_mode::per_row };
  }

  class flight
  {
  public:
    engine &synth;
    earth_tiles tiles;
    std::atomic<bool> earth_mode{ false };
    std::atomic<float> lat{ destination{}.lat }, lon{ destination{}.lon };
    std::atomic<int> zoom{ destination{}.zoom };
    destination place() const { return { lat, lon, zoom }; }
    // Go to Earth or Mars. Permission to stream ends with the visit.
    void enter(bool earth)
    {
      if(earth == earth_mode) return;
      tiles.online = false;
      earth_mode = earth;
    }
    void visit(destination d)
    {
      lat = std::clamp(d.lat, float(-max_latitude), float(max_latitude));
      lon = d.lon - 360 * std::floor((d.lon + 180) / 360);
      zoom = std::clamp(d.zoom, min_zoom, max_zoom);
    }
    std::atomic<bool> offline{ false };
    std::atomic<scan_fn> code{ &scan_strip }; // a new one rebuilds the bank

    // For display.
    std::atomic<long> builds{ 0 }, late{ 0 }; // late: ticks without the bank they were waiting for
    std::atomic<float> build_ms{ 0 }, max_build_ms{ 0 };

    explicit flight(engine &synth) : synth(synth) {}
    ~flight() { stop(); }
    flight(flight const &) = delete;

    // Call start and stop only while nothing calls render(). start scans the
    // first bank itself. The map must outlive the flight.
    void start(map const &m)
    {
      stop();
      if(!m) return;
      world = m;
      asked = strip_of(synth);
      on_earth = earth_mode;
      where = place();
      revision = tiles.revision;
      frozen = offline ? tiles.current() : nullptr;
      asked_code = code.load(std::memory_order_acquire);
      job = &banks[0];
      build();
      synth.silence();
      synth.play(job);
      state = idle;
      until_tick = 0;
      quit = false;
      worker = std::thread([this] { work(); });
    }
    void stop()
    {
      if(!worker.joinable()) return;
      quit = true;
      ring();
      worker.join();
      synth.silence();
    }
    bool running() const { return worker.joinable(); }

    // For display: the newest cycle at `morph`, about -1..1. Any thread but the
    // audio thread. Returns false before the first bank.
    static constexpr int shape_points = 256;
    bool waveform(float morph, float *out)
    {
      std::lock_guard const lock(shape_gate);
      if(shape.empty()) return false;
      float const y = std::clamp(morph, 0.0f, 1.0f) * (rows - 1);
      int const r = std::min(int(y), rows - 2);
      float const *a = shape.data() + r * shape_points, *b = a + shape_points;
      for(int i = 0; i < shape_points; ++i) out[i] = a[i] + (b[i] - a[i]) * (y - r);
      return true;
    }

    // Restart the tick, for repeatable renders.
    void rewind() { until_tick = 0; }

    // Writes n mono samples.
    void render(float *out, int n)
    {
      while(n > 0)
      {
        if(until_tick <= 0)
        {
          tick();
          until_tick = std::max(1, int(synth.sample_rate / ticks_per_second));
        }
        int const now = std::min(n, until_tick);
        synth.render(out, now);
        out += now;
        n -= now;
        until_tick -= now;
      }
    }

  private:
    enum : int { idle, wanted, ready };

#ifdef __linux__
    static void futex_wait(std::atomic<int> &word, int value)
    {
      syscall(SYS_futex, reinterpret_cast<int *>(&word), FUTEX_WAIT_PRIVATE, value, nullptr, nullptr, 0);
    }
    static void futex_wake(std::atomic<int> &word)
    {
      syscall(SYS_futex, reinterpret_cast<int *>(&word), FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0);
    }
    static_assert(sizeof(std::atomic<int>) == sizeof(int));
#elif defined(_WIN32)
    static void futex_wait(std::atomic<int> &word, int value) { win::wait(word, value); }
    static void futex_wake(std::atomic<int> &word) { win::wake(word); }
#elif defined(__EMSCRIPTEN__) // where std::atomic's wait polls
    static void futex_wait(std::atomic<int> &word, int value) { emscripten_futex_wait(&word, std::uint32_t(value), INFINITY); }
    static void futex_wake(std::atomic<int> &word) { emscripten_futex_wake(&word, INT_MAX); }
#else
    static void futex_wait(std::atomic<int> &word, int value) { word.wait(value); }
    static void futex_wake(std::atomic<int> &word) { word.notify_all(); }
#endif

    void ring()
    {
      bell.fetch_add(1);
      futex_wake(bell);
    }

    void tick()
    {
      if(!running()) return;
      int now = state.load(std::memory_order_acquire);
      if(offline.load(std::memory_order_relaxed))
        for(; now == wanted; now = state.load(std::memory_order_acquire)) futex_wait(state, wanted);
      if(now == wanted)
      {
        late.fetch_add(1, std::memory_order_relaxed);
        return;
      }
      if(now == ready)
      {
        synth.play(job);
        state.store(idle, std::memory_order_relaxed);
      }
      strip const s = strip_of(synth);
      scan_fn const f = code.load(std::memory_order_acquire);
      bool const earth = earth_mode;
      auto const d = place();
      unsigned const rev = offline ? revision : tiles.revision.load();
      if(s == asked && f == asked_code && on_earth == earth && (!earth || (where == d && revision == rev))) return;
      on_earth = earth;
      where = d;
      revision = rev;
      asked = s;
      asked_code = f;
      for(bank &b : banks)
        if(!synth.uses(&b)) job = &b;
      state.store(wanted, std::memory_order_release);
      ring();
    }

    void work()
    {
      while(true)
      {
        int const heard = bell.load();
        if(quit) return;
        if(state.load(std::memory_order_acquire) != wanted)
        {
          futex_wait(bell, heard);
          continue;
        }
        build();
        state.store(ready, std::memory_order_release);
        futex_wake(state); // an offline render may be waiting
      }
    }

    void build()
    {
      auto const from = std::chrono::steady_clock::now();
      if(on_earth)
      {
        if(!offline) tiles.request(where);
        auto const p = offline ? frozen : tiles.current();
        asked_code(work_memory, earth_tiles::select(where, p), project(where, asked), *job);
      }
      else asked_code(work_memory, world, asked, *job);
      publish(*job);
      float const ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - from).count();
      build_ms = ms;
      max_build_ms = std::max(max_build_ms.load(), ms);
      builds.fetch_add(1);
    }

    // The octave whose harmonics fit in shape_points.
    void publish(bank const &b)
    {
      constexpr int octave = 2, step = points / shape_points;
      static_assert((top_harmonic >> octave) * 2 <= shape_points);
      std::lock_guard const lock(shape_gate);
      shape.resize(std::size_t(rows) * shape_points);
      for(int r = 0; r < rows; ++r)
        for(int i = 0; i < shape_points; ++i) shape[std::size_t(r) * shape_points + i] = b.cycle(octave, r)[i * step];
    }

    // Shared by the worker and the window, never the audio thread.
    std::mutex shape_gate;
    std::vector<float> shape; // rows x shape_points

    map world;
    scanner work_memory;
    bank banks[3]; // playing, fading in, being built
    // The job. The audio thread writes it unless state is `wanted`; then the
    // worker reads it.
    strip asked;
    destination where;
    bool on_earth{};
    unsigned revision{};
    std::shared_ptr<patch const> frozen;
    scan_fn asked_code{ nullptr };
    bank *job{ nullptr };
    std::atomic<int> state{ idle }, bell{ 0 };
    std::atomic<bool> quit{ false };
    std::thread worker;
    int until_tick{ 0 };
  };
}
