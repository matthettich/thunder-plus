# PADFLASH-DESIGN: pad flashes, dancing dogs, stage and metronome click on the native engine

**Status: DRAFT, 1 Dec 2026.** Design only, no code. Written by a builder; the lead reads it, and (later) the audio-thread diffs, on the top model.
Owner report, 1 Dec: "playback isn't flashing the pads on the synth screen" (Mac native app; the same on Android native). N2-PAGE-CLIENT 2.5 and 8 (question 4) already said these are dropped in native mode.

Sources read: `docs/port/N2-PAGE-CLIENT.md` 2.5, 2.7, 4.7, 8; `CORE-BRIDGE.md` (the `rows` row); `METERS-DESIGN.md` (shape copied); `native/core/include/thunder/live.h` section 8; `native/core/src/live/live_host.{h,cpp}` (`stepLoop`, `notePos`, `dispatch`, `post`); `native/core/src/seq/seq.{h,cpp}` (`SeqEvent`, `SeqPos`); `render/players.cpp`; `native/android/.../live_events.cpp`; `native/desktop/shared/bridge_translator.cpp`; `thunder-core-client.js` (`phRows`, `phSend`, `phClock`); `index.html` as on `native` (c47e3ed). **Line numbers below are `native`'s index.html; the docs' `W:` numbers are an older snapshot and `beta` drifts again: re-grep by function name before editing.**

## 1. What the page's own sequencer does today

| Thing | Function (index.html) | Data it uses | When |
|---|---|---|---|
| Pad flash on the Synth screen | `padBlink(e)` 25809; called from `playEv` 26065 (page sequencer) and from the core-row loop 26179 (JS audio-thread core, only `if e.t >= ctx.currentTime - 0.03`) | per **note event** `e`: `pad`, `track`, `t` (audio time), plus `rate`, `ofs`, `ofsSec`, `durSec`, `rev`, `cut` for the scope; `ii` (instrument) | at the time the row is booked (up to ~100 ms to seconds ahead). It does `setTimeout(flash(e.pad), (e.t - ctx.currentTime + heardLat() + moFxLat()) * 1000)`: the flash is **scheduled against the latency-corrected clock**, 90 ms long (`flash` 14796). Skipped when the track is not `audible()`, when `view === 'tracker'`, or when no pad element. |
| Synth screen's scope / waveform playhead | `sndHit(pad, t, rate, mono, ev)` 15056, from `padBlink` when `sndOn()`; drawn by `sndFrame` (uses `ctx.currentTime - heardLat() - moFxLat()`, 15003) | `rate`, `ofsSec` / `ofs`, `durSec`, `rev`, `cut` | per note |
| INST LIST blink (tracker view) | `inlBlink(e)` 28257, from `padBlink` | `e.ii`, `e.t`, `e.track` | per note, same delay formula, 110 ms |
| Dancing dogs, DANCE / DRUM stage | `stageTick(now)` 32688 (from `draw()` 36702) -> `dogsFollow` / `dogsBeat(bar, ms)` 32678 / 32705 | **no note events.** A beat clock: `stgT0` (set by `stageStart(t0)` at PLAY, in `ctx` time), `tp.bpm`, `heardLat() + moFxLat()`; one hop per beat, `bar` every 4th. `dogsFollow` reads `tp.pos` (phrase / row change picks the next dance move). | per frame; a hop each beat. **Returns at once when `!ctx`** (32702), which is the native case. |
| DRUM stage hits (dogs on kit / bongos) | `sndKeep(i, q)` 32846 -> `dogsHit` 32754 -> `dkKit` / `dkBongo` | the **queue item's per-track `pos` entry**: `q.sc` (`[col, note]`), `q.off`, `q.offc`, `q.pd`. `sndKeep` is called when `draw()` shifts `tp.q` (36667), i.e. when the row is heard | per row, on the playhead's own clock |
| PIANO stage (keys lit) | `stagePiano` 32861 reads `tp.snd`, which `sndKeep` fills from `q.sc / off / offc` | same as above | per row |
| Metronome click | `metRun(s)` 26405, `click(t, acc)` 26396, `countIn` 26416 | `mx.beat` (the last `beat` event: `t`, beat position `v`), `s.bpm`, `recS.met` / `recS.lvl`; **WebAudio**: a triangle oscillator, 1568 Hz on the bar / 1046 Hz otherwise, 2 ms attack, exponential decay to 60 ms, level `recS.lvl` x 0.55 / 0.35, straight into `master` | clicks are booked on the song's beat clock up to 100 ms ahead, so they sit on the sound; run from `pump()` 25807 |

