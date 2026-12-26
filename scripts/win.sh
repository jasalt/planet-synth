#!/usr/bin/env bash
# Run stdin in the Windows VM's checkout (MSYS2 CLANG64), not the local tree.
# The VM is described in ../cljn-wxwidgets/docs/windows.md.
set -euo pipefail
exec ssh -T -o BatchMode=yes -p 2222 Docker@host.lima.internal \
  'C:\msys64\usr\bin\env HOME=/home/Docker MSYSTEM=CLANG64 CHERE_INVOKING=1 C:\msys64\usr\bin\bash -lc "mkdir -p ~/planet-synth && cd ~/planet-synth && exec bash -se"'
