#!/bin/sh
# U33: the copy of the pinned pump checkout that HOST builds compile (core/pump/CMakeLists.txt). Any patch here is a read or write outside a table found by AddressSanitizer in the fuzz of the
# synths (tests/test_pumpsynth_fuzz.cpp), minimal, and commented with the file, the line, the table's size and what triggers it. The owner's code is not copied into the repo: this makes
# a copy in the build folder. The wasm builds (build-wasm.sh, the web app's pump.wasm / pump-synth.wasm) are NOT patched: their bytes stay what the pin builds (third_party/PINS.md).
# Since pump e43ee10 (pump PR #6, fix/synth-table-reads; the pin moved past it to a4635be on 29 Nov) the four patches this script carried (WOB sub phase wrap, BandWaves::read, GLOSS DigiWaves::read, the SynthBase::run insertion sort)
# are upstream and are GONE from here (docs/port/REPIN-NATIVE-NOTES.md; the one patch left is the last block: f4 aligned(16), Windows). Instead the script FAILS when the checkout does not hold those fixes (a pin moved back to an older commit would silently
# reintroduce the over-reads and the per-block allocation).
# Usage: prepare-pump.sh PUMP_PIN_DIR OUT      (OUT gets common/ wasm/ plugins/)
set -e
P=$1; O=$2
[ -n "$P" ] && [ -n "$O" ] || { echo "usage: prepare-pump.sh PUMP_DIR OUT" >&2; exit 2; }
rm -rf "$O"; mkdir -p "$O"
for d in common wasm plugins; do cp -r "$P/$d" "$O/$d"; done
[ ! -d "$O/plugins/machine" ] || { echo "prepare-pump.sh: plugins/machine (GPL) is in the checkout" >&2; exit 1; }
# The upstream fixes this script used to patch in (each must be there exactly once):
need() { [ "$(grep -cF -- "$2" "$O/$1")" -eq 1 ] || { echo "prepare-pump.sh: $1 does not hold the upstream fix (expected once: $2): the pin is older than e43ee10" >&2; exit 1; }; }
need plugins/wob/WobEngine.hpp 'if (subPh >= 1.0) subPh -= std::floor(subPh);'
need common/dsp/Synth.hpp 'if (i >= n) { x -= n; i = 0; }'
need plugins/gloss/GlossEngine.hpp 'if (i >= kN) { x -= kN; i = 0; }'
need wasm/pump_synth.cpp 'while (j > 0 && m.offset < q[j - 1].offset)'
! grep -q 'std::stable_sort(' "$O/wasm/pump_synth.cpp" || { echo "prepare-pump.sh: pump_synth.cpp still calls std::stable_sort" >&2; exit 1; }

# W-PUMP (plugins/spring/SpringEngine.hpp, `typedef float f4 __attribute__((vector_size(16)));`, the four-lane vector of SPRING, COIL and BOING): under the Microsoft ABI (clang-cl) a GNU vector type's 16 bytes are only its NATURAL
# alignment, and a natural alignment is capped by `#pragma pack`: the MSVC standard library defines its containers inside `#pragma pack(push, 8)`, so std::array<Pad, 8> (BOING's pads; a Pad holds a coil::Voice, which holds f4
# members) is laid out with alignment 8 and lands at an address that is 8 mod 16, while the Voice's constructor stores with movaps: an access violation in psyn_new(8) on Windows (CI of PR #397, cdb: pump::coil::Voice::Voice
# from pump::boing::Engine::Engine, rcx = ...c28; rt_core, pumpsynth, pumpsynth_fuzz and dsp_smoke_pump_synth all died there). `aligned(16)` on the typedef makes the alignment REQUIRED (as __declspec(align(16)) does for __m128):
# pack no longer lowers it and every record that holds an f4 carries it. On Linux, macOS and Android the type already has alignment 16 in every layout, so nothing changes there (same bytes).
python3 - "$O/plugins/spring/SpringEngine.hpp" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
old="typedef float f4 __attribute__((vector_size(16)));\n"
new="typedef float f4 __attribute__((vector_size(16), aligned(16)));   // Thunder (prepare-pump.sh): aligned(16) makes the alignment required under the Microsoft ABI (#pragma pack(8) in the MSVC STL capped it: BOING crashed on Windows)\n"
if s.count(old)!=1: sys.exit("SpringEngine.hpp patch failed (the f4 typedef is not there exactly once)")
open(p,'w').write(s.replace(old,new,1))
PY

# W-PUMP (plugins/spring/SpringEngine.hpp, `typedef float f4 __attribute__((vector_size(16)));`, the four-lane vector of SPRING, COIL and BOING): under the Microsoft ABI (clang-cl) a GNU vector type's 16 bytes are only its NATURAL
# alignment, and a natural alignment is capped by `#pragma pack`: the MSVC standard library defines its containers inside `#pragma pack(push, 8)`, so std::array<Pad, 8> (BOING's pads; a Pad holds a coil::Voice, which holds f4
# members) is laid out with alignment 8 and lands at an address that is 8 mod 16, while the Voice's constructor stores with movaps: an access violation in psyn_new(8) on Windows (CI of PR #397, cdb: pump::coil::Voice::Voice
# from pump::boing::Engine::Engine, rcx = ...c28; rt_core, pumpsynth, pumpsynth_fuzz and dsp_smoke_pump_synth all died there). `aligned(16)` on the typedef makes the alignment REQUIRED (as __declspec(align(16)) does for __m128):
# pack no longer lowers it and every record that holds an f4 carries it. On Linux, macOS and Android the type already has alignment 16 in every layout, so nothing changes there (same bytes).
python3 - "$O/plugins/spring/SpringEngine.hpp" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
old="typedef float f4 __attribute__((vector_size(16)));\n"
new="typedef float f4 __attribute__((vector_size(16), aligned(16)));   // Thunder (prepare-pump.sh): aligned(16) makes the alignment required under the Microsoft ABI (#pragma pack(8) in the MSVC STL capped it: BOING crashed on Windows)\n"
if s.count(old)!=1: sys.exit("SpringEngine.hpp patch failed (the f4 typedef is not there exactly once)")
open(p,'w').write(s.replace(old,new,1))
PY
