#!/usr/bin/env bash
# Copy tracked and new files to the Windows VM's ~/planet-synth, and the Mars
# map once. Files deleted here stay there.
set -euo pipefail
cd "$(dirname "$0")/.."
archive=$(mktemp --suffix=.tgz)
trap 'rm -f "$archive"' EXIT
list() { git ls-files -co --exclude-standard -- native scripts test maps LICENSE LICENSE.jank-synth; }
if [[ $(echo 'test -f maps/mars-vm-128.i16 && echo yes || true' | scripts/win.sh) != yes ]]; then
  list() { git ls-files -co --exclude-standard -- native scripts test maps LICENSE LICENSE.jank-synth; echo maps/mars-vm-128.i16; }
fi
list | sort -u | while read -r p; do [[ ! -e $p ]] || echo "$p"; done | tar czf "$archive" -T -
scp -q -o BatchMode=yes -P 2222 "$archive" Docker@host.lima.internal:C:/msys64/home/Docker/planet-synth-sync.tgz
echo 'tar xzmf ~/planet-synth-sync.tgz && rm -f ~/planet-synth-sync.tgz' | scripts/win.sh
