# W-PUMP notes: pump on Windows through clang-cl (builder log, Sonnet, 29 Nov 2026)

Template: `W-TFX-NOTES.md`. Branch `n4/w-pump` from native 9b9d771.

## What was wrong
- `native/core/pump/CMakeLists.txt` returned early on MSVC, so a Windows build had no `thunder_pump`, `thunder_pump_synth` or `thunder_pump_pffft`, no `THUNDER_HAVE_PUMP`, and `fxpump.cpp` / `pumpsynth.cpp` used their "no library" branch (a pump slot is left out of the chain, MASTER passes the sound).
- The `windows-clangcl` job therefore tolerated three `live_meters2` failures (slots mask, type ids 7 and 201, COMP gain reduction).

## What was changed
1. `core/pump/CMakeLists.txt`
   - The early return is now `MSVC AND NOT Clang` (cl.exe still skips). clang-cl (`-T ClangCL`) builds the three libraries from the same sources, the same prepared copy (`prepare-pump.sh`, run by `sh` as for the effects) and the same strict host flags as Linux.
   - Flag translation for clang-cl in `pump_clangcl_flags()` (same idea as `dsp_group()`): `-O3`, `-fno-fast-math`, `-ffp-contract=off` become `/clang:...`; `-fno-rtti` becomes `/GR-`; `-w` becomes `/w`. `-fexceptions` needs nothing (`/EHsc` is in CMAKE_CXX_FLAGS). `-mno-mmx` is not passed: it is a GCC workaround (x87 stack, GCC 13); clang does not emit MMX there. Any other flag is a configure error (nothing dropped silently).
   - cl.exe fallback, as for tfx: `-DTHUNDER_PUMP_PREBUILT_DIR=<clang-cl build>\core\pump\Release` makes IMPORTED targets from the three `.lib` files (x64, Release only; anything else is a FATAL_ERROR). `thunder_pump` and `thunder_pump_synth` link `thunder_pump_pffft` as in the source build.
2. `.github/workflows/native.yml`, job `windows-clangcl`: the `-E "^live_meters2$"` and the three-known-failures gate step are gone; the full ctest runs everything. The strict subset step now also runs `live_meters2 pump pumpsynth pumpsynth_fuzz live_fxvalues dsp_smoke_pump_all dsp_smoke_pump_synth`, expects `TFX: yes` 3 times, fails on "not run" pump output, and requires `live_meters2: N checks, 0 failed`.
3. `.github/workflows/native-desktop.yml`, job `windows` (cl.exe shell): clang-cl also builds `thunder_pump thunder_pump_synth thunder_pump_pffft` into `build-clang`; the shell configure passes `THUNDER_PUMP_PREBUILT_DIR`. New test `desktop_pump` (`desktop/tests/test_pump.cpp`, in the Windows and macOS target lists): prints `PUMP: yes`, makes all 25 effect types, runs each as a slot of `FxHost` (finite, and not silent on noise for at least 23), checks the 13 synth tables; `THUNDER_EXPECT_PUMP=1` (set when the libraries are prebuilt) fails a shell with no pump.
4. No pump source and no `prepare-pump.sh` change. No DSP edit.

## Reading the sources for Windows problems (before CI)
Checked by reading, not by a compiler:
- `AlignedBuffer` (common/dsp/Util.hpp) already has a `_WIN32` branch (`_aligned_malloc` / `_aligned_free`); `fopenUtf8` has `_wfopen`; `DenormalGuard` uses `_mm_getcsr` under `PUMP_X86` (true for `__SSE__` / `_M_X64`).
- pffft: its own `COMPILER_MSVC` branch (`__forceinline`, `_alloca`), `M_PI` / `M_SQRT2` / `M_SQRT1_2` fallbacks under `#ifndef`, the SSE1 backend is chosen for `_M_X64`, and `pf_fma_x86.h` has a clang-cl case (no FMA unless `__AVX2__`).
- `long` is 32 bits on Windows: the only uses are in CrushEngine (`B` is at most 16 bits), TuneNotes (at most 1e7) and `Wav.hpp` (`1L << 30`), all inside 32 bits: same values.
- No `RAND_MAX`, `rand()`, `M_PI` (outside pffft), POSIX header, `ssize_t` or VLA in the compiled pump set. No alternative operator names (`and`, `or`) in the compiled set (clang `-fno-operator-names -fsyntax-only` is clean on pump_wasm.cpp, pump_synth.cpp and one fx unit).
- `prepare-pump.sh` uses `python3` text-mode read / write like `prepare.sh`; the four patched files decode as cp1252 (the Windows default) and contain no CR, so the "exactly once" check holds also with autocrlf.

## Linux, proving nothing moved (build dir /home/claude/build-wpump, GCC, Release, desktop tests ON for the new one)
`ctest -R "^(pump|pump_ref|pumpsynth|pumpsynth_ref|pumpsynth_fuzz|live_meters2|live_fxvalues|fxsong|dsp_smoke_pump_all|dsp_smoke_pump_[0-9]+|dsp_smoke_pump_synth|desktop_pump)$"`: 36 tests, 36 passed, 0 failed. `live_meters2: 615 checks, 0 failed`; `desktop_pump: 79 checks, 0 failed` (25 of 25 effects made, ran finite, not silent; 13 synths). The CMake changes are inside `MSVC` branches; the Linux and macOS flags are untouched.

## CI (to be filled from the logs)
(pending)

## Unverified / open for the lead
(pending)
