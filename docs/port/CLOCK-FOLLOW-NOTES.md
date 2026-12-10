# MIDI clock follow in the native engine (branch `n1/clock-follow`, 10 Dec 2026)

Status: built by an Opus / Sonnet session on the owner's rule of 10 Dec (audio-thread work may be built by them; Fable reviews later). PR is titled `[NEEDS FABLE REVIEW]`.

## What the page does (beta `index.html`, `clkIn` ~18819, `onMidi` ~18144, `clkFrom` ~18138, `songRowAt` ~18738)
- Setting `midi.clkIn` (checkbox `ckClkIn`). Off: every clock byte is ignored.
- Source: `clkFrom(src)`: the input picked in "Clock from", else the first input that sends clock, kept until it has been quiet for 2 s.
- 0xF8 tick: timestamps (ms) kept in `mx.inT` (cleared when a gap is over 1000 ms, at most 49 kept). From 25 stamps on: `bpm = 60000 / (24 * (T[last] - T[0]) / (n - 1))`; accepted only in 20 .. 400. `mx.ext = bpm`. While running, `mx.inK` counts ticks since Start. Acts only when `inK % 6 == 0` (every sixteenth; all ticks while no Start is running).
- Acting: `target = bpm`. In phase (playing, `mx.slave`, running, a booked beat exists): `ours = beat.b + (ta - beat.t) * seqBpm / 60`, `err = (inK - 1) / 24 + inOff - ours` (beats). If `|err| < 2`, `target = bpm * (1 + clamp(err / 2, -lim, lim))`, `lim = 0.08` when `|err| > 0.05` else `0.03`. Then `setTempoLive(target)`: the running Seq's bpm is set to the exact value; the song's `S.bpm` becomes `round(v)` clamped to 40 .. 300.
- 0xFA Start / 0xFB Continue: `inK = 0`, running, `inOff = 0`; stop a playing song; `if (mx.ext) setTempoLive(mx.ext)`; `slave = true`. P = Continue ? `inSpp / 4` beats (SPP latched once, then cleared) : 0. If P > 0 and `songRowAt(P)` finds a row, play the song from that row and `inOff = P - rowBeat`; otherwise play from the cursor row (`songRow()`).
- 0xF2 SPP: `inSpp = d1 | d2 << 7` (16ths), from the chosen source only. Applied at the next Continue, not at once.
- 0xFC Stop: not running; if playing and slave, stop; `slave = false`.
- `songRowAt(P)`: among the rows of the cursor's block with `beat <= P + 1e-6`, the one with the highest beat; for equal beats the higher row.
- `blocked` says "MIDI clock follow needs the old engine" while `midi.clkIn`; SongFit gives reason `clock-follow`.

## Design for native
- **Entry.** The shell's MIDI reader thread (desktop `MidiManager::readerMain`, Android `midi_jni.cpp` reader) already parses the bytes into `tpa::MidiInMsg`. With clock follow on, it calls `thunder_live_clock_in(L, src, bytes, n, ns, host_frame)` for F8 / FA / FB / FC / F2 and no longer sends those to the page as `midi.in` (the page must not follow a second time). `ns` is the OS time of the packet, `host_frame` is `hostFrameAt(ns)` (the frame being rendered when it arrived; the core takes the output latency off it; -1 unknown). The call pushes into a fixed lock-free SPSC ring (1024 records); one producer thread. No allocation, lock or log; a full ring drops and counts.
- **Audio thread** (`LiveHost::quantum`, right after the commands): drains the ring, runs the source rule, the estimator (the page's formula on the ns stamps as ms), the `inK % 6` rule and the phase nudge against `Seq::bt() / btT()` (the booked beat, the page's `mx.beat`), and applies the tempo with `Seq::setBpm` at that block boundary. 0xFC with a running Seq and `slave`: the same code as a STOP command. Fixed arrays only.
- **Start / Continue need an allocating play (SeqSession, plans), so they cannot be built on the audio thread.** The audio thread latches the request (small SPSC ring audio -> control); `LiveHost::collect()` (CONTROL, every shell calls it every few ms) turns it into a normal `play()` (stop first if playing, `t0 = -1`: the next quantum + 0.08 s, as a page PLAY), then `bpm(ext)` and a ring command that sets `inOff` and `slave` on the audio side, in ring order after the Play. So Start is heard at the first quantum after the next `collect()` (<= ~5 ms) + the page's usual 80 ms look-ahead. This is the one deviation from "applied at block boundaries on the audio thread" and is flagged for Fable.
- **What to play** comes from `thunder_live_clock_plan(L, play_opts, rows[], n)`: the page's `playCtx()` choice (mode, row, loop ...) and the block's `{row, beat}` table that `songRowAt` walks. Without a plan: the last `thunder_live_play` options of the host (else SONG from row 0), and a Continue with a position starts from that row. Same table rule as the page.
- **Status** (`thunder_live_clock_status`, any thread): follow on, running, slave, ext tempo, tick / drop counters.
- Cap bit 25 `THUNDER_LIVE_CAP_CLOCK_FOLLOW` (0x2000000u), set in every build. SongFit stops giving `clock-follow` when the cap is in the caps word (with an `#ifndef` fallback define as for `lxp` / `stretch`).