So: **flashes are per note, scheduled to the audio time**; **dogs are clock-only** (a hop per beat); the **stage piano and DRUM hits are fed by the playhead's per-track `pos` data**, not by notes; the **click is page WebAudio**.

What the native path gives the page today: `rows {f, evs:[{tr,row,cr,step,phrase}]}` per tracker row (`thunder-core-client.js` `phRows` 188, mapped to the page clock by `phSend` 183 as `t = (w0 + (f - f0)/sr*1000 + off + lat/sr*1000)/1000`, i.e. **the moment it is heard, in `performance.now()` seconds**), `pos`, `clock`. A native run has `tp.nc = true` and **no `AudioContext`**; `draw()` already reads `hear = performance.now()/1000 - phOff/1000` (36666). Nothing in it says which pad sounded.

The core knows all of it: `LiveHost::stepLoop` (live_host.cpp 1272) calls `notePos(st)` (ROWS) and then `dispatch(evs[i])` for every `SeqEvent`; a note is a `SEV_NOTE` with `track`, `pad`, `ii`, `col`, `rate`, `gain`, `ofs`, `rev`, `cut`, `ofsSec`, `durSec`, `t` (seq.cpp 946). `SeqPos` (seq.h 123) holds `nsc / scCol / scNote / off / offc / hasPd / pd` for the piano and drums, and `notePos` drops them.

## 2. The smallest native record: `NOTES` (type 15)

**One record per sequencer step, posted right after that step's ROWS record** (same `h.f` base, `seq` follows ROWS so the reader sees ROWS then NOTES). It lists the notes that step dispatched. Rationale for per step and not per quantum: the page already works per row; a step may produce up to 3 per quantum (catch-up), and the notes of one step share a time within the humanize spread.

```c
#define THUNDER_LIVE_EV_NOTES 15
#define THUNDER_LIVE_NOTES_MAX 12          /* notes per record: 16 + 8 + 12 * 24 = 312 <= THUNDER_LIVE_EV_MAX 320 (unchanged) */
typedef struct thunder_live_notent {       /* 24 bytes, one note */
  int32_t  df;       /* the note's frame minus the record's h.f (engine frames; negative: the humanized note is a little before the step; >= 0 mostly) */
  int16_t  track;    /* 0 .. 31 (SeqEvent::track) */
  int16_t  pad;      /* the pad (SeqEvent::pad; the virtual-track pad NPAD + t as the core uses it), -1 none */
  int16_t  ii;       /* the instrument index, -1 none (SeqEvent::ii) */
  uint8_t  flags;    /* bit0 rev, bit1 poly, bit2 acc (the accent), bit3 midi-only instrument (no sound here: the page may still flash, as it does) */
  uint8_t  vel;      /* gain 0 .. 255 (SeqEvent::gain x 255, clamped): lets the page dim the flash; the page's flash is not velocity-sensitive today, so unused in v1 */
  float    rate;     /* playback rate (for the scope) */
  float    ofs;      /* start offset: SeqEvent::ofsSec when SH_CHOP, else the raw ofs (0..255); semantics pinned by the builder, section 6 item 3 */
  float    dur;      /* ofsSec span (SH_CHOP) else 0 */
} thunder_live_notent;
typedef struct thunder_live_ev_notes {     /* 24 + 24 * n bytes, n <= 12 */
  thunder_live_ev_head h;                  /* f = the frame the step sounds at (the same f as its ROWS record) */
  uint16_t n;                              /* entries that follow */
  uint16_t rsv;
  uint32_t dropped;                        /* cumulative notes NOT reported (record full, ring full): a gap is visible to the page */
  /* thunder_live_notent ent[n] follows */
} thunder_live_ev_notes;
```

