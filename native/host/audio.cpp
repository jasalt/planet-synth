// See audio.hpp.
#include "host/audio.hpp"

#include <portaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

namespace planet::audio
{
  namespace
  {
    using clock = std::chrono::steady_clock;

    enum class kind { none, portaudio, null };

    std::atomic<source_fn> source{ nullptr };
    std::atomic<long long> n_blocks{ 0 }, n_xruns{ 0 }, max_ns{ 0 };
    kind driver{ kind::none };
    double rate{ 48000.0 };
    std::string last_error;

    PaStream *stream{ nullptr };
    bool pa_ready{ false };
    std::thread null_thread;
    std::atomic<bool> null_run{ false };

    void render(float *out, int n)
    {
      auto const t0 = clock::now();
      if(auto const f = source.load(std::memory_order_acquire)) f(out, n);
      else std::fill(out, out + n, 0.0f);
      long long const ns = std::chrono::nanoseconds(clock::now() - t0).count();
      if(ns > max_ns.load(std::memory_order_relaxed)) max_ns.store(ns, std::memory_order_relaxed);
      n_blocks.fetch_add(1, std::memory_order_relaxed);
    }

    int pa_callback(void const *, void *output, unsigned long frames, PaStreamCallbackTimeInfo const *,
                    PaStreamCallbackFlags flags, void *)
    {
      if(flags & (paOutputUnderflow | paOutputOverflow)) n_xruns.fetch_add(1, std::memory_order_relaxed);
      // Render mono at the start of the buffer, then spread to stereo from the
      // back so nothing is overwritten before it is read.
      float *out = static_cast<float *>(output);
      int const n = int(frames);
      render(out, n);
      for(int i = n - 1; i >= 0; --i) out[2 * i] = out[2 * i + 1] = out[i];
      return paContinue;
    }

    bool fail(PaError e)
    {
      last_error = Pa_GetErrorText(e);
      return false;
    }
  }

  void set_source(source_fn f) { source.store(f, std::memory_order_release); }

  bool start_portaudio(double sr, int frames)
  {
    if(running()) { last_error = "already running"; return false; }
    if(!pa_ready)
    {
      if(PaError e = Pa_Initialize(); e != paNoError) return fail(e);
      pa_ready = true;
    }
    PaError e = Pa_OpenDefaultStream(&stream, 0, 2, paFloat32, sr, frames, pa_callback, nullptr);
    if(e == paNoError) e = Pa_StartStream(stream);
    if(e != paNoError)
    {
      if(stream) Pa_CloseStream(stream);
      stream = nullptr;
      return fail(e);
    }
    rate = sr;
    driver = kind::portaudio;
    return true;
  }

  bool start_null(double sr, int frames)
  {
    if(running()) { last_error = "already running"; return false; }
    if(sr <= 0 || frames <= 0) { last_error = "bad sample rate or block size"; return false; }
    rate = sr;
    null_run = true;
    null_thread = std::thread{ [frames, sr] {
      std::vector<float> buf(frames);
      auto const period = std::chrono::nanoseconds(static_cast<long long>(1e9 * frames / sr));
      auto next = clock::now();
      while(null_run.load(std::memory_order_relaxed))
      {
        render(buf.data(), frames);
        next += period;
        if(auto const now = clock::now(); now > next + period)
        {
          n_xruns.fetch_add(1, std::memory_order_relaxed);
          next = now;
        }
        std::this_thread::sleep_until(next);
      }
    } };
    driver = kind::null;
    return true;
  }

  void stop()
  {
    if(stream)
    {
      Pa_StopStream(stream);
      Pa_CloseStream(stream);
      stream = nullptr;
    }
    null_run = false;
    if(null_thread.joinable()) null_thread.join();
    driver = kind::none;
  }

  bool running() { return driver != kind::none; }
  char const *driver_name()
  {
    return driver == kind::portaudio ? "portaudio" : driver == kind::null ? "null" : "none";
  }
  char const *error() { return last_error.c_str(); }
  double sample_rate() { return rate; }

  long long blocks() { return n_blocks.load(); }
  long long xruns() { return n_xruns.load(); }
  double max_block_us() { return double(max_ns.load()) / 1000.0; }
  void reset_stats()
  {
    n_blocks = 0;
    n_xruns = 0;
    max_ns = 0;
  }

  // When the process exits: destroying a running std::thread would abort it.
  // Last in the file, so it runs before the state above is destroyed.
  namespace
  {
    struct closer
    {
      ~closer() { stop(); }
    } const at_exit;
  }
}
