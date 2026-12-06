# Auto master LEARN and pump windows on the native engine (5 Dec 2026)

**Problem.** On a native run (Android app, Mac / Windows apps) pump MASTER's window (pump/ui/master.js) cannot LEARN and its
display never draws. `fxDynNodeOf` returns the page client's meter view (`NC().fxNode(32)`); that view's port only takes
`{lvl}` / `{tel}`, so `PumpFX.hold` (`{phold}`) and `PumpFX.subscribe` (`{ptel}`) have nowhere to go (since build 755
`PumpFX.hold` returns false on a native run and the window says so). The same gap hits every pump window (EQ listen band,
CALM audition, LIMIT reset, their displays): this design fixes all of them, MASTER is the one tested on devices.

## 1. How the web engine does it, end to end

| Step | Where |
|---|---|
| LEARN key | master.js `toggleLearn` -> `ui.hold(3, 1)` (start; 2 finish, 3 cancel); `learnCheck` re-sends a start no frame confirmed (4 tries, 0.6 s apart) |
| page | index.html `PumpFX.hold(t, k, kind, a, b, c, d)`: `nodeOf(t).port.postMessage({phold:{key:'k:type', kind, a, b, c, d}})`; MASTER LEARN starts are remembered (`learnOn`) so the song's STOP ends them (`endLearns`) |
| worklet | `ThunderFx` onmessage `phold`: the slot with that key -> `pump_hold(pu, kind, a, b, c, d)` (between blocks, on the audio thread) |
| pump | `pump_wasm.cpp` `pump_hold` -> `HostBase::hold` -> for MASTER `RunnerExtra::command`: `learnStart / learnFinish / learnCancel` = an atomic store of `engine.learnCmd` (no allocation, no lock). The plugin also finishes LEARN by itself when the transport stops after playing |
| subscribe | `PumpFX.subscribe(t, k, cb, {back})` -> `{ptel:{key, on:true, back}}`; `poll()` re-sends it every 500 ms when the node changes; unsubscribe `{ptel:{key, on:false}}` |
| telemetry | worklet, every 12th block (1536 frames, ~31 Hz) for each subscribed pump slot: `pumpTel` = `pump_tel(pu)` copied (`pump_tel_len(pt)` floats; it EXCHANGES the max-since-last-read meters, so it is read once per report) and `pumpFrame` = each sample feed's new samples since the last report (`pump_rings`, `pump_ring_pos / cap / read`; the first report reaches `back` samples into the past). Posted as `{pump:[{slot, key, type, sr, lat, t, rings:[{k, pos, d}]}]}` |
| rest | a subscribed slot never rests (`pumpRest`: `!this.ptel.has(s.key)`) |
| page | `tfxNode` onmessage -> `PumpFX._feed(n, frames)` -> each subscriber of that node and key whose frame has `rings` gets `cb(frame)` |
| window | master.js `frame(fr)`: `t[5 + i]` (learning, learned, LUFS, seconds learned, plan valid, the curves, the meters; layout in pump `wasm/fx/master.cpp`), ring k = 1 is the output spectrum |
| state out | worklet every 192 blocks: `pump_state_get` for each `pso` key; a changed text is posted `{pst:[[slot, key, 'analysis', text]]}` -> `PumpFX._pst` saves it in `f.pst.analysis` (saved with the song) |

## 2. What the native side has today

