# planet-synth: PoC plan

A polyphonic oscillator whose wavetable is scanned live from Mars elevation
data. You fly over the terrain, and the strip of land beneath you is the sound.

It is developed as a standalone app from the ClojureNative (Cljn) REPL and
exported as a CLAP plugin that uses the same C++ sound, terrain and UI code.

Status: steps 1 to 5 done except the final user check in Bitwig and the optional
voxel view; task status is in beads (`bd ready`). Background discussion is in [idea.md](idea.md).

## Decisions

| Topic | Decision |
|---|---|
| Scope | Terrain oscillator only. Filters, LFOs and effects are left to the DAW |
| Cljn in the plugin | None at runtime. Cljn data generates C++ at build time |
| Engine | One shared engine for standalone, WAV tests and plugin. Selected parts copied from `../jank-synth` at `91e4163` |
| UI | Handwritten Dear ImGui C++, the same in both targets. Parameter controls generated from Cljn data |
| Window and input | Pugl: top-level in the standalone, embedded in the plugin |
| Terrain view | Software-rendered to pixels, shown as one texture |
| Data | Mars MOLA, Valles Marineris region |
| Targets | Linux x86_64; CLAP in Flatpak Bitwig 5.3.13 |
| Output | Mono signal on a stereo port, 8 voices |

**Not in the PoC:** VST3, Windows/macOS, other worlds, whole-planet flight,
autopilot, flick inertia, filters and effects, per-note modulation, unison,
stereo spread, sustain pedal, UI layout DSL, text fields in the plugin.

## Architecture

```text
Cljn (REPL): params, palette ──► generated C++ ────────────┐
                                                           ▼
map ─► scanner ─► FFT band-limit ─► bank ══lock-free══► oscillator ─► audio
          ▲        (worker thread)                         ▲
     flight params                                  Morph, notes, level
```

| Part | Standalone | Plugin |
|---|---|---|
| Scanner, oscillator, terrain renderer, widgets | Shared C++, hot-swapped from the REPL | Same C++, compiled in |
| Parameters, palette | Cljn data, live | Same data, exported to C++ |
| Window | Pugl, top-level | Pugl, embedded |
| Audio and notes | PortAudio, ALSA MIDI | CLAP |

Rules:

- The audio thread runs only compiled C++. It never allocates, locks or frees.
- The map is read-only and can be shared. Banks, workers and ImGui contexts
  belong to one plugin instance.
- Shared C++ doesn't include PortAudio, CLAP or Cljn headers.
- `defonce` holds state. Scanner, oscillator, renderer and UI functions can be
  redefined while sound plays. Changing a shared struct's layout, the audio
  device or the threads needs an engine restart.
- Old code is unloaded only when no thread can still be running it.

### Proposed layout

```text
flake.nix  dev  run  run-tests        from jank-synth, without Qt
scripts/fetch-map                     download, crop, checksum
native/planet/map.hpp                 height lookup
native/planet/scan.hpp                strip -> wavetable bank
native/planet/osc.hpp                 voices, Morph, envelope
native/planet/engine.hpp              shared engine: notes, params, render
native/planet/view.hpp                terrain renderer
native/planet/ui.hpp                  ImGui widgets, Pugl host
native/host/                          audio, MIDI, hot swap (copied)
native/clap/                          plugin wrapper, test host (copied)
src/planet/{params,engine,ui,export}.jank
test/planet/
```

## Parameters

One table in `params.jank` drives the standalone, UI, CLAP parameters and saved
state. Each entry has a permanent numeric ID, never reused or derived from its
order. Ranges are starting points to tune by ear.

| Group | Parameter | Range | Applied by |
|---|---|---|---|
| Flight | Latitude | -16 to 0° | Table rebuild |
| | Longitude | 278 to 322° E | Table rebuild |
| | Heading | 0 to 360°, wraps | Table rebuild |
| | Width | 1 to 12° | Table rebuild |
| | Length | 0.5 to 10° | Table rebuild |
| Wavetable | Morph | 0 to 1 | Audio thread |
| | Tilt | -1 to 1 | Table rebuild |
| | Phase alignment | Off/on | Table rebuild |
| Voice | Attack | 1 ms to 5 s | Audio thread |
| | Release | 5 ms to 10 s | Audio thread |
| | Level | 0 to 1 | Audio thread |

