# Development

How to build, test and live-code Planet Synth. For playing it, see the
[README](../README.md).

- [PLAN.md](PLAN.md): the original design, decisions and test outcomes
- [idea.md](idea.md): background discussion
- [windows-testing.md](windows-testing.md): building and testing on Windows in a VM
- [maps/README.md](../maps/README.md): map sources and formats

Tasks are tracked with `bd`.

## Architecture

```text
Cljn (REPL): params, palette, places ──► generated C++ ────┐
                                                           ▼
map ─► scanner ─► FFT band-limit ─► bank ══lock-free══► oscillator ─► audio
          ▲        (worker thread)                         ▲
     flight params                                  Morph, notes, level
```

The standalone app and the plugins share the C++ engine, scanner and window. The
app adds audio and MIDI drivers and a ClojureNative (Cljn) REPL that can replace
C++ code while it runs. The plugins contain no Cljn. The VST3 is the CLAP inside
[clap-wrapper](https://github.com/free-audio/clap-wrapper), and doesn't need the
CLAP installed.

| Path | Contents |
|---|---|
| `native/planet/` | Shared engine, scanner, maps, window and UI |
| `native/host/` | Standalone app: audio, MIDI and live code |
| `native/clap/` | Plugin and its test hosts |
| `src/planet/` | REPL API, and the tables that generate C++ headers |
| `test/planet/` | Tests |

### C++ and ClojureNative

Approximate lines of code in December 2026, without blank lines and full-line
comments. C++ includes the Objective-C++ for macOS.

| Part | C++ | Cljn | Split |
|---|---|---|---|
| App and plugin | 5,800 | 950 | 86 / 14 |
| Tests | 1,300 | 850 | 61 / 39 |
| Total | 7,100 | 1,800 | 80 / 20 |

C++ does everything that runs in real time or draws: the engine, scanner, terrain
view, window, plugin, and audio and MIDI drivers.

Cljn is the control and authoring layer:

- **Source tables:** `params.jank`, `palette.jank` and `places.jank` define the
  parameters, colours and landmarks. `scripts/generate` writes them to
  `params.hpp`, `palette.hpp` and `places.hpp` in `native/planet/`. This is all
  that Cljn contributes to the plugins.
- **REPL control:** playing, flying, patches, scenes and rendering WAVs.
- **Live code:** compiles and swaps the scanner, voice, UI and terrain view while
  sound plays. The replacement code is itself C++, given as a string.
- **Tests:** Cljn runs the suite, with many of the detailed checks in C++.

### Rules and limits

- The audio thread never allocates or locks. A worker thread scans new wavetables,
  at most 30 per second, and the engine crossfades to them.
- Parameter IDs in `src/planet/params.jank` are permanent, because projects and
  automation refer to them.
- The VST3's ID is made from the CLAP's ID, so changing that would break saved
  projects.
- The world, Earth coordinates and zoom are saved with the project but aren't host
  parameters. The latitude and longitude parameters control Mars only. Width and
  length automate on both, and scale with Earth zoom.
- Earth uses Web Mercator (±85°), so distances are approximate. Zoom stops at 10
  because higher levels can lose the seabed.
- Streaming fetches a 3×3 neighbourhood of tiles and switches to it when complete.
  Until then it uses the previous patch if nearby, an embedded landmark tile or
  the coarse world map.

## Build and run

On Linux, the Nix flake expects a `clojurenative` checkout next to this directory.
On macOS (Apple silicon) it uses a published commit, and needs Xcode or its
command line tools.

```sh
nix develop            # shell with ClojureNative, PortAudio and (on Linux) ALSA
scripts/fetch-map      # download the Mars map (94 MB, once)
./dev                  # sound and an nREPL server (port in .nrepl-port)
./run-tests            # all tests, or ./run-tests <name>
scripts/generate       # after changing params, palette or places.jank
scripts/build-clap     # target/planet-synth.clap and target/planet-synth.vst3
scripts/validate-clap  # clap-validator (downloads and builds it once)
scripts/validate-vst3  # Steinberg's validator (builds it once)
scripts/package        # both in a .tar.gz (Linux) or .zip (macOS) for a release, with the license notices
scripts/stress         # 10-minute flight, checked for clicks and xruns
```

To install your build, copy the plugins from `target/` to the folders in the
[README](../README.md#install). Use `cp -R` for the VST3, and on macOS for the
CLAP too, as they are folders.

### Tests

The `ui` and `clap` tests open windows. Without a display, run them in Xvfb with
Mesa's softpipe driver, as llvmpipe crashes in the `ui` test. On a real display they
move the mouse pointer.

```sh
env -u WAYLAND_DISPLAY GALLIUM_DRIVER=softpipe LIBGL_ALWAYS_SOFTWARE=1 \
  xvfb-run -a -s "-screen 0 1920x1200x24" ./run-tests
```

On macOS the tests don't move the pointer, and skip dragging the wavetable to
another program. The window runs on the main thread there, so a program of your own
with a window must keep calling `planet::idle` (`native/host/idle.hpp`), as `./dev`
does.

### Windows

Only the plugin runs on Windows (x86-64), not the REPL. Build it in an MSYS2
CLANG64 shell with clang and python, after copying `maps/mars-vm-128.i16` there:

```sh
scripts/build-clap-win   # target/planet-synth.clap, .vst3 and the test hosts
scripts/package          # both in a zip for a release, with the license notices
```

The CLAP is one file and needs no other DLLs. The window needs OpenGL 3.3. Without
it the plugin still plays.

[windows-testing.md](windows-testing.md) describes building and testing from Linux
in a VM, with Bitwig on a virtual sound card and software OpenGL.

To check in Bitwig: it loads and plays, a flight records and replays as
automation, a saved project restores, the window survives closing and reopening
and has the right size on a scaled display, and **Drag Wavetable** drops onto a
wavetable synth.

### Browser

The same engine and window, compiled with Emscripten. There is no ClojureNative
in it, so no live code. Build it on Linux, after `scripts/fetch-map`:

```sh
nix develop .#web
scripts/build-web          # target/web
node web/serve.mjs         # http://localhost:8000
node web/test.mjs          # headless Chromium; TILES=1 also streams Earth
```

`native/web/` replaces the window, audio driver and HTTP client, and `web/` has
the page. Sound is rendered in an AudioWorklet; the flight's worker and the tile
loader are Web Workers. They share memory, which browsers allow only over HTTPS
or on localhost, with the headers in `web/_headers`.

Cloudflare Pages reads that file. Upload the built folder, as the Mars map is not
in git for Pages to build from:

```sh
npx wrangler pages deploy target/web --project-name planet-synth
```

GitHub Pages can't set these headers.

### Environment variables

| Variable | Effect |
|---|---|
| `PLANET_EXPORT_DIR` | Where wavetables are saved, instead of `~/planet-synth/wavetables` |
| `PLANET_TILES_URL` | Another HTTPS Terrarium root for Earth tiles, without a trailing slash |
| `XDG_CACHE_HOME` | Earth tiles are cached in `planet-synth` there (default `~/.cache`; inside the app's cache in Flatpak) |

## Playing from the REPL

Start `./dev` and connect to the nREPL port in `.nrepl-port`:

```clojure
(require '[planet.core :as planet] '[planet.ui :as ui])
(planet/start!)
(ui/open!)
(planet/note-on! 45)
(planet/fly! {:lat -13.4 :lon 300 :heading 90 :width 6})
```

`(planet/state)` holds the current patch, world and place. `(planet/export!)` saves
the wavetable.

To visit Earth and return:

```clojure
(planet/travel! :everest)
(planet/fly! {:world :earth :lat 27.988 :lon 86.925 :zoom 8})
(planet/fly! {:world :mars})
```

Streaming can only be allowed in the window.

### Live code

`planet/live-scan!`, `planet/live-voice!`, `ui/live-ui!` and `ui/live-view!`
replace running C++ code. `scripts/check-cpp` checks the syntax first, since the
JIT's parser can hang on typing errors. Code that doesn't compile throws and the
old code stays.

Every version is kept, so switching back needs no compiling:

```clojure
(require '[planet.live :as live])
(def soft (live/compile! :scanner "scan_strip(work, m, s, out); for(float &x : out.data) x *= 0.5f;"))
(live/use! soft)
(live/undo! :scanner)
```

After editing a namespace, `(require 'planet.core :reload)` keeps the sound, held
notes, patch and live code versions. Don't name a function like one in
`clojure.core`: jank then refuses to reload the namespace.

### Patches

Patches are plain maps; `planet.patch` compares, blends and varies them:

```clojure
(require '[planet.patch :as patch])
(def here (planet/state))
(planet/fly! (patch/between here (assoc here :width 12 :tilt -0.8) 0.4))
```

### Scenes

Scenes are data too: steps that jump, move, wait and play notes:

```clojure
(require '[planet.scene :as scene])
(scene/play! [[:at here] [:on 45] [:go 8 {:width 12}] [:off 45] [:wait 1]])
(scene/stop!)
```

`planet.wavs/render!` renders a scene to `target/wavs`, with chosen live code
versions if wanted: `(wavs/render! ["soft" scene] {:scanner soft :check? false})`.

## Origin

Audio drivers, MIDI input and build scripts are adapted from
[jank-synth](https://github.com/jasalt/jank-synth) at commit `91e4163`
(MIT, see [LICENSE.jank-synth](../LICENSE.jank-synth)). Its editor, patch compiler,
DaisySP nodes, sequencer and sample registry were left out.
