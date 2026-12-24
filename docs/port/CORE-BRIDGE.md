# The core bridge, version 1 (draft for N0 to prove)

Written 10 Nov 2026 by the lead. The contract between the interface (`index.html` and the two editors, in a web view) and
the C++ core. It replaces every boundary listed in [`BRIDGE-TODAY.md`](BRIDGE-TODAY.md) sections 1–3 and the audio / MIDI
parts of 4 and 6. Design rules are in `../NATIVE-DESKTOP-PLAN.md` sections 4.1 and 5; this file is the message list.
**`BRIDGE_V = 1`, frozen 15 Nov 2026 (tasks B1 and B2, the lead) for N1 steps 3 to 10.** One point stays open and blocks nothing (section 6): the Android bulk path's timings. A change to anything else now needs a new `BRIDGE_V`.

## 1. What is different from today (from the inventory)

- **The mixer becomes messages.** Today mute, fader, pan, sends and TRIM are direct Web Audio parameter writes
  (`rt.pl.*`); the core has no wire for them. New: `mix.set`.
- **One owner of the event stream.** Today the core plays what it can (`core:true`) and the page plays the rest in the
  same pass. In a native shell there is no Web Audio at all: everything the core cannot play yet is silent or uses its
  rendered buffer. The split survives only in the web copy during the port.
- **No reaching into other processors.** Today's core drives tfx / chains / master by object access inside the audio
  scope (`__tcNodes`, `__ov`, `__q`). In C++ these are function calls inside the core: no messages.
- **Renders go through the core.** Song renders run on the main thread in an `OfflineAudioContext` today; the render
  Worker has no cancel. New: `render.*` with progress and cancel.
- **Meters are one batched message**, not one stream per node (tfx `lvl`, chains `meter`, master `meter`, analysers).
- **Editors' own engines go.** …chains and …waves stop owning an AudioContext; auditioning in the editors plays through
  the core (`note.on` with a target).

## 2. Transport (the page sees one object on every platform)

```js
window.thunderCore = {
  v: 1,                                   // BRIDGE_V
  send(msg),                              // small JSON-able command, no reply
  ask(msg) -> Promise,                    // request / reply (id and timeout added by the bridge: 5 s, 30 s for device opens)
  put(id, {sr, ch, frames}, Float32Array[]) -> Promise,   // bulk audio in; resolves when the core holds it
  take(id) -> Promise<{sr, ch, frames, data: Float32Array[]}>,   // bulk audio out (renders, recordings)
  on(type, fn)                            // events up
};
```

| Host | `send` / `on` | `put` / `take` |
|---|---|---|
| Web copy | the `thunder-core` worklet's `port` (core.wasm) | transferables, as today |
| Android | a `WebMessagePort` pair to the Kotlin shell, JNI to the core | N0 decides: WebMessage `ArrayBuffer`, else a file in the app's cache the core maps |
| Windows / Mac | the web view's message channel (WebView2 `postMessage` / WKScriptMessageHandler) | shared buffer object (WebView2) / file fallback |

Rules: messages are plain objects `{t: 'type', ...}`; times are **frames on the core's sample timeline** (`f`), never
seconds or `performance.now()`; unknown types are ignored and logged once; every `on` event carries `f` when it refers
to a moment. The core never blocks on the page. `put` chunks are at most 1 MB.

## 3. Commands down

| `t` | Fields | Replaces today | Notes |
|---|---|---|---|
| `hello` (ask) | `{v, app}` → `{v, core, caps:{nativeAudio, midi, link, plugins, inputs, render, engines:[…], fx:[…]}}` | `CORE_REV` check | `caps.engines` / `caps.fx` list what this core build can play: the page shows "rendered" or "bypassed" for the rest |
| `song.load` | `{S, vars, rev}` | core `load` | Whole song snapshot; the core builds a new immutable copy off the audio thread and swaps |
| `song.patch` | `{ops, rev}` | core `patch` (key / index / len / del diff) | Same diff format as today: keep `core.mir` on the page |
| `kit.load` / `kit.patch` | `{kit, rev}` / `{ops, rev}` | `load` (kit part), page-side kit | Voice parameters; sample data travels by `put` |
| `buf.use` | `{id, pad, layer, kind:'pad'|'var'|'sample'|'ir'|'wt'|'sf'}` | core `buf` / `vbuf` / `sf` | Binds a buffer already sent with `put`; `buf.free {id}` releases it |
| `play` | `{mode, row, at?}` | `play` | `at` in frames for synced starts (Link, clock) |
| `stop` | `{at?}` | `stop {at}` | Clears booked MIDI and tails per the STOP rules |
| `loop`, `bpm`, `lead`, `hold`, `perf`, `lxp` | as today | same names | Small live commands |
| `mix.set` | `{tr, k:'vol'|'trim'|'pan'|'mute'|'solo'|'send'|'out', i?, v, ramp?}` | direct `rt.pl.*` writes | **New.** `ramp` in frames (the mute crossfade) |
| `fx.set` | `{tr, slot, p, v}` / `{tr, slot, on}` | tfx `{pset}`, master `{set}`, chains `param` | One message for track, bus, master, pump and chains parameters; target `{tr:'m'}` is the master |
| `note.on` / `note.off` | `{pad|tr, note, vel, target?:'waves'|'chains'}` | page voices, editors' own engines | Live playing (keys, pads, MIDI thru) |
| `chains.tel` | `{on, track?, rate?}` (n1/chains-readouts: `CHAINS-TELEMETRY.md` section 2; both shells) | `thunder_live_chains_tel` | page -> shell, no reply; `on:false` when the chains screen closes |
| `meters.want` | `{rate, fx:[…], dyn:[…], chains:[…], master:bool}` (as built: section 7.2 item 2; the draft's `tracks` and `spec` do not exist) | per-node `lvl` / `dyn` / `meter` subscriptions | The page asks only for what the showing screen draws |
| `midi.cfg` | `{outs:[…], clockOut, clockIn, gearDelay}` | Web MIDI + helper config | Read as arrays of four (`outs:[id,id,id,id]`, `clockOut:[bool x4]`, `gearDelay:[ms x4]`; lead's ruling 5.5 of `U36-SPEC.md`, 20 Nov 2026): the page's four letters and its Gear delay per port. `BRIDGE_V` stays 1. The shell feeds `thunder_midiout_*` (`midiport.h`); the new upward event `midi.ports` is additive (U36 PR B / the shells) |
| `dev.list` (ask) / `dev.open` (ask) | `{}` → `[{id,name,ins,outs,rates}]` / `{out, in?, sr, buf}` → `{sr, buf, latIn, latOut}` | helper `devices` / `open`, `setSinkId` | Native hosts only (`caps.nativeAudio`) |
| `rec.arm` / `rec.start` / `rec.stop` | `{ins:[…], sync:'free'|'pattern'}` | recorder worklet, helper input ring | Result fetched with `take` |
| `render.start` (ask) / `render.cancel` | `{what:'pad'|'song'|'stems'|'phrase', …, id}` → `{id}` | render Worker, `OfflineAudioContext` | Result by `take(id)`; pad renders by the page's Worker remain allowed until N3. **As built (n1/native-render): section 7.4** (song / stems only; the shell writes the file, no `take`) |
| `link.set` | `{on, tempo?, quantum?}` | Electron Link channels | `caps.link` |

## 4. Events up

| `t` | Fields | Rate | Replaces |
|---|---|---|---|
| `clock` | `{f, wallNs, sr, outLat, under}` | 10 /s | `a2p` / `amap`, `outputLatency`, playback report clock lines |
| `pos` | `{f, row, pat, step}` | 30 /s while playing | playhead from core `rows` |
| `rows` | `{f, evs:[…]}` | per tracker row | Kept for the web copy while the page still plays part of the stream; native shells need it only for UI flashes |
| `meters` | `{f, tr:Float32Array, m:[l,r,pk], fx:{…}, spec?}` | as asked, at most 30 /s | all meter streams, analysers |
| `fx.lvl` | `{seq, f, tr, a:[8]}` | every 12th FxHost block: 31.25 /s at 48 kHz (28.7 /s at 44.1 kHz), only for a watched track | the effects worklet's `{lvl}` (FX bar slot meters); section 7.2 |
| `fx.dyn` | `{seq, f, tr, d:[[slot, type, red, in, out], …]}` | as `fx.lvl`, only when the watched track has a dynamics slot | the worklet's `{dyn}` (FX dynamics, stage bars); section 7.2 |
| `chains.tel` | `{seq, tr, nodes, dropped, mismatch, mods:[[id, param, value]], shows:[[id, [values]]] (a Scope's picture too: [seq, hasB, 512 values, shown], only when it changed; n1/chains-scope), jacks:[[id, 'in'/'out', port, peak]], byp:[id]}` | 16 /s by default, up to 30 (asked with `chains.tel {on, track?, rate?}`; `hello.caps.chainsTel`); nothing while not asked; not critical | the chains screen's read-outs (the worklet's `telemetry()` shapes); `CHAINS-TELEMETRY.md` |
| `ch.lvl` | `{seq, f, tr, in:[l,r], out:[l,r]}` | 16 /s by default (15.6 /s measured in whole quanta at 48 kHz), one event per watched track that has a chains node | page analysers on the chains node (`peaks` / `peaksIn`); section 7.2 |
| `master.lvl` | `{seq, f, inPk, outPk, tp, inLu, outLu, comp, compIn, lim, load, sup}` | the mastering processor's own cadence: every 19 quanta, 19.7 /s at 48 kHz | the master worklet's `{meter}` (`mstMeter`); section 7.2 |
| `midi.in` | `{f, wallNs, port, bytes}` | per event | helper `midiIn`, Web MIDI |
| `dev` | `{kind:'changed'|'lost'|'reopened', …}` | rare | `devicechange` |
| `render` | `{id, done, of}` / `{id, ok}` / `{id, err}` | 4 /s | Worker `done` / `fail` |
| `rec` | `{pk, frames}` | 15 /s | recorder `pk` |
| `link` | `{peers, tempo, beat, f}` | 10 /s | `link-time` (50 /s today) |
| `err` | `{where, msg, fatal}` | rare | watchdog, failed effects (`failed` → bypass) |

## 5. Not on the bridge

Files, dialogs, the updater, window chrome, file associations, wake lock, notifications: these stay on
`window.thunderDesktop.*` with today's shape (BRIDGE-TODAY section 4), implemented per shell. Storage (localStorage
and IndexedDB keys in BRIDGE-TODAY section 6) stays in the web view; native shells add the songs folder through
`thunderDesktop`.

