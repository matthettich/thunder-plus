#!/bin/sh
# Rebuilds dsp/nuked-opl3/nuked-opl3.wasm (copied to nuked-opl3/ at the app root by this script) from Nuked OPL3 v1.8
# (opl3.c / opl3.h in this folder, unmodified, LGPL-2.1-or-later; see LICENSE) and the wrapper nuked_wasm.c.
# It is its OWN module, not linked into any other wasm, so the library stays replaceable: change opl3.c (or drop in another
# version), run this, and the app uses the new module.
# Toolchain: clang 18 + wasm-ld, freestanding (no libc, no sysroot): stub/ holds empty stand-ins for the headers opl3.c includes.
# Usage: sh dsp/nuked-opl3/build.sh
set -e
D=$(cd "$(dirname "$0")" && pwd)
clang --target=wasm32 -nostdlib -ffreestanding -O3 -msimd128 -fno-builtin -Wno-everything -I"$D/stub" -I"$D" -I"$D/../chip-common" \
  -Wl,--no-entry -Wl,--export=nk_init -Wl,--export=nk_write -Wl,--export=nk_dac -Wl,--export=nk_kernel -Wl,--export=nk_step -Wl,--export=nk_render -Wl,--export=nk_out -Wl,--export=nk_chip -Wl,--export=nk_chip_out -Wl,--export=nk_dacq -Wl,--export=nk_rs_in -Wl,--export=nk_rs_block -Wl,--export-memory \
  -Wl,--strip-all -Wl,-z,stack-size=65536 -Wl,--initial-memory=1048576 \
  "$D/opl3.c" "$D/nuked_wasm.c" -o "$D/../../nuked-opl3/nuked-opl3.wasm"
echo "Built nuked-opl3/nuked-opl3.wasm."
