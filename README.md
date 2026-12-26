# Planet Synth

A wavetable synth that plays the landscape of Mars and Earth. The strip of land
below you is the sound: fly over canyons and mountains while you hold a note, and
the timbre follows the terrain.

![Planet Synth flying over Valles Marineris on Mars](docs/planet-synth.png)

**[Try it in your browser](https://planet-synth.pages.dev/)**, with your computer
keyboard or a MIDI controller. Best on a desktop; the download is about 8 MB.

Demo video of basic controls:

[Screencast_20261224_183913-00.00.06.397-00.00.19.231.webm](https://github.com/user-attachments/assets/55d90499-e62c-45f8-9b0c-c1f32c21457d)

See few more examples in [docs/example-sounds.md](docs/example-sounds.md).

- CLAP and VST3 instrument for Linux, Windows and macOS
- Fly by dragging the terrain, or automate the flight over Mars from your DAW
- Mars and four Earth landmarks work offline; the rest of Earth can be streamed
- Export wavetables as `.wt` files for Bitwig and Surge XT
- 8 voices, with velocity and pitch bend (±2 semitones)

It is an oscillator with a simple envelope. Add filters, modulation and effects
in your DAW.

## Install

Download the package for your system from the
[releases page](https://github.com/jasalt/planet-synth/releases).

| System | Needs |
|---|---|
| Linux x86-64 | glibc 2.32 or newer, OpenGL 3.3, X11 or XWayland |
| Windows x86-64 | OpenGL 3.3 |
| macOS | Apple silicon |

Close your DAW, then copy the plugin to the folder below. Create the folder if it
doesn't exist.

| System | `planet-synth.clap` | `planet-synth.vst3` (the whole folder) |
|---|---|---|
| Linux | `~/.clap/` | `~/.vst3/` |
| Windows | `%LOCALAPPDATA%\Programs\Common\CLAP\` | `%LOCALAPPDATA%\Programs\Common\VST3\` |
| macOS | `~/Library/Audio/Plug-Ins/CLAP/` | `~/Library/Audio/Plug-Ins/VST3/` |

**CLAP or VST3?** Use the CLAP if your DAW supports it. They sound the same, but
the VST3's window draws at most about 33 frames per second, against about 60 in
the CLAP.

**On macOS**, the plugins aren't notarized by Apple, so macOS blocks them after a
download. To allow them, run the line for the one you copied in Terminal:

```sh
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/CLAP/planet-synth.clap
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/planet-synth.vst3
```

## First flight

1. Add Planet Synth to an instrument track and hold a low note.
2. Drag the terrain to fly, or click the small map to jump somewhere else.
3. Turn **Morph** to move through the land in view. The bright line on the terrain
   is the wave you hear, also drawn next to the map.
4. Turn **Heading** to cross the same place in another direction.
5. On Mars, record the flight as automation in your DAW.

Rough land sounds bright and complex. Smooth land sounds softer, and flat plains
are quieter.

## Controls

Drag knobs up and down. Hold Shift for fine control, and double-click for the
default.

| Control | What it does |
|---|---|
| **Latitude**, **Longitude** | Where you are |
| **Heading** | The direction you fly in |
| **Width** | How much land fits in one wave. Narrow strips hold less detail and sound darker |
| **Length** | How much land Morph travels through |
| **Morph** | Position in the wavetable, from the near edge of the land to the far edge |
| **Tilt** | Darker to the left, brighter to the right |
| **Phase alignment** | Lines up neighbouring waves, which changes how Morph sounds |
| **Attack**, **Release** | Fade in and out of each note |
| **Level** | Volume |

All of them can be automated. Latitude and Longitude automation only moves you
on Mars.

**Open in Mars Trek** or **Open in OpenStreetMap** shows the current place in
your web browser.

## Earth

Click **Earth** to go to the Grand Canyon. **Everest**, **Mariana** and **Fjords**
are one click away, and all four play offline. Click the world map to go anywhere
else, then drag the terrain to fine-tune. **−** and **+** change the scale.

Away from the landmarks, only a very coarse map is built in. It can be almost
silent, and the window then says **Coarse map**. Click **Stream S3** to download
detailed terrain:

- The tile server sees your IP address and the places you visit.
- The new terrain plays once the counter reaches **9/9**. If loading fails,
  switch streaming off and on to retry.
- Save your project after **9/9** to keep that terrain in it (about 1.2 MB). It
  then plays without a connection.
- Permission to stream isn't saved, so projects always open offline.

Downloaded tiles are kept in `~/.cache/planet-synth`, or
`%LOCALAPPDATA%\planet-synth` on Windows. The folder has no size limit. You can
delete it while the plugin is closed.

## Use the wavetables in other synths

**Export Wavetable** saves the current place as a `.wt` file with 64 waves of 2048
samples, for Bitwig and Surge XT. Files go to `planet-synth/wavetables` in your
home folder, and nothing is overwritten.

You can also drag from **Drag Wavetable** straight onto a wavetable synth, or
import the folder in Bitwig's wavetable browser.

## Development

The synth and its window are written in C++ (about 80% of the code).
[ClojureNative](https://github.com/clojurenative/clojurenative) (formerly jank,
about 20%) defines the parameters, runs the tests and drives a standalone app
whose sound and graphics code you can change while it plays. The plugins are pure
C++ at runtime.

See [docs/development.md](docs/development.md) for the architecture, building from
source and live coding.

## License and credits

Copyright (C) 2026 Jarkko Saltiola

This program is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation; either version 2 of the License, or (at your option) any later
version. It comes without any warranty. See [LICENSE](LICENSE).

SPDX-License-Identifier: GPL-2.0-or-later

The map data isn't covered by this license. Mars elevation is from NASA / JPL /
GSFC, MOLA Science Team, and Earth elevation from Mapzen Terrain Tiles. See
[maps/README.md](maps/README.md) for sources and credits.

Some code is adapted from [jank-synth](https://github.com/jasalt/jank-synth) (MIT,
see [LICENSE.jank-synth](LICENSE.jank-synth)).
