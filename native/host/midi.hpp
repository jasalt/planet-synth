// MIDI input through the ALSA sequencer (PipeWire exposes it too), or CoreMIDI
// on macOS (midi_mac.cpp).
// Adapted from jank-synth 91e4163, native/jank_synth/midi.hpp.
//
// A reader thread and the REPL queue events; one consumer, the audio thread,
// takes them. Producers share a mutex, the consumer never locks.
//
// On Linux the client is "planet-synth" with one port, "in". Connect a device with
// `aconnect <device> planet-synth`, or call connect_all.
#pragma once

namespace planet::midi
{
  enum kind : int
  {
    none = 0,
    note_on = 1,    // a = note, b = velocity 1..127
    note_off = 2,   // a = note
    cc = 3,         // a = controller, b = value 0..127
    pitch_bend = 4, // a = -8192..8191
  };

  struct event
  {
    int kind, channel, a, b;
  };

  bool open(); // create the client and start the reader; idempotent
  void close();
  bool is_open();
  int connect_all(); // subscribe to every readable non-system port; count
  char const *error();
  char const *sources(); // "client:port name\n..." of readable ports

  void send(int kind, int channel, int a, int b); // any thread but audio
  bool take(event &e);                            // the single consumer
  long long dropped();                            // events lost to a full queue
}
