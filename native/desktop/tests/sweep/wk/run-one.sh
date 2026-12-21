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
CARRY=$(mktemp)
for TRY in 1 2; do   # up to two retries, each with a fresh shell
  if grep -q -- "-- [0-9]* checks," "sweep-$NAME-macos.txt" && ! grep -q "the shell did not answer in\|shell timed out" "sweep-$NAME-macos.txt"; then break; fi   # (the sweep reached its summary and the shell never stopped answering the driver)
  echo "RETRY $TRY: $NAME did not finish; starting a fresh shell (the first attempt's log is kept above)"
  echo "--- the shell's output:"; tail -60 "shell-$NAME.txt"; kill -0 $TPD_SHELL_PID 2>/dev/null && echo "(the shell is still running)" || echo "(the shell is GONE: it exited or crashed on its own)"; crashes
  RESUME=""; if [ "$NAME" = layout ]; then RESUME=$(node native/desktop/tests/sweep/wk/resume-point.mjs "sweep-$NAME-macos.txt" "$CARRY.$TRY"); fi   # the layout sweep resumes at the size that hung (a re-run from the start meets the hang again)
  cp "sweep-$NAME-macos.txt" "sweep-$NAME-macos-attempt$TRY.txt"
  kill $TPD_SHELL_PID 2>/dev/null; sleep 2
  export TPD_SWEEP_DIR="$(mktemp -d)"
  "$APP" --null-audio --sweep-dir "$TPD_SWEEP_DIR" > "shell-$NAME-$((TRY+1)).txt" 2>&1 &
  export TPD_SHELL_PID=$!
  node native/desktop/tests/sweep/wk/ready.mjs || { cat "shell-$NAME-$((TRY+1)).txt"; kill $TPD_SHELL_PID 2>/dev/null; exit 2; }
  if [ -n "$RESUME" ]; then echo "RESUME: $NAME continues with $RESUME"; node --import ./native/desktop/tests/sweep/register.mjs "$@" "$RESUME" 2>&1 | tee "sweep-$NAME-macos.txt"
  else node --import ./native/desktop/tests/sweep/register.mjs "$@" 2>&1 | tee "sweep-$NAME-macos.txt"; fi
  [ -s "$CARRY.$TRY" ] && { echo "carried from the attempt before the hang:"; cat "$CARRY.$TRY"; cat "$CARRY.$TRY" >> "sweep-$NAME-macos.txt"; }   # (rows that failed before the hang count in the gate: they come after the final table, where the gate reads FAIL rows)
done
node native/desktop/tests/sweep/wk/gate.mjs "sweep-$NAME-macos.txt" | tee -a "sweep-$NAME-macos.txt"
CODE=${PIPESTATUS[0]}   # the gate's: the sweep ran to its end and every FAIL is in known-fails.txt
node native/desktop/tests/sweep/wk/quit.mjs 0
sleep 2; kill $TPD_SHELL_PID 2>/dev/null
crashes
echo "--- shell output (last 60 lines)"; tail -60 "shell-$NAME.txt"
exit $CODE