## Not covered (and why)
- Gear delay in the phase compare (`clkLat()`): the core does not know the port's Gear delay; the tick's `host_frame` is the heard time. Page parity differs by that delay.
- "Clock from" device pick (`midi.clkId`): the page's `midi.cfg` sends only `clockIn` as a flag; the core uses the first-source rule.
- `S.bpm` (the song's whole-BPM display) is not changed by the core; the page must read the tempo from `clock.status` / the POS record (`bpm10`).
- Ableton Link stays with the page.

## What the page side will need (a later beta PR)
1. Lift the `blocked` rule "MIDI clock follow needs the old engine" when the shell's hello caps say `clockFollow` (hello `caps.clockFollow`, from bit 25).
2. Send `midi.cfg` with `clockIn` as today (the shell enables the core's follow with it) and, before PLAY / on cursor moves, a `clock.plan` message (the play options of `playCtx()` and the block's `{row, beat}` list) - the shells carry the C API; the bridge message is the page PR's to define with the translators.
3. When native follows, ignore `midi.in` clock bytes (the shell no longer sends them), and show `mx.slave` / the tempo from the engine's state.

## As built (10 Dec)
- Core: `native/core/src/live/clock_follow.h` (estimator, row table, phase step, source rule: pure), `LiveHost::clockBlock / clockTick` (audio, step 1b of `quantum()`), `clockService` (control, inside `collect()`), `clockIn` (reader thread), live.h section 10, CAP bit 25.
- Differences from the page, all deliberate: (1) the phase compare treats |err| < 1e-9 beat as 0 (float noise: 125 BPM gave 125.00000000000003 and moved a sample); (2) no Gear-delay term; (3) the song's `S.bpm` is not touched; (4) the Start's play is made by the control side one `collect()` later; (5) the page rounds nothing in the Seq either (exact value), same here.
- Shells: desktop `MidiManager::readerMain` (clock bytes to `LiveEngine::clockIn` when `setClockIn(true)`), `BridgeSession::applyClockFollow` (on the explicit bridge message `clock.follow {on}` and again at every hello; `midi.cfg clockIn` no longer turns follow on), hello caps `clockFollow`; Android `live_jni.cpp` (`midiInSink`, `nativeClockFollow`, re-applied at engine start), `LiveNative.kt`, `LiveBridge.kt` + `BridgeTranslator.kt` (`clock.follow`, hello caps `clockFollow`). Kotlin, Obj-C and Windows code is compiled by CI only.
- Tests: `clock_follow` (page formulas, API, transport through a host, equality), `clock_follow_alloc` (no allocation), the cap checks in `android_live_engine`, a clock-routing case in `desktop_midi_manager`.
- Equality result: at a steady 125 BPM (an exact 20 ms tick: whole-ns stamps) the clock-started play is bit-equal to a normal play at 125. At 120 BPM it is not (informational line in the test): the 20833333.33 ns tick is stamped as whole ns, the estimate is 120 +- 1e-8, the phase compare drifts above its floor, and with every event on a whole frame a nudge moves a sample. The page behaves the same way.
- Not built: `clock.plan` bridge message (the C API exists, the shells do not carry it yet: a Start plays the last PLAY's options, a Continue with a pointer plays from that row unless the page sent a table); stretched pads at the clock's tempo (`bpm()` publishes them, the audio-side nudges do not); a `clock.state` bridge event for the page's UI (use `thunder_live_clock_status_get`).

## `clock.follow {on}` (review fix, 10 Dec)
Today the page on beta blocks the native engine while `midi.clkIn` is on, and on desktop the native engine is opt-in. Turning the core's follow on from `midi.cfg clockIn` would have left the old Web Audio engine playing with NO clock bytes (the shell would have taken them), and the core could start a play when an FA arrives while the page's engine is the one playing. So:
- Follow is **off by default** and turned on only by the bridge message `clock.follow {on: bool}` (desktop translator / `BridgeSession`, Android `BridgeTranslator.kt` / `LiveBridge.kt`), re-applied at every hello. Documented in CORE-BRIDGE.md section 9.1.
- Until a page sends it: clock bytes go to the page as `midi.in` as before and the core never acts on the clock. `midi.cfg clockIn` still feeds the SongFit flag; SongFit keeps `clock-follow` (the shells mask bit 25 out of the caps they give SongFit until `clock.follow` is on, fit flag bit 2).
- **The page PR's job:** lift the `blocked` rule "MIDI clock follow needs the old engine" when hello `caps.clockFollow` is true; send `clock.follow {on:true}` only when the native engine plays the song and `midi.clkIn` is on (`{on:false}` otherwise, and when it falls back to the old engine); send `clock.plan`; stop handling clock bytes itself while on.