- **Size bound.** A record is at most 312 bytes: fits the fixed `LiveEvSlot` (320) with no change to `THUNDER_LIVE_EV_MAX` and to the shells' 512-byte poll buffer. A step with more than 12 notes posts further records of the same step (at most **3 records = 36 notes** per step, `kSeqTracks` 33 x poly columns is the theoretical worst, the rest counted in `dropped`). Typical: 1 to 8 notes a step, 8 to 16 steps a second: 8 to 16 records a second, about 100 to 300 bytes each; ring cost against the 1024-record ring is the same order as ROWS.
- **Fields beyond `track/pad/ii/df` are v1 extras** for the scope (`sndHit`); a flash needs only `df, track, pad, ii`. Trim `rate/ofs/dur` if the lead wants 8 + 16 = a 16-byte entry (flash only). The scope data is wanted by the Synth screen's waveform playhead, which is the same screen as the pads, so I propose keeping them; **Q3** below.
- **Which notes.** Every `SEV_NOTE` with `track >= 0` that `LiveHost::dispatch` hands to `Players`, including live-engine pads and SoundFont pads (the page flashes any `padEls[e.pad]`). A note the Players later drops as late (`notesLate`, > 0.15 s behind) is still reported: the page applies its own old rule (skip when the note's heard time is more than 30 ms past, as 26179 does).
- **The frame.** `df + h.f` is the note's engine frame, `toFrame(e.t, sr_)` (as ROWS: `h.f` = `toFrame(st.t)`); `post()` adds `off_` to `h.f`, so a host frame results. The page maps it with the same `phSend` formula as ROWS, so **a flash and the playhead use one clock** (output latency included via `PH.lat`; the core's own FX latency is already in the engine frame).

### 2.1 Producing it on the audio thread without allocation

In `LiveHost::stepLoop`'s per-step lambda, which already holds `evs[0..k)` for the step and posts ROWS in `notePos(st)`:

