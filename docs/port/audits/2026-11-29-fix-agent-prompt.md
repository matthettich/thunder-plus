# Fix-agent prompt — 29 Nov 2026 audit (Thunder Plus native)

Give this file (or its text) to the agent that will act on the audit. The evidence is next to it in this
branch: **`docs/port/audits/thunder-plus-audit-2026-11-29.md`** — Parts 3, 4 and 5 are the three reviews
below; Parts 1 and 2 are earlier, unrelated audits (WinMM MIDI, `PICKUP.md` status), read them only if
you need the background.

---

You are working on Thunder Plus (repo `matthettich/thunder-plus`, port work lives on the `native` branch).
A read-only audit was done of three things and is in `docs/port/audits/thunder-plus-audit-2026-11-29.md`
on branch `audit/2026-11-29-native-review`. Read Parts 3, 4 and 5 of it first — it has the evidence,
the file/line references and a confidence line per finding. Then verify every claim against the code at
the stated commit before changing anything (line numbers were captured at those heads and may have
shifted), fix what holds, and say plainly what does not hold. Nothing in the audit was built or run: no
Android device, NDK, MIDI or Mac hardware was available.

Refs
- PR #388 "F4d: real device callbacks, tuner ceiling, hint headroom", head `9b5f83cc` (branch
  `n2/f4d-callback-size`), base `native` `8183685c`, 2 commits (`f39eb3bc`, `9b5f83cc`), open.
- Branch `n2/f4d-peak`, head `6cc5e8f3`, 3 files +12/−3 (`BridgeTranslator.kt`, `LiveBridge.kt`,
  `BridgeTranslatorTest.kt`), no PR.
- `native/core/src/fx/fxhost.cpp` on `native`.

TASK A — PR #388 (`native/android/app/src/main/cpp/live_jni.cpp`, `buf_tune.h`)

A1 (high, certain data race): `g_cbMax` is a non-atomic load/store RMW in `dataCallback` (~line 235):
`if ((int)frames > g_cbMax.load(relaxed)) g_cbMax.store((int)frames, relaxed);`
It is zeroed from three places: `onDeviceNotification` on miniaudio's NOTIFICATION thread for a
re-route (~247), `nativeStart` (~336) and `nativeReopenStream` (~403). During a re-route a straggler
callback from the old stream can re-raise the OLD size after the zeroing, or the zeroing can land after
the new stream's first callback. Either way `tuneFloor` (`buf_tune.h:22-25`) loses the `2*cbMax` term (or
keeps the previous stream's size), so the buffer can be smaller than two device callbacks — the exact
cause of "every callback is an xrun" that the floor exists to prevent (`buf_tune.h:5`).
Fix: generation-tag the max (one atomic holding gen|size, CAS loop, ignore when gen != `g_tuneGen`); zero
it only where a stream is made (start / reopen), not in the notification. Print gen+cbMax in `nativeTune`.

A2 (medium): `tuneLocked`'s `setTo` (~121-129) does `if (r > 0) g_tune.stuck = b;` on any positive answer
that is not a grow, and `ceil = min(ceil, stuck)` (~118-119) then caps the stream for its whole life.
`AAudioStream_setBufferSizeInFrames` also returns the kept (positive) size when the stream cannot be
resized right now — starting, pausing, being re-routed — which is exactly when the tuner runs. One
transient refusal permanently disables growth and nothing in the tune line shows it.
Fix: latch only for a structural refusal (`r == b && b >= cap - burst`, the ceiling in `buf_tune.h:3-4`),
or clear `stuck` after a few rounds / a second without xruns; store `r` rather than `b`; add `stuck` to the
`nativeTune` line.

A3 (medium): `applyCallbackSize` sets `noFixedSizedCallback = MA_TRUE` (~94) with `kForceCallback = false`
(~87), so `dataCallback` may be called with ANY size. `frames == 0` makes `period == 0` (~231) and the load
figures become `inf` permanently; a handful of frames (8/16) divides the per-callback fixed cost by
0.17 ms instead of 2 ms (load in the hundreds of %) and gives the ADPF session a target of tens of
microseconds. Also `docs/port/SCREENOFF-NOTES.md:158`'s pass line ("avg load under ~50 %") is no longer
comparable to the 84 % at line 154, and with the new 50 % target "load 50 %" now means "at the target",
not "half the budget".
Fix: clamp `frames` at the top of `dataCallback` (silence and return below ~16), guard `period > 0`, print
which period the % is against, and restate the pass line in `SCREENOFF-NOTES.md`.

A4 (low-medium): `hintCallback` (~201-212) ignores the return value of `updateTargetWorkDuration` and sets
`cbTarget = periodNs` unconditionally. A failed binder call is then never retried, because the 2× rule sees
`cbTarget` as already updated. Fix: only set `cbTarget` when `update` returns 0.

