## Verdict

**Yes. I think planet-synth would make an excellent first real-world application of cljn-faust.** I would use cljn-faust as a **DSP authoring and compilation layer**, rather than replacing planet-synth's entire audio engine with cljn-faust's runtime.

This would let you write substantially more of the sound synthesis in Clojure, while retaining the existing native performance, plugin portability and real-time guarantees.

The biggest missing feature in cljn-faust is **access to dynamically supplied, externally owned wavetables**.

## 1. How the projects fit together

Planet-synth already has a surprisingly good architecture for this integration.

Its current audio pipeline is:

```text
ClojureNative
  Parameters, patches, scenes, REPL
                  │
                  ▼
C++ worker thread
  Terrain → Scanner → FFT → Wavetable bank
                                  │
                        Lock-free publication
                                  │
                                  ▼
C++ audio thread
  MIDI → Voice allocation → Terrain oscillator
                          → Envelope
                          → Mixing
                          → Output
```

I would aim for:

```text
ClojureNative
  Parameters, patches, scenes, REPL
  Oscillator, envelope, modulation, effects
                  │
             cljn-faust
                  │
           Faust compiler
                  │
           Native DSP code
                  │
                  ▼
C++ audio thread
  MIDI → Voice allocation → Generated DSP → Output
                                  ▲
                                  │
C++ worker thread                 │
  Terrain → Scanner → FFT → Wavetable bank
```

Clojure becomes the **source language of the synthesizer**, not the language executing individual audio samples.

This distinction is important because planet-synth explicitly requires its audio thread to never allocate or lock.

## 2. What could move to Clojure?

Looking at [`../planet-synth/native/planet/engine.hpp`](../planet-synth/native/planet/engine.hpp):

| Component | Suitability for cljn-faust | Recommendation |
|---|---|---|
| Phase accumulator | Excellent | Move to graph |
| Attack/release envelope | Excellent | Move to graph |
| Velocity scaling | Excellent | Move to graph |
| Pitch calculation | Excellent | Either |
| Morph smoothing | Excellent | Move to graph eventually |
| Wavetable interpolation | Good, with extension | Add native primitive |
| Octave selection | Good | Move to graph |
| Bank crossfading | Excellent | Move to graph |
| Filters | Excellent | Add in Clojure |
| LFOs and modulation | Excellent | Add in Clojure |
| Reverb, delay, distortion | Excellent | Add in Clojure |
| Voice allocation and stealing | Possible | Keep existing C++ initially |
| Terrain scanning | Poor fit | Keep C++ |
| FFT bank generation | Poor fit | Keep C++ |
| Bank ownership and publication | Poor fit | Keep C++ |
| MIDI and plugin integration | Poor fit | Keep C++ |
| Audio drivers | Unnecessary | Keep existing C++ |

The distinction is between **signal processing**, which Faust is excellent at, and **resource management and event handling**, which planet-synth already handles well.

## 3. The main obstacle: dynamic wavetables

Planet-synth isn't a conventional wavetable synthesizer with a handful of predefined waves.

[`native/planet/scan.hpp`](../planet-synth/native/planet/scan.hpp) generates banks containing:

- 64 morph positions
- 2,048 samples per cycle
- 10 band-limited octave levels
- Approximately 5 MiB of waveform data per bank

New banks can be generated up to 30 times per second.

For every oscillator sample, `read_bank()` performs:

1. Pitch-dependent octave selection.
2. Selection of two neighbouring morph rows.
3. Four-point cubic interpolation within each cycle.
4. Interpolation between morph rows.
5. Interpolation between octave levels.
6. Potentially another complete bank read during a terrain crossfade.

This is the distinctive part of planet-synth's sound.

cljn-faust currently has no first-class facility for supplying that kind of externally managed data to a graph. Its graph supports arithmetic, feedback, delays, controls, named signal inputs and arbitrary Faust expressions.