1. A new `notesPost(const SeqEvent* evs, int k, const SeqStep& st)` called **right after `notePos(st)`** and before the dispatch loop, **only when `notesOn_`**. It scans the `k` events for `type == SEV_NOTE`, fills a **stack buffer** `alignas(8) uint8_t buf[sizeof(thunder_live_ev_notes) + 24 * 12]` (the same pattern as `notePos`'s `buf`), and `post()`s it. 12 entries max per record; the rest into a second and third record; beyond 36: `notesDropped_ += rest` (a plain member counter, audio thread only) and carried in the next record's `dropped`.
2. `post()` is the existing path (copy into a `LiveEvSlot`, push into `evRing_`; a full ring refuses the newest and counts `evtDropped_`; if that happens `notesDropped_ += n` too). The record goes on the **big (non-critical) ring**; `eventIsCritical` is unchanged.
3. No allocation, no lock, no log: only stack memory and member counters. The cost with `notesOn_ == false` is **one predictable branch per step**, nothing else (zero when idle, as `meters_want`).
4. **Ordering.** Posting before the dispatch loop means the note record precedes anything the dispatch itself posts; ROWS then NOTES for the step, both with the step's time.

### 2.2 Subscription

On only when the page asks, like `meters_want`. Reuse `thunder_live_meters_set`: **a new kinds bit `THUNDER_LIVE_MK_NOTES 16u`** (no new struct field, no ABI change; a caller that does not know it never sets it; `kinds` bits above `MK_MASTERM` are `E_ARG` today, so the validator's mask gains `16`). Needs `F_METERS` (the shells have it); no track mask in v1 (the page filters). The `LiveCmd::MetersSet` command already carries `i0 = kinds`; `applyMetersSet` (live_host.cpp, step 1) sets `notesOn_ = (kinds & MK_NOTES) != 0`: a plain bool on the audio thread, nothing to allocate or reset. The page sends it with the rest of `meters.want`. **Alternative the lead may prefer:** a separate `thunder_live_notes_want(L, bool)` (new `LiveCmdType`): cleaner for a reader, one more command kind. I recommend the kinds bit.

### 2.3 Audio-thread files that change

| File | Change | Audio thread? |
|---|---|---|
| `native/core/include/thunder/live.h` | `THUNDER_LIVE_EV_NOTES 15`, the two structs, `THUNDER_LIVE_MK_NOTES`, comment in section 8 | no (header; but the layout is the contract) |
| `native/core/src/live/live_host.h` | `bool notesOn_`, `uint32_t notesDropped_`, `notesPost(...)` | yes (declarations) |
| `native/core/src/live/live_host.cpp` | `notesPost`, one call in `stepLoop`'s lambda, `notesOn_` in `applyMetersSet`, kinds validation in `metersSet`, reset of `notesOn_` / the counter at destroy and when the subscription goes off | **yes: the lead reads these line by line** |
| `native/core/src/live/live_api.cpp` | nothing, if the kinds bit is used (the mask check lives in `metersSet`) | no |

Nothing in `Players`, `Seq` or the mixer changes.

### 2.4 Phase B (optional): the piano stage and DRUM-stage hits

`sndKeep` needs per-track `q.sc / off / offc / pd` on the queue item. The core has them (`SeqPos`), ROWS drops them. If the owner wants the stage piano lit and the dogs hitting the kit / bongos natively (today they would just stay still), add a second record `SOUND` (type 16) built in `notePos` (same stack-buffer pattern, same subscription bit): per track with `nsc > 0 || off || offc`: `int8 track, nsc, offc; uint8 flags (bit0 off, bit1 hasPd); int8 col[4]; int16 note[4]; int16 pd` (about 24 bytes), and `phRows` merges it into the queue item's `pos[tr]` (`sc: [[col,note]...]`, `off`, `offc`, `pd`) before `phSend`, so `sndKeep` and `dogsHit` run **unchanged**. Not part of the first build; **Q5**.

## 3. JSON and page client

### 3.1 `eventToJson` (Android `live_events.cpp`; the desktop shell shares that file)

```
{"t":"notes","f":<h.f>,"n":N,"dropped":D,"ev":[{"df":<int>,"tr":T,"pad":P,"ii":I,"fl":F,"v":V,"rate":R,"ofs":O,"dur":U}, ...]}
```

One `case THUNDER_LIVE_EV_NOTES:` next to ROWS, same `take()` / bounds style as the ROWS entry loop (`off + sizeof ent > bytes` returns false), floats `%.5g`, a non-finite float printed 0; `n` clamped to 12 and to what `bytes` holds. Not critical (`eventIsCritical` unchanged). A shell that does not know type 15 skips it by `bytes` (existing rule), so old shells are safe; the page learns support from `hello.caps.notes` (add next to `caps.meters2`).

### 3.2 Bridge translator (Kotlin `BridgeTranslator.kt`, desktop `bridge_translator.cpp` line ~200)

`meters.want` gains `notes: bool`; it ORs `MK_NOTES` into `kinds`. `meters.want` is a replacement state already; `notes:false` or absent is off. Both translators: a boolean check only (`refuse` on a non-boolean, as `master`).

### 3.3 Page client (`thunder-core-client.js` + hooks in `index.html`): goes on `beta`, a separate PR

1. **Client:** `on('notes', phNotes)`. `phNotes(m)`: for each `ev` build the same object the page's `padBlink` takes, `{type:'note', track, pad, ii, rate, t, ...}` with `t` from `phSend`'s formula applied to `m.f + df` (factor that formula into `hostT(f)`; the `PH.have` / `PH.pend` wait for the first `clock` is the same as ROWS: queue `{f, notes}` until `phClock`). Then call a **new host hook `host.note(e)`**. Skip notes whose heard time is more than 30 ms in the past. Dedupe by `h.f + df + track + col`-free key not needed (NOTES arrives once; ROWS' `PH.seen` guard covers repeats of a step: use the same guard keyed on `m.f` of NOTES records, since a step can post up to 3 records, key on `seq`).
2. **meters.want:** `wanted.notes = true` while a native PLAY runs and `view` is `synth`, `tracker` (INST LIST open) or the stage shows dogs / drum / piano; false otherwise, so a screen that shows nothing costs the core nothing. Sent with the existing debounce (`METER_MS`), whole state.
3. **index.html hooks (small):**
   - `ncSongHost.note = e => { if (e.t - nowS() ... ) padBlink(e) }` where `nowS()` = `tp.nc ? performance.now()/1000 : ctx.currentTime`.
   - `padBlink` (25809): replace `(e.t - ctx.currentTime + heardLat() + moFxLat())` by `tp.nc ? (e.t - performance.now()/1000)` (the native `t` is already the heard time: no latency terms). `inlBlink` 28257 the same.
   - `sndFrame` / `sndHit` (15003, 15056): the same clock swap (they read `ctx.currentTime - heardLat() - moFxLat()`); with `tp.nc` use `performance.now()/1000`.
   - **Dogs / stage beat** (`stageTick` 32702): the `!ctx` early return and the `ctx.currentTime - lat` clock become `tp.nc ? performance.now()/1000 : ctx.currentTime - lat`; `stgT0` for a native run is set from the first heard row's time (in `draw()` 36667's dequeue, where `tp.st` is set) rather than `stageStart(ctx time)`. **This needs no core record at all**: only `tp.bpm` (already set from `rows`/`pos`) and the heard clock.
   - `audible(track)` and `view` checks stay as they are.
4. Tests: the client test with a fake core (the same harness that checks `rows`): `notes` before `clock` is held and sent after; a late note is dropped; `host.note` gets `t` on the page clock; `meters.want` carries `notes` only while wanted.

## 4. The metronome click

**Today:** page WebAudio (`click` 26396), booked from the song's beat clock. **In native mode the page has no `AudioContext` for the run** (N2-PAGE-CLIENT 4.7) and the WebView's audio output has a different, unknown latency from the engine's Oboe / CoreAudio stream (and on Mac native, the shell's stream). A page-side click would be off the beat by `engine out_lat - webview latency`, which can be 50 to 200 ms on Android, and it would need a second audio graph running only for a tick. That is the reason the doc 2.7 table says "silent while the core plays".

**Recommendation: the core renders the click; a separate small item (C), independent of NOTES.** The core already sees the beat grid: `SEV_BEAT` (`t` = the step's time, `v` = the song position in beats) goes to `mix_->event(e)` in `LiveHost::dispatch`; with `seq.bpm()` a beat `b` falls at `t_b = t + (b - v) * 60 / bpm`, exactly the page's `metRun` arithmetic (`b.t + (met.next - b.b) * 60 / s.bpm`). Design:

- **Control:** `thunder_live_metro(L, const thunder_live_metro_spec*)`: `{size; uint32 mode (0 off, 1 on); float level 0..1 (the page's recS.lvl/100); uint32 accent_every (4)}`, a new `LiveCmdType::Metro` (replacement state, applied at the top of a quantum). The page sends it as a bridge message `metro {on, lvl}` when `recS.met` / `recS.lvl` change and at PLAY (`metOn()` = `recS.met === 2 || (met === 1 && rec.on)`).
- **Audio side:** in `stepLoop`, at each `SEV_BEAT`, advance a "next beat" counter (counted even while off, as `met.next`, so switching on mid-song stays on the beat) and push **at most a few** `{frame, accent}` entries into a small fixed array (`click_[8]`) of pending clicks; the quantum's render loop starts a click voice (a triangle oscillator with the page's envelope: 2 ms attack, exponential decay to -80 dB at 60 ms, 1568 / 1046 Hz) at the sample of its frame inside the quantum and **adds it to the master output after the master chain and the safety limiter** (a click must not be compressed, delayed by the PDC, or reach the mastering meters), but **not into offline renders**. A fixed 2-voice state, no allocation. Frame accuracy is the audio thread's own, so the click and the sound are one clock and the count-in problem of the page's latency maths disappears.
- **Count-in** (before the song starts) is still a fallback condition (`blocked()` in `ncSongHost`); a core count-in is a later extension of the same item (clicks before step 0 at the song's own tempo).
- Audio-thread files: `live_host.{h,cpp}` (stepLoop hook, the click voice, the mix-in point after the master chain: the lead reads these), `live.h` (the spec), `live_api.cpp`, the shells' translators (`metro` message), `index.html` (the `recS` hooks), the settings.
- Hours: about 6 to 8 builder-hours including tests; the audio-thread part is the riskiest (the mix-in point and the tail/limit behaviour).

**Not recommended:** a page-side click from the clock only. It needs only `clock`, so it is cheap, but it plays on the wrong latency; keep it as a stop-gap only if the owner prefers "approximately on the beat" to "silent", and then only on Mac native where the WebView's latency is small and fixed (Q6).

## 5. Work split

| Unit | What | Audio thread? | Files | Hours (builder, a mid-size model) |
|---|---|---|---|---|
| **P1 core: NOTES record** | struct and constants in `live.h`; `notesPost` in `stepLoop`; `MK_NOTES` in `metersSet` / `applyMetersSet`; a test (`test_live_notes.cpp`, copy `test_live_events.cpp`): play a fixed song, assert ROWS then NOTES per step with the same `f`, `df`, pad / track / ii match the `dumpEvs_` ground truth (F_DUMP_STEPS), the 12-entry split, the `dropped` count with a full ring, **no allocation** (the repo's rt-alloc harness), and nothing posted with the subscription off | **YES, lead reads line by line**: `notesPost`, the `stepLoop` call, `applyMetersSet`, the counters | `live.h`, `live_host.{h,cpp}`, a new test, CMake | 4 to 6 |
| **P2 bridge: JSON + translators** | `case THUNDER_LIVE_EV_NOTES` in `live_events.cpp`; `meters.want {notes}` in `BridgeTranslator.kt` and `bridge_translator.cpp`; `hello.caps.notes`; JNI / desktop kinds; tests (`eventToJson` golden, bounds / truncated record, translator unit tests on both shells) | no | `live_events.cpp`, `BridgeTranslator.kt`, `bridge_translator.cpp`, `bridge_session.cpp`, `LiveNative.kt` | 3 to 4 |
| **P3 page client on `beta`** (separate PR) | `phNotes`, `hostT`, `host.note`, `wanted.notes`, the `padBlink` / `inlBlink` / `sndHit` / `sndFrame` / `stageTick` clock swaps; fake-core tests | no | `thunder-core-client.js`, `index.html` hooks, `tests/` | 4 to 6 |
| **C core click** (separate, optional order) | section 4 | **YES** | `live.h`, `live_host.{h,cpp}`, shells, page | 6 to 8 |
| **P4 phase B** (only if wanted) | `SOUND` record for the piano stage / DRUM hits | YES (small: built in `notePos`) | as P1 | 3 to 4 |
| **D docs** | CORE-BRIDGE 7.x (event 15, `meters.want.notes`, `caps.notes`), N2-PAGE-CLIENT 2.5 / 2.7 / 8 rows | no | `docs/port/` | 1 |

Order: P1 -> P2 -> P3 gives flashes (about 11 to 16 h). The dogs' beat hop is in P3 alone and can ship first (page-only, no core change). C and P4 after. **Lead reads on the top model: P1's audio-thread diff, C's whole audio-thread diff.** A cheaper model may do P2 and P3 against the P1 header.

**Risks.**
1. The ring: NOTES adds 8 to 16 records a second (up to 3 per step on a dense song) to the 1024-record big ring that METERS / FX meters share; a shell that polls every 100 ms holds 0.5 s of it: fine, and the page filters by `dropped`.
2. A dense song: 36 notes a step is a hard cap; a step with more loses flashes only (counted), never audio.
3. Clock mapping: flashes use `phSend`'s `off` / `lat`; a wrong `PH.off` shows as a flash early or late exactly as the playhead does today, so the playhead's own "phOff" setting moves both together (the page's flash path should add `phOff` too, as `draw()` does).
4. Reordering: NOTES must reach the page after the matching ROWS is not required (separate paths); the page queues until `PH.have` as ROWS does.
5. Page-side DOM cost: a flash per note, `setTimeout` per note as today; the same as the page sequencer.
6. `hidden` page / screen off: flashes are skipped by `document.hidden` as today; `wanted.notes` drops to false when the page is hidden (no records, no cost).

**Owner's test (Mac native app and Fold):** open the Synth screen with a song that plays pads, press PLAY: each pad lights when you hear its note (not before, not after: compare with a loud kick), the INST LIST blinks in the tracker view, the scope shows the playing sample; mute a track and its pads stay dark; solo works; open the DANCE stage and the dogs hop each beat on the beat; stop and the flashes stop at once; with the Synth screen closed, `COPY RESULTS` shows no `notes` records posted (cost zero). Metronome (item C): METRONOME on, PLAY: the click is on the kick, accent every 4th, level follows CLICK LEVEL; off means no click.

## 6. Uncertain (read before building)

1. **Does `heard-time + phOff` match the flash feel?** The playhead uses `performance.now()/1000 - phOff/1000`; I assume the flash should use the same `phOff`. Not checked on a device; the playhead's own alignment on Android has had owner tuning (6 Nov).
2. **`stageStart`'s native origin.** I propose `stgT0` from the first heard row; the beat hop then follows `tp.bpm` changes via the existing re-anchor. I did not trace `stageStart` callers (`tStart`) for the native path or what `tp.st` holds at the first dequeue. A beat-aligned dog could be off by up to a step if the song starts mid-bar (the old code has the same assumption: `stgT0` = the start time).
3. **Scope fields.** `ev.ofs` (0 to 255 of the sample) needs the pad's length to turn into seconds (`sndHit` computes `s0 = ofs / 256 * dur`); the core has `ofs` as a number but I did not check whether `ofsSec` is set only with `SH_CHOP`. The entry's `ofs` / `dur` semantics (a fraction vs seconds) must be pinned by the builder from `Players::note` / `applyChop`; if undecided, send the raw `ofs` (0..255) and `ofsSec` / `durSec` as two floats and let the page do what `sndHit` does.
4. **`SeqEvent::ii`** is a `double` and may be NaN ("none"); the record uses -1. `pad` for a virtual track is `NPAD + t` (the page's `padEls` has no element for it: no flash, correct).
5. **Phase B (stage piano, DRUM hits)** is not in the first build; until then, in native mode these stay still. The piano stage reads `tp.snd`, which `sndKeep` only fills from `pos.sc`.
6. **Click on the page's clock as a stop-gap**: not measured; the Mac WebView's audio latency vs the CoreAudio stream is unknown.
7. **Late-drop and MIDI-only notes**: I report them and let the page decide. If the owner wants MIDI-only instruments (`mo == 1`) NOT to flash, the core must skip them (one test in `notesPost` against `song.insts[ii].mo`).
8. **The ring slot size**: the record fits `THUNDER_LIVE_EV_MAX` 320 at 12 entries only; any added field forces `EV_MAX` up (a layout change to every ring slot, 330 KB now).
9. **Index.html lines are `native`'s** and will drift on `beta`; `W:` numbers in the other docs are older still.
10. **Is `hello.caps` the right place for `notes`** or should the page detect by the first `notes` event? Follow whatever `meters2` did (not re-read here).

## 7. Questions for the lead / owner

1. Phase 1 = flash + INST LIST blink + scope + dogs' hop (P1..P3); piano stage and DRUM hits later (P4)? Owner's choice.
2. The click: core-rendered (C, recommended) or silent as now?
3. Keep the scope fields (`rate`, `ofs`, `dur`) in the entry (24 bytes) or flash-only (16 bytes, then 17 notes a record)?
4. `MK_NOTES` kinds bit in `meters_set` (recommended) or its own call?
5. Should the page-side `padBlink` be velocity-sensitive (`vel`)? Not today.
6. Dogs: should the dance be driven from the clock only (recommended, page-only, can ship before P1)?
