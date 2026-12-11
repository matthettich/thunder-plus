# Chains telemetry: the chains screen's live read-outs in a native run (n1/chains-readouts, 11 Dec 2026)

PARITY-AUDIT section 10, row "Chains screen live read-outs" and item 13 (second half). This is the core and bridge side (the page client is a later beta PR). It carries what the page's chains worklet
reports with `telemetry` on (`chains/chains-worklet.js`, `ChainsEngine.telemetry()`, line 6416): the modulated slider values (`mods`), the Meter / Limiter / dynamics displays (`shows`), the jack meters
(`jacks`) and the bypass lights (`byp`). `peaks` / `peaksIn` already come from `ch.lvl` (M3) and `load` is the page's own (below). NEEDS FABLE REVIEW: it touches the audio thread.

## 1. What the page does today (the shapes to match)

`chNativeFeed()` (`index.html` ~37450) calls `chApi().meters({ peaks, peaksIn })`. The web path (`idleTick`, ~37460-37486) calls
`api.meters({ peaks, peaksIn, load, mods, shows, jacks, byp })`, where each of the four comes from the worklets' `telemetry()` posts (every 12 blocks, about 31 a second at 48 kHz; the page draws at 16 a second):

| key | worklet shape | meaning |
|---|---|---|
| `mods` | `[[moduleId, paramName, value], ...]` | the live value of each parameter that a cable modulates (`io.pm[k]`: the slider plus the cable's value across the slider's range, clamped, stepped) |
| `shows` | `[[moduleId, [values...]], ...]` | what `def.show(st)` returns: the Meter's `[VU L dB, VU R dB, peak L dB, peak R dB]`, the Limiter's `[gain reduction dB, level in dB, peak out dB]`, the dynamics modules' `[reduction, level in, peak out]` |
| `jacks` | `[[moduleId, 'in' or 'out', port, peak], ...]` | the loudest sample on each output and each PATCHED input since the last report; only those over 1e-4; peak held to 4 and rounded to 0.001; a module whose Source (`sck`) is a send or a track also reports an `'in'` jack called `scbus` |
| `byp` | `[moduleId, ...]` | the modules passing their dry sound now (own `_byp` or a BYP switch) |
| `load` | number | not in the native record: the page reads the CPU load itself (`globalCpuValue()` -> `ncCpu()`), so `chNativeFeed` should pass `load: globalCpuValue()` as the web path does |

The page merges across the track engines: `mods` and `shows` from the FIRST engine that has each module, `jacks` the loudest reading of each jack across the engines, `byp` the union. The native core does
the same merge itself (below), so the page gets one list.

## 2. The message (page -> shell, `send`, no reply)

`chains.tel {on, track?, rate?}`

- `on`: boolean, required. `true` starts (or changes) the watching, `false` stops it.
- `track`: integer 0..31, optional. Absent (or null): every track that has a chains node, merged as the page does. A track number: that track's node alone (what a chains screen focused on one track wants; the
  page's `chNativeWant` track set is for the level bars and is separate). A track with no node gives no events.
