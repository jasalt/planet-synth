// The synth engine shared by the standalone app, WAV tests and plugin: note
// events, parameters, voice allocation and mixing. No audio driver, CLAP or
// ClojureNative headers here.
//
// render(), note and bend calls belong to one thread (the audio thread, or the
// caller of an offline render). Parameters and the voice function may be set
// from any thread. Nothing here allocates or locks.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

namespace planet
{
  constexpr int max_voices = 8;
  constexpr int max_block = 64; // voice functions get at most this many samples
  constexpr float bend_range = 2.0f; // semitones
  constexpr float steal_fade = 0.003f; // seconds

  enum param : int
  {
    latitude, longitude, heading, width, length, // flight
    morph, tilt, align,                          // wavetable
    attack, release, level,                      // voice
    param_count
  };

  struct voice
  {
    enum stage : int { idle, held, released };
    int state{ idle };
    int note{ -1 };
    float velocity{ 0 };
    long long since{ 0 }; // order of the last note-on or release
    float hz{ 0 };        // with pitch bend, updated per block
    double phase{ 0 };    // 0..1
    float env{ 0 };       // 0..1
    float gain{ 1 };      // steal fade
    // The note that takes over once a stolen voice has faded out.
    int next_note{ -1 };
    float next_velocity{ 0 };
    bool next_held{ false };
  };

  struct block
  {
    float sample_rate;
    float const *params; // param_count values, fixed for the block
  };

  // Adds n samples of v to out, advancing phase and envelope. Sets v.state to
  // idle when a released voice has finished.
  using voice_fn = void (*)(voice &v, block const &b, float *out, int n);

  // Linear attack, exponential release (level falls 60 dB in `release`).
  // Returns the envelope for this sample.
  inline float envelope(voice &v, float attack_step, float release_mul)
  {
    if(v.state == voice::held) v.env = std::min(1.0f, v.env + attack_step);
    else v.env *= release_mul;
    return v.env;
  }
  inline float attack_step(block const &b)
  {
    return 1.0f / std::max(1.0f, b.params[attack] * b.sample_rate);
  }
  inline float release_mul(block const &b)
  {
    return std::exp(-6.9078f / std::max(1.0f, b.params[release] * b.sample_rate));
  }

  // The default voice: a sine, for checking the engine without a map.
  inline void test_tone(voice &v, block const &b, float *out, int n)
  {
    float const up = attack_step(b), down = release_mul(b);
    double const step = v.hz / b.sample_rate;
    for(int i = 0; i < n; ++i)
    {
      out[i] += std::sin(float(v.phase) * 6.2831853f) * envelope(v, up, down) * v.velocity * v.gain;
      v.phase += step;
      v.phase -= std::floor(v.phase);
    }
    if(v.state == voice::released && v.env < 1e-4f) v.state = voice::idle;
  }

  struct engine
  {
    std::atomic<float> params[param_count];
    std::atomic<voice_fn> voice_code{ &test_tone };
    voice voices[max_voices];
    float sample_rate{ 48000 };
    float bend{ 0 }; // semitones
    long long clock{ 0 };

    engine()
    {
      float const d[param_count] = { -9.5f, 289, 90, 8, 4, 0, 0, 0, 0.01f, 0.3f, 0.5f };
      for(int i = 0; i < param_count; ++i) params[i].store(d[i], std::memory_order_relaxed);
    }

    void set(int i, float x)
    {
      if(i >= 0 && i < param_count && std::isfinite(x)) params[i].store(x, std::memory_order_relaxed);
    }
    float get(int i) const
    {
      return i >= 0 && i < param_count ? params[i].load(std::memory_order_relaxed) : 0.0f;
    }

    void note_on(int note, float velocity)
    {
      if(velocity <= 0) return note_off(note);
      // A note that is already sounding is played again on its own voice.
      voice *v = nullptr;
      for(auto &x : voices)
        if(x.state == voice::held && x.note == note && x.next_note < 0) v = &x;
      if(!v) v = oldest(voice::idle);
      if(!v) v = oldest(voice::released);
      if(!v) v = oldest(voice::held);
      ++clock;
      if(v->state == voice::idle) return start(*v, note, velocity, true);
      v->next_note = note;
      v->next_velocity = velocity;
      v->next_held = true;
      v->since = clock;
      v->state = voice::held; // so the voice counts as busy
    }

    void note_off(int note)
    {
      for(auto &v : voices)
      {
        if(v.next_note >= 0)
        {
          if(v.next_note == note) v.next_held = false;
        }
        else if(v.state == voice::held && v.note == note) let_go(v);
      }
    }

    void all_notes_off()
    {
      for(auto &v : voices)
      {
        if(v.next_note >= 0) v.next_held = false;
        else if(v.state == voice::held) let_go(v);
      }
    }

    void pitch_bend(float amount) { bend = std::clamp(amount, -1.0f, 1.0f) * bend_range; }

    // Silence everything and forget the notes.
    void reset()
    {
      for(auto &v : voices) v = voice{};
      bend = 0;
      clock = 0;
    }

    int active() const
    {
      return int(std::count_if(voices, voices + max_voices, [](voice const &v) { return v.state != voice::idle; }));
    }

    // Writes n mono samples.
    void render(float *out, int n)
    {
      for(int at = 0; at < n; at += max_block) render_block(out + at, std::min(max_block, n - at));
    }

  private:
    voice *oldest(int state)
    {
      voice *best = nullptr;
      for(auto &v : voices)
        if(v.state == state && (!best || v.since < best->since)) best = &v;
      return best;
    }

    void start(voice &v, int note, float velocity, bool held)
    {
      long long const since = v.since;
      v = voice{};
      v.state = held ? voice::held : voice::released;
      // A note released during the steal fade still sounds, briefly.
      if(!held) v.env = 1;
      v.note = note;
      v.velocity = velocity;
      v.since = held ? clock : since;
    }

    void let_go(voice &v)
    {
      v.state = voice::released;
      v.since = ++clock;
    }

    void render_block(float *out, int n)
    {
      float p[param_count];
      for(int i = 0; i < param_count; ++i) p[i] = params[i].load(std::memory_order_relaxed);
      block const b{ sample_rate, p };
      voice_fn const code = voice_code.load(std::memory_order_acquire);
      std::fill(out, out + n, 0.0f);
      for(auto &v : voices)
      {
        if(v.state == voice::idle) continue;
        for(int i = 0; i < n && v.state != voice::idle;)
        {
          v.hz = 440.0f * std::exp2((float(v.note) - 69.0f + bend) / 12.0f);
          if(v.next_note < 0)
          {
            code(v, b, out + i, n - i);
            break;
          }
          // Stolen: fade out sample by sample, then start the new note.
          v.gain -= 1.0f / (steal_fade * sample_rate);
          if(v.gain <= 0)
          {
            start(v, v.next_note, v.next_velocity, v.next_held);
            continue;
          }
          code(v, b, out + i, 1);
          if(v.state == voice::idle) v.state = voice::held; // still waiting to restart
          ++i;
        }
      }
      for(int i = 0; i < n; ++i)
      {
        // Level is smoothed over about 5 ms so automation does not click.
        smooth_level += (p[level] - smooth_level) * std::min(1.0f, 200.0f / sample_rate);
        out[i] *= smooth_level * headroom;
      }
    }

    static constexpr float headroom = 1.0f / max_voices;
    float smooth_level{ 0.5f };
  };
}