## 6. B1: the draft reviewed against N0's results (15 Nov 2026), and what B2 froze

N0 passed on the owner's Fold (`native/tests/RESULTS-N0.md`): the clock held in all three runs with no underrun, the page
loaded in the Android web view, and commands and events crossed through the core's two rings. What that settles:

1. **Time is frames, and a command can name its frame.** Any command in section 3 may carry `at` (a frame on the core's
   timeline, as `clock` reports it). It takes effect on exactly that sample, wherever in a block it falls; without `at`, on
   the first sample of the next block; an `at` already past is applied at once. Commands for the same frame apply in the
   order they were sent. Built and tested in U05 (`native/tests/test_runtime.cpp`). The page converts a wall-clock moment
   to a frame from the last `clock` event (`f`, `wallNs`, `sr`); N0 measured that pair steady to 1 ppm.
2. **Latency classes.** N0 measured callbacks arriving in bunches (longest gap 33 to 41 ms) and 26 ms of output latency
   with the screen on. So: `note.on` / `note.off` and `mix.set` never wait for a snapshot; they are small commands and
   land on the next block (open point 4 of the draft: closed, no separate class is needed). `song.load`, `kit.load` and
   `buf.use` are snapshots: built off the audio thread, swapped at a block's start, and each is acknowledged.
3. **Acknowledgements (new in v1).** Event `song {rev, f}`: the audio thread reads snapshot `rev` from frame `f`. The page
   must not assume a `song.load` / `song.patch` is audible before its `song` event; `kit` and `buf` follow the same
   pattern when U06 / U08 land (`kit {rev, f}`, `buf {id, f}`). When several snapshots arrive between two blocks only the
   newest is acknowledged.
4. **`song.patch` keeps today's diff format** (key / index / len / del, `core.mir` on the page): it exists and is tested
   (draft point 2: closed).
5. **Block size.** The host may ask for any number of frames; the core works in pieces of at most `max_block`. The host
   sets flush-to-zero or not as it likes: the core sets it for the length of its callback and restores the host's mode.
6. **Overload is counted, never blocking.** A full command ring makes `send` fail on the control side (the shell retries
   on its next tick and reports `err {where:'cmd', fatal:false}` after one second). A full event ring drops the event;
   `clock` carries on, so the page's clock mapping survives. More than 64 timed commands waiting: the extra one is applied
   at once and counted.
7. **Bulk path on Android (draft point 1): chosen, timings still to come.** `WEB_MESSAGE_ARRAY_BUFFER` is supported on the
   owner's phone (Android 17, WebView 157), so `put` / `take` use ArrayBuffer messages in 1 MB chunks (path a2); the
   base64-to-file path stays as the fallback for a web view without that feature. **Open:** the A4 timings on the phone
   (not run in N0). They decide only whether a 5-minute sample is sent in one go or behind a progress bar, not the API.
