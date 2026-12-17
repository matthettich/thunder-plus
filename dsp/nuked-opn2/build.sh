#!/bin/sh
# Rebuilds dsp/nuked-opn2/nuked-opn2.wasm (copied to nuked-opn2/ at the app root by this script) from Nuked OPN2 v1.0.9
# (ym3438.c / ym3438.h in this folder, unmodified, LGPL-2.1-or-later; see LICENSE) and the wrapper nuked_wasm.c, which includes the
# resampler shared by all chip modules (dsp/chip-common/chip_resample.h).
# It is its OWN module, not linked into any other wasm (nor into any other chip module), so the library stays replaceable: change ym3438.c
# (or drop in another version), run this, and the app uses the new module.
# Toolchain: clang 18 + wasm-ld, freestanding (no libc, no sysroot): stub/ holds empty stand-ins for the headers ym3438.c includes.
# Usage: sh dsp/nuked-opn2/build.sh
set -e
D=$(cd "$(dirname "$0")" && pwd)
clang --target=wasm32 -nostdlib -ffreestanding -O3 -msimd128 -fno-builtin -Wno-everything -I"$D/stub" -I"$D" -I"$D/../chip-common" \
  -Wl,--no-entry -Wl,--export=nk_init -Wl,--export=nk_write -Wl,--export=nk_flush -Wl,--export=nk_dac -Wl,--export=nk_kernel -Wl,--export=nk_step -Wl,--export=nk_render -Wl,--export=nk_out -Wl,--export=nk_chip -Wl,--export=nk_chip_out -Wl,--export=nk_rs_in -Wl,--export=nk_rs_block -Wl,--export-memory \
  -Wl,--strip-all -Wl,-z,stack-size=65536 -Wl,--initial-memory=1048576 \
  "$D/ym3438.c" "$D/nuked_wasm.c" -o "$D/../../nuked-opn2/nuked-opn2.wasm"
echo "Built nuked-opn2/nuked-opn2.wasm."
