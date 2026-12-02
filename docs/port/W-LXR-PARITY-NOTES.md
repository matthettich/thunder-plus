# W-LXR parity: Windows LXR voices against Linux / Mac (work in progress, 2 Dec 2026)

## Facts so far (Linux, measured here)
- The LXR firmware calls libm in the voice path only through: `fmaf` (filters, one-pole, snare mix; hot path, exactly rounded by definition),
  `sqrtf` (exact), `expf` (`CALC_FILTER_FREQ` in 1PoleLp.c, run when a coefficient is set), `fmod` (module: Distortion FX only) and, in the effects
  that a voice does not use, `exp`, `logf`, `sinf`. The module's own maths (`lxr_module.cpp`) already uses the core's `js_pow` / `js_tanh`.
- The web reference is `lxr.wasm` built with wasi-sdk (musl libm, `-ffast-math`), NOT fdlibm / jsmath: jsmath is V8's double-precision Math.*, which
  the firmware does not use. So the core's fdlibm is not the web app's LXR maths either. Native LXR is already "within -60 dB by class" of the wasm
  (test_lxr: 76 of 819 cases bit-exact on Linux GCC, worst -60.5 dB), not bit-identical, on every platform.
- Linux clang (glibc libm) renders all 819 cases with the same bits as Linux GCC: the compiler does not matter, only libm.
- New: `test_lxr` now compares each platform's render with the Linux / GCC render committed in `native/tests/golden/lxr_xplat.inc` (hash, length,
  distance from the wasm of every case) and `lxr_xplat.f32` (first 12288 samples of 100+ cases), and prints per voice kind how many cases have the same
  bits and the worst `max|diff| / peak`. `LXR_XPLAT_VERBOSE=1` lists the differing cases. The Core clang-cl job now builds LXR (default ON in a clang-cl configure).

## Windows numbers
(pending CI)