8. **`meters` layout (draft point 3): fixed by U13, 15 Nov.** `{t:"meters", seq, at, a:[70 floats]}` at 30 a second.
   `a[2s]` is the peak and `a[2s+1]` the RMS of slot `s`: slots 0 to 31 the tracks (a 512-sample window of the mono mix
   (L+R)/2, as the page's analysers), 32 the preview bus, 33 master left, 34 master right (1024 samples per channel).
   Decay, holds and floors stay with the page. The FX bar's per-slot peaks come with U14; the master processor's own
   reduction meters are a separate small message.

Exactness (decided in U05, recorded here because every later unit depends on it): the core is built without fused
multiply-add and uses its own `exp` (fdlibm's, as V8), so values the sequencer and the automation compute are the same
bits as the web copy's on every platform. `pow` and `sin` join `js_exp` in the first unit whose golden needs them exact.


## 7. BRIDGE_V 1 additions for N2 (24 Nov 2026, the lead on Opus; FROZEN 25 Nov 2026 after the lead's top-model read)

All ADDITIVE (unknown types are ignored and logged once; reply fields are only added), so BRIDGE_V stays 1. Source: `docs/port/N2-PAGE-CLIENT.md` section 3 (gaps G1..G14), which has the page side and file:line for each.
Adopted as proposed there:
- **G1** `hello` reply adds `sr`, `outLat` (frames), `host` (`'android'`, `'web'`, `'android-n0'`), `maxPadBytes`, `maxSongBytes`.
- **G2** `put` is the contract's form only (`put(id, {sr, ch, frames}, Float32Array[])`); the client carries a small adapter for the N0 shim (`host === 'android-n0'`).
- **G3** new `pads.commit {n}` (shell: `thunder_live_pads_publish`); the existing `pads` event says the batch is audible.
- **G4** `buf.use` with `kind:'var'` adds `ii`, `vk`; new `pad.chop {pad, loopSecs, slices:[frames...]}` (shell: `var_set`, `pad_chop`, `pad_hits`).
- **G5a** new `fx.plan {tr, slots, bpm}` (shell: `fx_plan` then `fx_commit` at NOW); `fx.set {tr, slot, p:[12]}` as section 3. **G5b** new `master.config {mst, safety}`. **G5c** new `chain.edit {ops}` (shell: `thunder_live_chain_edit`; all or nothing; an `err` event on refusal).
- **G8** new `pdc.set {mode: 0|1|2}`. **G9** `clock` adds `load` (callback time over period, measured by the shell). **G13** new `engine.reset {}` (shell: stop, panic, destroy, create; the page re-sends song, kit and pads on `{t:'engine', up:true}`).
- **G14** `song.load` may be sent with `ask`; reply `{ok, rev, reasons:[...], warn:[...]}`; `ok:false` is the fallback verdict (the shell's `SongFit`). No reply within 5 s: treated as NOT ok (reason `no-verdict`): the old engine plays the song (the lead's ruling, 25 Nov: a missing verdict must never put a song the core may not fit on the new engine).
Deferred (not in N2; the page shows nothing or falls back): **G6** FX / chains / master / TRIM meters, **G7** spectrum, **G10** `note.on` / `note.off` (hand-played sound stays on the page's own AudioContext in N2), **G11** `lxp` (a song using it falls back), **G12** `play` from a step (RESUME restarts the row).
- **Added from H1c (#315), same status:** a shell event `{t:'device', reason:'noisy'|'focus'|'stream', stopped:true, sr?, resume?}` (headphones pulled, audio focus lost, output stream rebuilt: the page shows its transport stopped); `song.load` may carry `title` (the notification's song name; else the song's name unless it is "Song N", else the file name). The page must not set `navigator.mediaSession` while the native engine plays (one media notification, the shell's).
- **Added from H2 (#316), same status:** `midi.ports` (shell -> page, after hello, on every hot-plug and every 3 s): `{devs, ins:[{id, name, port}], ports:[four, with name], late, sent}` (`ins` and `ports[].name` extend the U36-SPEC sketch); `midi.in` (shell -> page, channel messages, Clock / Start / Continue / Stop, SPP; Active Sensing, Reset, SysEx, MTC dropped); `midi.cfg` (page -> shell: the four port letters, the clock boxes, Gear delay clamped to -50..200 ms; `clockIn` has no effect natively: MIDI-clock follow stays a fallback condition); `hello` reply `caps.midi`.
- **Added from H3 (#317), same status:** files (the page keeps `uri` where the desktop keeps `projPath`; the shell moves bytes and never parses a song): requests `file.folders`, `file.pick`, `file.forget`, `file.list {kind, dir?}` (songs newest first; samples folders first, then audio by name), `file.open {uri | dialog}`, `file.read` (samples as base64, cap 16 MiB; songs cap 16 MiB), `file.save {uri, text, force?}` (a file changed underneath answers `changed:true` and writes nothing; `readOnly` -> `file.saveAs`; the last 3 versions kept privately), `file.saveAs {name, text, dialog?}`, `file.ready`; event `file.opened` (held until `file.ready`); `hello` caps `files:true`. Full table: `docs/port/N2-NOTES.md` section H3.
- **Added from the verify-n2 fixes (#313), same status:** the `song.load` reply may be `{ok:false, pending:true, reasons:['no-kit']}` when no kit has been loaded yet: no verdict; the shell sends a `fit` event with the real verdict after `kit.load`, and the page waits for it (or asks again). SongFit reasons now include `resample`, `pump-in-chain`, `module`, `lxp`, `clock-follow`. (N2-PAGE-CLIENT section 4.6 must handle `pending`.)


### 7.1 Additions and clarifications from PC1..PC3 (25 Nov 2026)

Section 7 above stays FROZEN as written. This sub-section is additive only: BRIDGE_V stays 1, nothing above is changed or removed, and where a line here is more exact than section 7 it adds to it. Each item was checked against the page client on `beta` (`thunder-core-client.js`, `docs/plans/PC1-NOTES.md`, `PC2-NOTES.md`, `PC3-NOTES.md`, `PC23-NOTES.md`) and the shell on `n1/n2-anr` (`LiveBridge.kt`, `BridgeTranslator.kt`, `live_jni.cpp`).

1. **`hello` carries `live: true`** (page -> shell: `{t:'hello', v, live:true, app}`). The shell starts the live engine, and the page switches to it, only with this field; a `hello` without it is the N0 test core (`LiveBridge.hello`, `BridgeTranslator` `"hello"`). The client turns on only when the reply has `v === 1`, `caps.nativeAudio` and a usable `sr`. The reply also carries `live: true`, `chains`, `sf`, `engines` and `caps` (`midi`, `files`).
2. **`kit.load` is `{kit, rev}`.** `kit` is the page's kit JSON (`kitToJSON(true)`: voices, held, slots, waves; no sample data) and `rev` a counter the client bumps; it is sent only when the voice list changed (and after an engine rebuild). The shell renders the pads it can from it. It answers with a `{t:'kit', ok, rc, err, pads, skipped, dry, renderMs, empty:[slots]}` event (`empty` = the slots the page must `put`) and then a `fit` event (item 9). The client no longer acts on `empty`: after a real `kit.load` it sends every pad again (PC23 F3).
3. **`buf.use {kind:'pad', frames:0}` removes the pad.** No `put` is needed (`{t:'buf.use', id:-1, pad, layer:0, kind:'pad', frames:0}`; `BufUse.frames` defaults to -1 = a normal take). Shell commit c872f73 (`nativePadRemove`; live.h `pad_set` with `frames == 0`). Like a take, the removal is audible at `pads.commit`.
4. **`buf.free {id}` after every `buf.use`.** `PutStore.take` does not release the buffer, so without the free the 256 MB store fills. `put` ids are small integers (a counter), not strings. `pads.commit` force-sweeps unfinished puts, so the client commits only with an idle queue, one commit 40 ms after the last `buf.use`.
5. **`pad.chop` `slices` are FRAMES at the engine rate** (`NC.sr`, from `hello` / `engine up`; the shell divides by its rate), not seconds; `loopSecs` stays seconds. `n` (slice count) is sent, clamped 2..64 by the shell; `loopSecs: 0` with `slices: []` says the pad no longer chops. A negative or non-numeric point is refused.
6. **`song.load` is an `ask`** `{t:'song.load', title, S, vars, rev}` plus the ask's `id`. **Key order matters:** the shell reads `t` and `title` from the head of the text and `rev` and `id` from the tail (`idOf`, `revOf`; it never parses the song), so a client must keep `S` and `vars` in the middle. The whole song goes each time (never `song.patch` from this client), 250 ms after the last edit.
7. **The reply is `{ok, pending, rev, reasons, warn}`.** `ok:false` with `pending:false` is the verdict "fall back" (reasons are readable texts); `warn` is non-fatal facts. The shell's `fit` event carries the same verdict (`{t:'fit', rev, ok, pending, reasonTexts, warn}`).
8. **`pending` means no kit has reached the shell yet. It is not a verdict.** The reply is `{ok:false, pending:true, reasons:['no-kit']}`; the shell sends a `fit` event with the real verdict after `kit.load`. The client waits for that event for 5 s.
9. **No verdict is NOT ok.** A reply that does not come within 5 s, or a `pending` that no `fit` settles in 5 s, gives the verdict `{ok:false, reasons:['no-verdict']}` (this reverses the draft's "treated as ok" in G14; `docs/port/N2-PAGE-CLIENT.md` is corrected). A `no-verdict` is never "current": the client asks again (a new `song.load`) at PLAY, and a later `fit` for the same `rev` replaces it.
10. **Event `{t:'engine', up}`.** `up:false` while the shell rebuilds the engine (`engine.reset`, or a stream reopen that failed): a playing song has stopped, the page sends nothing until `up:true`. `up:true` carries `sr` (the new rate): the page sends the song, kit and pads again (`engine.reset`, G13).
11. **Event `{t:'device', reason, stopped, sr?}`.** `reason` is `'noisy'` (headphones pulled), `'focus'` (audio focus lost) or `'stream'` (output rebuilt); `stopped:true` = the shell has stopped playing, so the page shows its transport stopped and says why; `sr` is the new output rate when it changed (the page re-renders its pads at it). This is the H1c event of section 7 with its fields as built.


### 7.2 Effect, chains and master meters, `fx.values` and `recovery.put` (26 Nov 2026, from M1..M4 and PP, PC6, M5B, M5C as built)

Section 7 and 7.1 stay as written. This sub-section is additive only: BRIDGE_V stays 1 (METERS-DESIGN 5a ruling 8; every addition is a new message type, a new field or a new cap, and an old shell or page ignores what it does not know). It closes **G6** for the FX, chains and master meters (the TRIM light, the stereo focus pair, the spectrum and `master.resetPeak` are NOT here: see "Known gaps"). It was written from the code and the notes: core `live.h`, `live_host.cpp`, `live_api.cpp` (M1 #329 merged; M3 #334, M2 #336, M4 #332 not merged when this was written), shell `live_events.cpp`, `BridgeTranslator.kt`, `LiveBridge.kt`, `Recovery.kt`, and the page's `thunder-core-client.js` on `beta` (builds 680 to 683). Where the notes differ from the code, the code is followed here (list: `M6-NOTES.md`).

1. **`hello` reply caps.** Three new booleans in `caps`: `meters2` (the core has `thunder_live_meters_set` and the four records below; from the core's `THUNDER_LIVE_CAP_METERS2`, 0x400, set in every build), `fxValues` (the core has `thunder_live_fx_values`; from `THUNDER_LIVE_CAP_FXVALUES`, 0x800), `recoveryPut` (the shell stores `recovery.put`; always `true` from the live shell). The page asks for nothing from a group whose cap is missing: without `meters2` no `meters.want` is sent and the panels stay empty as before; without `fxValues` no `fx.values`; without `recoveryPut` no `recovery.put`. `meters2` covers all four meter events (no separate bit for chains or master).

2. **`meters.want {rate, fx, dyn, chains, master}`: the whole subscription, a REPLACEMENT state** (page -> shell, no reply). What is not named is switched off, so the page may re-send the full state at any time and it must after `engine {up:true}`. Exact rules (`BridgeTranslator`):
   - `rate` is required (a number; else the message is refused). It is clamped to 0..30 (below 0 is 0, above 30 is 30); 0 switches the 70-float `meters` event off. It drives only that event: the new events below are not paced by it.
   - **Rate-only form.** If none of the keys `fx`, `dyn`, `chains`, `master`, `trim` is present, the shell calls `thunder_live_meters_want(rate)` and nothing else changes (the old behaviour; the shell's own 10 Hz at `hello`). If any of the five is present the message is the whole state (`thunder_live_meters_set`): a list or `master` that is absent or `null` is OFF.
   - **`fx` and `dyn`: arrays of tracks.** Each entry is a number 0..31 (a track) or 32 or `"m"` (the master's effects); anything else refuses the message. `fx` non-empty switches `fx.lvl` on, `dyn` non-empty switches `fx.dyn` on. **The two lists are folded into ONE track mask** (their union), so `fx:[3], dyn:[5]` posts both events for both 3 and 5. The page always sends the same single track in both. A list that is not an array refuses the message. The number is read as an integer (3.7 is 3).
   - **`chains`: an array of tracks 0..31 with its OWN mask** (the chains screen's track need not be the FX bar's). 32 or `"m"` refuses the message (there is no chains node on the master). Non-empty switches `ch.lvl` on. A boolean (the old page's form) is accepted and ignored: it names no track. Any other type refuses the message.
   - **`master`: a boolean.** `true` switches `master.lvl` on; `false`, `null` or absent is off; any other type refuses the message. There is no track mask: the master is one.
   - **`trim`** is read as a key (it selects the whole-state form) and its value is ignored until the TRIM light exists.
   - There is no cap on the number of watched tracks in the core or the shell (ruling 3); the page client subscribes ONE track in `fx` / `dyn` at a time (a new one replaces the old) and the tracks that the chains patch's Track In / Chain Out modules name (usually 1 to 4) in `chains`.
   - **Refusals and errors.** A refused message changes nothing and answers with an `err` event `{where:'meters.want', msg}` (and `{ok:false, error}` as a reply if it carried an `id`). A core error (`E_ARG`: a bad rate or bit; `E_STATE`: no meters in this build; `E_BUSY`: the command ring is full) is an `err` event too; nothing is retried by the shell, the page re-sends its state on its next change.
   - **What the page sends (`thunder-core-client.js`).** One message with the whole state, 100 ms after the last change of anything it depends on (debounced), and again after `engine {up:true}`. The wish goes out only while a native PLAY runs, `meterHold()` (the page's METERS: OFF while playing) is false and `caps.meters2` is set; otherwise the message carries `fx:[]`, `dyn:[]`, `chains:[]`, `master:false`, so the core does no metering work. `rate` is 10 (the rate the shell asked for at `hello`). `chains` is asked at every look (the 100 ms timer and the 500 ms tick), so leaving the chains screen turns it off within about 0.6 s. Nothing is sent before the first wish unless forced (the shell's own `hello` state stands).

3. **Event `fx.lvl {seq, f, tr, a:[8]}`.** `tr` is 0..31 or 32 (the master's effects). `a[k]` is the **peak out of slot k, linear** (max of the absolute values of L and R) since the previous post; 0 for a slot that did not report, was off all the time, or does not exist (the core's `slots` bit mask is not forwarded). The page maps it to -54..0 dB itself. A value that is not finite, negative or above 1e30 is sent as 0. `f` is the engine frame at the end of the quantum that posted it; `seq` is the core record's own. Rate: the FxHost's own post, every 12th 128-frame block (1536 frames): 31.25 a second at 48 kHz, 28.7 at 44.1 kHz. **Age limit on the page: 400 ms** (a reading older than that draws as 0; the page stamps arrival time itself and ignores `f`). Only for a watched track; an unwatched track computes and posts nothing.

4. **Event `fx.dyn {seq, f, tr, d:[[slot, type, red, in, out], ...]}`.** The same cadence and watching as `fx.lvl`; posted only when the watched track has a dynamics slot (the level-only types 7, 26, 28 and the pump COMP, LIMIT and BAND slots), 1..8 entries. `slot` is 0..7; **`type` is the page's type string** (`"comp"`, `"pcomp"`, a MODFX key; from the core's `thunder_fx_type_name`, which turns the core's `int16` type id into it): the page drops an entry whose type is not the type of its own slot, which covers a plan swapped a moment ago. The three numbers are **dB, the worklet's own**: `red` is gain reduction (<= 0; 0 for the level-only types), `in` the level in, `out` the peak out; **-180 means silence**; a non-finite `red` is sent as 0 and a non-finite `in` / `out` as -180. Three decimals. An entry whose type has no name or whose slot is outside 0..7 is left out of the list. The page feeds the entries to its `fxDynIn` and keeps its own 80-point history; no age stamp applies to it.

5. **Event `ch.lvl {seq, f, tr, in:[l,r], out:[l,r]}`.** One event per watched track that has a chains node (a watched track without a node posts nothing). `tr` is 0..31. All four numbers are **linear peaks**: `in` is what the chains node received (after the mixer's TRIM), `out` what came out (before the track's effects, fader and pan); each is the running maximum since the previous `ch.lvl` of that track, so no peak is lost between posts; the first after watching starts covers one quantum. Rate: 16 a second by default (the page's 60 ms chains timer); the core's `chains_hz` (0 means 16, at most 30) is not on the bridge, so the rate is fixed. It is paced in whole 128-frame quanta, so at 48 kHz it comes every 24 quanta, 15.6 a second. The page draws one mono bar per track as `max(l, r)`. **Age limit on the page: 400 ms.** Only `peaks` and `peaksIn` reach the chains screen: `mods`, `shows`, `jacks`, `byp` and `load` stay dark in native mode (METERS-DESIGN 5a rulings 1 and 2, phase 2).

6. **Event `master.lvl {seq, f, inPk, outPk, tp, inLu, outLu, comp, compIn, lim, load, sup}`**, the field names of the master worklet's `e.data.meter` (the page's `mstMeter`). Units: `inPk`, `outPk`, `tp` **linear** (peaks since the last message; `tp` is the true-peak read-out, held since the metering was switched on, because nothing resets it); `inLu`, `outLu` short-term loudness in LUFS, **-180 = none yet or silence**; `comp` compressor gain reduction in dB (<= 0), `compIn` the compressor's detector level in dB, **-200 when the compressor is off** (a different number from -180 on purpose, as the worklet); `lim` limiter gain reduction in dB (<= 0, 0 when off); `load` the mastering processor's share of real time (0..1+, a half-second average, wall clock: not reproducible); `sup` the suppressor's 48 band reductions in dB (20 Hz to 20 kHz, log spaced) or `null` when the suppressor is off. A non-finite number is sent as 0 (loudness -180, `compIn` -200). Three decimals for dB. Rate: the processor's own, one message per `round(sr / 128 / 20)` quanta: every 19 quanta, 19.7 a second at 48 kHz; `rate` does not pace it. It comes from the MASTERING processor only (the song's `mst`), never the safety limiter (no `lim2`), and **nothing is posted while the mastering worklet is not in the path** (the song's `mst` off, or no stage on), as the page's own worklet does not exist then. The page ignores `inPk` / `outPk`, cleans every number, and **draws a record older than 600 ms as a silent one** (zeros and dashes, the limiter history keeps scrolling). Switching it on does not allocate or reset a filter on the audio thread: the meter state always exists and a flag turns the work on; the cost measured on the CI Linux machine is about +1.2 to +1.6 microseconds per 128-frame quantum (0.05 to 0.06 % of a core; `M2-NOTES.md`, not measured on the Fold).

7. **Core records (`live.h`, packed, little-endian, 8-byte aligned, a 16-byte head first; types 1..10 were taken), all on the big (non-critical) ring: a full ring drops the NEWEST and counts it (`evt_dropped`), as for `METERS`.** Posted in step 9 of the quantum in this order: `METERS`, FXLVL / FXDYN, CHLVL, MASTERM; `f` is the frame at the end of that quantum.

   | Type | Name | Bytes | Body after the head |
   |---|---|---|---|
   | 11 | `FXLVL` | 56 | `int32 track` (0..31, 32 the master's effects), `uint32 slots` (bit k: the chain has slot k), `float lvl[8]` |
   | 12 | `FXDYN` | 152 | `int16 track`, `int16 n` (1..8), `int32 reserved`, then 8 entries of 16 bytes `{int16 slot, int16 type, float red_db, in_db, out_db}`, the unused tail zero |
   | 13 | `CHLVL` | 40 | `int32 track` (0..31), `uint32 reserved`, `float in[2]`, `float out[2]` |
   | 14 | `MASTERM` | 248 | `float in_pk, out_pk, tp, in_lu, out_lu, comp, comp_in, lim, load`, `uint32 flags` (bit 0: `sup[]` present), `float sup[48]` |

   (**Not what METERS-DESIGN 4.1 sketched:** `CHLVL` is one record per track with L and R, 40 bytes, not a 280-byte record of all 32 tracks; `TRIMLVL` 15 and `FXPTEL` 16 do not exist, and the numbers 15 and 16 stay free.) `fx.lvl`, `fx.dyn`, `ch.lvl` and `master.lvl` are the shell's JSON for 11, 12, 13 and 14.

8. **`thunder_live_meters_set(L, const thunder_live_meters_spec*)`** (core API, CONTROL; the shell's `meters.want` maps to it). `thunder_live_meters_spec` is **40 bytes**: `uint32 size`, `uint32 kinds` (`THUNDER_LIVE_MK_FXLVL` 1, `FXDYN` 2, `CHLVL` 4, `MASTERM` 8), `double rate_hz`, `uint64 fx_tracks` (bit t 0..31 a track's effects, bit 32 the master's), `double chains_hz`, `uint64 chains_tracks` (bit t 0..31). **ABI size rule:** the caller sets `size` to the size of the struct it was built with and the core copies at most that many bytes and zero-fills the rest, so a caller built with the 32-byte struct (before `chains_tracks` was added) watches no chains track and one built with an older struct still works; a LARGER struct is accepted only if every byte beyond ours is zero. `E_ARG`: `NULL`, `size` below 4, a non-zero byte past our struct, unknown `kinds` bits, `fx_tracks` above bit 32, `chains_tracks` above bit 31, a `rate_hz` or `chains_hz` that is NaN, negative or above 30. `E_STATE` without `THUNDER_LIVE_F_METERS`; without `F_EFFECTS` the FX kinds post nothing, without `F_CHAINS` no CHLVL, without `F_MASTER` no MASTERM. `E_BUSY` when the command ring is full: nothing changed. It is a NEW command (`MetersSet`), applied at the top of the next quantum; `thunder_live_meters_want` still works alone, and `rate_hz` of the spec drives `METERS` exactly as it does (0 is off): of the two calls the later one wins for the `METERS` rate. A re-sent identical spec is a no-op (only the hosts whose watching changes are switched, so the 12-block window is not restarted). A host that becomes watched has an old unposted post dropped, so its first record is fresh. With nothing watched the cost is zero: no pops, no peaks.

9. **`fx.values {tr, slot, kind:'pump'|'mod', v:[numbers], at?}` (an ASK)**, page -> shell, with `hello.caps.fxValues`. The slot's WHOLE value list at once (`thunder_live_fx_values`, PP): for a pump slot the plugin's own parameter list in its own order (`pumpPv`: 32 values for WIDE, 277 for EQ), for a modular slot the module's controls (`TFX[type].map`, doubles, at most 16). `tr` is 0..31, 32 or `"m"`; `slot` 0..7; `at` as `fx.set` (a frame; absent is now). **The shell refuses before the core** a missing or bad `tr`, a `slot` outside 0..7, a `kind` other than `pump` or `mod`, `v` missing, empty or longer than **FXV_MAX = 512**, or a value that is not a finite number. **The core refuses** (`E_ARG`): a slot that is not a hosted pump / modular slot of that kind in the LAST PLANNED chain; a count that is not the planned one; a non-finite value (a pump value is cut to float32 first and must stay finite); and the values that ride in the song: the EQ's `phase` and `lin_quality` changed from the planned value, and **any** value for an EQ planned in linear phase (changing them allocates). `E_STATE` without `F_EFFECTS` (the shell words `E_UNSUPPORTED` too); `E_BUSY` when the core's ring of 16 is full. A refusal leaves the audio untouched. **Replies** (with the ask's `id`): `{ok:true}`; `{ok:false, busy:true, error:'busy'}` for `E_BUSY` (the page sends that slot's list again at its next tick); `{ok:false, error:'rc N (...)'}` for any other core error; `{ok:false, error}` for a message the shell refused and `{ok:false, error:'engine down'}` while the engine is down. Without an `id` a refusal or core error is an `err` event `{where:'fx.values', msg}` instead (the page always asks). The page sends only while a native PLAY runs, from its live diff (last value wins, one task per 16 ms); a slot that the core refused is marked and rides in the song until the next accepted song, a new `fx.plan` for that track, or an engine restart (no ask storm for a linear-phase EQ drag); a missing reply in 2 s counts as a refusal. Rides in the song, not here: a slot's on / off and type (`fx.plan`), COMP / VOX external sidechain, a song's own FXV lanes for the slot.

10. **`recovery.put {project}`** (page -> shell, `send`, NO reply), with `hello.caps.recoveryPut`. `project` is the page's own project file text (`{app:'thunder-project', v:1, build, song, kit}`, with kit sample audio). The page puts it about every 10 s while the song is unsaved and the text changed, never while a recovery copy awaits the person's answer, and never above **24,000,000 characters** (`RCV_MAX`); the shell applies the same cap (`PUT_MAX_CHARS`, 24,000,000 UTF-16 characters) and ignores a put that is not a string, is empty or is over it; the older copy then stays. It is written at once on the shell's recovery thread (never the main or audio thread), **atomically** (temp file then rename, the sidecar last) to `recovery.put.thunder` and `recovery.put.json` in the app's files folder, beside the `song.load` copy (`recovery.thunder`, which is still written only on swipe-away and is never overwritten by a put). **`recovery.get {id}`** (ask) returns the put text when a put exists, else the `song.load` copy: `{ok, title, time, file, source:'put'|'song.load', text}`; `source` is informational, the page decides by the text itself (`app:'thunder-project'` is a full restore; the `song.load` copy lacks the kit, presets and impulse responses and the page says so). The `recovery` event (after each `hello` reply, once, when a copy exists) uses the put's title / time / file when there is a put. **`recovery.drop {id}`** (ask) deletes both copies and answers `{ok:true}`. **The save-drops-put rule:** a successful `file.save` or `file.saveAs` also deletes the put (it is older than the save); the swipe-away writer is unchanged.

**Known gaps (all deliberate, none blocks the beta):**
- **No `master.resetPeak`.** Nothing calls the processor's reset live, so `tp` (the PEAK readout) only grows within one watching (it is zeroed each time `master:true` switches on); the page's click on the PEAK readout does nothing natively. A small follow-up command if the owner wants it.
- **LUFS after the master panel opens (decided at the lead's read of M2, 25 Nov).** Switching the metering on resets the two loudness windows (measurement only; the audio does not read them), so IN / OUT LUFS read none (`-180`) for the first 100 ms and then build over 3 s; nothing of an older part of the song is shown. `chains_hz` below 1 is taken as 1.
- **Undo-to-clean leaves the put.** If the person undoes back to a clean state without saving, an old put stays on disk and is offered at the next start (the page does not tell the shell; it only stops sending).
- **Union mask.** `fx` and `dyn` share one track mask (item 2): harmless for the page's one-track rule.
- **Not metered, by ruling:** ~~the chains `mods`, `shows`, `jacks`, `byp` and `load` (phase 2)~~ (built 11 Dec: `chains.tel`, `CHAINS-TELEMETRY.md`; `load` stays the page's own); the pump METER / LIMIT loudness read-outs (`FXPTEL`, phase 2); the TRIM light and the stereo focus-track pair (M7, optional); the safety limiter's reduction; the preview bus's effects.

### 7.3 caps2: the second caps word (n1/caps2, 11 Dec 2026)

The core's first caps word (`thunder_live_caps`, hello `caps.liveCaps`) is full (bit 31 `THUNDER_LIVE_CAP_LINK_FOLLOW`). The next capabilities go in the second word, `thunder_live_caps2()` (live.h "CAPS2", bits `THUNDER_LIVE_CAP2_*`; bit 0 is `THUNDER_LIVE_CAP2_NOTE_CHOP` since n1/note-on-chop, bit 1 `THUNDER_LIVE_CAP2_LIVE_PAD` since n1/live-pad-note-on, the rest are free).

- **Hello.** Both bridges (Android `LiveBridge.hello` via `LiveNative.caps2()`, desktop `BridgeSession::hello` via `LiveHost::liveCaps2()`) send the raw word as `caps.liveCaps2` (unsigned, beside `caps.liveCaps`), and **each caps2 bit as its own named boolean in `caps`**, the way `noteOn` / `linkFollow` come from the first word. The page reads the booleans and never decodes either number (`thunder-core-client.js` does not read `liveCaps` today).
- **Convention for a new caps2 capability:** a `THUNDER_LIVE_CAP2_<NAME>` define in live.h (the next free bit: 2), the bit set in `thunder_live_caps2()` (live_api.cpp), one named boolean in each bridge's hello caps, and a line here.
- **Old core.** A shell built against a live.h without `THUNDER_LIVE_CAPS2` (the macro) uses 0; the Android Kotlin side reads a native library without `nativeCaps2` (UnsatisfiedLinkError) as 0. caps2 == 0 (or `liveCaps2` absent from an old shell's hello) means none of the caps2 parts: every named boolean is false or absent.

| caps2 bit | define | hello `caps` boolean | what |
|---|---|---|---|
| 0 | `THUNDER_LIVE_CAP2_NOTE_CHOP` | `noteChop` | n1/note-on-chop: `thunder_live_note_on_x`, a hand-played note with a shape (slice / sync / start offset / gate): `note.on`'s `ofs`, `ofsSec`, `durSec`, `st`, `rel` (NOTE-ON-BRIDGE.md "The shape") |
| 1 | `THUNDER_LIVE_CAP2_LIVE_PAD` | `livePad` | n1/live-pad-note-on: `thunder_live_live_ready`, which live-engine pads a hand-played `note.on` plays (on which tracks) in the pool the engine holds. The shells send it as the **`live.ready` event** `{t:"live.ready", gen, pads:[[pad, mask], ...]}` (mask: bit t = track t, 0..31; a pad not listed plays no engine by hand), from the shared `LiveEngine` control thread whenever the report's `gen` moves, and once more on the page's **`live.ready {}`** message (no fields; the page sends it after hello and after `engine up:true`). NOTE-ON-BRIDGE.md "Live-engine pads" |
| 2 | `THUNDER_LIVE_CAP2_RENDER` | `nativeRender` | n1/native-render: `thunder_live_render_snap_*`, the export on the core: `render.start` / `render.cancel` and the `render` event (section 7.4) |
| 3 | `THUNDER_LIVE_CAP2_RENDER_SEED` | `renderSeed` | n1/render-seed: `render.start` takes an optional `seed` (section 7.4); `thunder_render_opts.has_seed` / `seed` |
| 4 | `THUNDER_LIVE_CAP2_LAYERS` | (none) | layered pads: `thunder_live_pad_layers_set` / `_take`, `thunder_live_pad_layer`, for an external host of the C API; the bridges do not send it (Thunder Plus never makes a layered pad) |
| 5 | `THUNDER_LIVE_CAP2_STEM` | `stem` | the STEM track effect (type `stem`, 104) plays in the engine; the client's `NC.stemOk()`. Without it the page keeps a song with an audible STEM on its own engine (`stemNeedsPage`) |

### 7.4 The export on the core: `render.start`, `render.cancel`, `render` (n1/native-render, 11 Dec 2026)

Additive (BRIDGE_V stays 1). Replaces the section 3 draft row for `what:'song'|'stems'` (pad and phrase renders are not on the bridge: the page keeps its own). Both shells; hello `caps.nativeRender` (caps2 bit 2). The core side is live.h "OFFLINE RENDER FROM THE LIVE HOST"; the shells' job is `native/android/app/src/main/cpp/render_job.{h,cpp}` (compiled by both).

- **`render.start` (an ask), page -> shell:** `{rid, what:'song'|'stems', stems?:[1..32], names?:[mix, one per stem], bits:16|24, norm:bool, tail:bool, pdc:0|1|2, sr, name, path?}`. `rid`: the page's render id (a whole number >= 0; the events carry it; the ask's own `id` is the reply's). `stems` / `names`: RENDER STEMS only (the zip's entries in order: the mix, then each stem track; names are file names, no path separators). `norm`: normalise (the page sends `ex.norm && !mastered`). `tail`: the song has effect tails (8 s more, then the silence is trimmed). `pdc`: the page's delay compensation mode. `sr`: the export rate; a rate other than the engine's is refused (the page falls back). `name`: the file's name (Android's save dialog). `seed?` (caps2 bit 3, hello `caps.renderSeed`; n1/render-seed): the page's RENDER SEED (build 824), a whole number 0 .. 4294967295, anything else refused ("seed must be a whole number 0..4294967295"); absent or null = the render as before, exactly. It is `thunder_render_opts.has_seed` / `seed` on every pass (the mix and each stem) and reaches every sequencer of the render: the chance rolls (`SeqOpts.hasSeed` / `seed`, the JS `o.seed`) and the old random stream (`SeqOpts.seedRand`, `rbase_`: HUMAN, RND, RNL, ONE, NTH, DIR random, ARC random, the LFOs' S&H and random shapes), seeded as the JS makeSeq's `rbase` is (`(imul(seed ^ 0x5EED1E57, 2654435761) >>> 0) || 1`); a song's own SED still wins and SED 00 hands back to this stream. Same seed twice: bit-identical files. The waves worklet's VCO start phase (page `rseed`) is NOT seeded natively. `path`: desktop only, REQUIRED there: where the Save dialog said (`thunderDesktop.files.outPick`); Android ignores it (the file goes to the app's cache and then to the system save dialog, as a page download does, `WebFiles.saveFile`; `window.__tpSaveDone` tells the page how the save ended).
- **Reply:** `{ok:true, rid}` once the job runs, or `{ok:false, rid, error}` (and an `err` event): a bad field, `busy` (one render at a time), no song loaded, the engine down, the rate. The song and the pads are the ones the live host holds: the page makes sure its last edit and every pad are in (`song.load` verdict ok, `whenPads`) before it asks.
- **`render.cancel {rid?}`** (send or ask): the running job stops at its next block, deletes what it wrote and ends with `{ok:false, cancelled:true}`; an ask is answered `{ok:true}` or `{ok:false, error:'no such render'}`. Allowed while the engine is down.
- **Event `render`** (shell -> page): progress `{t:'render', rid, pass, passes, done:0..1, stage:'mix'|'stem', track}` at most 4 a second (pass 0 is the mix, then one pass per stem); the end, once: `{t:'render', rid, ok:true, bytes, frames, sr, peak, gain, files, limit, path, name}` / `{t:'render', rid, ok:false, err}` / `{t:'render', rid, ok:false, cancelled:true}`. Nothing large crosses the bridge: the shell writes the file (`<path>.part`, renamed when complete).
- **What the file holds (the page's `renderOut`):** the mix from RENDER FROM until the song is over and every voice has ended (the render handle's own end test, found at a 512-frame read block) + 0.05 s, + 8 s with `tail`; with `tail`, the silence after the last sample above max(peak x 1e-4, 1e-6) cut (50 ms kept) and the last 20 ms faded; the gain (normalise to 0.966 / peak, else 0.999 / peak above full scale) as float32 products; 16 / 24-bit PCM as the page's `wavN`; stems at the mix's length, cut and gain, in a stored zip after the mix. The render is the core's offline renderer with the live host's flags (effects, master chain, chains), the snapshot's pads; ctest `live_render` proves it equals the direct `thunder_render` C API render bit for bit; `desktop_render_session` proves the file is that render encoded as the page's.
- **Threads:** the snapshot is made on the engine's control thread (a copy of the sampler pads); the render runs on the job's own thread (never the audio thread, never the bridge's worker or the UI); events leave through the shells' 20 ms pump.

## 8. H7 additions (desktop audio and MIDI, additive)

`dev.list`, `dev.open`, `rec.arm`, `rec.start`, `rec.stop`, `take` (+ `take.chunk` events), `take.free`, `rt.reset`, `rt.snapshot`, and the `dev`, `rec`, `rec.done`, `midi.ports`, `midi.in` events are real in the desktop shell (they are no longer refused with H7). `hello.caps.midi`, `inputs`, `devices` and `rt` are truthful. Field-level detail: `H7-NOTES.md`.

## 9. The message-support table (review package 11, 28 Nov 2026)

**The rule: a new bridge message is added to both shells, or it is marked here.** `BridgeTranslator.kt` (Android) and `bridge_translator.cpp` (desktop) point to this table in their header comments; an F-review of any change to either translator, to `Bridge.kt` / `LiveBridge.kt` / `Recovery.kt` / `SongFiles.kt` (Android) or to `bridge_session.cpp` / `desktop_api.cpp` / `shell_core.cpp` (desktop) checks that the row for the message is still true.

Built from the code, not from the review, on `origin/native` at `0fc99f8`. Files read: Android `BridgeTranslator.kt`, `Bridge.kt`, `LiveBridge.kt`, `Recovery.kt`, `SongFiles.kt`, `MidiPorts.kt`; desktop `bridge_translator.cpp`, `bridge_session.cpp`, `desktop_api.cpp`, `shell_core.cpp` (plus `bridge_session.h`, `recovery_store.cpp`, `put_store.cpp`, `input_capture.cpp`, `midi_*.cpp` for limits and event names).

Cell words:

- **supported**: the message is acted on.
- **refused (reply)**: the translator answers with an `err` event `{t:'err', where:<t>, msg, fatal:false}` and, when the message carried an `id`, a `reply {id, err, ok:false, error}` (both shells, same fields). The text in brackets is the `msg`.
- **not reached**: the message never gets to code that acts on it. Where it falls through the translator's `else` / final branch it is **dropped silently**: no `err`, no `reply`, so an `ask` waits for the page's own timeout (5 s, 30 s for device opens).

In every row, "Android live" means a page that said `hello {live:true}` (`LiveBridge.liveSession`); the N0 test core is covered in its own rows.

### 9.1 Page to shell (`t`)

| `t` | Android | Desktop | Notes (drift) |
|---|---|---|---|
| `hello {live:true}` (ask) | supported (`LiveBridge.hello`, core `n2-live`, host `android`) | supported (`BridgeSession::hello`, core `h6-live`, host `desktop`) | **Reply fields differ.** Android `caps`: `files:true`, `recoveryPut:true` always, no `devices`, no `rt`, `inputs:false`; desktop: `files:false`, `recoveryPut` / `inputs` / `midi` truthful, adds `devices:true`, `rt:true`, a top-level `live:true`, and the `audio` / `input` bodies. **Failure reply differs:** Android `{v:1, err, ok:false}`, desktop `{err}` only (no `ok`, no `v`). Both advertise `maxSongBytes` 16 MiB; only desktop enforces it (see `song.load`). |
| `hello` without `live` (ask) | supported only while no live session: the N0 test core answers (`core:'n0-test'`, `files:true`). After a live session it is routed to `LiveBridge` and answers as a live hello (starts the engine; see 9.4, item 1) | supported: answered `core:'h6-desktop'`, `nativeAudio:false`, `files:false`, nothing started | There is no N0 test core on the desktop. |
| `song.load` (send, or ask) | supported; ask reply `{ok, pending, rev, reasons, warn}` | supported, same reply | Size: desktop refuses over 16 MiB (`bridge_session.cpp` `post`: err `refused: a song.load over 16 MiB (maxSongBytes)` plus an error reply); Android has no limit. `id` / `rev` are read from the last 200 characters on both (Kotlin `Regex` `[0-9]+` / `-?[0-9]+`; C++ `strtod`, so a decimal or exponent `rev` reads differently). Engine down: both answer `{ok:false, err}`. |
| `song.patch` | refused (`the live host takes the whole song: send song.load`) | refused (same text) | Same. |
| `kit.load` | supported; emits `kit` then `fit` | supported; emits `kit` then `fit` | `kit` event body is the core's JSON on Android, a fixed `snprintf` on desktop (same keys). A failed load is an `err` only, no reply, on both. |
| `kit.patch` | refused (`the live host takes the whole kit: send kit.load`) | refused (same text) | Same. |
| `put.header` + bytes | supported: header as JSON text, then a binary `ArrayBuffer` message (`LiveBridge.onBytes`) | supported: header as JSON text, then a text message `B:<base64>` | Reply is the `put.done {pid, ok, info}` event on both. Held-bytes cap 256 MiB on both. A `B:` chunk over 24 M characters is refused on desktop only. `info` / error wording differs slightly (Android names the channel: `incomplete (channel 1 has N of M floats)`; desktop `incomplete (a channel has missing floats)`; `pid was started for id X, not Y` vs `another id`). |
| `buf.use` `kind:'pad'|'var'` | supported | supported | Same rules (`vk` `g|m` plus 1 to 3 digits). |
| `buf.use` `kind:'sample'|'ir'|'wt'|'sf'` | refused (`buf.use kind 'K' is not an input of the live host`) | refused (same text) | Same; but see 9.4 item 3 for the reply id. |
| `buf.free` | supported | supported | Android refuses it while the engine is down, desktop applies it (9.4 item 4). |
| `play`, `stop`, `hold`, `loop`, `bpm`, `lead`, `perf` | supported | supported | `play` with a mode of another JSON type: Android `unknown play mode <value>`, desktop `unknown play mode`. Android's `org.json` coerces numeric strings (`"bpm":"120"` is accepted); desktop requires a JSON number (`bpm without a number`) (9.4 item 5). |
| `mix.set` | supported for `k` `vol trim pan mute solo out` | same | `k:'send'` refused on both (`mix.set send has no live call (the page folds sends into the song text)`). `tr` accepts 0..32 or `'m'` on both although the refusal text says `0..31 or 'm'`. |
| `fx.plan`, `fx.commit`, `fx.set` / `fx.param` (12-value vector), `master.config`, `chain.edit`, `pdc.set`, `pads.commit`, `pad.chop`, `engine.reset` | supported | supported | `fx.set` with the old single-parameter form refused on both with the same text. Android's `p` values and `pad.chop` slices coerce numeric strings, desktop's do not. `chain.edit` without the chains host: `rc -9 (not supported by this build)` on both. `engine.reset` failure is signalled differently (9.4 item 2). |
| `meters.want` (rate only, and the `fx` / `dyn` / `chains` / `master` / `trim` form) | supported | supported | Same rules and refusals. `trim` is read and ignored on both. (The desktop comment at `bridge_translator.cpp:203` says `chains / master / trim are read and ignored, as on Android`; that is stale: `chains` and `master` are acted on, on both.) |
| `fx.values` (send, or ask) | supported; ask reply `{ok}` / `{ok:false, busy:true, error:'busy'}` / `{ok:false, error:'rc N (...)'}` | supported, same reply bodies | Same. Engine down: both `{ok:false, error:'engine down'}`. |
| `render.start` (ask), `render.cancel` | supported (n1/native-render: `LiveBridge.renderStart`, `live_jni.cpp` `nativeRenderStart`; the file goes to the save dialog) | supported (`BridgeSession::renderStart`; the file goes to `path`) | Section 7.4. Both read the message with `renderSpecFromJson` (render_job.cpp); Android checks rid / what / name first in Kotlin. Was refused on both before 11 Dec (`renders do not go through the live host`). |
| `midi.cfg` | supported (`LiveMidi.apply`) | supported (`MidiManager::applyCfg`); with no MIDI backend an `err` `this shell has no MIDI (hello.caps.midi is false)` | Same translation (`gearDelay` clamped to -50..200 ms, whole ms; `clockIn` read as a boolean or a non-empty string). Android refuses it while the engine is down; desktop does not (9.4 item 4). |
| `lxp` | supported (changes the SongFit verdict only) | supported | Android refuses it while the engine is down; desktop does not. The Android header comment (`BridgeTranslator.kt:31`) still lists `lxp` and `fx.set` as not on the live host: stale. |
| `chains.tel` `{on: bool, track?: 0..31, rate?: 0..30}` | supported (n1/chains-readouts) | supported | The chains screen's live read-outs (`CHAINS-TELEMETRY.md`): `on` not a boolean, a `track` that is not an integer 0..31 or a `rate` that is not a number is refused (`err {where:'chains.tel'}`); a rate above 30 is clamped to 30, below 0 to 0 (as `meters.want`); a core refusal (`E_STATE` without chains, `E_BUSY`) is an `err` too. Events `chains.tel`; `hello.caps.chainsTel`. |
| `clock.follow` `{on: bool}` | supported (n1/clock-follow) | supported | Default off, re-applied at every hello. ON: the core follows the external MIDI clock (live.h section 10, `THUNDER_LIVE_CAP_CLOCK_FOLLOW`, hello `caps.clockFollow`) and the shell's MIDI reader stops sending F8 / FA / FB / FC / F2 to the page as `midi.in`. `midi.cfg clockIn` alone changes nothing but the SongFit verdict (bytes still go to the page; SongFit keeps `clock-follow` until `clock.follow` is on). Only a page that lets the native engine play the song may send it. Allowed while the engine is down (kept, applied at the next hello). |
| `link.follow` `{on: bool}` | supported (n1/link-engine) | not built (no Link on Android) | Default off, re-applied at every hello. ON: the core follows the shell's Ableton Link session (live.h section 13, `THUNDER_LIVE_CAP_LINK_FOLLOW`, hello `caps.linkFollow`, true only where the cap is set AND the shell has a Link session): a `play` is booked on Link's bar at Link's tempo, tempo changes and drift are followed, start/stop sync both ways (docs/port/LINK-FOLLOW-NOTES.md). Only a page that lets the native engine play the song with Link on may send it. Allowed while the engine is down (kept, applied at the next hello). |
| `note.on` `{track, pad, note?, vel?, pan?, col?, flags?, at?}`, `note.off` `{track, cols?, at?}` | supported (n1/note-on-bridge) | supported | Hand-played notes through the core (`thunder_live_note_on` / `note_off`, hello `caps.noteOn`). No reply; a bad field or a core refusal is an `err` event. Schema, defaults and the when-to-send rules: `NOTE-ON-BRIDGE.md`. |
| `link.set` | refused (`Link is not on the live host`) | refused (same text) | Same. |
| `dev.list`, `dev.open` (ask) | refused (`audio devices are the shell's own (H1c)`) | supported (`devList`, `devOpen`; `dev.open` ask timeout 30 s on the page side) | Deliberate (H7, section 8): desktop only. |
| `rec.arm`, `rec.start`, `rec.stop` (ask) | refused (`recording is not on the live host`) | supported; with no input device an error reply `this shell has no audio input (hello.caps.inputs is false)` | Deliberate (H7). |
| `take`, `take.free` | **not reached** (not in the translator's refusal list: dropped silently) | supported (`takeFetch`: `take.chunk` events then the reply; 64 MiB per call) | Drift: Android refuses `rec.*` with a reply but ignores `take*` without one. Harmless while `caps.inputs` is false. |
| `rt.reset`, `rt.snapshot` (ask) | **not reached** (dropped silently; no `rt` cap) | supported | Android's logger arrives as the N0 `rtlog` event instead (9.2). |
| `recovery.put` (send) | supported (`Recovery.handle`, outside the translator, in any mode; over 24 M characters or not a string: ignored) | supported (translator + `RecoveryStore`; the same limit: ignored) | No reply on both. |
| `recovery.get`, `recovery.drop` (ask) | supported; `get` reply `{ok, title, time, file, source:'put'|'song.load', text}` | supported; `get` reply `{ok, ...}` from `RecoveryStore::getBody`, or `{ok:false, error:'there is no recovery copy'}` | Android also keeps the last `song.load` as a second source (`source:'song.load'`, written on swipe-away); desktop keeps only the page's `put`. |
| `file.ready`, `file.folders`, `file.pick`, `file.forget`, `file.list`, `file.open`, `file.read`, `file.save`, `file.saveAs` | supported (`SongFiles.kt`, in every mode: live, N0, no engine) | **not reached** (dropped silently). The desktop page uses `D:` envelopes instead (next row); `hello.caps.files` is `false` | Deliberate: different file model (SAF tree vs. native dialogs). **Note (30 Nov): the Android page does not send `file.*` today either**; its Open / Save / export use the browser paths (`<input type=file>`, `<a download>` on a `blob:` URL), which the shell now serves itself with `WebFiles.kt` (system picker through `onShowFileChooser`; blob downloads through a `DownloadListener` and a chunk receiver, then `ACTION_CREATE_DOCUMENT`): N2-NOTES "Open and Save in the WebView". |
| `D:<json>` (`thunder:file-open`, `file-read`, `file-save`, `file-saveas`, `out-pick`, `out-write`, `out-show`, `link-*`, `io-*`, `natural-scroll`, `upd-*`, `page-ready`, `close-ack`, `close-reply`, `playing`, `reload`) | **not reached** (the Android page has no `D:` path) | supported (`DesktopApi::handle`; replies `dreply`, pushes `dpush`); `link-*` are real (n1/desktop-link; `false` / `0` in a shell without the Link SDK), `io-*` answer `ok:false` | Desktop only. |
| `S:<json>` (selftest verdict) | not reached | supported only under `--selftest`; ignored otherwise | Desktop only. |
| `open`, `close`, `info`, and the N0 test core's `play` / `stop` / ... without a live session | supported (`ThunderHost.command`, N0 test core) | **not reached** (`Translation::kIgnored`; no N0 test core) | Deliberate. |
| `dev.fallback` | not reached | supported as an internal message (the hot-plug watcher posts it; a page can too: harmless, it acts only on a device that is really gone) | Desktop only. |
| a type the shell does not know | not reached: `Ignored`, logged (`Log.i`), no `err`, no reply | not reached: `kIgnored`, no log, no `err`, no reply | CORE-BRIDGE section 2 says "ignored and logged once": Android logs every one, desktop logs none. |
| not JSON (any known type) | refused (`the message is not JSON`) | refused (same text) | Same. |
| over the size limit | no limit | refused: `refused: a message over 64 MiB`, `a song.load over 16 MiB (maxSongBytes)`, `a put chunk over 24 M characters`, `the shell's message queue is full` (`err` plus an error reply for an ask); `shell_core.cpp`: `a message over 720 MiB` | Drift: desktop bounds everything, Android bounds only the `PutStore` (256 MiB). |

### 9.2 Shell to page (events and replies)

| `t` | Android | Desktop | Notes (drift) |
|---|---|---|---|
| `reply` | supported (`LiveBridge.reply`, `Recovery`, `SongFiles`) | supported (`BridgeSession::reply`) | Both: `{t:'reply', id, ...}`, only when `id >= 0`. |
| `err` | supported | supported | Same shape. Desktop's engine-restart failure is `fatal:true` (C-2); Android's is `fatal:false` (9.4 item 2). |
| `engine` `{up, sr}` | supported (`engineReset`; `{up:false}` on a failed stream reopen) | supported (`rebuild`); on failure `{up:false, error}` | Android's failed restart sends no `engine` event with an `error`. |
| `fit`, `kit`, `clock` (with `load`), and the other events the core drains (`pos`, `song`, `midi.in`, ...) | supported (pump every 20 ms) | supported (pump every 20 ms) | Same; `clock` gets `,"load":x.xxx` added by the shell on both. Desktop sends one batched `emit` per drain, Android one per line. |
| `render` | supported (`LiveBridge.renderPump`, polled with the engine's events) | supported (`BridgeSession::pump`) | Section 7.4. Sent while the engine is down too (the job does not need it). |
| `put.done` | supported | supported | Same shape. |
| `device` `{reason, stopped}` | supported: `noisy`, `focus` (`resume`), `stream` (`LiveSession.kt`) | `stream` only (the lost-output fallback) | Audio focus and the noisy broadcast are Android concepts. |
| `dev` `{kind: lost / changed / reopened, ...}` | not reached | supported (`devEvents`, `devWatch`, `devFallback`) | Desktop only (H7). |
| `midi.ports` | supported (`MidiPorts.publishPorts`) | supported (`MidiRegistry`) | Same event, built by two implementations (`MidiModel.kt` / `midi_registry.cpp`). |
| `midi.in` | supported (native `midi_in.cpp`) | supported (`MidiManager` reader thread) | Same. |
| `rec`, `rec.done`, `take.chunk` | not reached (no input) | supported (`input_capture.cpp`, `closeInputKeepTake`, `takeFetch`) | Desktop only (H7). |
| `recovery` (after `hello`) | supported with the real `title`, `time`, `file` | supported with `title:''`, `file:null` always (`recovery_store.cpp:60`) | Drift: the desktop page cannot show a title for the recovery copy. |
| `caps` (at port attach) | supported (`Bridge.doAttach`: `arrayBuffer`, model, webview, `running`) | not reached | Android test-harness event. |
| `rtlog` | supported (N0 test core only, `ThunderHost.kt:104`) | not reached (`rt.snapshot` and the `--a5-log` file instead) | |
| `file.opened`, `file.done` | supported (`SongFiles`; `file.done` from the N0 base64 `put` path in `Bridge.kt`) | not reached (`dpush` `thunder:open-path` instead) | |
| `dreply`, `dpush` | not reached | supported (`DesktopApi`) | Desktop only. |

### 9.3 Where the review's section 7.1 table is wrong

Section 7.1, row 1 says the desktop translator adds `dev.list`, `dev.open`, `rec.*`, `take*`, `rt.reset`, `rt.snapshot` and `recovery.*`, and that Android adds `midi.cfg`, `lxp` and `file.*`. Corrections from the code:

- **`midi.cfg` and `lxp` are in both translators** (`BridgeTranslator.kt:142`, `:170`; `bridge_translator.cpp` `t == "lxp"`, `t == "midi.cfg"`). Only `file.*` is Android-only.
- **`recovery.*` is on both shells.** Android handles it in `Recovery.kt` (called from `Bridge.kt` before the live check), desktop in its translator; the review notes the first part but lists it as a desktop addition.
- The Android shell does not just lack `dev.*` and `rec.*`: it **refuses** them with a reply, whereas it silently ignores `take`, `take.free`, `rt.reset` and `rt.snapshot`. "Adds" hides that difference.
- `desktop_api.cpp` (the `D:` channels) and `thunder:file-*` have no row in 7.1; they are the desktop's counterpart of `file.*`.

### 9.4 Drift that may be a bug (not changed in this package)

1. **FIXED (follow-up PR, 28 Nov): a non-live `hello` during a live session now ends the session and gets the N0 answer (`Bridge.kt`).** Was: **Android: `hello` without `live` after a live session starts the live engine.** `Bridge.kt:105` sends every message to `LiveBridge` while `liveSession` is true, so the `"hello"` branch at `Bridge.kt:108` (which calls `endSession()` and answers as the N0 core) can only run when `liveSession` is already false; the `endSession()` there is dead. The page gets a full live reply, `LiveBridge.kt:158` sets `session = false`, and `flag = false` (`:164`) while the pump starts (`:165`). Desktop answers without starting anything (`bridge_session.cpp:228`).
2. **`engine.reset` that cannot restart:** desktop emits `engine {up:false, error}` and a `fatal:true` err (`bridge_session.cpp:302`); Android emits only `engine {up:false}` first and then a non-fatal err (`LiveBridge.kt:195`, `:200`), so the page has no definite "down for good" signal.
3. **FIXED (follow-up PR, 28 Nov): `buf.use` / `buf.free` refusals are `err` events with no reply, on both shells.** Was: **A refused `buf.use` replies with the buffer id.** `id` is read as the reply id for every message (`BridgeTranslator.kt:124`, `bridge_translator.cpp:103`), but on `buf.use` it is the buffer's id; a refusal (kind `sample` / `ir` / `wt` / `sf`, a missing `pad`, a `var` without `vk`) sends `reply {id:<bufferId>, ok:false}`, which can settle an unrelated pending ask with the same number. Same on both shells.
4. **Engine-down guard exempts different messages.** Android exempts only `Hello` and `EngineReset` (`LiveBridge.kt:69`), so `buf.free`, `lxp` and `midi.cfg` are refused with the engine-down error. Desktop also exempts `BufFree`, `Lxp`, `MidiCfg`, `Dev*`, `Rec*`, `Take*`, `Rt*` and `Recovery*` (`bridge_session.cpp:121`) and applies them. (Android's `recovery.*` is outside the guard by routing.)
5. **Numeric strings.** `org.json` coerces `"120"` to a number in `optDouble` / `optInt` (`BridgeTranslator.kt:166`, `:183`, and the `num` helper); the desktop translator requires a JSON number. The same page message can be accepted on Android and refused on desktop.
6. **FIXED (follow-up PR, 28 Nov): Android refuses a `song.load` over 16 MiB too (`LiveBridge.kt`, same words and reply).** Was: **`song.load` size:** both shells tell the page `maxSongBytes` 16 MiB; only desktop enforces it (`bridge_session.cpp` `post`).
7. **Stale header comments:** `BridgeTranslator.kt:31-32` lists `lxp` and `fx.set` as unsupported, `bridge_translator.cpp:203` says `chains / master / trim are read and ignored`. Both are wrong (comment only).