MIDI supplies pitch, velocity and pitch bend. Voice count, palette and view
style are not automatable.

**Voice defaults.** Pitch bend is ±2 semitones. When all 8 voices are busy,
steal the oldest released voice, then the oldest active one, with a short fade.
The default Level leaves headroom for 8 voices at full velocity.

## Sound design

**Map.** Crop 24°S-8°N, 270-330°E at the source's 128 pixels/degree: 7680 x 4096
16-bit samples, about 63 MB. Use this during development. Step 2A compares it
with 64 pixels/degree (about 16 MB) to choose the export size. The 8° margin
around the flight area keeps even a rotated 12 x 10° strip inside the map
(half-diagonal 7.8°).

The strip checked during planning covers only 3-18°S, so the crop needs a new
download, including the MOLA tile north of the equator.

**Geometry.** Latitude and longitude are the strip's centre. Heading is
clockwise from north. Width runs across the heading, left to right; Morph 0 is
the rear edge and Morph 1 the front. Distances are plain map degrees, which
stretches east-west by at most about 4% at 16°S.

**Scan.**

1. Take 64 rows of 2048 interpolated points. Rows run across the flight
   direction; Morph moves along it.
2. Subtract each row's end-to-end slope and mean, so the cycle closes.
3. Apply optional phase alignment, using the method chosen in step 2A: align
   each row's fundamental, or shift it to best match the previous row.
4. Apply Tilt in the frequency domain.
5. Normalise with a capped gain, so plains stay quiet. Step 2A chooses between
   one gain per row and one per bank.
6. Make one band-limited version per octave.

At 128 pixels/degree, a 12° strip has about 1536 height points, or up to 768
harmonics. A 1° strip has 128 points and up to 64 harmonics, so narrow strips
will sound darker. At 64 pixels/degree, these limits halve.

**Table changes.** Table parameters are sampled on a fixed tick of about 30 Hz,
counted in audio samples and independent of the host's buffer size. If they
changed, the worker builds a bank from the newest values, skipping older ones.
Banks are preallocated and reused. A finished bank starts at the next tick, with
a crossfade shorter than one tick.

**Offline renders.** These use the same ticks, but wait at the next tick if the
bank isn't ready, so repeated renders match at any buffer size. In live playback
a late bank starts one or more ticks later; the audio thread never waits.

## Steps

### 1. Setup

- Copy only the audio drivers, MIDI, hot swap, export and portability tooling,
  CLAP wrapper and their tests. Record the source commit and keep the licence
  notices.
- Leave behind Qt, DaisySP, the patch compiler, DSP nodes, sequencer and sample
  registry. Adapt copied code that depends on them.
- Write a small `engine.hpp` with a fixed signal path and voice handling, used
  by every target.
- Write `scripts/fetch-map`, with source URLs, checksums and usage terms.

**Done when:** the adapted tests pass, a test tone plays from the REPL and can
be redefined while playing, and known elevations read correctly from the map.

### 2A. Mars WAV test

Build `map.hpp`, `scan.hpp` and `osc.hpp`, then render offline from the REPL:

| File | Contents |
|---|---|
| `places.wav` | One held note over a canyon, plateau and crater |
| `flight.wav` | A held note flying east along the canyon |
| `morph.wav` | One strip swept with phase alignment off, by fundamental, then by best match |
| `gain.wav` | Plains to mountains, normalised per row, then per bank |
| `resolution.wav` | The same strips at 128, then 64 pixels/degree |
| `shape.wav` | Width, heading and Tilt swept one at a time |
| `notes.wav` | A low-to-high scale, then chords |
| `reference.wav` | A saw at matched loudness |

Save a wavetable image and a settings file with each terrain file.

**Automatic checks**

- No jumps at the loop seam or during bank crossfades.
- High-note aliasing stays below a limit, starting at -60 dB relative to the
  loudest harmonic.
- No clipping or non-finite samples; flat terrain stays quiet.
- The same settings give identical output twice.

**Decision (user, by ear)**

- **Continue** if places sound distinct and the flight is pleasant.
- **Adjust** Tilt, width or normalisation if it is dull.
- **Rethink the scan** before more UI work if everything sounds alike.
- Choose the phase alignment method, and whether to keep the control.
- Choose per-row or per-bank normalisation, and the export map size.