- `rate`: number, optional. Events per second. 0 or absent: 16 (the page's draw rate). Above 30 is clamped to 30 and below 0 to 0 (as `meters.want`); a rate under 1 is taken as 1. Paced in whole 128-frame quanta
  against the engine frame, as `ch.lvl`: at 48 kHz 16 a second is 15.6 measured.

A refused message (`on` not a boolean, `track` not an integer 0..31, `rate` not a number) changes nothing and answers with an `err` event `{where:'chains.tel', msg}`. A core refusal (a build without
chains, `E_STATE`; the command ring full, `E_BUSY`) is an `err` too, `{where:'chains.tel', msg:'rc N (...)'}`: on `E_BUSY` the page sends again at its next tick. A re-sent identical message is a no-op in the
core (the pacing and the running jack peaks go on), so the page may send its state on every change of screen or track without a restart. A change of `track` or `rate` is a new watching (the pacing starts over: the first frame comes at
the next quantum; a node that was not watched before counts its jack peaks from silence). Leaving the chains screen: send `{on:false}`; with nothing watched the cost is zero (below).

`hello.caps.chainsTel` (boolean) says the shell has it (core `THUNDER_LIVE_CAP_CHAINS_TEL`, bit 29 of `liveCaps`). Without it the page keeps its present `peaks` / `peaksIn` only feed.

Both shells map it: Android `BridgeTranslator.kt` (`LiveCall.ChainsTel`) -> `LiveBridge.kt` -> `LiveNative.nativeChainsTel` -> `live_jni.cpp` -> `thunder_live_chains_tel`; desktop `bridge_translator.cpp`
(`Op::ChainsTel`) -> `bridge_session.cpp` -> `thunder_live_chains_tel`. (CORE-BRIDGE section 9 has the row.)

## 3. The event (shell -> page)

`chains.tel`, one per frame, not critical (a slow page loses the oldest, the next one replaces it; `seq` shows the gap):

```
{"t":"chains.tel","seq":12,"tr":-1,"nodes":2,"dropped":0,"mismatch":0,
 "mods":[["u1","gain",-1.5999998]],
 "shows":[["m1",[-11.2,-12.9,-3.54,-12.06]],["l1",[0,-3.54,-3.55]]],
 "jacks":[["i1","out","out",0.8],["i1","out","outR",0.3],["m1","in","in",0.832]],
 "byp":["b1"]}
```

- `seq`: the frames of this watching, from 1. `tr`: the `track` asked for (-1: every node). `nodes`: how many nodes' readings are in it. `dropped`: entries left out for want of room (limits below). `mismatch`: nodes skipped
  because their patch differed from the first node's (a patch swap in flight; it clears itself at the next frame).
- `mods`, `shows`, `jacks`, `byp` are the worklet's shapes above, ready for `api.meters({ peaks, peaksIn, load, mods, shows, jacks, byp })`. Module ids are the patch's own strings. An empty list is `[]`: **a key
  that is present and empty means "none now"** (the page's `mods` / `shows` / `jacks` / `byp` are replaced by each frame, as on the web); the page should treat a frame older than 500 ms as the web does
  (`modsT > fresh`) and show nothing.
- Values are finite numbers: a non-finite value is written as 0. `mods` values are doubles (17 digits), `shows` and `jacks` floats (9 digits).
- Order: `mods` and `shows` and `byp` in patch order, `mods` within a module in parameter order (the worklet's is cable order: the page keys by id and name, so it does not matter); `jacks`: per module its outputs
  in port order, then its patched inputs in port order, then `scbus`.

### Feeding `chNativeFeed` (the page PR)

```js
// on chains.tel: ncChTel = {mods, shows, jacks, byp, t: performance.now()}
// chNativeFeed(): ... const f = ncChTel && now - ncChTel.t <= 500 ? ncChTel : null;
//   api.meters({ peaks:out, peaksIn:inp, load:globalCpuValue(), mods: f ? f.mods : [], shows: f ? f.shows : [], jacks: f ? f.jacks : [], byp: f ? f.byp : [] });
// chNativeWant()'s tick also sends {t:'chains.tel', on:true} while view === 'chains' (and {on:false} when it leaves), one send per change.
```

## 4. The core (`live.h` section 11)

```
int thunder_live_chains_tel(thunder_live* L, int on, int track /* -1 or 0..31 */, double rate_hz /* 0 (16) .. 30 */);       // CONTROL
int thunder_live_chains_tel_poll(thunder_live* L, thunder_live_chtel_frame* out);                                              // CONSUMER (the thread that polls)
```

`E_STATE` without `F_CHAINS`; `E_ARG` for `on` not 0 / 1, `track` outside -1..31, `rate_hz` NaN, negative or above 30; `E_BUSY` when the command ring is full (nothing changed). The poll needs
`out->size == sizeof(thunder_live_chtel_frame)` (about 77 KB since n1/chains-scope (60 KB before): the poller allocates it once; `E_ARG` otherwise) and returns 1 with the newest unread frame, 0 for none. A frame made for an earlier watching is never
handed out; a frame the reader did not take in time is replaced by the next (`seq` gap). The frame holds a module table (`mods[]`: id and `flags` bit 0 = bypassed) and entries that point into it by index
(`pars[]`, `shows[]`, `jacks[]`; and since n1/chains-scope `scopes[]`, the Scope pictures, section 4); the shells turn it into the JSON of section 3 (`chainsTelToJson`, `live_events.cpp`, shared by Android and the desktop shell).

Limits per frame (an entry past one is left out and counted in `dropped`): 512 modules (a patch has up to 1024: later ones are not reported; a module id of 40 bytes or more is not reported), 256 modulated parameters,
64 displays of up to 10 values (8 until n1/chains-show: Life's display is 10), 1024 jack readings. A patch with a module past the first 512, or whose jack places pass 16384, has no jack meters for the later modules.

### What the audio thread does (REVIEW THIS)

1. `ChainsEngine::sizeTel` (control thread, in `preparePatch` / `addModule` / `removeModule`) gives every module a place in `PatchImpl::tpk` for its jack peaks (outs, patched ins, `scbus`) and finds its `sck` / `sc`. The only
   allocation; the patch carries it, so a swapped-in patch is already sized.
2. `LiveHost::applyChainsTel` (step 1, a new `LiveCmdType::ChainsTel`): `ChainsHost::telWatch(on, track)` sets each watched node's `ChainsEngine::setTelRt` (an `atomic<bool>`, relaxed). A node a later `commit()` brings
   in is watched too. **A watched node uses the page's telemetry run list** (`actTel`: the Sidechain Ins and probes run although no cable leads them to a Chain Out), exactly as the worklet's `telemetryOn === true`
   does. That changes which modules run, never the output of the track (the test compares the audio bit for bit watched and not).
3. `ChainsEngine::render`: only while watched, after each module's run (and after its bypass crossfade), `telJacks` takes the loudest sample of each out port, each patched in port, and (not in the bypass branch, as the
   worklet) the Source bus, into `tpk`: plain loops over what the module already holds. **Unwatched this is one relaxed atomic load per block and one branch per module.**
4. `LiveHost::postChainsTel` (step 9, after `postChainsMeters`): at most once per `1 / rate` seconds `ChainsHost::telCollect` fills the back frame of a triple buffer (`ChainsTelBank`, made with the host when `F_CHAINS`,
   about 300 KB since n1/chains-scope), reading each watched node in track order: bypass flags, the modulated parameters of a module this node RAN (`Slot::p == pm`, `inMo`), `Module::show()` of every module with a display (and `Module::picture()` of a Scope, section 4; its
   accumulators start over, as the worklet's), and the jack peaks, which are merged by maximum into a scratch (`TelMerge::dense`) and reset. `telEnd` then writes the jack entries. The frame is published with one
   exchange; the consumer takes the middle frame, wait-free both ways (the pattern of `FxTelSub`).
5. Merge rule over nodes (track -1): the first node read gives the module table; a later node adds only if its patch has the same modules in the same order (the nodes of a host share one document), else it is
   skipped and counted in `mismatch`. `mods` and `shows` come from the first node that ran the module, `jacks` are the maximum, `byp` the union. A module that a node does not run (its run list) contributes no
   `mods` / `shows` from that node, as the worklet's `io` does not exist for it.

No allocation, no lock, no I/O, no log on the audio thread: `live_chtel_alloc` counts malloc / calloc / realloc / free / operator new over 400 quanta with 30 frames a second, and over the edges (a new watching, another track, off).

### Shows: which modules have a display natively

The worklet's `show` exists for 19 module types (the …chains-only ones and the shared block). Native `Module::show()` gives the same values in the same shape for every one but the Scope:

| module | values (the worklet's `show`) | starts over at each read |
|---|---|---|
| `meter` | [VU L dB, VU R dB, peak L dB, peak R dB] | the peaks |
| `limiter` | [gain reduction dB, level in dB, peak out dB] | yes |
| `compressor`, `buscomp`, `glue` | [-reduction dB, detector dB, peak out dB] | yes |
| `ngate` | [reduction dB, level dB, peak out dB] | yes |
| `mixer`, `smixer`, `scout` | [peak dB] (OUT METER; -120 below 1e-5; Stereo mixer: the louder side; Sidechain Out: what it sends) | yes |
| `scin` | [peak dB of its Source, the envelope's highest 0..1] | yes |
| `sccomp` | [linDb(lowest gain), linDb(highest envelope), linDb(peak out)] | yes |
| `comp` (Pressure), `transient`, `ott` | [0, peak in dB, peak out dB] (`withLevels`: a sample of 8 or more is not counted) | yes |
| `expr` | [error code, its place in the text] (0, 0: it compiles) | no |
| `morph` | [frame size in use (0 before the first block), Freeze 0 / 1 / 2] | no |
| `blipdrum` | per voice max(hit, the voice's envelope while on, at most 1): 8 values 0..1 (hit: 1 at a trigger, x 0.9 a block) | no |
| `life` | [playhead column, generation, the 8 rows of the grid as bit masks] (10 values) | no |

Each is an override in the module and nothing else (n1/chains-show): the values are accumulated beside the output, which is unchanged (`live_chtel` compares the audio bit for bit watched and not, on a patch with all of them),
and `ChainsEngine::telCollect` reads them as before. The display limit per module went from 8 to 10 values for Life (`THUNDER_LIVE_CHTEL_SHOWV`).

**The Scope (n1/chains-scope, 11 Dec; NEEDS FABLE REVIEW).** Its `show` is a picture of 515 numbers: [sweep number, B patched (1 / 0), then lowA, highA, lowB, highB for 128 columns, then the Time the
sweep was taken at], each column value rounded to 0.001 (not finite or outside +-1e6: 0). It does not fit a display entry, so:

- **The module.** `wmods.cpp` `Scope::process` is the worklet's `process` line for line (Free / Rising / Gate triggers, the two-sweep timeout, a Time change dropping the sweep under way, Freeze, B patched or not), into two
  fixed 512-float pictures in the object (the JS's back / front Float32Arrays). It writes no output (a probe: it runs only in the telemetry run list, as before). `Module::picture(&seq, &hasB, &shown)` (new virtual,
  `modfx.h`) hands the last whole sweep; `show()` stays 0, so a Scope has no display entry.
- **The frame.** `thunder_live_chtel_frame` has, after `jacks`, `n_scopes` and `scopes[THUNDER_LIVE_CHTEL_SCOPES = 8]` of `thunder_live_chtel_scope {mod, has_b, seq, shown, v[512]}` (2064 bytes each; the raw floats,
  rounding is the JSON's). The frame grew from 60208 to 76728 bytes: the struct is not extensible in place, so a poller built against the old header gets `E_ARG` from the size check (both shells allocate
  `sizeof`, so they only need a rebuild). No cap bit: `chainsTel` (bit 29) already says the event exists, and the page needs no way to tell a build with pictures from one without (it just gets no Scope entry).
- **When a picture is sent.** `telCollect` (audio thread, at the frame rate) copies a Scope's picture (from the first node that ran it) only when its sweep number differs from the one last sent for that module, at the
  first frame of a new watching (`TelMerge::gen`), or every `kTelPicRefresh` = 16 frames (about one a second: a frame the reader missed, a page that drew its screen anew). Otherwise nothing: a Scope that is frozen
  or sweeping slower than the frame rate costs nothing. Past 8 pictures in a frame, `dropped` counts them. The dedupe state is three words on the module's `ModNode` (`tPicGen`, `tPicSeq`, `tPicAt`).
- **The event.** `chainsTelToJson` appends each picture to `shows` (after the other displays) as `[id, [seq, hasB, v0 .. v511, shown]]`: each value as the worklet's `Math.round(v * 1000) / 1000` printed as
  `JSON.stringify` prints it (`-0` as 0), `shown` in its shortest exact digits (0.02). That is the worklet's `show()` exactly, so the page's `paintShows` draws it unchanged (it redraws a Scope only when `v[0]`, the
  sweep number, changed, and a frame without the Scope's entry leaves its picture as it is). **The page needs no change** beyond the planned page client that passes `chains.tel`'s `shows` to `api.meters`.
  A picture is about 1.5 to 3.5 KB of JSON; with a fast sweep (every frame new) that is up to about 56 KB a second per Scope at 16 frames a second, as the worklet posts.
- **Tests.** `live_chtel` (6): the native Scope driven directly with a known signal (integer arithmetic over the sample number: the same in Node and C++) through a scenario of every trigger mode, a Time change,
  B patched and not, Freeze, blocks of 1 to 128 frames: at 10 checkpoints every one of the 515 values equals the real worklet's `show()` (`native/tools/scope-dump.mjs` writes `native/tests/golden/scope_golden.inc`;
  `--check` compares). `live_chtel` (5): in the show patch, a Free Scope gives a picture in every frame with a rising sweep number, B patched, Time 0.02 (seq 0 before the first sweep: Time 0, as the worklet), low <=
  high in every column; a Scope frozen from the start gives its empty picture at frame 1 and every 16 frames only; the audio is bit-equal watched or not. `live_chtel_alloc` runs that patch (0 allocator calls).
  `android_live_events`: the picture's JSON against the string Node gives for the same values (rounding halves, -0, NaN, outside +-1e6, 0.9996 -> 1).

## 5. Tests

- `live_chtel` (`native/tests/test_live_chtel.cpp`): the layout; the calls and their errors; the values against a known patch (a Utility whose gain is modulated by a Const, the Meter's and Limiter's displays, the
  jack peaks of a known input, the bypassed module); off gives no frames; a frame of an earlier watching is not handed out; the audio is bit-equal watched or not; the merge over two nodes against one node; a
  track with no node; the rate. Section (5) (n1/chains-show): a patch with every other display module (mixer, smixer, scin, sccomp, scout, comp, transient, ott, morph, expr with a good and a bad text,
  blipdrum driven by life): each display's length and values against the worklet's `show`, and the audio bit-equal watched or not.
- `live_chtel_alloc` runs that patch too.
- `live_chtel_alloc`: no allocator call on the audio path while watched and across the edges (Linux / glibc, not under a sanitizer: skipped elsewhere).
- n1/chains-scope: `live_chtel` (6) the Scope's picture against the worklet's `show()` value for value, (5) the pictures in the live frames (section 4, "The Scope").
- `android_live_events` (`chains.tel` JSON), desktop `test_translator` and `test_session` (the message, the caps bit, events end to end through the shell session), Kotlin `BridgeTranslatorTest.chainsTelWatching`.
- Sanitizer (ASan / UBSan) run of `live_chtel` and the chains tests: see the PR.

## 6. Known gaps

- `load` (page-side); the worklet's `quality` / `nanScrubs` / `buses` fields of `telemetry()` (not used by the page's meters call).
- A frame is made only while some watched node exists; a chains screen with no CHN track gets no events (the page shows nothing, as on the web with no node).
- `mods` order within a module is parameter order, not cable order.
