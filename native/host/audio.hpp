// Audio drivers for the standalone app: PortAudio and a real-time null driver
// (a thread that paces blocks like a sound card, for machines without audio).
// Adapted from jank-synth 91e4163, native/jank_synth/engine.hpp.
//
// The drivers call one source function, which can be replaced while running.
// Code compiled at the REPL is never unloaded, so a source that has just been
// replaced may safely finish its last block.
#pragma once

namespace planet::audio
{
  // Writes n mono samples. Called on the audio thread.
  using source_fn = void (*)(float *out, int n);

  void set_source(source_fn f); // nullptr = silence

  bool start_portaudio(double sample_rate, int frames);
  bool start_null(double sample_rate, int frames);
  void stop(); // the source is not called again after this returns
  bool running();
  char const *driver_name(); // "portaudio", "null" or "none"
  char const *error();
  double sample_rate(); // of the running or last driver

  long long blocks();
  long long xruns();
  double max_block_us();
  void reset_stats();
}
