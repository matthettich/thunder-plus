# W-LXR parity: Windows LXR voices against Linux / Mac (2 Dec 2026)

**Result: there is no Windows (or Mac) difference to fix.** On the Windows clang-cl CI job (UCRT libm, clang-cl 19+ of VS 2026), every one of the 819 LXR
cases (all four voices, the kit / preset / knob / tune / vdst / bpm / sr cases, and ELECTRO's two lxsnare tracks and BETA-TESTING-ELECTRO's one) renders with
the same bits as on Linux x86-64 GCC. Same on macOS (Core macOS universal job) and on Linux clang. So the suspicion in #442 (UCRT libm last bits) did not
materialise, and no change to the LXR maths was made: no patch, no forced include, no fdlibm stand-in.

## The numbers (CI run of 390bc4c, test `lxr`; before = there was no measurement on Windows: the module was not built in the Core job)
| Platform | cases with the same bits as Linux / GCC | per voice (drum / snare / cym / hat) | worst max-diff / peak vs Linux |
|---|---|---|---|
| Linux GCC (reference, 3,039,532 bytes of samples committed) | 819 / 819 | 212 / 202 / 200 / 205 | none (exact) |
| Linux clang (local, glibc) | 819 / 819 | 212 / 202 / 200 / 205 | exact |
| Windows x64, clang-cl, UCRT | 819 / 819 | 212 / 202 / 200 / 205 | exact (-inf dB) |
| macOS universal (Apple libm) | gate passed (a differing case fails the test) | n/a (output not printed on a pass) | exact |

Windows against the web app's wasm, from the same run: 76 bit-exact, 31 outside the -60 dB class rule (named in `lxr_leftout.inc`), 712 within class, worst
-60.5 dB (`vdst_lxhat_11`): the very figures of Linux. ELECTRO and BETA-TESTING-ELECTRO print `fit ok` in the Windows desktop job's corpus lines.

## Why it is equal
- The voices call libm only for `fmaf` (filters, the one-pole, the snare mix: an exactly rounded fused multiply-add on every libm that is correct, and
  clang-cl does not contract on its own: `-ffp-contract=off`), `sqrtf` (exact), `expf` (once per coefficient set, `CALC_FILTER_FREQ`) and `fmod` (only the
  Distortion effect, which the pad render does not run). Inputs of those `expf` calls are a handful of constants and knob values; UCRT's `expf` gave the
  same float as glibc's for every one of them in these 819 cases. `exp`, `logf`, `sinf` sit in Compressor / TiltEq / sinCos, effects that a voice does not use.
- The module's own maths already goes through the core's `js_pow` / `js_tanh`.
- Not fdlibm: the reference of these voices is `lxr.wasm` (wasi-sdk, musl float libm, `-ffast-math`), not V8, so `rt/fdlibm.cpp` / `rt/jsmath.h` (V8's
  double-precision `Math.*`) is not what the web app's LXR uses either. Nothing compares the LXR voices to jsmath. Forcing fdlibm in would have moved
  Linux / Mac away from the wasm without a gain. Native LXR against the web remains "within -60 dB by class" (U04), not bit-exact, on all platforms.

## What was added (and what goes if the LXR code goes)
- `native/tests/test_lxr.cpp`: a cross-platform section. Every case's hash and length is compared with the Linux / GCC render committed in
  `native/tests/golden/lxr_xplat.inc`; the first 12288 samples of 100+ cases with `golden/lxr_xplat.f32`, giving the peak difference per voice kind. A
  differing case now fails `lxr` (with `LXR_XPLAT_VERBOSE=1`, lists them). Re-make both files on Linux x86-64 GCC:
  `test_lxr <ref dir> --write-xplat native/tests/golden/lxr_xplat` (only when the LXR render is changed on purpose).
- `native/CMakeLists.txt`: `THUNDER_LXR_CLANGCL` defaults ON in a clang-cl configure, so the Core clang-cl job builds LXR and runs `lxr`, `lxr_fuzz`,
  `lxr_seam` and the LXR parts of other tests on Windows (before, it was OFF there and only the desktop job built the module).
- `native/tests/CMakeLists.txt`: `-DLXR_XPLAT_F32=...` for `test_lxr`; `lxr_tables_current` and `lxr_cases_current` (byte comparisons of committed files)
  are not registered on Windows, where they failed (the checkout's line ends); they run on Linux / Mac.
- **Files that go with LXR if the owner sells the app and removes the GPL code:** `native/tests/golden/lxr_xplat.inc`, `native/tests/golden/lxr_xplat.f32`
  (renders made by the GPL firmware: output data, remove them with it), and the cross-platform section of `native/tests/test_lxr.cpp` (the file is already
  LXR-only). The `THUNDER_LXR_CLANGCL` option and the `lxr` test block in `native/tests/CMakeLists.txt` are LXR's already (both are inside the LXR conditions).
  Nothing was added to `native/core`.

## Not verified
- Android arm64 and iOS: the LXR tests do not run there in CI (cross-built only), so only desktop Linux / Windows / Mac are covered. A phone's libm
  (bionic) is the likely next difference, if any; the same `--write-xplat` check runs on a device if `test_lxr` is cross-built for it.
- macOS: shown only as "the gate passed", the counts per voice were not printed (a passing test prints nothing in the CI log).
- Windows ARM64, and a Windows machine whose CPU lacks FMA3 (the runner has it; UCRT's `fmaf` takes another path without it).
