# Thunder Plus native: Fable review of the NEEDS FABLE REVIEW PRs (7 Dec 2026)

**Reviewer:** Claude Fable 5.2. **Baseline:** `native` at `b662885` (#667), pump at the pin `eadd48d`.
**Scope:** pump #15, and thunder-plus #619, #620, #622, #623, #632, #633, #640, #642, #644, #649, #655 (merged), #666, #672 (open).
**Focus:** audio-thread safety (no allocation or lock on the callback), concurrency, lifetimes, bridge input validation.
**Context used:** `docs/port/audits/thunder-plus-native-review-2026-12-06.md` on `review/native-2026-12-06` (its NAT ids are used below).

**What was run:** nothing locally. Every verdict rests on reading the diffs and the code they touch at the baseline, including pump's own sources at the pin (`wasm/pump_wasm.cpp`, `wasm/pump_synth.cpp`, `wasm/fx/master.cpp`, `plugins/master/*`, `plugins/limit/LimitEngine.hpp`). CI results are those the PRs already had.

## Verdict

No blocker. Nothing found allocates, locks or logs on the audio callback, and no memory-safety defect was found in the merged PRs. Four small real problems (F1 to F4) get fix PRs; the rest are observations.

| PR | Verdict | Notes |
|---|---|---|
| pump #15 (MASTER low latency) | Pass | `setLowLatency` → `applyLatencyMode` → `LimitEngine::configure(false)` only resets and re-lengths pre-sized lines. `bypass` is sized for `maxLatency()`, so switching back fits. `lowLat` / `resPath` are plain bools: correct only because every caller is on the thread that runs the instance, inside the pump gate (true in thunder-plus). |
| #619 (pump windows, core) | Pass, F1, F2 | Triple buffer and FIFOs are wait-free and correctly ordered. `PumpGate` is Dekker on two seq-cst atomics: no lock on the audio path. `holdNow` / `copyFxTel` do fixed-size copies only. `pump_ring_read` is asked for at most 8192 (its buffer holds 32768); `pump_tel` writes at most 4096 and the copy is clipped to 1024. |
| #620 (pump windows, shells) | Pass, F1 | Translators check tr, slot 0..7, type, kind 0..3, finite a..d, back 0..32768, mask 0..15 on both shells. The poller is the one consumer of `fx_tel_poll`, with scratch made at create. |
| #622 (learned analysis back to the song) | Pass, F3 | The control thread reads pump (`pump_tel`, `pump_state_get`) while holding the control gate, so the audio thread is locked out of pump for that time. Handle, ready flag and request id are published with the right orders. `fxStatePoll`'s mutex is never taken on the audio thread. |
| #623 (count-in) | Pass | `MetroClick::cue` writes a fixed array (16 slots, at most 8 count-in clicks), drops when full, counted. `count_in` 0..8 checked in the core and both translators. |
| #632 (low latency, native) | Pass | `giveLowLat` runs in `make` (control gate), and in `renew` / `spareAdopt` (audio, inside an ok gate): allocation-free in pump. `MasterChain::setLowLatency` → `Limiter::set` → `alloc()` only refills buffers sized at construction (the name misleads). Taken at a play only. |
| #633 (web setting) | Pass | Page only. Sends `lowlat.set` before PLAY and on change, only with `caps.lowLat`. |
| #640 (eight pump synths, rendered) | Pass | Control thread only. The unbounded warm loop the handover flagged was bounded in #649 (`warmAll`, `kPsynWarmCalls` = 256, instance refused when reached). |
| #642 (C4 chains pump service) | Pass | `serviceSpares` runs from `collect()` on the control thread, on settled nodes only. |
| #644 (drop the TUNE / STUTTER overlay) | Pass | Build scripts and goldens only. |
| #649 (pump synths live) | Pass, O2 | `PsynLiveInst` lives outside pump's handle table and plays into the node's own buffers. `PsynEng::chunk` / `runPsyn` use fixed arrays and the pre-made `evs_`. Sources are finished on the control thread before an instance or a changed value reaches the audio thread (`make`, `psyn_warm_for` before the message is published; FREEZE through `PUMP_FREEZE_EAGER` in the constructor). `setParams` takes the config by reference: no copy on the audio thread. A NaN block silences and fails the node instead of re-making it on the audio thread. |
| #655 (pad.set) | Pass, O3 | Render outside every lock, publish inside one engine call, the lambda owns its data through `shared_ptr` (a late run after a timeout is safe). `g.device.sampleRate` is read under `g_life`, which `nativeReopenStream` holds for the whole reopen, so NAT-025 does not extend here. NAT-022 does (already in the 6 Dec audit). |
| #666 (NAT-043 put offsets) | Approve | Offset validated as a double against the frame count before any multiply, on both shells; `nb & 3` is checked earlier, so `nb / 4` loses nothing. Tests cover the ASan case, the aliasing case and the exact-end cases. |
| #672 (NAT-035, NAT-025, NAT-019) | Approve, F4 | `selM_` covers every watcher read; the worker is the only writer. `nativePadChop` uses the engine's rate; `nativeTune` try-locks `g_dev`. `safeInt` is correct. `PutStore::header`'s casts are left out (said so in the PR): F4. |

## Findings (fixed in follow-up PRs)

### F1 (P3): `fx.hold` lets the page send pump MASTER's LOW LATENCY command mid-song
`thunder_live_fx_hold` accepts kind 3 with any finite `a`. On `pmaster`, `a = 4` is the host-only LOW LATENCY command (`wasm/fx/master.cpp` `command`, c == 4), so `fx.hold {type:"pmaster", kind:3, a:4, b:…}` runs `PluginMaster::setLowLatency` on the audio thread while a song plays: the delay lines are cleared at once and the instance's latency no longer matches the plan's `lat` / PDC until the next plan. Not a memory-safety problem (the rest buffer is `kPumpRestMax`-sized and checked; `bypass` is sized for the full latency), but the page should not reach it. **Fix:** `LiveHost::fxHold` answers `E_ARG` for kind 3 on `pmaster` unless `a` is 1, 2 or 3.

### F2 (P4): `fx_tel_poll` can hand out feed samples a new watching is overwriting
The consumer checks `F.gen == g`, then copies `[w - take, w)` from the FIFO. If the control thread re-subscribes the same slot in between, the audio side's first report of the new watching treats everything before `from` as room and may write over the range being copied. Display data only (a torn spectrum for one report), but it is a data race. **Fix:** after the copy, reload `gen`; if it changed, drop the report.

### F3 (P3): `serviceLearn` takes the pump gate before it knows the engine is stopped and silent
The gate is taken, then the audio side is asked. Two consequences:
- When the answer is "not ready" (state IDLE but live pads still sounding), every pump slot of every host has passed the sound dry for at least one quantum, and that repeats every 250 ms for up to 12 tries. Audible as clicks in pump-processed sound after a stop while a LEARN result is pending.
- With no audio callback running (stream paused), the control thread sleeps up to 100 ms holding the gate and `g_ctlMu`, every 500 ms, without limit.
**Fix:** ask once without the gate; take the gate (and ask again, as now) only when that answer says ready with a handle. Back off the no-answer retry (500 ms doubling to 4 s).
Left as is: on the success path the gate still spans one or two quanta, so a pump reverb or echo tail still ringing after the stop gets a one-quantum hole, once per LEARN.

### F4 (P3): `PutStore::header` still casts unchecked JSON numbers (NAT-019's original site)
`put_store.cpp` casts `pid`, `id`, `c`, `n`, `ch`, `frames` from `double` with no range check (the UBSan reproduction in the 6 Dec audit is this line). #672 fixed the other sites and left this one for after #666. **Fix:** `safeInt` plus an `int` range check on each field; a failure rejects the header without arming it (which also covers NAT-023 for this path). Test with 1e30, -1e30, 1.5, NaN-like text.

## Observations (no change made)

- **O1 (#622):** `pump::tel(h)` on the control thread exchanges MASTER's max-since-last-read meters (`compGR`, `limGR`, `resGR`): one display frame may miss a peak. Harmless.
- **O2 (#649):** the audio thread reads the warm caches' `done` `shared_ptr`s without synchronisation. This is correct only because every source an instance can play was finished before the instance (or the changed value) crossed to the audio thread through a release/acquire hand-off. A future path that lets the audio thread select a source the control thread has not finished would be both an allocation on the callback and a race with `stepOne`. The rule is stated in `pumpsynth.h`; keep it when adding parameters that pick sources.
- **O3 (#655):** `numOf` is `strtoll` on the raw member text, so `"slot":"x"` reads as slot 0 and `1.9` as 1. Own page only; refuse a non-integer token when this code is next touched.
- **O4 (#619):** `telWatch_` and the hold list assume `FxHost` runs on the one audio thread (the documented pump rule, NAT-003).
- **O5 (#672):** `float-cast-overflow` reports but does not fail the sanitizer job yet. Make it fatal after F4 lands and one full run is clean.
- **O6 (#672 PR text):** about 180 TSan reports remain in engine / host teardown of `test_desktop_audio_session`, not looked at. Worth one triage pass: teardown races are where NAT-026 / NAT-031 style lifetime bugs hide.

## Actions

1. Merge #666 and #672 when their checks are green (both approved here).
2. Fix PR "core review fixes F1, F2, F3" into `native` (core only; tests in `test_live_fxhold` / `test_live_fxstate`).
3. Fix PR "F4 PutStore header" into `native` after #666 and #672 (desktop shared; Kotlin `PutStore.header` checked for the same).
4. The 6 Dec audit's remaining list (NAT-001/004/005, 020/021/022, G1 to G3, 031, 037, 026 to 028, 008/009, 011, 034, 036, 041) is unchanged by this review.
