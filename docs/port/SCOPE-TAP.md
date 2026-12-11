# SCOPE-TAP: the master's samples for the scope and spectrum screens (n1/spectrum-tap, parity audit item 13, first half)

Status: core and both shells built (live.h section 11, `THUNDER_LIVE_CAP_SCOPE` = bit 27). The page client (the second half, on `beta`) is not built; this file is what it needs.

## Why

The scope, oscilloscope and spectrum screens read the PAGE master with `createAnalyser` (index.html: sound page `sndAn` fftSize 2048 at 15158; drum-deck `specAnalyser` / `dkAn` fftSize 4096, smoothingTimeConstant 0.8, at 34769; the stage and deck spectrum at 33847 / 34186 / 34781 with `getFloatFrequencyData`; the byte spectrum at 35217). A native run makes no page master, so they are blank. The METERS record is peaks and RMS only. The core now ships the master's SAMPLES; the page makes the FFT itself, so every `fftSize` the page already uses (512 .. 4096) works from one tap, and the core pays for no FFT.

## What the tap is

* The signal: the master's output as `thunder_live_process` hands it out (after the master chain, the safety limiter and the metronome click), downmixed to MONO as an `AnalyserNode` does it: `(L + R) / 2` (float32, no other scaling).
* Window: the newest `frames` samples, oldest first, `frames` 128 .. 8192 (default 2048). Rate: `hz` windows a second, 0 (default 20) .. 30, paced in whole 128-frame quanta, so the real gap is `round(sr / hz)` frames rounded up to a quantum (30 Hz at 48 kHz: 1600 frames; the windows overlap when `frames` is larger).
* `f`: the HOST frame of the sample after the window's last sample (the same timeline as `f` of every other event; the page maps it with its `clock` events; a window is therefore `[f - n, f)`). The audio is that much later than the speakers by the usual output latency, as for `meters`.
* The core keeps a ring of 16384 frames. A reader that falls behind by more than about 170 ms of audio is given the newest window instead (`lapped` counts how often), never torn samples.
* Cost: off, one branch per quantum on the audio thread. On, 128 float stores and one release store per quantum plus a counter bump per window; no allocation, no lock, no event record, no FFT. The ring is made when the host is made (64 KiB) and zeroed on the audio thread when the tap goes on.

## Bridge messages (page to shell)

