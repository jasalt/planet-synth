# planet-synth

A synth whose wavetable is scanned from Mars or Earth elevation data. See
[docs/PLAN.md](docs/PLAN.md) for the design; tasks are tracked with `bd`.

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

The `ui` and `clap` tests open windows. Without a display, run them in Xvfb with
Mesa's softpipe driver, as llvmpipe crashes in the `ui` test. On a real display they
move the mouse pointer.

```sh
env -u WAYLAND_DISPLAY GALLIUM_DRIVER=softpipe LIBGL_ALWAYS_SOFTWARE=1 \
  xvfb-run -a -s "-screen 0 1920x1200x24" ./run-tests
```

On macOS (Apple silicon, with Xcode or its command line tools) the tests don't
move the pointer, and skip dragging the wavetable to another program. The window
runs on the main thread there, so a program of your own with a window must keep
calling `planet::idle` (`native/host/idle.hpp`), as `./dev` does.

At the REPL:

```clojure
(require '[planet.core :as planet] '[planet.ui :as ui])
(planet/start!)
(ui/open!)
(planet/note-on! 45)
(planet/fly! {:lat -13.4 :lon 300 :heading 90 :width 6})
```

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

Patches are plain maps; `planet.patch` compares, blends and varies them:

```clojure
(require '[planet.patch :as patch])
(def here (planet/state))
(planet/fly! (patch/between here (assoc here :width 12 :tilt -0.8) 0.4))
```

Scenes are data too: steps that jump, move, wait and play notes:

```clojure
(require '[planet.scene :as scene])
(scene/play! [[:at here] [:on 45] [:go 8 {:width 12}] [:off 45] [:wait 1]])
(scene/stop!)
```

After editing a namespace, `(require 'planet.core :reload)` keeps the sound, held
notes, patch and live code versions. Don't name a function like one in
`clojure.core`: jank then refuses to reload the namespace.

`planet.wavs/render!` renders a scene to `target/wavs`, with chosen live code
versions if wanted: `(wavs/render! ["soft" scene] {:scanner soft :check? false})`.

The link over the terrain opens the current place in your browser:
OpenStreetMap for Earth, NASA's Mars Trek for Mars.

**Export Wavetable** saves the wavetable of the current place as a `.wt` file (64
waves of 2048 samples) for Bitwig and Surge XT, in `~/planet-synth/wavetables` or
`$PLANET_EXPORT_DIR`. Nothing is overwritten. To use it in Bitwig, drag from
**Drag Wavetable** onto a wavetable synth, or import the folder in its wavetable
browser. At the REPL, `(planet/export!)` saves too.

In the window, drag the terrain or the overview map to fly. Drag knobs up and
down (Shift: fine, double-click: default).

To install the plugin, close Bitwig and copy `target/planet-synth.clap` to
`~/.clap/`, or on macOS to `~/Library/Audio/Plug-Ins/CLAP/` (`cp -R`, as it is a
folder there). On Windows see below.

### CLAP or VST3

Use the CLAP if your host supports it. The VST3 is the same plugin inside
[clap-wrapper](https://github.com/free-audio/clap-wrapper), for hosts without
CLAP. It doesn't need the CLAP installed. The wrapper runs the window's timer at
most every 30 ms, so the VST3's window draws about 33 frames per second at most,
against about 60 in the CLAP. The sound isn't affected.

`planet-synth.vst3` is a folder on every system. Copy all of it (`cp -R`) to:

| System | Folder |
|---|---|
| Linux | `~/.vst3/` |
| macOS | `~/Library/Audio/Plug-Ins/VST3/` |
| Windows | `%LOCALAPPDATA%\Programs\Common\VST3\` |

The VST3's ID is made from the CLAP's ID, so changing that would break saved projects.

On Linux, the Nix flake expects a `clojurenative` checkout next to this directory.

## Windows

Only the plugin runs on Windows (x86-64), not the REPL. Build it in an MSYS2
CLANG64 shell with clang and python, after copying `maps/mars-vm-128.i16` there:

```sh
scripts/build-clap-win   # target/planet-synth.clap, .vst3 and the test hosts
scripts/package          # both in a zip for a release, with the license notices
```

The window needs OpenGL 3.3. Without it the plugin still plays.

[docs/windows-testing.md](docs/windows-testing.md) describes building and testing
from Linux in a VM, with Bitwig on a virtual sound card and software OpenGL.

To install, close Bitwig and copy `planet-synth.clap` to
`%LOCALAPPDATA%\Programs\Common\CLAP\` (create the folder if needed). It is one
file and needs no other DLLs. For the VST3 see [above](#clap-or-vst3). Wavetables go to
`%USERPROFILE%\planet-synth\wavetables`, and Earth tiles to
`%LOCALAPPDATA%\planet-synth`.

To check in Bitwig: it loads and plays, a flight records and replays as
automation, a saved project restores, the window survives closing and reopening
and has the right size on a scaled display, and **Drag Wavetable** drops onto a
wavetable synth.

## Earth

Click **Earth** for the Grand Canyon. The landmarks play offline. Choose one or
click the world map, then drag the terrain for fine positioning. **− / +**
change the scale. Earth uses Web Mercator (±85°); distances are approximate.
Zoom stops at 10 because higher levels can lose the seabed.

**Stream S3** opts this instance into network access. The server sees your IP
and the visited tile coordinates. The plugin fetches a 3×3 neighbourhood and
switches to it when complete. Until then it uses the previous patch if nearby,
an embedded landmark tile or a very coarse world map (possibly almost silent;
the window then says **Coarse map**).
Toggle streaming off and on to retry. The PNG cache in
`$XDG_CACHE_HOME/planet-synth` (default `~/.cache/planet-synth`, inside the
app cache in Flatpak) has no size limit; remove it with the app closed if needed.
`PLANET_TILES_URL` overrides the HTTPS Terrarium root, without a trailing slash.

At the REPL, `(planet/fly! {:world :earth :lat 27.988 :lon 86.925 :zoom 8})`
or `(planet/travel! :everest)` goes to Earth and `(planet/fly! {:world :mars})` returns. `(planet/state)` holds
the world and place too. Streaming can only be allowed in the window.

World, Earth coordinates and zoom are local to the instrument. The original DAW
latitude/longitude parameters still control Mars only. Width and length automate
as before but scale with Earth zoom. Save after **9/9** to include the active
terrain in the project (~1.2 MB). Network permission is not saved. See
[maps/README.md](maps/README.md) for sources.

## Origin

Audio drivers, MIDI input and build scripts are adapted from
[jank-synth](https://github.com/jasalt/jank-synth) at commit `91e4163`
(MIT, see [LICENSE.jank-synth](LICENSE.jank-synth)). Its editor, patch compiler, DaisySP nodes,
sequencer and sample registry were left out.

## License

Copyright (C) 2026 Jarkko Saltiola

This program is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation; either version 2 of the License, or (at your option) any later
version. It comes without any warranty. See [LICENSE](LICENSE).

SPDX-License-Identifier: GPL-2.0-or-later

The map data isn't covered by this license; see [maps/README.md](maps/README.md).
