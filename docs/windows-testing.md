# Testing the plugin on Windows in a VM

The VM is the `win11` Podman container (dockur/windows) on the Fedora host. Its
setup, with SSH and MSYS2, is in `../cljn-wxwidgets/docs/windows.md`. It has no
sound card and no OpenGL 3.3 driver, so Bitwig needs the two additions below.
A Windows PC with sound and a normal GPU driver needs neither.

Use the desktop at http://localhost:8006 on the host. The commands here run in
Lima, from this repository.

## Build and test

```sh
scripts/win-sync.sh                             # copy the sources to the VM
echo scripts/build-clap-win | scripts/win.sh    # build there
```

`scripts/win.sh` runs its input in the VM's `~/planet-synth`. SSH sessions have
no desktop, so `scripts/win-desktop.sh` runs window tests in the logged-in one.
They move the mouse pointer.

Before Mesa is next to the test host, check that the window is refused cleanly:

```sh
scripts/win-desktop.sh 'target\clap-gui-host.exe target\planet-synth.clap --no-opengl'
```

Then get Mesa, and run the window tests with it:

```sh
scripts/win.sh <<'EOF'
mkdir -p target/mesa && cd target/mesa
curl -sSfL https://github.com/pal1000/mesa-dist-win/releases/download/26.3.3/mesa3d-26.3.3-release-msvc.7z -o m.7z
echo "13e1eac06eae95235d9fc539479e76249aae620073db2a9f3724c25a4d92f48c *m.7z" | sha256sum -c
bsdtar xf m.7z x64/opengl32.dll x64/libgallium_wgl.dll
cp -f x64/*.dll ..
EOF
scripts/win-desktop.sh 'set GALLIUM_DRIVER=llvmpipe& target\clap-gui-host.exe target\planet-synth.clap'
```

The same for the VST3:

```sh
echo scripts/validate-vst3 | scripts/win.sh     # Steinberg's validator
scripts/win-desktop.sh 'set GALLIUM_DRIVER=llvmpipe& target\vst3-gui-host.exe target\planet-synth.vst3'
```

Keep `GALLIUM_DRIVER=llvmpipe` (drawing on the CPU). Mesa's own choice in this VM,
Direct3D 12, crashed inside Mesa.

## OpenGL in Bitwig

Copy the same two DLLs next to Bitwig's programs, and set the driver for the
Windows user:

```sh
scripts/win.sh <<'EOF'
cp target/{opengl32,libgallium_wgl}.dll "/c/Program Files/Bitwig Studio/bin/"
EOF
scripts/win-desktop.sh "powershell -NoProfile -Command \"[Environment]::SetEnvironmentVariable('GALLIUM_DRIVER','llvmpipe','User')\""
```

Then quit Bitwig completely and start it again. To undo this, delete the two DLLs
from that folder. Installing another version of Bitwig may remove them.

## Sound in Bitwig: VB-CABLE

Bitwig's engine needs an audio device. [VB-CABLE](https://vb-audio.com/Cable/) is a
virtual one: **nothing is audible**, but the engine runs and the level meters move.

Unpack `VBCABLE_Driver_Pack46.zip` in the VM and run `VBCABLE_Setup_x64.exe` as
administrator. Over SSH, which has administrator rights, this installs it without
questions, from the unpacked folder:

```sh
powershell -NoProfile -Command 'Start-Process -Wait .\VBCABLE_Setup_x64.exe -ArgumentList "-i","-h"' </dev/null
```

It worked here without restarting Windows. In Bitwig's audio settings choose
**WASAPI** and VB-CABLE's output, and leave the input off, as the cable would feed
the output back.

To listen, export the audio to a WAV file and copy it out. Untested: RDP with
sound (`xfreerdp /v:localhost:3389 /u:Docker /sound:sys:pulse`).

## Install the plugin

```sh
scripts/win.sh <<'EOF'
d="$(cygpath -u "$LOCALAPPDATA")/Programs/Common/CLAP"
mkdir -p "$d" && cp -f target/planet-synth.clap "$d/"
EOF
```

Close Bitwig first, as Windows doesn't overwrite a loaded plugin.

## If something fails

Bitwig's logs are in `%LOCALAPPDATA%\Bitwig Studio`: `engine.log` has the plugin's
own messages, and `BitwigStudio.log` says `Plug-in crashed`. "no window: needs
OpenGL 3.3" means that Mesa's DLLs weren't loaded.

## Results

2026-12-26, Bitwig Studio 6.1.10 in the VM: the plugin loads and plays, and its
window works. Not tested yet: a real GPU driver, display scaling, and listening
to it.