`{t:"scope.want", on:true|false, hz?:0..30, frames?:0|128..8192}` a REPLACEMENT state, like `meters.want`: re-send it after `{t:'engine',up:true}`, after `hello`, and when the screen or its fftSize changes. `on` is required and must be a boolean; `hz` 0 or absent = 20; `frames` 0 or absent = 2048. Anything else is refused with an `err` event `{where:"scope.want", ...}` and nothing changes. `on:false` stops the windows (and the cost). A core without the cap (`caps.scope` false) answers `err` and ignores it. Turning it on starts a fresh ring (a window never holds an earlier watching's samples); changing `frames` also does.

`hello` reply `caps.scope` is true when the engine has the tap (`liveCaps & 0x8000000`).

## Event (shell to page)

`{t:"scope", seq, f, sr, n, lapped, b}`

| field | meaning |
|---|---|
| `seq` | counts windows delivered by the shell's poller (a gap = the shell dropped some: harmless) |
| `f` | host frame after the window's last sample |
| `sr` | the engine rate (48000 or 44100 ...) |
| `n` | samples in the window (the `frames` asked for) |
| `lapped` | cumulative windows the audio side overwrote while they were read (diagnostic) |
| `b` | base64 (RFC 4648, padded) of `n` little-endian float32, mono, oldest first. Decode with `new Float32Array(bytes.buffer)` on an `Uint8Array` of the decoded bytes (same as `fx.tel` / `chains.resample.chunk`) |

Not critical: a full shell queue drops the oldest non-critical event first. At 4096 frames and 30 Hz this is about 22 KB x 30 = 650 KB/s of JSON text; ask for the smallest `frames` and `hz` the visible screen needs (a 2048 window at 20 Hz is 190 KB/s).

## What the page client should build (beta, not in this PR)

A small object with the `AnalyserNode` methods the drawing code calls, fed from `scope` events (keep the newest window): `fftSize`, `frequencyBinCount` (= `fftSize / 2`), `smoothingTimeConstant`, `minDecibels` / `maxDecibels` (-100 / -30), `getFloatTimeDomainData(buf)`, `getFloatFrequencyData(buf)`, `getByteFrequencyData(buf)`, `getByteTimeDomainData(buf)`, and `_m` if the code reads it. Then `specAnalyser()` / `sndAnalyser` return it when `nat` is on, and the existing drawing code is unchanged.

* Time domain: copy the last `fftSize` samples of the newest window (if `n < fftSize`, left-pad with zeros). With `fftSize` = 2048 the page asks for `frames: 2048`; with the deck at 4096, `frames: 4096`; ask for the largest `fftSize` the open screens use (the byte spectrum at 35217 may be a different analyser: check its `fftSize`).
* Frequency domain, as the Web Audio spec's `AnalyserNode` (so the screens look the same): Blackman window with alpha 0.16 over the `fftSize` samples; real FFT; `X[k] = |FFT[k]| / fftSize`; smoothing per bin `s[k] = tau * s[k] + (1 - tau) * X[k]` (tau = `smoothingTimeConstant`, 0.8 on the deck; the smoothing advances once per `getFloat/ByteFrequencyData` call per new window: do not smooth twice on the same window); `getFloatFrequencyData`: `20 * log10(s[k])` (-Infinity for 0: the page's code already clamps); `getByteFrequencyData`: `clamp(round(255 * (dB - minDecibels) / (maxDecibels - minDecibels)), 0, 255)`.
* Draw only when a window newer than the last draw arrived; there is no new data between windows. Windows come at `hz`; the page's draw loop runs faster.
* Ask on screen entry, switch off on exit (`scope.want {on:false}`): the cost is only paid while a scope screen is visible.
* Reconnect: after `{t:'engine',up:true}` send `scope.want` again.

The chains screen's live read-outs (the second half of item 13) are not in this file.

## C API (shells, tests)

`thunder_live_scope_set(L, &spec)` CONTROL, the same replacement state (`thunder_live_scope_spec {size, on, hz, frames, reserved}`; E_ARG for hz NaN / negative / above 30, frames not 0 and outside 128 .. 8192, `on` not 0 / 1, reserved not 0). `thunder_live_scope_poll(L, &out, mono, cap)` CONSUMER, one thread: 1 = a window was ready (copied), 0 = none, `E_LIMIT` = `cap` below the window (nothing consumed). The shells' poller (`live_engine.cpp pollLoop`, shared by Android and the desktop shells) calls it every pass; `live_events.cpp scopeToJson` makes the event above. Android: `LiveNative.nativeScopeSet` (`live_jni.cpp`), `BridgeTranslator.ScopeWant`, `LiveBridge`. Desktop: `bridge_translator.cpp` (`Op::ScopeWant`), `bridge_session.cpp`.

## Not done

* Per-track taps (the live track meters already have peaks natively; the page's per-track analysers feed only peak meters and the 512-sample `an` of the mixer). A mask would be one more ring per watched track and a `tracks` field in the spec.
* A stereo tap (L and R apart): the page's analysers are mono.
* A core-side FFT (`spec` event): chosen against, see Why.

## Tests

ctest `scope_tap` (test_scope_tap.cpp): the cap bit; validation; off = no windows; on = every window sample equals `0.5 * (L + R)` of the process output at the frame `f` names (ELECTRO playing, 4 s, 512 frames at 30 Hz: window count, pacing, header fields); output bit-identical with the tap on and off; E_LIMIT keeps the window; a re-send replaces length and rate; a long stall delivers the newest window; off stops the windows; a 1 kHz sine pad played by a hand note shows the right zero-crossing count. `scope_tap_alloc`: zero allocator calls in `process()` with the tap off, on, re-sent and off again (glibc, not under a sanitizer). Sanitizer build (`THUNDER_SANITIZE=ON`): `scope_tap` clean. `live_events` (scope JSON), desktop `translator` and `session` (message, caps, event, off).