See:

- [`src/cljn_faust/graph.jank`](src/cljn_faust/graph.jank)
- [`src/cljn_faust/lower.jank`](src/cljn_faust/lower.jank)

Faust has table facilities, but compiling a new graph whenever the terrain changes would be the wrong architecture. Copying multi-megabyte banks into every voice would also be undesirable.

**The wavetable data needs to remain independent of compiled DSP code.**

### Recommended extension

I would consider adding an external read-only buffer or native DSP primitive abstraction to cljn-faust.

Conceptually:

```clojure
[:wavetable :terrain phase morph frequency]
```

Or a more general facility:

```clojure
[:external :terrain-read phase morph frequency]
```

The implementation would resolve the currently published bank through a native DSP context.

Planet-synth could initially provide its existing `read_bank()` implementation as the primitive, while the rest of the oscillator is described in Clojure.

The context should be per engine instance, not a process-global pointer, so multiple plugin instances remain independent.

This would also be useful beyond planet-synth for:

- Sample playback
- Granular synthesis
- User-loaded wavetables
- Loopers
- Sample-based instruments
- Large shared lookup tables

It could become a valuable general-purpose cljn-faust feature.

## 4. What the resulting Clojure could look like

With that extension, a future `planet.voice` namespace could look something like this.

**Illustrative API, not currently implemented:**

```clojure
(ns planet.voice
  (:require [cljn-faust.sounds :as sound]
            [planet.wavetable :as wt]))

(defn terrain-osc [freq morph mix]
  (let [phase (sound/phasor freq)
        a     (wt/read-bank :current phase morph freq)
        b     (wt/read-bank :next phase morph freq)]
    [:+ a [:* mix [:- b a]]]))

(defn terrain-envelope [attack release gate]
  (sound/ar attack release gate))

(defn terrain-voice
  [{:keys [freq velocity gate attack release morph mix]}]
  (let [osc (terrain-osc freq morph mix)
        env (terrain-envelope attack release gate)]
    [:* velocity env osc]))
```

That is already a much nicer representation of the musical intent than the equivalent imperative C++ loop.

More importantly, experimentation becomes straightforward:

```clojure
(defn animated-voice
  [{:keys [freq velocity gate attack release morph mix
           cutoff movement]}]
  (let [lfo (sound/sine 0.3)
        pos [:+ morph [:* movement lfo]]
        osc (terrain-osc freq pos mix)
        env (terrain-envelope attack release gate)
        sig [:faust "fi.lowpass(2)" cutoff osc]]
    [:* velocity env sig]))
```

You could develop alternative sonifications without continually writing C++ function bodies.

For sonic compatibility, the actual envelope implementation should reproduce planet-synth's existing linear attack and exponential release, rather than substituting a generic ADSR.

## 5. Planet-synth already has the integration point

This was the most encouraging finding in the review.

[`native/planet/engine.hpp`](../planet-synth/native/planet/engine.hpp) defines:

```cpp
using voice_fn =
  void (*)(voice &v, block const &b, float *out, int n);
```

And stores it as:

```cpp
std::atomic<voice_fn> voice_code{ &terrain_voice };
```

The engine already supports replacing the voice implementation while playing.

[`src/planet/live.jank`](../planet-synth/src/planet/live.jank) exposes that facility at the REPL:

```clojure
(live/use! :voice "...C++ function body...")
```

This could evolve into something like:

```clojure
(voice/use! terrain-voice)
```

Where cljn-faust compiles the graph and installs a native adapter compatible with the existing engine.

The main additional requirement is persistent, preallocated DSP state per voice. The current function pointer interface doesn't itself carry a Faust processor instance, so that part would need extending.

Care would also be needed to preserve phase and envelope state when replacing a playing voice.

## 6. The export path is particularly promising

I would actually prioritise **ahead-of-time DSP generation** over runtime integration.

cljn-faust already has almost everything needed for this.

