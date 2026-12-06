# REC-NATIVE: recording on the native engine (plan, 5 Dec 2026)

Owner, 5 Dec (Android app; Mac / Windows native apps too): turning REC on in the native engine shows a message and drops out
of the native engine. HANDOVER "Owner's to-do" item 3; `docs/port/PARITY-AUDIT.md` section 5. This file is the plan; the
PRs that build it are listed at the end. Line numbers: `index.html` / `thunder-core-client.js` on `beta` at build 751,
`native/` on `native` at 08bab34 / the branch base of this file.

## 0. What the owner most likely saw

Neither "Rec off" nor "recording is off" is a fall-back text. Two real texts fit:

- `setRec(false)` toasts **"REC off"** (`index.html` 26529): a second tap on REC.
- The fall-back toast: **"Not using Native (beta) for this song: the REC count-in needs Classic or Tight timing."**
  (`thunder-core-client.js` 293, `userWhy` rewrites "... needs the old engine"). It comes from `blocked()` (`index.html`
  25595) on the first PLAY after REC goes on, because COUNT-IN defaults to 1 BAR (`recS.cnt = 1`, 26515). The song then
  plays on the page engine: that is the "drops out of the native engine".

So the drop-out is the count-in rule. Fixed by section 2 (a).

## 1. Every REC mode the page has, what it does on the web engine, where it breaks on native

| # | Mode | Web engine (what it does) | Native today: where it breaks (file:line) |
|---|---|---|---|
| A1 | **Tracker REC, stopped** (`rec.on`, song stopped): a note / chord from the MIDI keyboard, keys or pads goes at the cursor of the open phrase, cursor moves down (`recNote`, 26566) | page only, no engine | **works**: nothing native is involved |
| A2 | **Tracker REC while playing** (pads / keys / MIDI): the note goes on the step heard when it was played, on the track under the cursor (`recLive`, 26584). `recHist` (26546) logs when each step of that track is heard (from the page pump 26024 and the JS core rows 26417); `recStep` (26552) finds the step for `p2a(ts)`; TICKS timing writes DEL; REC NOTE OFFS writes OFF (`recOff`, 26603); one undo step per take (`recEndTake`) | **BROKEN, silently** (not in the audit): on a native run the playhead items come from `host.row` (25652) which never calls `recHist`, so `rec.hist` stays empty, `recStep` returns null and `recLive` drops every note as "the track hasn't started yet (counting in)". Also the time bases differ: native `tp.q` items are seconds on `performance.now()` (heard time, the client adds output latency), while `recLive` / `recOff` convert the press with `p2a()` to AudioContext time |
| A3 | **COUNT-IN** (Settings > Record & play, OFF / 1 BAR / 2 BARS, default 1): PLAY from stopped with REC on clicks `cnt * 4` beats (accent every 4, `countIn`, 26643) at CLICK LEVEL whatever METRONOME says, the song starts after them (`ci` in `tStart`, 25690 / 25707); the REC button reads COUNT meanwhile (`rec.cnt`) | **FALLS BACK** to the page engine: `blocked()` 25595 (`rec.on && recS.cnt > 0 && !tp.on && !mx.slave`). The core click (`metro_click.h`) only clicks on the song's SEV_BEAT grid: nothing exists before the first step (CLICK-NOTES GUESS 5) |
| A4 | **Metronome while recording** (METRONOME = WHILE RECORDING / ALWAYS) | page click on the beat grid | **works** (core click, build 724, `metro` message, `host.metro` 25647) |
| A5 | **Overdub** | tracker REC always overdubs: a note goes into the first free column of a poly row (or rotates), the rest of the phrase stays; the audio recorder has no overdub (each take is a new sample) | same as A2 (nothing separate to build) |
| B1 | **Audio recorder, FREE take** (Record a sample..., Record to Stop; `rcdStart` 17139) | worklet records the input; take edited, kept in a pad | **Desktop: works** through the shell's own input (`rcdOpenNat` 19175, `rec.arm / rec.start / rec.stop / take`, `native/desktop/shared/input_capture.cpp`); hardware unverified (500R8 28 inputs, mic prompt). **Android: missing**: `rec.*` are refused ("recording is not on the live host", `BridgeTranslator.kt` 99), hello says `inputs:false`, no RECORD_AUDIO in the manifest, so `natIn()` is null and the page falls back to the WebView's getUserMedia, which has no permission |
| B2 | **Audio recorder, PATTERN take** (default `rcdSet.mode = 'sync'`, Renoise pattern sync): armed, starts at the next pattern edge (`rcdStep` 17074, fed from every `tp.q` push), ends at an edge after LENGTH patterns or at Stop (`rcdEndAt`, `rcdEdgeAhead`); Stop on the SONG holds to the pattern end (`rcdHoldStop`, EXACT STOP); stopped: starts the song from the cursor's row | **Desktop native input:** turned into a FREE take with a toast "not cut at pattern edges yet" (17142). **Any other input:** `RCD.sync` makes `blocked()` fall back to the page engine. `host.row` never calls `rcdStep`, and the take has no song position. **Android:** as B1 |
| B3 | **Input monitoring** (recorder, MONITOR ON: worklet second output, ~12 ms) | page WebAudio | **missing on native** (the shell has no monitor path; `rcdOpenNat` sets `mon:null`) |
| B4 | **Input meters** | page | **Desktop: works** (`rec` events, 15 Hz). Android: missing (B1) |
| B5 | **Measure gear delay** (Settings > MIDI > Measure) | records input with timestamps | refused on the native input (17183: "needs timed input"): out of scope here |

