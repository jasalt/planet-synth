// The synth engine shared by the standalone app, WAV tests and plugin: note
// events, parameters, voice allocation and mixing. No audio driver, CLAP or
// ClojureNative headers here.
//
// render(), note and bend calls belong to one thread (the audio thread, or the
// caller of an offline render). Parameters and the voice function may be set
// from any thread. Nothing here allocates or locks.
#pragma once

#include "planet/params.hpp"
#include "planet/scan.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace planet
{
  constexpr int max_voices = 8;
  constexpr int max_block = 64; // voice functions get at most this many samples
  constexpr float bend_range = 2.0f; // semitones
  constexpr float steal_fade = 0.003f; // seconds
  constexpr float bank_fade = 0.02f;

  // The nearest allowed value of parameter i. x must be finite.
  inline float allowed(int i, float x)
  {
    param_info const &p = param_table[i];
    if(p.shape == scale::steps) x = std::round(x);
    if(p.shape == scale::wrap && (x < p.low || x > p.high))
    {
      float const span = p.high - p.low;
      x -= span * std::floor((x - p.low) / span);
    }
    return std::clamp(x, p.low, p.high);
  }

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
    float const *morph;  // per sample, smoothed, 0..1
    bank const *now;     // nullptr until the first bank arrives
    bank const *next;    // nullptr unless crossfading
    float const *mix;    // per sample share of next, 0..1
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

  // A sine, for checking the engine without a map.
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

  // Table choice for a pitch: tables floor(x) and floor(x) + 1 are mixed, so
  // harmonics fade as the pitch glides. All of them stay below Nyquist and
  // 20 kHz.
  inline float table_choice(float hz, float sample_rate)
  {
    float const limit = std::min(20000.0f, 0.5f * sample_rate);
    return std::clamp(1 + std::log2(top_harmonic * std::max(hz, 1.0f) / limit), 0.0f, octaves - 1.0f);
  }

  // Four-point cubic (Catmull-Rom) read of one cycle.
  inline float read_cycle(float const *t, int i, float f)
  {
    constexpr int m = points - 1;
    float const a = t[(i - 1) & m], b = t[i], c = t[(i + 1) & m], d = t[(i + 2) & m];
    return b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
  }

  inline float read_bank(bank const &b, float table, float morph, double phase)
  {
    int const o = std::min(int(table), octaves - 2);
    float const fo = table - o, y = std::clamp(morph, 0.0f, 1.0f) * (rows - 1);
    int const r = std::min(int(y), rows - 2);
    float const fy = y - r;
    double const x = phase * points;
    int const i = int(x) & (points - 1);
    float const f = float(x - std::floor(x));
    auto at = [&](int oct) {
      float const p = read_cycle(b.cycle(oct, r), i, f), q = read_cycle(b.cycle(oct, r + 1), i, f);
      return p + (q - p) * fy;
    };
    float const p = at(o);
    return p + (at(o + 1) - p) * fo;
  }

  // The terrain oscillator.
  inline void terrain_voice(voice &v, block const &b, float *out, int n)
  {
    float const up = attack_step(b), down = release_mul(b), table = table_choice(v.hz, b.sample_rate);
    double const step = v.hz / b.sample_rate;
    for(int i = 0; i < n; ++i)
    {
      float x = b.now ? read_bank(*b.now, table, b.morph[i], v.phase) : 0.0f;
      if(b.next) x += (read_bank(*b.next, table, b.morph[i], v.phase) - x) * b.mix[i];
      out[i] += x * envelope(v, up, down) * v.velocity * v.gain;
      v.phase += step;
      v.phase -= std::floor(v.phase);
    }
    if(v.state == voice::released && v.env < 1e-4f) v.state = voice::idle;
  }

  struct engine
  {
    std::atomic<float> params[param_count];
    std::atomic<voice_fn> voice_code{ &terrain_voice };
    voice voices[max_voices];
    float sample_rate{ 48000 };
    float bend{ 0 }; // semitones
    long long clock{ 0 };

    engine()
    {
      for(int i = 0; i < param_count; ++i) params[i].store(param_table[i].initial, std::memory_order_relaxed);
    }

    void set(int i, float x)
    {
      if(i >= 0 && i < param_count && std::isfinite(x)) params[i].store(allowed(i, x), std::memory_order_relaxed);
    }
    float get(int i) const
    {
      return i >= 0 && i < param_count ? params[i].load(std::memory_order_relaxed) : 0.0f;
    }

    void note_on(int note, float velocity)
    {
      if(velocity <= 0) return note_off(note);
      // From silence, start at the set Morph instead of gliding to it.
      if(active() == 0) smooth_morph = get(morph);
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
      smooth_level = get(level);
      smooth_morph = get(morph);
    }

    // Crossfade to b. The caller keeps b alive until it is no longer now or
    // next, and waits while fading() is true.
    void play(bank const *b)
    {
      if(!now) now = b;
      else if(b != now) { next = b; mix = 0; }
    }
    // Forget the banks at once. Only while no notes sound.
    void silence() { now = next = nullptr; }
    bool fading() const { return next != nullptr; }
    bank const *playing() const { return now; }
    bool uses(bank const *b) const { return b == now || b == next; }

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
      float morphs[max_block], mixes[max_block];
      float const ease = std::min(1.0f, 200.0f / sample_rate); // about 5 ms
      for(int i = 0; i < n; ++i)
      {
        morphs[i] = smooth_morph += (p[morph] - smooth_morph) * ease;
        mix = next ? std::min(1.0f, mix + 1.0f / (bank_fade * sample_rate)) : 0.0f;
        // An S-curve: the corners of a straight fade are audible as ticks.
        mixes[i] = mix * mix * (3 - 2 * mix);
      }
      block const b{ sample_rate, p, morphs, now, next, mixes };
      voice_fn const code = voice_code.load(std::memory_order_acquire);
      std::fill(out, out + n, 0.0f);
      for(auto &v : voices)
      {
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
          block one = b;
          one.morph += i;
          one.mix += i;
          code(v, one, out + i, 1);
          if(v.state == voice::idle) v.state = voice::held; // still waiting to restart
          ++i;
        }
      }
      for(int i = 0; i < n; ++i)
      {
        smooth_level += (p[level] - smooth_level) * ease;
        out[i] *= smooth_level * headroom;
      }
      if(next && mix >= 1)
      {
        now = next;
        next = nullptr;
      }
    }

    // Eight full voices reach at most 1 at the default Level of 0.5.
    static constexpr float headroom = 2.0f / max_voices;
    float smooth_level{ 0.5f }, smooth_morph{ 0 }, mix{ 0 };
    bank const *now{ nullptr }, *next{ nullptr };
  };
}