**Outcome (2026-12-24):** continue; the user found the sound OK for now. The
rest was chosen from measurements, not by ear, so it is open to change:

- Phase alignment stays as an off/on control, off by default. On means best
  match: aligning by fundamental changed the table most between ticks (worst
  0.185, against 0.056 off and 0.062 best match) and lost most level between
  rows (0.56, against 0.70 and 0.78).
- Gain is per row, which holds the level steady while morphing.
- The plugin embeds 64 pixels/degree: 1.5% RMS difference at 1 degree width and
  under 0.5% at 8 degrees. The standalone keeps 128.

### 2B. Window test

Independent of 2A. Show one ImGui knob and one changing texture through Pugl:

1. In the standalone, with the UI code redefined from the REPL.
2. In a minimal CLAP, opened in a test host and then in Bitwig.

**Check**

- Hardware OpenGL works in the JIT process. `cljn-cv-lab` found that Mesa's
  llvmpipe crashes it.
- Opening, closing and reopening works, as do two instances at once.
- The plugin loads against Flatpak's older system libraries.

**Decision:** if OpenGL fails only in the JIT, use a software rasteriser for
ImGui's triangles. If embedding fails, try raw Xlib. The sound code is
unaffected in both cases.

**Outcome (2026-12-24):** no fallback needed. Hardware OpenGL works in the JIT
process, and the user confirmed the window in Bitwig: drag, close and reopen,
two instances and cloning.

### 3. Live flight

- Add the worker, fixed tick, lock-free bank exchange and crossfade.
- Add `fly!` and `set!`, and play from MIDI.

```clojure
;; Proposed API
(planet/fly! {:lat -9.5 :lon 289 :heading 90 :width 8})
(planet/set! :morph 0.4)
```

**Done when**

- 10 minutes of continuous flight with held notes has no clicks or xruns.
- Rebuilds fit within one tick (about 33 ms) on the development machine.
- The scanner can be redefined while playing.
- Offline flight renders match at buffer sizes of 64, 256 and 1024.

**Outcome:** 10 minutes on an idle machine (`scripts/stress`): no clicks, xruns or
late ticks; rebuilds about 10 ms, longest 20 ms. The bank crossfade is an S-curve,
because a straight one ticked faintly in narrow strips.

### 4. Terrain view and controls

- Ridgeline view, since each line is a wavetable frame. A voxel view is optional
  and doesn't hold up step 5.
- Drag to fly, with controls for heading, width and length.
- Show the scanned strip, Morph position, current waveform and an overview map.
- Write the layout by hand in C++. Generate only the parameter controls from the
  Cljn table.

**Done when:** every parameter is usable by mouse, and layout, palette and
renderer changes appear in the open window without a restart.

### 5. CLAP plugin

- Generate the CLAP parameters, UI controls and state from the Cljn table, using
  its permanent IDs.
- Embed the map as binary data, not as text floats.
- Send UI edits to the host with begin/end gestures, so drags are recorded.
- Show Phase alignment as named steps.
- Save all parameters plus a map ID and scanner version.

**Done when**

- Plugin and standalone offline renders match to 1e-5 for the same notes and
  settings.
- State survives save and reload, and `clap-validator` passes.
- Sound and flight automation keep working with the window closed.
- In Bitwig (user check, still open): it loads, plays, records and replays a flight, and
  survives closing and reopening the window.

## Risks

| Risk | Tested in | Fallback |
|---|---|---|
| Mars sounds dull or samey | 2A | Tilt, other widths, different scan method |
| OpenGL conflicts with the JIT | 2B | Software rasteriser |
| Pugl embedding in Bitwig under XWayland | 2B | Raw Xlib |
| Libraries built by Nix don't load in Flatpak | 2B | jank-synth's portability fixes; load GL at runtime |
| Rebuilds too slow for smooth flight | 3 | Fewer rows while moving, incremental rows |
| Plugin too large with the map | 2A, 5 | 64 pixels/degree, or compress it |

## After the PoC

VST3 through clap-wrapper, more regions and worlds (Grand Canyon, Mariana
Trench, Tycho), whole-planet flight, autopilot, per-note Morph, reverb, and a
Cljn companion app that edits a running plugin over a socket.
