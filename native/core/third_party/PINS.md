# Upstream pins (U02, U03)

`fetch.sh` fetches exactly these commits (`git fetch --depth 1 origin <sha>`; it fails if the checkout is not that commit). No branch is
ever followed. `prepare.sh` then applies, on a copy, the same patches `dsp/build.sh`, `dsp/tfx/build.sh` and `dsp/mods/build.sh` apply.
CMake runs both at configure time (`native/core/dsp/CMakeLists.txt`); `native/tools/build-wasm.sh` and `parity.sh` use them too.
Pinned on 15 Nov 2026 at each repository's default-branch HEAD of that day: **the build scripts name no commits, so the commits the
committed wasm files were built from are not known** (see "Parity" below).

| Upstream | Commit (full) | Licence | Used for | In `thunder_core`? |
|---|---|---|---|---|
| pichenettes/eurorack | `f4cfa7697095a28d292bff758beb51deb49b5a86` | MIT (STM32F projects: plaits, rings, clouds, elements, beads, warps, marbles, tides2; the AVR projects are GPL-3.0 and are not used) | Plaits, Rings, Clouds, Elements, Beads, Warps, Marbles, Tides 2 | yes (permissive) |
| pichenettes/stmlib (eurorack's submodule) | `e3bd7c9cc00e4364166f9905c0509b6ffd0535ec` (the commit eurorack records) | MIT | shared DSP / utils | yes |
| electro-smith/DaisySP | `2c72eaf9eac5fc0dca1919d65d606da907832618` | MIT | chorus, decimator, flanger, phaser, tremolo, overdrive, wavefolder, autowah, ladder, oscillator, phasor | yes |
| airwindows/airwindows (sparse: 14 `plugins/LinuxVST/src/*` folders) | `143a86df3642881e0be4bf827815050721063b41` | MIT | Density, ToTape6, EQ, Pressure4, Galactic, TapeDelay2, DeRez2, PurestDrive, Air3, Verbity2, ToVinyl4, Dubly, Cabs, Tube2 | yes |
| GhostNoteAudio/CloudSeedCore | `deb21ded9eb7dad9b3ff94ce1ba96a963716594e` | MIT | Cloud Seed reverb | yes |

Licences were read from each repository's LICENSE file at the pin (eurorack: its README, "Code (STM32F projects): MIT license"; the
per-file headers of the files used are MIT). Nothing non-permissive is fetched. Toolchain for wasm: wasi-sdk 25 (Apache-2.0 with LLVM
exceptions), downloaded in CI, never vendored.

