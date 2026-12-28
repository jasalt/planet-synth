# Faust in planet-synth: feasibility analysis (llm)

Findings from 2026-12-27 and 28.

**In short:** Faust, through [cljn-faust](../../cljn-faust/README.md), is a feasible way to add
filters and effects written as Clojure data. Replacing the audio engine with it would probably
not add much by itself.

## Feasible uses

cljn-faust's `write-dsp!` exports a graph as a C++ header. The plugins and the browser version would
need only that header, not Faust, LLVM or ClojureNative.

| Use | Status | Notes |
|---|---|---|
| Filter or saturation in each voice, between the oscillator and the envelope | Tried in the engine with a low-pass | The best fit: phase, bank reads, envelope and stealing stay in C++ |
| LFO in each voice | Not tried | Some Faust oscillators share a table that each new instance rewrites: a data race between plugin instances |
| Echo or reverb after the mix | Not tried here; cljn-faust has both | Stereo needs changes in every target, as the engine is mono |
| The terrain oscillator itself | Tried outside the engine | Works, but is only useful for phase modulation, sync or feedback into the phase |
| Swapping graphs from the REPL | Partly tried | The low-pass compiled with Faust's LLVM backend, but wasn't played in the engine |

## Replacing the audio engine

| Part | With Faust |
|---|---|
| Oscillator, envelope | Possible. Replaces about 30 lines of C++ with the same sound |
| Bank reads and crossfade | Still C++, called from the graph. The LLVM backend refuses such calls unless the functions are registered |
| Voices, stealing, pitch bend | Still C++. cljn-faust's own polyphonic engine has no pitch bend, and its stealing and note timing differ |
| Scanner, FFT, lock-free bank exchange | Still C++: they run on a worker thread, not per sample |
| Plugin, MIDI, audio drivers, window | Not affected |

**It would give** voices written as Clojure data, and easy access to Faust's library of filters and
effects. The per-voice insert gives both too, except for sounds that change the oscillator's phase.

**It would cost** double precision and care with the phase step to match today's sound, a second
language at the bank reads, and a development dependency. Oscillator in Faust takes slightly more CPU.

## Measurements

In the Linux VM with Faust 2.95.5 at `-O2`, using made-up banks. CPU is for 8 voices, 64 samples per
call, as a share of one core. The two tests used different compilers and adapters, so compare only
within a table.

Insert, in the real engine (GCC):

| Voice | CPU | Difference from `terrain_voice` |
|---|---|---|
| `terrain_voice` | 0.57% | |
| Insert, passing through | 0.65% | none, over 10 s with steals, crossfades and a release |
| Insert, low-pass, fixed cutoff | 0.84% | |
| Insert, low-pass, cutoff as a per-sample input | 1.00% | |

Oscillator and envelope in Faust, outside the engine (Clang):

| Voice | CPU | Difference from `terrain_voice` |
|---|---|---|
| `terrain_voice` | 0.50% | |
| Single precision | not measured | up to -27 dB, as the phase drifts |
| Double precision | not measured | -46 to -77 dB |
| Double precision, with the engine's phase step | 0.54% | -141 to -149 dB |

**Not tested:** real terrain, listening, moving cutoffs, clearing filter state between notes, slow
filters near silence, and builds for macOS, Windows and the browser.

## If we add an insert

- Clear its state at each note start, and initialise it again when the sample rate changes.
- "Fully open" must bypass the filter, so that old projects sound the same.
- `s_load` in the plugin keeps the current value of parameters missing from a saved project. New ones
  should get their defaults instead.
- Library code has its own licences, for example STK-4.3 for `fi.lowpass`. Check them before release.