- `pump::hold`, `pump::tel`, `pump::tel_len`, `pump::latency` wrappers (core/src/fx/fxpump.cpp) over the pinned pump's C API: **the entry points exist** in the native pump build (same `pump_wasm.cpp`, `PUMP_API` is extern "C" off wasm). `pump_rings / pump_ring_pos / pump_ring_cap / pump_ring_read` exist in the library but have no wrapper yet; `pump_state_get` likewise.
- `FxHost::hold(key, ...)` (the `{phold}` handler, takes an audio-side `PumpGate`) exists but nothing in the live host calls it.
- `FxHost::pumpTelSlot` reads `pump_tel` every 12th block while `{tel}` is on, for the FX screen's dynamics display (FXDYN, M5) only; nothing keeps a whole snapshot or the rings.
- `pumpRest` has no "a window is fed" condition (the comment says so).
- Control -> audio: the 256-entry `LiveCmd` ring (`applyCommands`, step 1) and the PP `fx.values` path (`thunder_live_fx_values` -> `fxValues_` ring -> `FxHost::psetPumpRt`). Audio -> control: the event rings (`post`, records <= 320 bytes: too small for MASTER's 309-float snapshot) and `postFxMeters` (step 9).
- Shells: Android `BridgeTranslator.kt` / `LiveBridge.kt` / `live_jni.cpp`, desktop `bridge_translator.cpp` / `bridge_session.cpp`; both run the Android `LiveEngine` (live_engine.cpp), whose POLLER thread turns live records into bridge events (`live_events.cpp`).
- Page client (thunder-core-client.js): `NC.fxNode(tr)` views (M5), `fx.values` (PC6).

## 3. The design (the smallest that works, reusing the above)

### (a) hold: page -> shell -> core -> the effect, between blocks
- C API `thunder_live_fx_hold(L, track, slot, fx_type, kind, a, b, c, d)` (CONTROL). `fx_type` is the page's slot type string (`"pmaster"`); the control side resolves it to the pump type (E_ARG when it is not a pump type, a bad track / slot / kind, a non-finite number).
- It rides the existing `LiveCmd` ring (new `LiveCmdType::FxHold`: i0 track, i1 slot, i2 pump type | kind << 8, x a, y b, i64a the float bits of c and d), always `at = NOW`. No new ring.
- Audio side, `applyOne`: `FxHost::holdSlot(slot, pt, kind, a, b, c, d)`: the slot with that NUMBER whose pump instance has that TYPE (a plan swapped since: dropped) -> `pump::hold` inside an audio `PumpGate`. If the gate is closed (the control thread is making a pump instance that block) the hold waits in a 8-entry retry list and is tried again at the next quanta (at most 64), so a FINISH is not lost. Counted: `fxHoldMiss` (no such slot / type), `fxHoldDrop` (the list was full or 64 quanta passed).
- Cost: an atomic store in the plugin. No allocation, no lock, nothing per block when no hold is sent.

### (b) telemetry back: a snapshot the audio thread fills, read by the shell's poller
- C API `thunder_live_fx_tel_on(L, track, slot, fx_type, back, ring_mask)` / `thunder_live_fx_tel_off(L, track, slot)` (CONTROL): up to 4 subscriptions (`E_BUSY` beyond: a window per pump slot, and one is open at a time on the page). They ride the `LiveCmd` ring too (`LiveCmdType::FxTel`).
- Audio side (step 9, after `postFxMeters`): for each active subscription, every 1536 frames (the worklet's 12 blocks of 128, scaled for other rates: `round(sr * 1536 / 48000)`), `FxHost::pumpTelCopy`: inside an audio `PumpGate`, `pump::tel` copied (`pump_tel_len` floats, at most 1024) into a preallocated **triple buffer** (writer audio, reader the poller: wait-free, never torn), with the latency, the sample rate, the type and a counter; then for each feed in `ring_mask` its new samples since the last copy (`pump_ring_pos` / `pump_ring_read`, the first copy reaching `back` samples back) appended to a preallocated SPSC sample FIFO per feed (8192 floats; a reader that falls behind loses the oldest new samples, counted).
- The subscribed slot never rests (`FxHost::telWatch_` bit per slot number, checked in `pumpRest` as the JS's `ptel.has`): only while subscribed, so a run with no window is bit-identical to today.
- Memory: 4 subscriptions x (3 x 1024 + 4 x 8192 floats) = about 570 KB, allocated with the host when F_EFFECTS is on. Nothing runs when no subscription is active (one branch per quantum).
- Reader: `thunder_live_fx_tel_poll(L, hdr, t, t_cap, rings, rings_cap)` (CONSUMER: ONE thread, the one that calls `thunder_live_poll`): the next subscription with a frame it has not handed out yet; returns 1 (call again), 0 nothing new. No allocation, no lock. A frame of an older subscription of the same entry (off then on again) is never handed out (a generation number).
- The live records stay as they are (a snapshot does not fit a 320-byte record); the shell's poller calls `fx_tel_poll` in its loop (only when a subscription is on: a flag the CONTROL side keeps), and pushes the bridge event `fx.tel {tr, slot, type, seq, sr, lat, t64, rings:[{k, pos, d64}]}` (float32 arrays as base64: exact, and a third of the JSON). At 48 kHz MASTER with ring 1 only: ~31 events a second, ~260 KB/s; master.js asks for ring 1 only (`ring_mask` 2).

### (c) the page client: hold and subscribe on its fxNode, PumpFX unchanged
- `NC.fxNode(tr)`'s port also takes `{phold:{key, kind, a..d}}` -> `fx.hold {tr, slot, type, kind, a..d}` and `{ptel:{key, on, back, rings}}` -> `fx.telOn / fx.telOff` (only with `hello.caps.fxHold`), and `fx.tel` events become `{pump:[frame]}` handed to `host.pumpFeed(view, frames)` = `PumpFX._feed`. The view exists also without `meters2` when the shell says `fxHold`.
- index.html: `PumpFX.hold` drops its build-755 "native: return false" when `NC().fxHoldOn()`; `subscribe` passes `opts.rings`; master.js asks `{rings:[1]}`. A telOn is only sent while a native PLAY runs? **No**: the effect runs (and LEARN can start) while stopped too (the page's own rule: "also while the song is stopped, as long as sound reaches the effect"), so the client sends the subscription whenever the engine is up, and again after an engine rebuild.

### (d) the learned analysis back into the song (`pst`): BUILT as a follow-up (the lead's yes, 5 Dec)
- The web reads `pump_state_get` on the audio thread every 192 blocks. Natively that call allocates (a `std::string` key, `serializeAnalysis`) and uses pump's shared text buffer, which the audio thread's renew also writes. So it is read on the **control** side, with the pump gate held (`pump_ctl_gated`, as a `pump_new`), and only while the transport is stopped and silent (state IDLE, no stalled play, no live voice: `adoptLivePool`'s rule). The skipped quantum or two of pump work is inaudible while stopped.
- When: `fx_hold` kind 3 a = 1 notes a LEARN (`LiveHost::learn_`, 8 entries). FINISH (a = 2) arms a read. A song that played and then stopped also arms one: the plugin finishes LEARN by itself at the stop. CANCEL (a = 3) drops the entry. `serviceLearn()` runs inside `collect()`, every few ms on the shells' control thread. A LEARN that ends while playing is read at the next stop. The control thread holds the gate, pushes `LiveCmdType::FxStateAsk`, and waits (100 ms at most) for the audio side's answer: three atomic stores giving the instance's handle and whether it is stopped and silent. Then `pump_tel` t[5] says whether MASTER still listens; if not, `pump_state_get("analysis")` gives the text. Still listening (LEARN pressed while stopped, waiting for PLAY): tried again 12 times 250 ms apart, then at the next stop.
- Out: `thunder_live_fx_state_poll` (any thread, a control-side mutex; `CAP_FXSTATE` 0x8000). The shells' poller sends `fx.state {tr, slot, pt, key:'analysis', text}` (critical); the page saves it as the slot's `pst.analysis`, as the worklet's `{pst}` does.
- Restore: already there. A plan whose slot carries `pst.analysis` (the song reader, `fx_entry_pump`) gives it to a FRESH instance (`PumpSlot::make` -> `giveState`). A slot kept by its key keeps its own state, so the page's next `fx.plan` with the same text changes nothing.
- Measured: the text read this way is byte-identical to the worklet's `{pst}` post for the same input (fxhold_web, 1092 bytes).

## 4. Pull requests (in order)

1. **native core** (`native`, NEEDS FABLE REVIEW): `thunder_live_fx_hold / fx_tel_on / fx_tel_off / fx_tel_poll`, `THUNDER_LIVE_CAP_FXHOLD` (bit 14, 0x4000), `FxHost::holdSlot / pumpTelCopy / telWatch_`, the ring wrappers. Tests: `live_fxhold` (bit-exact output with no hold / no subscription, a hold reaches MASTER (the snapshot says learning), a hold for a swapped type is dropped, telemetry equals the same pump's own `pump_tel` on an FxHost fed the same input, triple-buffer and FIFO rules, E_BUSY at 5 subscriptions, the poll after off/on), `live_fxhold_alloc` (glibc counting allocator around `thunder_live_process` while holds and subscriptions run).
2. **shells** (`native`): Android `BridgeTranslator.kt` / `LiveBridge.kt` / `LiveNative.kt` / `live_jni.cpp`, desktop `bridge_translator` / `bridge_session`: the three ops, `caps.fxHold`; `LiveEngine::pollLoop` calls `fx_tel_poll` and pushes `fx.tel` (shared by both shells).
3. **page** (`beta`): the client's fxNode hold / subscribe, `PumpFX.hold` on native, master.js `{rings:[1]}`, tests in `tests/native-client-*.test.js`.

Device test (punch list): Fold and Mac, native engine on: open auto master during a song, press LEARN: the stop button counts, the display draws, STOP ends the learn. Then (d): reload the song: the learned analysis is kept.