[`native/cljn_faust/export.hpp:52`](native/cljn_faust/export.hpp#L52) contains:

```cpp
inline std::string box_source(long long h)
```

Which calls:

```cpp
createSourceFromBoxes(
  root_name, box_of(h), "cpp", 0, nullptr, err);
```

It already turns the Clojure-defined DSP graph into C++ source.

Currently, the public API wraps that in either:

```clojure
(write-program! synth "synth.cpp")
```

or:

```clojure
(write-plugin! synth "synth.cpp" {:voices 8})
```

I'd add a third option:

```clojure
(write-dsp! synth "terrain_dsp.hpp"
            {:class-name "TerrainDSP"})
```

This would generate an embeddable DSP class, without an audio driver, application entry point or plugin wrapper.

### Why this fits planet-synth so well

Planet-synth already generates native headers from Clojure:

| Clojure source | Generated C++ |
|---|---|
| `params.jank` | `params.hpp` |
| `palette.jank` | `palette.hpp` |
| `places.jank` | `places.hpp` |
| **`voice.jank`** | **`terrain_dsp.hpp`** |
| **`effects.jank`** | **`effects_dsp.hpp`** |

The existing [`scripts/generate`](../planet-synth/scripts/generate) is the natural place to integrate it.

This preserves the existing distribution architecture:

| Target | Approach |
|---|---|
| Standalone REPL | Generated DSP, optionally live Faust compilation |
| CLAP | Generated C++ DSP |
| VST3 | Same generated DSP through existing wrapper |
| Windows | Compile generated C++ |
| macOS | Compile generated C++ |
| WebAssembly | Compile generated C++ with Emscripten |
| Offline WAV rendering | Same generated DSP |

No need to ship libfaust, LLVM or ClojureNative with the plugins or web application, provided the generated header includes the necessary standalone support code.

That is a significant advantage over embedding the entire cljn-faust runtime.

## 7. A lower-risk approach that works without wavetable extensions

There is also a useful intermediate architecture.

Keep the existing native terrain oscillator and feed its output into a Clojure-defined Faust graph.

```text
Native terrain oscillator
          │
          ▼
     Audio signal
          │
          ▼
  Clojure-defined DSP
    ├── Envelope
    ├── Filter
    ├── Saturation
    └── Gain
          │
          ▼
        Mixer
```

cljn-faust already supports arbitrary named graph inputs, so the graph representation for this is possible today.

For example, using the existing graph vocabulary:

```clojure
(def voice-graph
  {:inputs [:wave :envelope :velocity :cutoff]
   :outputs
   [[:* :velocity
        :envelope
        [:faust "fi.lowpass(2)" :cutoff :wave]]]})
```

Or a simple saturation stage:

```clojure
(def saturation
  {:inputs [:signal :drive]
   :outputs
   [[:faust "ma.tanh" [:* :drive :signal]]]})
```

The missing piece here is principally the embeddable export API and the native adapter, not an entirely new compiler facility.

This would let you start creating new sounds in Clojure before tackling the more difficult external wavetable problem.

## 8. What I would not replace

I would resist adopting cljn-faust's existing polyphonic engine wholesale.

Planet-synth already has specific behaviour worth preserving:

| Behaviour | Current implementation |
|---|---|
| Polyphony | 8 voices |
| Voice processing blocks | Up to 64 samples |
| Pitch bend | ±2 semitones |
| Voice stealing | 3 ms fade |
| Bank replacement | 20 ms S-curve crossfade |
| Morph smoothing | Approximately 5 ms |
| Phase accumulation | Double precision |
| Release | Exponential, −60 dB over release time |
| Anti-aliasing | Interpolated band-limited octave tables |

In particular, the existing voice-stealing implementation can invoke a voice function one sample at a time during a fade. A Faust adapter would need to handle that efficiently.

Replacing all this with another engine introduces unnecessary behavioural and performance risks.

The existing CLAP implementation also handles considerably more instrument-specific functionality than cljn-faust's generic plugin exporter needs to.

## 9. Suggested implementation roadmap

### Phase 1 — Embeddable Faust DSP export

**In cljn-faust:**

- Expose C++ DSP source generation from checked graphs.
- Support configurable class names.
- Generate self-contained headers suitable for embedding.
- Support named audio inputs and outputs.
- Test compilation without libfaust installed at runtime.

Proposed API:

```clojure
(export/write-dsp! graph "generated.hpp"
                   {:class-name "PlanetVoice"})
```

This is independently useful to cljn-faust regardless of planet-synth.

### Phase 2 — Planet-synth proof of concept

**In planet-synth:**

- Keep the existing oscillator and voice allocation.
- Add a small generated Clojure-defined signal-processing stage.
- Integrate generation with `scripts/generate`.
- Compare native and generated implementations using offline renders.
- Benchmark the generated code with eight voices and continuous terrain changes.

Start with an identity or gain graph so the integration can be tested independently of intentional sound changes.

### Phase 3 — External wavetable access

**In cljn-faust:**

- Design a mechanism for externally owned DSP resources.
- Support per-instance resource bindings.
- Allow read-only bank replacement without graph recompilation.
- Ensure generated and live-compiled backends can implement compatible semantics.

**In planet-synth:**

- Expose the native terrain read operation.
- Move the oscillator composition, envelope and modulation to Clojure.
- Preserve the existing bank lifetime protocol.

### Phase 4 — Live DSP programming

Enable something like:

```clojure
(require '[planet.voice :as voice])

(voice/use! voice/terrain)
(voice/use! voice/animated)
(voice/use! voice/filtered)
(voice/undo!)
```

Eventually, redefining a voice graph at the REPL could update the running instrument automatically, much like `defsynth` already does in cljn-faust.

## 10. Risks to validate

The main technical uncertainties are:

| Risk | Importance |
|---|---|
| External bank access from Faust-generated code | High |
| Maintaining separate state per voice and plugin instance | High |
| Preserving phase precision and existing sound | High |
| Avoiding unnecessary reads of the second bank when not fading | High |
| Performance with eight voices and small blocks | High |
| State continuity during live graph replacements | Medium |
| Generated C++ compatibility with Emscripten and Windows | Medium |
| Generated Faust library code licensing | Review before distribution |

The existing planet-synth tests provide a good starting point, especially `engine_test.jank`, `engine_checks.hpp`, `flight_realtime.cpp` and the stress tests.

I'd retain the original C++ voice as a reference implementation until the generated version passes waveform, spectral, timing and allocation checks.

## Overall recommendation

I would position the projects as follows:

```text
cljn-faust
  General-purpose Clojure DSP compiler and live environment
  ├── Graph DSL
  ├── Faust lowering
  ├── Live compilation
  ├── Embeddable C++ export
  └── External DSP resources

planet-synth
  Terrain synthesizer
  ├── Clojure-defined instrument
  ├── Clojure-defined modulation and effects
  ├── Native terrain sampling and FFT
  ├── Native real-time host
  └── Native plugin and web integration
```

**The goal should be to make the synthesizer musically programmable in Clojure, not necessarily to eliminate every line of C++.**

Planet-synth's current development documentation estimates an 86/14 C++/Cljn split for the app and plugin. This integration alone won't dramatically reverse that ratio, because much of the C++ is graphics, platform integration and terrain processing. But it could move the most creatively interesting parts of the audio engine into Clojure.

I'd start with **`cljn-faust.export/write-dsp!`**. It is the smallest broadly useful addition, follows the existing architecture of both projects, and opens up a practical path to testing the integration before committing to the harder wavetable resource design.

*This was a source-level architecture review of both repositories. No files were modified, and performance or compilation compatibility has not yet been experimentally verified.*