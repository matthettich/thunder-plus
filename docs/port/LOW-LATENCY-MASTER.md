# Low latency (live pads): the master's look-ahead skipped in the real-time engine

Owner, 5 Dec: on the Android app with the native engine, pads played live sound late. The playback report gave
outLat 780 frames (16 ms) and fxLat 8694 frames (181 ms at 48 kHz). fxLat is `LiveHost::latencyFrames()`: the master
chain, plus the PDC's T, plus the latency of the master's pump effects. Everything played live reaches the speaker that
much late. The playheads make up for it, so you can't see it, but finger drumming feels late. His decision: "skipping
look-ahead is fine". Lead's choice: option A + the limiters (sound unchanged, no "live jam" bypass).

## Where the 181 ms comes from (STEP 1, measured)

Measured with SongRenderer, set up as render_api / test_live_fx do (effects, the song's master chain, a PDC plan from
the bank's slots, Auto). 48 kHz, frames:

| | BETA-TESTING-ELECTRO | ELECTRO (demo) |
|---|---|---|
| master pump MASTER (slot 7) | 4454 = 4096 RESONANCE's CALM STFT (counted while RESONANCE is OFF) + 358 its LIMIT (5 ms + TP detector + 2x OS) | - |
| master pump CALM (slot 4, quality 1) | 2048 (STFT) | - |
| master pump TONE (slot 6, quality 0 = its smallest) | 2048 (STFT) | - |
| master pump EQ / COMP (look-ahead 0), Flex | 0 | - |
| old Thunder mastering (`mst.on`) | off | 2560 suppressor (STFT 2048 + hop 512) + 144 limiter (3 ms) |
| old Thunder safety limiter (`limiter:true`) | 144 (3 ms) | out of the path (mastering's limiter is on) |
| PDC T (STRIP 63 on track 7, TUBE 69 on track 10) | 69 | 0 |
| **total** | **8763** (8694 without the PDC: the owner's figure) | **2704** |

True look-ahead is only about 500 frames. The rest is STFT latency, and 4096 of it belongs to a stage that is OFF.

## Design (what was built)

**One setting, "Low latency (live)", on the real-time engine only.** `thunder_live_low_latency(L, on)` is the C API.
It is ON by default in the native apps: the shells call it when they make the engine, and the page's Settings row can
switch it off (Settings → Sound → Timing → Low latency (live), beta PR #633, build 775). The page sends
`lowlat.set` before every PLAY and again after an engine rebuild, so a rebuilt engine (which starts ON) gets the
page's choice back before it plays. The core's own default is OFF, so tests, goldens and renders don't change. The web engine doesn't have
it: the page's `pump/pump.wasm` is still the c034b67 build and has no low-latency command (see "Follow-ups").

**When on, taken at the next PLAY, never mid-song.** It moves the sound by the master's look-ahead, so it can't change
mid-song. `LiveHost::lowLatency` only records the wish; `play()` applies it:
- `FxHost::setLowLatency(on)` runs on the master's host before the song's master effects are planned. Every pump
  MASTER in that plan is made in pump's LOW LATENCY mode (pump PR #15:
  `Engine::setLowLatency(on, withResonance)`, `pump_hold(h, 3, 4, on, res, 0)`):
  - its LOUDNESS limiter runs at 1 ms of look-ahead instead of 5. Its true-peak detector, its safety stage and its
    clip at the ceiling stay, and a clip at the ceiling follows the whole chain.
  - RESONANCE's 4096-sample STFT leaves the chain and the latency, unless RESONANCE is on at that PLAY.
- `PlayPlan::lowLat` makes `MasterChain::setLowLatency` run the SAFETY limiter at 1 ms instead of SAFE_LIM's 3 ms.
  True peak and the clip at -1 dBFS stay.
- Track effects, the PDC between tracks, and the song's own mastering stages (the old suppressor / limiter) are not
  touched.

**The latency the clock reports follows exactly.** `FxEntry::lat` is measured by `PumpSlot::probeLatency` on a temporary
instance given the same low-latency command. `FxBank::masterPumpLatency()` sums it. `MasterChain::latency()` reads the
safety limiter's real L. So `latencyFrames()`, `stats.latency_frames` and the clock event's `fx_lat` are the new figure.

**RESONANCE during a song: no timing jump.** The STFT's place in the path is chosen in one place only: the first
`FxHost::plan()` after `setLowLatency`, which is the play's own plan. A later plan, such as a mid-song `fx_plan` on the
master, keeps the path of the instance it reuses, and its `lat` with it. An instance whose mode differs is never reused.
Inside pump, `set()` never changes the latency. So RESONANCE switched on mid-song stays silent until the next PLAY, and
the latency never moves mid-song (test_live_lowlat 3). Every later instance of the same slot gets the same command:
`PumpSlot::giveLowLat` after `make`, after `renew` (the runaway-output remake), and after an adopted spare.

**Offline renders and exports keep the full look-ahead.** SongRenderer / render_api never call it, and
test_live_lowlat 4 checks a render made after a low-latency host has run.

**Allocation.** The pump command is allocation-free: it reconfigures LIMIT within its storage, sets the delays within
the sizes `prepare()` gave, and resets CALM's state. So is `MasterChain::setLowLatency`: `Limiter::alloc()` only fills.
test_live_lowlat 5 counts both, and FxHost::process with a low-latency MASTER, under the malloc guard.

## Result (48 kHz)

| | off | on |
|---|---|---|
| BETA-TESTING-ELECTRO | 8763 frames, 182.6 ms | **4379 frames, 91.2 ms** (MASTER 4454 -> 166, safety 144 -> 48) |
| ELECTRO | 2704 frames, 56.3 ms | 2704 (it has no pump MASTER, and its mastering limiter replaces the safety one) |

On the test mix at its defaults, pump MASTER with 1 ms of look-ahead is 0.28 dB louder than with 5 ms (pump
test_master), with the same -1 dBTP ceiling. 2 ms would give +0.19 dB for 1 ms more latency
(`Engine::kLowLatLookMs`).

What is left on the owner's song is CALM 2048 + TONE 2048 (STFT). Only shorter FFTs (a sound change) or a live bypass
would remove those, and the lead chose neither.

## Known edge (out of memory only)

When `play()` fails after the master's plan was made (a later track plan or the PDC plan throws: E_MEMORY), that
plan must still be committed, because FxHost::plan's commits go in order (`unwindFx`). Its pump MASTER instances then
take the new mode at that commit, while the old song keeps playing. The latency the clock reports follows that commit
exactly, so the playheads stay right. The safety limiter keeps its old look-ahead until the next successful PLAY.

## Follow-ups

- The web engine: ship a `pump/pump.wasm` built from the new pin. Then the page's row can show on the web engine too
  (default off there), and the TUNE / STUTTER overlay (`native/core/third_party/overlay-pump.sh`) can go in the same PR. (6 Dec: the web wasm shipped in build 776 and the overlay was dropped in its own native PR; the web Low latency row is still to do.)
- Re-pin pump to the merge commit of pump PR #15 once the owner merges it (same code).
