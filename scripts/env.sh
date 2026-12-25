# Sourced by dev and run-tests. Sets JANK, jank_flags and module_path, and
# builds target/libplanet.so. Run inside `nix develop` (see flake.nix): jank,
# PortAudio and ALSA then share one glibc and the JIT loads them directly.
# Adapted from jank-synth 91e4163.
if [[ -z ${PLANET_NIX_ENV:-} ]]; then
  echo "planet-synth: run inside 'nix develop' (or 'nix develop -c ./dev')" >&2
  exit 1
fi
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
mkdir -p "$root/target"

# target/libgui.a: Pugl (OpenGL only) and Dear ImGui, for both
# libplanet.so and the plugin.
source "$root/scripts/build-gui"

# target/libplanet.so (.dylib on macOS): everything that owns state or threads. It is a shared
# library so that code compiled at the REPL sees the same state as the app.
if [[ $(uname) == Darwin ]]; then
  lib=$root/target/libplanet.dylib
  # The absolute install name lets programs find it without DYLD_LIBRARY_PATH,
  # which macOS removes when a system program such as /bin/sh starts.
  lib_flags=(-fobjc-arc "$root"/native/host/*.mm "$root"/native/planet/*.mm -Wl,-force_load,"$root/target/libgui.a"
    -install_name "$lib" $(pkg-config --cflags --libs portaudio-2.0) "${gui_libs[@]}" -framework CoreMIDI)
else
  lib=$root/target/libplanet.so
  lib_flags=(-Wl,--whole-archive "$root/target/libgui.a" -Wl,--no-whole-archive
    $(pkg-config --cflags --libs portaudio-2.0 alsa gl x11) -ldl)
fi
if [[ ! -f $lib || -n $(find "$root/native" "$root/scripts/env.sh" "$root/target/libgui.a" -newer "$lib" -type f -not -path '*/clap/*' | head -1) ]]; then
  echo "building $lib" >&2
  ${CXX:-clang++} -std=c++20 -O2 -Wall -Wextra -fPIC -shared -I "$root/native" "${gui_flags[@]}" \
    "$root"/native/host/*.cpp "$root"/native/planet/*.cpp "$root/native/planet/earth_data.S" -Wa,-I,"$root" \
    "${lib_flags[@]}" -o "$lib.tmp" || exit 1
  mv -f "$lib.tmp" "$lib"
fi

# target/live.pch: the headers live code uses, for scripts/check-cpp.
pch=$root/target/live.pch
if [[ ! -f $pch || -n $(find "$root/native" "$root/scripts/env.sh" "$root/target/libgui.a" -newer "$pch" -type f -not -path '*/clap/*' | head -1) ]]; then
  printf '#include "%s"\n' host/live.hpp host/audio.hpp planet/ui.hpp |
    clang++ -std=c++20 -w -I "$root/native" "${gui_flags[@]}" -x c++-header - -o "$pch.tmp" || exit 1
  mv -f "$pch.tmp" "$pch"
fi
export PLANET_CHECK_FLAGS="-I $root/native ${gui_flags[*]} -include-pch $pch"
export PLANET_CHECK_CPP="'$root/scripts/check-cpp'"
# More errors than this in one input (20 by default) are fatal to Clang, and then
# later live code no longer links.
export JANK_EXTRA_FLAGS="${JANK_EXTRA_FLAGS:-} -ferror-limit=1000"

# -O2: jank's JIT defaults to -O0, which made an FFT about 9 times slower for
# the same compile time.
jank_flags=(-O2 -I "$root/native" -I "$root/test" "${gui_flags[@]}" -L "$root/target" -lplanet)
module_path=$root/src:$root/test
if [[ $(uname) == Darwin ]]; then return 0; fi
export LIBGL_DRIVERS_PATH=$PLANET_MESA/lib/dri
# The plugin has no RUNPATH, so test hosts need libGL and libX11 from here.
export LD_LIBRARY_PATH=$root/target:$(pkg-config --variable=libdir libcurl):$PLANET_MESA/lib:$(pkg-config --variable=libdir gl):$(pkg-config --variable=libdir x11)${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
