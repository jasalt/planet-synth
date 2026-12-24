# planet-synth

A synth whose wavetable is scanned from Mars elevation data. See
[PLAN.md](PLAN.md) for the design; tasks are tracked with `bd`.

```sh
nix develop            # shell with ClojureNative, PortAudio and ALSA
scripts/fetch-map      # download the Mars map (94 MB, once)
./dev                  # sound and an nREPL server (port in .nrepl-port)
./run-tests            # all tests, or ./run-tests <name>
scripts/generate       # after changing params.jank or palette.jank
scripts/build-clap     # target/planet-synth.clap
scripts/validate-clap  # clap-validator (downloads and builds it once)
scripts/stress         # 10-minute flight, checked for clicks and xruns
```

At the REPL:

```clojure
(require '[planet.core :as planet] '[planet.ui :as ui])
(planet/start!)
(ui/open!)
(planet/note-on! 45)
(planet/fly! {:lat -13.4 :lon 300 :heading 90 :width 6})
```

In the window, drag the terrain or the overview map to fly. Drag knobs up and
down (Shift: fine, double-click: default).

To install the plugin, close Bitwig and copy `target/planet-synth.clap` to
`~/.clap/`.

The Nix flake expects a `clojurenative` checkout next to this directory.

## Origin

Audio drivers, MIDI input and build scripts are adapted from
[jank-synth](https://github.com/jasalt/jank-synth) at commit `91e4163`
(MIT, see [LICENSE](LICENSE)). Its editor, patch compiler, DaisySP nodes,
sequencer and sample registry were left out.
