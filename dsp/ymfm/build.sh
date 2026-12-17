#!/bin/sh
# Rebuilds dsp/ymfm/ymfm.wasm (copied to ymfm/ at the app root by this script) from ymfm (src/, unmodified, BSD-3-Clause, Aaron Giles; see LICENSE)
# and the wrapper ymfm_wasm.cpp, which includes the resampler shared by all chip modules (dsp/chip-common/chip_resample.h).
# inst_opl.cpp / inst_opn.cpp include ymfm's ymfm_opl.cpp / ymfm_opn.cpp (unchanged) and instantiate the register classes the wrapper uses.
# One module for every ymfm chip: OPL (YM3526), OPL2 (YM3812), OPL3 (YMF262), OPLL (YM2413), OPN (YM2203), OPNA (YM2608), OPNB (YM2610), OPN2 (YM2612),
# YM3438, OPM (YM2151), OPZ (YM2414). FM parts only: the ADPCM and SSG code is compiled in (the chips' classes hold it) but never clocked.
# Toolchain: clang 18 + wasm-ld, C++17, freestanding: no libc, no libc++, no exceptions, no RTTI. stub/ holds minimal stand-ins for the
# standard headers ymfm includes (<array>, <memory>, <algorithm>, <string>, <vector>, ...); the wrapper supplies operator new (a bump arena),
# a few mem functions and no-op printf. ymfm's sources are not changed (the wrapper reaches the chips' private FM engine with
# '#define private public' around its own #includes, to clock the FM engine without ymfm's DAC step, so the DAC can be switched).
# Usage: sh dsp/ymfm/build.sh
set -e
D=$(cd "$(dirname "$0")" && pwd)
OUT="$D/../../ymfm"
mkdir -p "$OUT"
CXX="clang++ --target=wasm32 -std=c++17 -O3 -msimd128 -ffreestanding -fno-exceptions -fno-rtti -fno-threadsafe-statics -nostdinc++ -nostdlib -Wno-everything -I$D/stub -I$D/src -I$D/../chip-common"
EXPORTS=""
for e in nk_init nk_write nk_flush nk_dac nk_dacq nk_ref nk_rate nk_clock nk_kernel nk_step nk_render nk_out nk_chip nk_chip_out nk_rs_in nk_rs_block; do EXPORTS="$EXPORTS -Wl,--export=$e"; done
$CXX -Wl,--no-entry $EXPORTS -Wl,--export-memory -Wl,--strip-all -Wl,--gc-sections -Wl,-z,stack-size=65536 -Wl,--initial-memory=2097152 \
  "$D/ymfm_wasm.cpp" "$D/inst_opl.cpp" "$D/inst_opn.cpp" "$D/src/ymfm_opm.cpp" "$D/src/ymfm_opz.cpp" "$D/src/ymfm_adpcm.cpp" "$D/src/ymfm_ssg.cpp" \
  -o "$OUT/ymfm.wasm"
echo "Built ymfm/ymfm.wasm."