## 2. Smallest design per mode, reusing what exists

### (a) Tracker REC with count-in, on the native engine (first: it is the drop-out)

**A2, page only (no native change).** In `ncSongHost.row` (the native playhead's `tp.q` insert) also log the step for REC:
`if (rec.on) recHistNat(it)`, the same entry `recHist` makes, but with `it.t` (page seconds, heard), `it.bpm`, `it.tks`, kept in
time order. `recLive` / `recOff`: the press time is `ts / 1000` (page seconds) on a native run (`tp.nc`), `p2a(ts)` otherwise.
The press is compared with the moment the step is HEARD (the client's rows include the output latency), which is what a
player plays along to. `begin` clears `rec.hist` as `tStart` does. Hand-played notes still sound through the page (audit
section 9); only where they are written changes.

**A3, count-in on the native clock: core + shells + page.** The click exists natively (build 724), the count-in does not.
Smallest design that keeps the song and the count-in on one clock:

- **Core** (`live.h`): `thunder_live_play_opts` gets `int32_t count_in` (beats, 0..8; ABI: appended, a shorter caller
  reads 0) and `int32_t reserved1` (must be 0). New cap `THUNDER_LIVE_CAP_COUNT_IN 0x8000u` (bit 15; bit 14 is FXHOLD). `LiveHost::play`
  checks the range (E_ARG) and puts it in the `PlayPlan`.
- **Audio thread** (`tryStartPlay`, `live_host.cpp`): with `count_in = n > 0` the play's start `t0` (the given frame, or
  the next quantum + 0.08 s) becomes the **first count-in click**, and the song's first step is set `n` beats later:
  `d = 60 / Seq::bpm()` (the start tempo, as the page's `countIn(t0start - ci, recS.cnt, seq.bpm)`), `Seq::setTime(t0 + n d)`;
  then `n` clicks are cued at `t0 + k d` (+ the click's latency offset, as the beat clicks), accent on `k % 4 == 0`. The cue
  is `MetroClick::cue()`: the existing pending list (16, fixed array) with a `force` flag so a count-in click sounds with
  METRONOME off, at CLICK LEVEL (the page's `countIn` clicks whatever METRONOME says). STOP drops cued clicks (`reset()`,
  as today), EXACT STOP cuts them (`cutFrom`). No allocation, lock, log or system call; no change when `count_in = 0`
  (the existing goldens / metro tests stay bit-identical). Clock behaviour is unchanged: it is the same as a caller
  sending a later `t0`, which the API already allows.
- **Shells:** `play` takes `ci` (0..8, else refused) in `bridge_translator.cpp` and `BridgeTranslator.kt`, passed through
  `LiveHost::play` (desktop) / `live_jni.cpp` (Android) into `po.count_in`; hello `caps.countIn` from the cap bit, both shells.
- **Page / client:** `blocked()` no longer refuses the count-in when the client says `countInOk()` (hello caps.countIn and
  caps.metro); the client's `sendPlay` adds `ci: beats` (`recS.cnt * 4`) when REC is on, the song was stopped and the page
  is not MIDI-clock slaved (the page's own rule); the page shows COUNT on the REC button for the count (visual only, from
  when `play` is sent). An older shell without the cap: unchanged (falls back, says why).
- **Interim, no code:** COUNT-IN OFF stays native (then A2 decides whether notes land: fixed by the page PR).

Rejected: a page-side count-in (page WebAudio clicks, then `play` with a later `at`): the WebView's output and the native
output are different devices / latencies, the last click would not line up with bar 1, and on a native run the page has no
reliable audio clock. A silent visual-only count was the fallback if the core click could not start early: it can, so the
count-in is audible.

### (b) Desktop audio recording into a pad from a chosen input, synced to pattern start / end (B2), page only

What exists: the desktop shell takes (`rec.start` replies `hostNs`, the take's frame-0 time on the shell's monotonic clock;
`take` returns the frames); the client's clock map pairs engine frames with the same monotonic clock (`clock {f, wallNs,
nowNs}`, `PH.off` = page ms minus shell ns / 1e6, `thunder-core-client.js` 196-205); EXACT STOP on native (`hold`, `held`).

Design:
1. `rcdStart` on the native input with mode PATTERN: arm `RCD.sync` as on the web path, but start the native take at once
   (it records from Record, as FREE does) and remember its `hostNs`. Stopped: start the song as today (`RCD.starting`).
2. `ncSongHost.row` also calls `rcdStep(it)`: edges (`R.t0`, `R.edgeT`, `R.t1`) are then page seconds of HEARD steps.
3. `blocked()`: `RCD.sync` no longer falls back when the input is the native one.
4. `rcdEndAt` (native): wait until `performance.now()` passes `t1` + the input latency + 60 ms, `rec.stop`, fetch the take,
   then cut `[t0, t1]` out of it: take frame of page time t = `((t*1000 - PH.off) * 1e6 - hostNs) * sr / 1e9` + the
   input latency in frames (the shell's `inp.latIn`) + EXTRA LATENCY (`rcdSet.lat`, as today). The client exposes the map
   as `NC.nsOfPage(ms)`.
5. Song STOP while recording: `rcdHoldStop` sends the native `hold` (EXACT STOP at the pattern edge; `NC.hold()` exists),
   the `held` event ends the take at the edge.
6. FREE stays as it is.
Needs from the owner: a test on the Mac / Windows app with the 500R8 (a click track recorded back through a loopback
should land on the grid within a few ms; EXTRA LATENCY fixes the rest). Not audio-thread code.

**B3 monitoring:** not built in this plan. The 500R8 has direct (zero-latency) hardware monitoring; software monitoring in
the native shell needs an input-to-output path across two device clocks on the audio thread (drift, a resampler or a
shared duplex device): top model, separate design. The recorder says "use the interface's direct monitoring" on native.

### (c) Android input (B1, B2, B4 on the phone)

- Manifest `RECORD_AUDIO`, runtime request (Activity `requestPermissions`) the first time the recorder opens, and a clear
  text when refused ("Allow the microphone in Android Settings > Apps > Thunder Plus > Permissions").
- Input stream: miniaudio's capture device on AAudio (the Android build already compiles miniaudio with AAudio only),
  feeding the platform-neutral `input_ring.h` / `input_capture.{h,cpp}` (they compile in place). A USB interface on the
  Fold appears as an AAudio input device.
- `BridgeTranslator.kt`: `rec.arm / rec.start / rec.stop / take / take.free / dev.list / dev.open (input only)` routed to
  JNI instead of refused; `live_jni.cpp`: the `InputCapture` calls; hello `inputs:true` (and a minimal `devices` list
  for the input choice).
- Then (b)'s page code works unchanged on the phone.
- Audio-thread / capture-thread code: the capture callback (one ring push), the frame-0 clock relation; top model reviews.
Needs from the owner: allow the microphone on the first open; test with the Fold's mic and, if he has one, a USB interface.

## 3. Order (value early) and what each needs

| Step | What | Code | Who / review | Needs from the owner |
|---|---|---|---|---|
| 1 | A2: notes recorded on the right step during a native run (COUNT-IN OFF works fully) | page (beta) | Opus; no audio thread | Fold + Mac: REC with COUNT-IN OFF, play pads / MIDI, notes land on the step |
| 2 | A3 core + shells: `ci` count-in on the native clock | native (core + both shells) | **NEEDS FABLE REVIEW** (`tryStartPlay`, `MetroClick::cue`) | nothing until the next Android beta / desktop-native-test |
| 3 | A3 page: count-in no longer falls back when the shell has `caps.countIn` | page (beta) | Opus | Fold + Mac: REC on, COUNT-IN 1 BAR, PLAY: 4 clicks, then the song on the native engine (no "Not using Native" toast) |
| 4 | B2 desktop pattern takes on the native input | page (beta) | Opus (Fable optional: timing math) | Mac / Windows with the 500R8 |
| 5 | C Android input | native (Android shell) + page caps | **NEEDS FABLE REVIEW** | RECORD_AUDIO prompt on the Fold |
| later | B3 native input monitoring | native | top model | decision: needed, or hardware monitoring is enough |

Steps 1 and 3 are one page PR (3 is behind `caps.countIn`, harmless before step 2 ships).

## 4. PRs

- **#623** (into `native`, NEEDS FABLE REVIEW): this plan; `count_in` in the core (`tryStartPlay`, `MetroClick::cue`), `ci` on both shells, hello `countIn`. Tests: `live_countin` (26 checks), `live_metro_alloc` with count-in plays, `live_c`, `live_h`, translator / session tests.
- **#625** (into `beta`, build 771, client `?v=27`): step 1 (notes land on the heard step during a native run) and step 3 (count-in via the engine when `caps.countIn`). Independent of #623 (without the cap: falls back as before). Tests: `tests/native-rec.test.js` (7), full `npm test` green.
- Not started: step 4 (B2 desktop pattern takes; it touches the same `host.row` / `blocked()` lines as #625, so it waits for #625 to merge), step 5 (Android input).