A5 (low): `hintCloseLocked` (~192-198) resets `cbSess` / `cbTarget` / `periodNs` but NOT `sessTarget`
(~151), and the 2× rule can keep a target derived from a callback size that no longer exists. Fix: reset
`sessTarget`, and consider updating also when the difference is > 25 %.

Checked and believed CORRECT — do not "fix" these: the `sessTarget` publish order (relaxed store before the
`acq_rel` exchange of `sess`, `acquire` load of `sess` in the callback) is sound; `buf_tune.h`'s
ceiling/floor/grow arithmetic; "only a real grow counts" in `setTo`; measuring the work before calling
`hintCallback` so its own cost stays out of the load number.

TASK B — branch `n2/f4d-peak`

B1 (high — the fix may not fix): `shellMetersHz` only rewrites the RATE. `nativeMetersSet` takes the page's
whole spec (`hz`, `kinds`, `fxTracks`, `chainsTracks`), and the master peak is `MK_MASTERM` (bit 3,
`BridgeTranslator.kt:40`), which the translator adds only when the page's own spec asked for the master
meter (`mv`, ~:225). So a page that turned meters off with `kinds == 0` now runs a 10 Hz record carrying NO
master bit: the status peak still reads 0.00 — the symptom the branch targets — while the audio thread pays
for an empty record. Fix: merge `kinds or MK_MASTERM` (and `fxTracks` bit 32, the master's) for the shell's
own calls, or when the page's spec is off send a shell-only spec (10 Hz, `MK_MASTERM`, 0, 0) instead of
re-enabling the page's payload.

B2 (medium): `LiveBridge.kt:113` calls `nativeMetersWant(10)` on every `Play`. A page that asked for 30 Hz
is silently dropped to 10 Hz until it happens to re-send, and this is the one bridge call whose return value
is not checked. Fix: `max(pageHz, 10)` and `check()`.

B3 (medium, product decision): `shellMetersHz(0) = 10` removes the page's "off" (0 = off), so the meter
record runs for the whole session including screen-off — the saving F4d is about — and the test
`shellMetersNeverOff` locks that in. Fix: keep the shell's master bit separate from the page's record so the
page's 0 still means off.

B4: the test asserts the helper only; it cannot see B1, B2 or B3. Add a translator test that asserts the
emitted `meters.set` kinds include `MK_MASTERM`, and one that a `Play` after `meters.want(30)` does not
lower the rate.

TASK C — why a track with a Cab or a modular slot never meets the 1 s silence sleep (`fxhost.cpp`)

The blocker is NOT `clockedNeed`: a Cab (tfx 32) or a `mod:` slot (300+) is skipped there, so `ck == 0`
(:347-357). It is the output gate: `idle_ = ip < 1e-7 && op < 1e-6 ? idle_ + n : 0` (:422), where `op` is
the peak of the whole node's output after every slot (:421). The count must be unbroken, so ONE block above
−120 dBFS in that second restarts it — a steady floor holds the node awake forever (the "6 % stopped" in
`SCREENOFF-NOTES.md:154`). `slotNap` cannot rescue it: it is a stricter and much slower gate (1e-9, 30 s,
:318-325), and `s.nn` slots (:319) plus the JS cores 99/103 (:404) are exempt from napping because they
make their own noise.

Why these two families: Cabs (`dsp/tfx/aw_Cabs.cc:7-11`) is a thin Airwindows wrapper that processes in
place and never hands back digital silence (Airwindows dithers its input); modular `dg` adds noise
independent of its input (`native/core/src/modfx/mod_misc.cpp:284-294`); blip/bytebeat/CV slots generate;
spring/BBD with feedback ~1 do not decay (the JS says so itself, `index.html:21401`). The JS `p1` has the
identical rule (`index.html:21386-21423`, `idle` at `21488`), so this is not a port regression. The flag
that would fix it exists and is dead: `ModDef.tail` (`native/core/src/fx/modfxtable.inc:5`, `259-290`) and
the page's `tail:` flags are parsed but have no reader in `native/core/src/fx`.

Do: (a) MEASURE first — log `ip`, `op` and each slot's output peak for a stopped song with a Cab alone,
then each modular effect (the `PROF_IDLE` hook in `prof_live_callback.cpp` is the place); (b) then pick one:
sleep on the input plus each slot's own silent verdict (`s.zz` / `s.zq`), per-slot gating that ignores
self-noise slots, or wire the `tail` flags so a tail slot allows the 1 s sleep and a generator never blocks
it.

Rules: confirm or refute each item before touching code and say which; keep changes on a branch, never push
to `native` directly; build and test what you can (host test `test_android_buf_tune.cpp` exists for
`buf_tune.h`, the Kotlin has JVM tests, `fxhost` has host tests); report per item: confirmed/refuted, the
fix, and the test that covers it.
