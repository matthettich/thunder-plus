#!/bin/sh
# The pump tree the native builds compile: the pinned checkout's common/ wasm/ plugins/, with TWO files taken from the OLDER pump commit pump-fx-old (fetch.sh): plugins/tune/TuneEngine.hpp and
# plugins/stutter/StutterEngine.hpp (they also reach VOX through VoxFx.hpp and GRUMBLE).
# Why: pump main (200f82e; the pin 5c07fad is 200f82e + MASTER's low-latency mode, which touches neither file) holds the TUNE / STUTTER click fixes (pump PRs "TUNE: no clicks on non-vocal input", "STUTTER: crossfade every seam"), but the page's committed pump/pump.wasm is still the
# c034b67 build (web build 754 shipped a new pump-synth.wasm only), and the page's goldens (tests/golden/chains*.json: ptune, pvox) and tests (the pump effects against pump/pump.wasm) hold the OLD audio.
# Native must render what the page renders, so these two files stay at c034b67 until the page ships a pump.wasm built from the pin (then: delete this script, the pump-fx-old pin and its uses in
# core/pump/CMakeLists.txt, prepare-pump.sh, and re-run the goldens' tools). Nothing else differs: the synths (pump_synth.cpp and the plugins/<synth> folders) include neither file.
# Usage: overlay-pump.sh PUMP_PIN_DIR PUMP_FX_OLD_DIR OUT      (OUT gets common/ wasm/ plugins/)
set -e
P=$1; OLD=$2; O=$3
[ -n "$P" ] && [ -n "$OLD" ] && [ -n "$O" ] || { echo "usage: overlay-pump.sh PUMP_DIR PUMP_FX_OLD_DIR OUT" >&2; exit 2; }
rm -rf "$O"; mkdir -p "$O"
for d in common wasm plugins; do cp -r "$P/$d" "$O/$d"; done
for f in plugins/tune/TuneEngine.hpp plugins/stutter/StutterEngine.hpp; do
  [ -f "$OLD/$f" ] || { echo "overlay-pump.sh: $OLD/$f is missing (run fetch.sh)" >&2; exit 1; }
  cp "$OLD/$f" "$O/$f"
done
