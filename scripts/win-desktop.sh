#!/usr/bin/env bash
# Run a command in the Windows VM's logged-in desktop, as SSH sessions have
# none, and print its output: scripts/win-desktop.sh 'target\clap-gui-host.exe target\planet-synth.clap'
set -euo pipefail
"$(dirname "$0")/win.sh" <<EOF
mkdir -p target && rm -f target/desktop.log target/desktop.exit
cat >target/desktop.cmd <<'CMD'
@echo off
cd /d C:\\msys64\\home\\Docker\\planet-synth
set PLANET_EXPORT_DIR=target\\export-clap
$1 > target\\desktop.log 2>&1
echo %errorlevel% > target\\desktop.exit
CMD
powershell -NoProfile -Command '
  \$a = New-ScheduledTaskAction -Execute cmd.exe -Argument "/c C:\\msys64\\home\\Docker\\planet-synth\\target\\desktop.cmd"
  \$p = New-ScheduledTaskPrincipal -UserId Docker -LogonType Interactive
  Register-ScheduledTask -Force -TaskName planet-synth-test -Action \$a -Principal \$p | Out-Null
  Start-ScheduledTask planet-synth-test' </dev/null
for ((i = 0; i < ${WAIT:-120}; ++i)); do [[ -s target/desktop.exit ]] && break; sleep 1; done
powershell -NoProfile -Command 'Stop-ScheduledTask planet-synth-test; Unregister-ScheduledTask planet-synth-test -Confirm:\$false' </dev/null
cat target/desktop.log
[[ -s target/desktop.exit ]] || { echo "win-desktop: timed out" >&2; exit 1; }
exit "\$(tr -dc 0-9 <target/desktop.exit)"
EOF
