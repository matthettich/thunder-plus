#!/bin/bash
# H9: runs ONE node sweep against a fresh Mac shell (the CI macOS job calls this once per sweep, so a hang in one cannot take the others with it).
#   sh run-one.sh <name> <node arguments after --import register.mjs ...>
# Starts "Thunder Plus --null-audio --sweep-dir <tmp>", waits for it (ready.mjs), runs the sweep with its output in sweep-<name>-macos.txt, tells the shell to quit. Exit code = gate.mjs's (known-fails.txt).
cd "$(dirname "$0")/../../../../.." || exit 2   # the repo root
crashes() {   # a shell that died on its own leaves a crash report: print the head of the newest one (the exception, the crashed thread)
  for f in $(ls -t "$HOME"/Library/Logs/DiagnosticReports/*Thunder* 2>/dev/null | head -2); do echo "--- crash report $f"; head -c 5000 "$f"; echo; cp "$f" . 2>/dev/null; done
}
NAME="$1"; shift
APP="build/desktop/Thunder Plus.app/Contents/MacOS/Thunder Plus"
export TPD_SWEEP_DIR="$(mktemp -d)" TPD_SWEEP_SHIM=wk SWEEP_LIVE=1
"$APP" --null-audio --sweep-dir "$TPD_SWEEP_DIR" > "shell-$NAME.txt" 2>&1 &
export TPD_SHELL_PID=$!
if ! node native/desktop/tests/sweep/wk/ready.mjs; then cat "shell-$NAME.txt"; kill $TPD_SHELL_PID 2>/dev/null; exit 2; fi
node --import ./native/desktop/tests/sweep/register.mjs "$@" 2>&1 | tee "sweep-$NAME-macos.txt"
if ! grep -q -- "-- [0-9]* checks," "sweep-$NAME-macos.txt" || grep -q "the shell did not answer in\|shell timed out" "sweep-$NAME-macos.txt"; then   # the sweep never reached its summary, or the shell stopped answering the driver (a hang of the shell, not a check; CI 5 Dec: the probe's first `info` got no answer while the shell sat idle): once more with a fresh shell, and say so. A second failure stands.
  echo "RETRY: $NAME did not finish; starting a fresh shell and running it once more (the first attempt's log is kept above)"
  echo "--- the first shell's output:"; tail -60 "shell-$NAME.txt"; kill -0 $TPD_SHELL_PID 2>/dev/null && echo "(the first shell is still running)" || echo "(the first shell is GONE: it exited or crashed on its own)"; crashes
  kill $TPD_SHELL_PID 2>/dev/null; sleep 2
  export TPD_SWEEP_DIR="$(mktemp -d)"
  "$APP" --null-audio --sweep-dir "$TPD_SWEEP_DIR" > "shell-$NAME-2.txt" 2>&1 &
  export TPD_SHELL_PID=$!
  node native/desktop/tests/sweep/wk/ready.mjs || { cat "shell-$NAME-2.txt"; kill $TPD_SHELL_PID 2>/dev/null; exit 2; }
  node --import ./native/desktop/tests/sweep/register.mjs "$@" 2>&1 | tee "sweep-$NAME-macos.txt"
fi
node native/desktop/tests/sweep/wk/gate.mjs "sweep-$NAME-macos.txt" | tee -a "sweep-$NAME-macos.txt"
CODE=${PIPESTATUS[0]}   # the gate's: the sweep ran to its end and every FAIL is in known-fails.txt
node native/desktop/tests/sweep/wk/quit.mjs 0
sleep 2; kill $TPD_SHELL_PID 2>/dev/null
crashes
echo "--- shell output (last 60 lines)"; tail -60 "shell-$NAME.txt"
exit $CODE
