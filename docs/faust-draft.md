# Draft: voices written in Clojure with cljn-faust

Status: draft, 2026-12-27. Nothing here is implemented. A throwaway test covered the
main risks; see [Evidence](#evidence).

## Summary

Use [cljn-faust](../../cljn-faust/README.md) to write the voice's signal processing as Clojure
data and export it to C++ headers, as `scripts/generate` already does for the parameters.
Everything else in the engine stays as it is.

- **It works for exported C++.** A Clojure graph with its own phase and envelope, reading the
  banks through the existing `read_bank()`, matched `terrain_voice` to about -140 dB at nearly
  the same CPU cost.
- **The port alone isn't worth it.** It replaces roughly 30 lines of C++ and adds a build
  dependency. It pays off if we want to design filters, modulation and effects in Clojure.
  Step 3 of the [roadmap](#roadmap) tests that.

## What moves and what stays

```text
Clojure graph ── cljn-faust, at development time ──► generated C++ header
                                                             │
worker thread:  terrain ► scanner ► FFT ► bank ══lock-free══╗│
                                                            ▼▼
audio thread:   notes ► voice allocation ► generated voice ► mix ► output
```

| Part | Where |
|---|---|
| Phase, attack and release | Clojure graph |
| Filters, LFOs, saturation (new) | Clojure graph |
| Bank reads, octave choice and bank crossfade | C++, called from the graph |
| Voice allocation, stealing, pitch bend, Morph and Level smoothing | C++ |
| Scanner, FFT, bank ownership | C++ |
| Plugin, MIDI, audio drivers, window | C++ |

The plugins and the browser version would need only the generated header, not Faust, LLVM or
ClojureNative. We don't use cljn-faust's own polyphonic engine: it has no pitch bend, and its
stealing and note timing differ from ours.

## Design

### Reading the banks

Faust can call a C++ function through `ffunction`, and cljn-faust's `[:faust ...]` already accepts
that, so no new graph syntax is needed:

```clojure
(def table [:faust "ffunction(float terrain_table(float), \"\", \"\")" hz])
(defn read-terrain [morph phase]
  [:faust "ffunction(float terrain_read(float,float,float), \"\", \"\")" table morph phase])
```

In the exported class the call is unqualified, so it can resolve to a member of a base class. That
gives each voice of each plugin instance its own bank, without globals:

```cpp
struct bank_dsp : dsp
{
  block const *b;
  float sr;
  int i; // sample in the block; set to 0 before compute()
  float terrain_table(float hz) const;
  template <class T> float terrain_read(T table, T morph, T phase);
};
```

- `terrain_read` also does the crossfade, and reads the second bank only while one is running. Two
  separate reads in the graph would always pay for both.
- It counts samples to find its place in `block::mix`, so a graph may call it only once per sample.
  A voice with two terrain oscillators needs another way, such as passing `mix` as an input.

### Precision

- Generate in double precision. cljn-faust uses single, in which the phase drifts.
- Calculate the phase step as the engine does: `v.hz / b.sample_rate`, rounded to float. The simplest
  way is probably to pass the step to the graph instead of the frequency.

The drift is a tiny pitch error and probably inaudible, but it makes comparing samples useless.

### Voice state

`voice_fn` is a plain function, and `voice` holds the phase and envelope. A generated voice keeps
its own state, so:

- Each of the 8 voices needs its own preallocated DSP object.
- Its state must be cleared whenever `start()` begins a note, including after a steal.
- A note released during the steal fade starts with its envelope at 1, not 0. The graph needs an
  input or parameter for that.
- The graph must output the envelope as well as the sound, as the engine uses it to see when a
  released voice has finished.
- A sound that rings on after the envelope, such as a resonant filter or an echo, needs another
  rule for when it has finished.
- During a steal the engine calls the voice one sample at a time. That works, at a higher cost.

### Generated files

- Commit the generated headers, as now. Building the plugins must not need Faust.
- `scripts/generate` needs cljn-faust and libfaust for this part. Keep it a separate command, so that
  the parameter tables can still be generated without them.
- cljn-faust's flake supports only Linux, and planet-synth is also developed on macOS. Until that
  changes, voices can only be regenerated on Linux.
- `params_test` checks that headers are up to date. For voices, either run that check only where
  Faust is available, or store a hash of the graph in the header.

### New controls and stereo

- Each new control, such as a cutoff, needs a permanent parameter ID in `params.jank`.
- The engine is mono, and the plugin copies left to right. Stereo effects need changes to the
  engine, plugin, standalone app, browser version and offline renderer.
- Effects shared by all voices belong after the mix, not in the voice graph.

### Live use

Harder than export, so it comes last:

- Faust's LLVM backend refuses unknown functions. After `registerForeignFunction` the graph
  compiled, but we haven't run it.
- Registered functions are global, so they need some other way to find the right voice's bank.
- `live/use!` swaps only a function pointer. A live voice also has to swap 8 DSP objects, without
  allocating or freeing on the audio thread, and decide what happens to notes that are sounding.

A simpler option to try first is to compile the exported C++ with the existing `live/compile!`
machinery. That code is never freed, but the same is already true of live C++.

### Licences

planet-synth is GPL-2.0-or-later. Faust records these licences for library code we might use:

| Code | Licence |
|---|---|
| `fi.lowpass` | STK-4.3 |
| `maths.lib`, for example `ma.tanh` and `ma.SR` | LGPL-2.1-or-later with the Faust exception |

Check both, and any later additions, before release. cljn-faust has no licence file yet and needs
one, as its support code would be included too.

## Roadmap

1. **`write-dsp!` in cljn-faust.** Writes only the generated class, with options for class name, base
   class and double precision. The shared support code goes in a header of its own, so that several
   generated classes can be used together.
2. **The terrain voice as a graph.** Add the per-voice DSP objects and state handling. Keep
   `terrain_voice` as the reference. Done when:
   - the difference is below -120 dB over 10 s, for low, middle and high notes, with crossfades
     and a release;
   - the engine and aliasing checks pass for both voices. `osc_checks.hpp` calls `terrain_voice`
     directly, so it must first accept either;
   - nothing allocates on the audio thread;
   - it builds and runs on Linux, macOS, Windows and in the browser.
3. **One new sound,** for example a filter per voice with a cutoff parameter.
   **Then decide whether to go on:** was it better to write than C++, and does it sound good?
   If not, remove it and keep the C++ voice.
4. **Separately, if wanted:** live swapping from the REPL, and stereo effects after the mix.

## Evidence

Tested on 2026-12-27 in the Linux VM with Faust 2.95.5 and Clang at `-O2`. The graph had its own
phase and envelope; a small adapter applied velocity and the steal fade. The banks were made up, not
scanned from terrain. Each run had crossfades and a release.

Difference from `terrain_voice`, relative to its level, over up to 10 s:

| Generated code | 27.5 Hz | 261.6 Hz | 4186 Hz |
|---|---|---|---|
| Single precision | -35 dB | -27 dB | none |
| Double precision | -77 dB | -62 dB | -46 dB |
| Double, with the engine's phase step | -149 dB | -143 dB | -141 dB |

There is no single-precision error at 4186 Hz only because that step happens to be exact in float;
4185 and 4187 Hz drift like the others. For the last row the step was edited into the generated file
by hand.

CPU for 8 voices, as a share of one core (best of 7 runs):

| Samples per call | Bank crossfade | `terrain_voice` | Generated, double |
|---|---|---|---|
| 64 | no | 0.50% | 0.54% |
| 64 | yes | 0.94% | 1.02% |
| 1, as in a steal | no | 1.09% | 1.38% |
| 1, as in a steal | yes | 1.47% | 1.83% |

Two generated classes with their own sine tables also compiled into one program.

**Not tested:** the adapter inside the engine, note starts and steals, running a live LLVM version,
filters and other effects, real terrain, macOS, Windows, and speed in the browser.