## Patches `prepare.sh` adds beyond the build scripts' own (U14 diagnosis, 15 Nov 2026)
Each is explained at its place in `prepare.sh`. tfx.wasm built from the patched tree gives the same 91 `fx_golden.inc` hashes as the committed one.
| File | What | Applies to |
|---|---|---|
| `beads/dsp/delay_granular_player.h` | the three random draws of a new grain (time, pitch, shape) sequenced in clang's order: as arguments of one call their order is unspecified, and GCC takes the other one | every build (same audio from clang / wasm) |
| `stmlib/utils/random.h` | `Random`'s state through a per-thread pointer set by the effect host (one state per wasm instance in the web app, one per process natively) | host builds (`#ifndef __wasm__`) |
| DaisySP `Effects/pitchshifter.h` (a patched copy in `ds/Effects/`) | `myrand()`'s seed per effect host, same reason | host builds (the wasm build does not use the copy) |
| `clouds/dsp/grain.h` | no read of `lut_window[4097]` (one past the table, multiplied by 0) | every build (same value) |
| `clouds/dsp/correlator.cc` | shift count masked to 5 bits (was a shift by 32: undefined; wasm takes it modulo 32) | every build (the wasm's result everywhere) |
| `plaits/dsp/engine/waveshaping_engine.cc`, `plaits/dsp/speech/lpc_speech_synth.h`, `plaits/dsp/engine/wavetable_engine.cc`, `plaits/dsp/engine2/wave_terrain_engine.cc`, `plaits/dsp/oscillator/sine_oscillator.h` | indices kept inside their tables (`lut_fold`, `phonemes_`, `wave_map_`, `lut_sine` x2; U25, ASan fuzz; file, size and trigger in `prepare.sh`); no committed output changes | host builds (`#ifndef __wasm__`) |
| `elements/dsp/string.cc`, `elements/dsp/resonator.cc` | no read of `lut_svf_shift[257]` / `lut_stiffness[257]` (one past a 257-entry table, multiplied by 0; U25, found by ASan; wasm unchanged) | host builds (`#ifndef __wasm__`) |

## Parity
The gate is the audio, not the bytes: `native/tools/parity.sh u02` builds the three wasm files with CMake, swaps them (and the
`MODS_WASM_B64` base64 in both worklet files) into a temporary copy of the tree, and runs the golden tests there as `npm test` does
(chains-modules / chains-processor / chains-thunder-node / waves-modules / waves-processor and every other test that loads these files).
Local result at the pins above: every one PASSes, so the pins reproduce today's hashes. mods.wasm is also byte-identical to the committed
one; tfx.wasm and thunder-dsp.wasm differ in bytes (the committed files came from unpinned upstreams) but not in audio.

**Canonical link order.** `dsp/build.sh` links `"$O"/*.o`, a shell glob of names made from absolute temp paths, so its bytes depend on the
checkout path and locale. The CMake wasm link lists every object sorted by its source path relative to `dsp/`, DaisySP or the prepared
upstream tree (`native/core/dsp/CMakeLists.txt`, `dsp_wasm`), so two builds on different machines or paths give the same bytes (checked:
same tfx / thunder-dsp / mods hashes from two different checkout paths). `dsp/build.sh` is unchanged.

## pump (U03): the owner's own repository
| Upstream | Commit (full) | Licence | Used for | In `thunder_core`? |
|---|---|---|---|---|
| matthettich/pump (public; the owner's code) | `8e5e4527822fcdd95e6f2208595ba839d0c43c32` (main: merge of pump PR #16, eadd48d + `psyn_file_slot`, the File sources of ZIP, PRISM A / B and BREAK; re-pinned from `eadd48de33cf` on 8 Dec, see below; eadd48d = main: merge of pump PR #15, 200f82e + MASTER's low-latency mode; was c290384 on the PR branch; re-pinned from `200f82ea1b00` on 5 Dec, see below; 200f82e = main: merge of pump PR #14, the eight synths ACID KIT MODAL PHASE PRISM VECTOR ZIP BREAK; re-pinned from `c034b670d573` on 5 Dec after web build 754) | All rights reserved, (c) 2026 wake: the owner's own code, compiled into his own app (pump `LICENSE`). Not an open licence: do not redistribute the sources | `thunder_pump` (pump_wasm.cpp + wasm/fx/*.cpp), `thunder_pump_synth` (pump_synth.cpp), `pump.wasm`, `pump-synth.wasm` | no: separate libraries (`native/core/pump`), linked by the hosting glue (U18, U33) |

Fetched by `fetch.sh` (sparse checkout: `common/`, `wasm/`, `plugins/` **without `plugins/machine/`**, the licence files, `tests/data/mix.f32`), the
same mechanism as every other pin. WORKPLAN section 12's default was a git submodule; the fetch script was used instead so there is one
mechanism and one place (this file) that lists every pin, and because a sparse fetch can leave the GPL folder out of the checkout. A submodule
would put all of `plugins/machine/` on disk. No pump source is copied into this repo.

**8 Dec re-pin to 8e5e452 (main: the merge of pump PR #16; web build 791).** eadd48d plus `psyn_file_slot(h, slot, n, sr)`: the File sources of ZIP (slot 0, spectra of the first 20 s), PRISM (slot 0 File A, slot 1 File B, `analyse` of the first 20 s) and BREAK (slot 0, the first 30 s, cut in 16 by FILE LENGTH); `psyn_file` = slot 0 (FREEZE), unchanged. Only `wasm/pump_synth.cpp` (and `wasm/build.sh`'s export list, a test, a doc) differ: no parameter table moved, so `pumpsynthtable.inc` / `pumptable.inc` stay. Found by building: `wasm/build.sh` at 8e5e452 with wasi-sdk 25 gives `pump-synth.wasm` SHA-256 `f0cdefab892f27d65218af7322dca81c8556a0f0f323edb65fe56d58413c87aa` and `pump.wasm` `9f8dfa7b...e40381`, both byte-identical to the page's (build 791), and the two meta files byte-identical too. `SynthBase::file` now takes the slot, so `prepare-pump.sh`'s PL block calls it with one and adds `psyn_i_file_slot` (the live instances' File sources, made on the control thread). Every existing pump synth case is unchanged (test_pumpsynth: the 911 earlier cases give the same verdicts; seven File cases appended).

**5 Dec (evening) re-pin to eadd48d (main: the merge of pump PR #15; its head c290384 was the pin while the PR was open, the code is the same).** 200f82e plus MASTER's LOW LATENCY mode: `Engine::setLowLatency(on, withResonance)` / `pump_hold(h, 3, 4, on, res, 0)`, OFF unless a host sends it, and with it off every output is byte-identical to 200f82e (pump's `test_master`, and an A/B on pump's test mix). Only these files differ (the head also sizes the bypass delay for the full latency, `Engine::maxLatency`): `plugins/master/MasterEngine.hpp`, `plugins/master/PluginMaster.hpp`, `plugins/limit/LimitEngine.hpp` (adds `reconfigureNow()`), `wasm/fx/master.cpp`, comments in `wasm/pump_wasm.cpp`, two tests. The parameter tables are unchanged (no new parameter), so `pumptable.inc` and the page's `pump/pump-meta.js` stay. The page's `pump/pump.wasm` is still the c034b67 build and has no low-latency command (the page shows the setting only where the engine has it: the native apps).
**5 Dec re-pin to 200f82e (web build 754: `pump/synth/pump-synth.wasm` with 21 instruments, the eight new ones are types 13-20).** Found by building: `wasm/build.sh` at 200f82e gives `pump-synth.wasm` SHA-256 `3f3a4a827abc2ed9950492a1ffb39105a69fbd0c80ea8fc2ae99247a4c41aef8`, byte-identical to the committed file (1,303,568 B; CMake's build of it is byte-identical too, with `psyn_warm_type` exported); the HANDOVER entry names pump PR #14 only, and #14's merge commit is 200f82e (its branch head 29e5e62 is the same code). `pump/pump-meta.js` and `pump-synth-meta.js` carry the same sha1 stamps as the pin's tables (`parity-u03.sh` INFO lines).
**6 Dec: the TUNE / STUTTER overlay is gone.** The page's `pump/pump.wasm` is now built from the pin (eadd48d; web build 776, wasi-sdk 25, sha256 `9f8dfa7b...e40381`), so the two files of c034b67 that `overlay-pump.sh` laid over the pin (`plugins/tune/TuneEngine.hpp`, `plugins/stutter/StutterEngine.hpp`) are no longer needed: the script, the `get pump-fx-old` line in `fetch.sh` and their uses in `core/pump/CMakeLists.txt` and `prepare-pump.sh` are deleted. The host copy is now the plain pin plus `prepare-pump.sh`'s PS block; the wasm builds use the pin as it is. The page's goldens (`tests/golden/chains-modules.json`: ptune, pvox) were re-made in web build 776.
The native host runs the first 13 instruments only (`kPsynTypes`); `pumpsynthtable.inc` lists all 21 (append-only: the first 13 keep their ids and rows). docs/port/PUMP-SYNTHS-8-NOTES.md has the port list.

**1 Dec re-pin to c034b67 (web build 720; 27 effect types: WARBLE is type 26, last).** `pump/pump.wasm` 1,704,773 B, SHA-256 `1cee0246317c26ea9520420608a92847d6d348b8ab23a8ebc0a0a347966141bf`, and `pump/synth/pump-synth.wasm` unchanged (928,382 B, `c4766676...4a9be7`); both byte-identical to `build-wasm.sh` on the pin (checked 1 Dec: same SHA-256s). `prepare-pump.sh` still makes no patch (its five `need` checks hold at c034b67). `wasm/build.sh` / CMake build `wasm/fx/warble.cpp` too (`FX_NAMES` in `core/pump/CMakeLists.txt`, the list in `parity-u03.sh`).

**30 Nov re-pin to 59d7ea5 (web build 709).** `pump/pump.wasm` 1,643,872 B, SHA-256 `b8c86296b3ebeeb5efff4d17e0762f7095950abe4bbdc07e4318ea84d44e59c0`; `pump/synth/pump-synth.wasm` unchanged (928,382 B, `c4766676...4a9be7`); both byte-identical to `build-wasm.sh` on the pin. `prepare-pump.sh` makes NO patch now (f4 `aligned(16)` is upstream; all five are checked). The a4635be paragraph below still describes everything else.

**29 Nov re-pin to a4635be (26 effect types: BOUNCE is type 25, last).** The app's committed files (web build 707) are byte-identical to what `build-wasm.sh` builds from this pin (wasi-sdk 25): `pump/pump.wasm` 1,643,686 B, SHA-256 `cbf319cbc9234ccc5bd1326d78b85e63fe58fbc8813a82b190dbb9007f1a1da0`; `pump/synth/pump-synth.wasm` 928,382 B, `c4766676f556efef97410f372dfcd62644de6adb8c830ebb49ec5190c04a9be7` (the synth wasm now exports `psyn_warm` too). Host builds define `PUMP_FREEZE_EAGER=1` (FREEZE's spectra are made in `psyn_new`, on the control thread, not in the first note's block) and `prepare-pump.sh` makes one patch (`aligned(16)` on SPRING's `f4`, for Windows). The paragraphs below are the history of the deb07d3 pin.

**Which pump commit the app's committed wasm comes from: the pin (since web build 638, 16 Nov; `native` took the files on 17 Nov).** `pump/pump.wasm` (1,601,290 B, SHA-256 `ecbfadc17eb40fc5585e86cd95d33ac2ce977fca36320e077c1fb70cee1830ae`)
is **byte-identical** to the `pump.wasm` that `native/tools/build-wasm.sh` builds from this pin (wasi-sdk 25), `pump/synth/pump-synth.wasm` is byte-identical to the pin's `pump-synth.wasm`, and `pump/pump-meta.js` carries the
sha1 stamp (`72cc7e55...`) the pin generates. MASTER (type 23) has 77 parameters and latency 4454 in the web app and in the native build alike.
History (kept as the record of the skew that 638 removed): until build 637 the shipped `pump/pump.wasm` (1,599,108 B) was not byte-equal to any build tried (pin 1,601,290 B; wasm/build.sh at 6f1ec29, 3d53287 and 7b8cb1d 1,599,184 B; at 4a1533b
1,599,823 B; at ff046ce 1,599,488 B), its `pump-meta.js` stamp was `30b389d8...` (what pump produces from 6f1ec29 up to 4a1533b / ff046ce) and its MASTER was older than the pin's (75 parameters, latency 358: the pin adds 30a3e95
"pump MASTER: resonance stage", 14 Nov). Measured on 15 Nov by `parity.sh u03`; resolved on 16 Nov by the owner shipping the pin in build 638. Every golden and test that renders through pump passed at the pin before and after.

### Everything the pump wasm build compiles in (`wasm/build.sh`; checked by `g++ -MM` over every translation unit)
| Component | Licence | Where | In `thunder_pump*`? |
|---|---|---|---|
| pump's own DSP (`common/dsp`, `common/PumpParams.hpp`, `plugins/<name>/*Dsp.hpp|*Params.hpp|*Engine.hpp`, `wasm/`) | All rights reserved (owner) | pump repo | yes |
| pffft (`common/third_party/pffft`, via `common/pump_pffft.c`) | BSD-style FFTPACK licence (`common/third_party/pffft/LICENSE.txt`: Pommier, Mambro, Ayguen, UCAR) | pump repo | yes, as `thunder_pump_pffft` (shared by both libraries) |
| DPF stand-in (`wasm/shim/DistrhoPlugin.hpp`, replaces DISTRHO's header) | pump's own file; no DPF code is compiled (DPF is ISC and is not fetched) | pump repo | yes |
| wasi-sdk 25 (compiler, libc, libc++) | Apache-2.0 with LLVM exceptions (+ MIT / BSD for wasi-libc) | downloaded in CI, never vendored | toolchain only |
| NeuralAmpModelerCore (MIT) + Eigen (MPL-2.0) + nlohmann/json | listed in pump's THIRD_PARTY_NOTICES for pump AMP | `third_party/` | **no** (not fetched; not reachable from wasm/build.sh) |
| LXR firmware, `plugins/machine/` | **GPL-3.0-only** (+ terms) | pump repo | **no**: left out of the checkout (`fetch.sh` sparse exclusion); CMake aborts if the folder exists; no `wasm/*.cpp` includes it (checked: no `machine/` include in any translation unit's dependency list) |

pump's `tools/check-licence-boundary.sh` needs `plugins/machine/` to exist, so it is not run here; the checks above replace it.

### U03 parity and findings
- `parity.sh u03`: pump-synth golden, every test that loads `pump.wasm` / `pump-synth.wasm` (block-size, chains, eng-targets-pump, fx-rest,
  off-pump-latency, psyn-guard, worklet-memory) and the whole `npm test`, in a temp copy of the tree with the CMake-built files: all PASS.
  Plus pump's own `wasm/compare.cpp` + `compare.mjs`, gated for the nine mastering effects (types 0-8: worst native-vs-wasm difference far below -80 dB).
- pump's `wasm/compare.cpp` is stale for types 9+ (reported, not fixed): its usage comment says "type 0-8", its link line (in its header) omits
  `wasm/fx/*.cpp` (the parity script adds them), and `presetsOf()` falls through to METER's presets for every other type, so for the
  creative effects the native side is not given the wasm side's values (VOX shows latency 0 against 1024). Reported as INFO only.
- Host (native) build, found by the smoke test and FIXED 16 Nov: on Linux x86-64 with GCC 13, STUTTER (type 20) put out NaN at its first sample
  if a SPRING (type 13) instance had run earlier in the same process. Cause: GCC 13 uses an MMX register in `SpringTank::process` and no EMMS, so
  the x87 registers stay tagged in use; STUTTER's `fmod` is an inlined x87 `fprem` under -ffast-math and its load overflows the x87 stack.
  `core/pump/CMakeLists.txt` now passes `-mno-mmx` on x86 host builds, and ctest also runs all 25 types in one process (`dsp_smoke_pump_all`).
  A host process whose OTHER code leaves MMX state behind would hit the same NaN in any x87 code: for the shells, nothing of ours uses MMX.
- `wasm/pump_synth.cpp` defines `struct std::mutex` (no-op) inside `namespace std` when building for wasm (undefined behaviour in
  principle; works with wasi-sdk 25). Reported, not changed.
- MSVC: the pump libraries are skipped (the build needs clang or gcc, as for the U02 DSP). Windows hosting would build pump with clang-cl: later unit.

## fast_float (N1 review C9): the JSON number reader
Vendored as one header, `native/core/third_party/fast_float/fast_float.h` (with `LICENSE-MIT`, `LICENSE-APACHE`, `LICENSE-BOOST` beside it).
Used by `rt/json.cpp` `toDouble()` instead of the platform's `from_chars` / `strtod`, so every platform parses a number to the same bits.

| Upstream | Tag | Commit (full) | File sha256 | Licence |
|---|---|---|---|---|
| fastfloat/fast_float | `v8.3.3` | `dbeabeeb3e6791cb96994c2a7a084c36e62ccfb2` (the commit the tag points at; the tag object is `048df798cab53c26c9ab1a7c15585ecf6fd5ef9c`) | `2a8d07368d7d7280741db8de9dbdc69ea3c2955afbcdd54b8165e67fea02cc04` | MIT OR Apache-2.0 OR BSL-1.0 (any one; the three licence files are copied unchanged from the tag) |

The header is the `fast_float.h` release asset of GitHub release v8.3.3, copied unchanged. C++11, no exceptions. Included as a SYSTEM
include path (`third_party`) in CMake and as `-isystem` in the wasm job of `.github/workflows/native.yml`, plus an MSVC `warning(push, 0)`
around the include. Update: change the tag, re-download the asset, and update this table and the sha256 together.

## LXR firmware (U04): the optional, GPL-3.0-only module (`native/lxr`)
| Upstream | Commit (full) | Licence | Used for | In `thunder_core`? |
|---|---|---|---|---|
| erica-synths/lxr-desktop-app (the files in this repository's `lxr/src/firmware/Core`, `lxr/src/stub`, `lxr/src/lxr_wasm.c`) | `a43cd4fcda23ec3d577dc425261c3eb28bd5abff` (23 Oct 2026) | GPL-3.0-only + the firmware's section 7 additional permission / terms (`lxr/src/firmware/NOTICE.md`) | `thunder_lxr` (`native/lxr`): the four LXR engines (drum, snare, cymbal, hat), offline pad render and a provisional live block | **no**: a separate library behind `THUNDER_WITH_LXR` (default ON for the owner's builds; OFF = nothing of it is configured, built or linked). The core talks to it through `thunder/lxr_seam.h` only. Facts and what a closed build leaves out: `native/lxr/LICENSES.md` |

Reference: the web app's `lxr/lxr.wasm` (sha256 `ec6ab14cb540e56156814f13fe3d7a245dd9815e65f8c30331a9cfe4b360f637`), built by `lxr/build.sh` with clang `--target=wasm32-wasi -O3 -ffast-math -funsigned-char -std=gnu11`.
**Reproducible from the repository's source: yes** (wasi-sdk 25, clang 19.1.5, `lxr/build.sh` as it is: the same sha256, byte for byte).
The native module compiles the same sources STRICT (no fast-math, no contraction) with host-only patches made at configure time into the build directory (`native/lxr/prepare-lxr.sh`; each fails loudly if its text is not found exactly once). The patches are listed in `docs/port/U04-NOTES.md`.

## stb_vorbis (U32): the SoundFont player's decoder for SF3 samples (Ogg Vorbis)
| Upstream | Commit (full) | Licence | Used for | In `thunder_core`? |
|---|---|---|---|---|
| nothings/stb (one file: `stb_vorbis.c`, v1.24 in its own header; `LICENSE` beside it) | `9600522de53973336fa033a289858a4354cbb04c` (master, 12 Nov 2026) | MIT or public domain (Unlicense), the reader's choice | `thunder_stb_vorbis` (a C static library linked into `thunder_core`; the in-memory API `stb_vorbis_open_memory` only: no stdio, no push-data API) | yes (permissive; the SoundFont player stays in the core) |

Chosen by the owner on 17 Nov 2026 (U32). `stb_vorbis.c` at the pin: sha256 `b52cf518355f7b2d181f18b97b812f361ffeb26299d935c8cf29e842401d60a6`, 198,004 bytes.
**Licence, read from the file at the pin.** The text below is the licence block of `stb_vorbis.c` (lines 5664 to 5702, the block just before the closing `*/`), copied byte for byte by script from the fetched file (sha256 above); the file's own header says "Ogg Vorbis audio decoder - v1.24 - public domain". The repository's `LICENSE` opens with: "The software libraries in this repository are in the public domain. Most of them are also available under the MIT license -- choose whichever you prefer.". Nothing is vendored: `fetch.sh` fetches the file at the pin; `THUNDER_FETCH_STB_ONLY=1 fetch.sh DEST` fetches only this (the closed build has no DSP and needs nothing else).

```text
------------------------------------------------------------------------------
This software is available under 2 licenses -- choose whichever you prefer.
------------------------------------------------------------------------------
ALTERNATIVE A - MIT License
Copyright (c) 2017 Sean Barrett
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
------------------------------------------------------------------------------
ALTERNATIVE B - Public Domain (www.unlicense.org)
This is free and unencumbered software released into the public domain.
Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
software, either in source code form or as a compiled binary, for any purpose,
commercial or non-commercial, and by any means.
In jurisdictions that recognize copyright laws, the author or authors of this
software dedicate any and all copyright interest in the software to the public
domain. We make this dedication for the benefit of the public at large and to
the detriment of our heirs and successors. We intend this dedication to be an
overt act of relinquishment in perpetuity of all present and future rights to
this software under copyright law.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
------------------------------------------------------------------------------
```
`prepare-stb.sh` makes the patched copy the host builds compile (see `docs/port/U32-NOTES.md` for each patch and the input that triggers it; none while the file is empty of patches).
The decoder runs at font load / preparation time, never on the audio thread; the host hands the bytes in (nothing in the core opens a file).

## Chip emulators (the chip layers nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm; 17 Dec 2026)
Copied UNCHANGED from the web app's `dsp/` folders (`origin/beta-ymfm`, web build 851), because the layers must render bit-exactly like the web app's wasm modules built from those same files. The commits are the upstream commits whose files are byte-identical
to the copies (checked on 17 Dec by comparing the git blob hashes of every file with the upstream repository at that commit; the web repository records no commit for the Nuked cores). Not fetched by `fetch.sh`: the sources are in this repository.

| Upstream | Commit (full) | Licence | Files (all in this folder, unmodified) | In `thunder_core`? |
|---|---|---|---|---|
| nukeykt/Nuked-OPL3 (v1.8; HEAD "mixer latch slot seem to be mixed up between left and right channels") | `267ec689abd2792469698a85bec1ebb4d57254ce` | LGPL-2.1-or-later (`nuked-opl3/LICENSE`; the file header says "version 2.1 of the License, or (at your option) any later version") | `nuked-opl3/opl3.c`, `opl3.h`, `LICENSE` | no: its own SHARED library `nuked_opl3`, linked dynamically (`core/chips/CMakeLists.txt`) |
| nukeykt/Nuked-OPN2 (v1.0.9) | `335747d78cb0abbc3b55b004e62dad9763140115` | LGPL-2.1-or-later (`nuked-opn2/LICENSE`) | `nuked-opn2/ym3438.c`, `ym3438.h`, `LICENSE` | no: SHARED library `nuked_opn2` |
| nukeykt/Nuked-OPM (v1.0, "lfo apply fix 2") | `f209e6ed3712032b641d53ce8fb24824eae6adc3` | LGPL-2.1-or-later (`nuked-opm/LICENSE`) | `nuked-opm/opm.c`, `opm.h`, `LICENSE` | no: SHARED library `nuked_opm` |
| aaronsgiles/ymfm | `7c14828549bcfc0fde5347aa32518eb25386d68b` | BSD-3-Clause (`ymfm/LICENSE`: "Copyright (c) 2021, Aaron Giles") | `ymfm/src/*` (22 files), `ymfm/LICENSE`, and `ymfm/inst_opl.cpp`, `ymfm/inst_opn.cpp` (the web build's own instantiation units, copied as they are) | yes (permissive): static library `thunder_ymfm`; three small instantiation units of ours (`core/chips/ymfm_inst_opm.cpp`, `_opz.cpp`, `_opll.cpp`) |

Thunder Plus's own wrappers (the web's `nuked_wasm.c` / `ymfm_wasm.cpp` / `chip_resample.h` in C++): `core/src/engine/chip_nuked.cpp`, `chip_ymfm.cpp`, `layer_chips.cpp`. Reference for every render: the web app's own `.wasm` builds of the same sources (`engine-chip-dump.mjs`,
`tests/golden/engine_chip_golden.inc`, bit-exact). The Nuked libraries are built with `-ffp-contract=off` and without warnings-as-errors. The `THUNDER_SANITIZE` build was not run on them here: if UBSan flags the unmodified upstream code, build these targets with `-fno-sanitize=undefined` (do not edit the sources).
