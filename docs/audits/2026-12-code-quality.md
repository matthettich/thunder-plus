# Code-quality review, December 2026

**Date:** 21 Dec 2026. **Branches:** `beta` at build 857 (web app), `native` at 28a4561 (native port).
**Scope:** the web app (`index.html`, `core/`, the client, the master and chip worklets), `chains/`, `waves/`, `native/` (core and shells).
**This is a report. Nothing was refactored.** The owner picks which stages to do (section 6).

**How it was made.** Eight read-only sweeps by cheaper agents (index.html in thirds; core + client + desktop shell + tools; chains; waves; native core; native shells), each asked for file, line, impact and risk. The lead then judged the four boundaries the owner named and ranked the result. The sweeps read in targeted blocks, not every line: a finding marked "by reading" was traced in the code but not run. Line numbers are for the commits above and will drift.

**Not repeated here.** `2026-11-27-code-review.md` (one global scope, one-line style, empty catches, silent failures), `2026-12-04-code-review.md` (on `native` and `main` only: CI that cannot fail, the desktop shell's security, the stale `stable/` copy, tests that never run the code), `2026-11-13-waves-chains-ux.md` (the editor is kept twice: taken further in B3 below), and the "not done" list of the 18 Dec review in HANDOVER. Where one of those is still the root of a finding, it is named.

Impact = how much it slows or endangers future work. Risk = the risk of fixing it. Size: S (hours), M (a day or two), L (several days, staged).

---

## 1. The short version

The code works and is well tested for what it does today. What costs time is that **the same rule lives in several places with no single owner**, so each new feature is written two to five times and the copies drift. The five that matter most:

1. **The modular patch has no owner.** The …chains / …waves patch format, its edit operations and its graph rules are implemented in the editor, the engine, the host page (twice) and the native core. The editor is kept twice by hand (about 88% identical). One module is defined in 8 to 15 places. This is the main obstacle to macros and to any larger modular system (B1 to B4).
2. **The song has no edit API and its view state is mixed into the cursor.** Arrange, Song, generators and paste write `S.song` / `S.phrases` directly and each remembers the rules itself. This is the main obstacle to a left-to-right song view (D1 to D3).
3. **Playing a song is written three times** (page sequencer, audio-thread core, native), and the voice logic twice by hand on the web (A1, A2, C1).
4. **Two branches carry two versions of the shipped page**, and four hand-kept file lists decide what each app ships (C2, C3).
5. **Most tests pin source text**, so any rename or move fails hundreds of tests with no behaviour change. This multiplies the cost of every fix above (T1).

Section 5 lists real bugs found in passing. They are not fixed here.

---

## 2. The four boundaries

### A. Audio thread vs UI

**A1. The page player and the audio-thread core are two hand-written copies of the same voice logic.** HIGH / risk HIGH / L.
`index.html:26154-26954` (`makePlayer`, one closure of about 825 lines: routing, buses, latency compensation, four live-node families, voices, SoundFont voices, FX routing) against `core/core-processor.js:435-756` (`POLY`, `relTc`, `live1`, `kill`, `pitchMods`, `modVoice`, `polyVox` / `polyPs`, `startNote`, `sfNote`). The sequencer is generated (`makeSeq` to `core/seq-core.js`); the player is not. Voice takeover / choke rules alone are written in five places (`startNote` twice, `sfNote`, `coreTake`, `polyVox` / `polyPs`). The goldens compare sequencer rows, not sampler audio, so nothing checks the two agree.
*Direction:* move only the pure rules (note allocation, mono takeover and choke, SoundFont zone maths) into functions `tools/make-core.mjs` copies, as it already does for `sfPick` / `sfVoice`. Do not merge the two players.

**A2. The core's override hooks are an undocumented contract copied by hand into nine processors.** HIGH / risk MED-HIGH / M.
`globalThis.__tcNodes / __tcOv / __tcPost`, `__ov`, `__q`, `__wl`, keys `'fx:t'`, `'chn:t'`, `t:pad:kind[:j]`. The register / dispose / apply code is repeated in `index.html:23508, 27417, 27502, 27583`, `chains-worklet.js:6574-6618`, `waves-worklet.js:6321-6340`, `pump-synth-worklet.js:88`, `chiplive/chip-live-worklet.js`. A new live engine learns it by imitation; a fix to one copy misses the others (the 18 Dec review fixed two such cases).
*Direction:* one generated block (as `make-fx-cores.mjs` does) plus a short written contract. Worklets cannot import, so generation is the tool.

**A3. Three live worklet sources and four live-node factories repeat their scaffolding.** MED / risk MED / S-M.
`BASS_PROC` 27396, `VOX_PROC` 27480, `XPROC` 27563 each carry the engine-target code; `bassNode` 26317, `psNode` 26346, `wlNode` 26367, `clNode` 26388 each build node, gain, panner, load smoothing and failure handlers. The chip live engine (build 852) was the fourth copy.

**A4. The UI reads and writes player internals.** MED-HIGH / risk MED / M.
`rt.pl.buses[t]` is read all over the page (30529, 35247, 35908, 36312, 37645, 40051-40350); `frame` stores meter state on the audio bus objects (`b.lv`, `b.ipk` ...) and switches between analysers and the native record inline; the CPU panel loops the buses four times reading `b.chn.mods / shows / jacks / byp`. Each of these needs a native twin today.
*Direction:* `meters()` and `busInfo(t)` accessors with one implementation per engine.

**A5. Pad render state is about 13 parallel arrays with hand-written invalidation.** HIGH / risk MED-HIGH / M.
`cache`, `dirty`, `bufs`, `pend`, `padRev`, `playing`, `playOnRender`, `audWait`, `heldLive`, `synHeld`, `padSrcs`, `hits` (around `index.html:10150-10330`); `setSlots` 11067 clears two of them, `hushPad` 10563 another four. There is also no single "pad edited" path: `changed()` 10683 does mark / undo / push / render / save / audition and other callers hand-roll subsets (`updChoke`, `vName`, direct `kit.voices[x] =` at six sites). Start with `invalidatePad(i)` (S, low risk).

**A6. Lint and drift checks skip the hand-written audio code.** MED / risk LOW / S.
`tools/lint.mjs` covers the page's inline scripts, the desktop shell, `sw.js` and the client, but not `core/core-processor.js`, `chiplive/`, `master-worklet.js` or the chains / waves / pump worklets. A misspelled name there is found on the audio thread at run time. Related: nine DSP cores are hand-copied between `index.html` and the worklets, only four are generated, and two have already drifted (B5).

**A7. Native: at least six ways to hand data between the audio thread and the rest.** HIGH / risk HIGH / M for a first step.
SPSC rings (`rt/spsc.h`, about a dozen in `live_host.h`), snapshot slots (`rt/snap.h`), hand-rolled triple buffers, the remake state machine in the chains engine, plain atomics, and test seams. Each has its own memory-order argument to re-review. `LiveHost` (2,994-line .cpp, 740-line header) holds members of all three thread roles in one private section, with ownership stated by comment only (N1).

### B. …chains / …waves vs the host

**B1. Module definition is spread over 8 to 15 places.** HIGH / risk HIGH / L.
For one shared module (example `autopan`): DSP definition and registry (`chains-worklet.js:5747, 5890`), the editor's definition with params typed a second time (`chains/index.html:1341`), family, palette, category colour, use text, presets, optional width / summary / hint tables; then the sync script, `?v=` in three files, and natively the generator, the C++ DSP, the memory table and goldens. Params equality between editor and engine is tested for some families only. Evidence of drift: 20 …waves modules carry `scope: mono` in the editor while the DSP says `poly` (the engine ignores the editor's value).
*Direction:* one descriptor per module (ports, params, UI, text, family, scope) that worklet, editor and the native generator all read.

**B2. The patch's edit rules and graph rules are re-implemented outside the engine.** HIGH / risk MED / M-L.
Two apply-op functions on the page (`wvLiveMod` 21526, `patchOp` 21597: the second has no `params` op); cable-graph walks rebuilt in `srEdges` 24088, `busPlan` 24102, `chainOutTargetsOf` 24315, `chainInSourcesOf` 24332, and again for the Arrange dock in `chainMods / chainReach / chainOrder / chainFeed` 38275-38345, each with the Send / Receive rule patched in; module labels and value formatters copied into the host (`DKC_LAB`, `DKC_FMT`); the host builds modules and pixel positions by hand (`CHN_BOX`, `chainsBlank`, `unBus`, `ensureChainPair`), still at x 354 although modules are now 300 px wide on touch. Natively `chost` / `cdiff` mirror it again.
*Direction:* one small pure "patch" module (apply-op, adjacency with Send / Receive resolved, reachability, migrate) used by host, both editors and the engines.

**B3. The editor is kept twice by hand.** HIGH / risk MED / L.
Outside the marked shared block, about 2,660 of 3,030 non-trivial lines of `waves/index.html` are textually the same as `chains/index.html` (477 same-named functions with identical bodies: `onJackDown`, `slider`, `buildNode`, `jackPos`, `drawCables`, `MidiLearn`, `PatchStore` ...). Only the marked block is guarded by a test. Every touch fix this month was made twice. First raised 13 Nov; still the largest single duplication in the repo. The engines are less alike (472 of 1,338 lines match) and have drifted in behaviour: …chains has the per-module NaN scrub and rest, …waves does not.

**B4. No versioning or validation at the patch boundary.** HIGH for future work / risk MED / M.
`version: 1` is written and never read. Migrations are stateless flags run on every load (`view.ui`, `st2`, `ti2`, cable renames, feedback marks), partly mirrored in the engine and the host. Unknown module types are deleted by the editor and the stripped patch is saved into the song (bug F1 in section 5). The message protocol lists 14 op names but the handlers use string literals and handle more; `PROTOCOL = 2` is checked only by the standalone bridge, never by the host; `{failed: ...}` from the worklet has no handler in the host.
*Direction:* a versioned `migrate()` shared by editor and engine; unknown modules kept as inert placeholders. This must land before macros, or older builds will strip them from songs.

**B5. Hand-copied DSP cores.** MED / risk MED (goldens) / S-M.
`DegradeCore`, `ResonCore`, `ChaosCore` are identical copies in `index.html` and `chains-worklet.js`; `PitchFxCore` and `BytebeatCore` have drifted (all-pass loop; release floor 1 ms against 2 ms); `BBExpr` exists three times. `make-fx-cores.mjs` names only four cores. Add the rest after choosing one version each.

**B6. Host and patch settings that do nothing.** MED / risk LOW / S.
The patch "Quality" control and `voice.maxVoices` are honoured by the standalone editor and ignored when embedded (live is fixed at 8 voices, renders at 4, quality full); `voice.mode / steal / glide`, `host.envelopes`, `transport.swing` are written and never read. The …waves starter patch exists twice (`starterDoc` in the editor, `wlStart` on the page) and the page's copy lacks `view.ui: 2`, so its positions are scaled on first open.

**B7. `window.thunderChains` has three write paths with different side effects** (`save`, `param`, `mod`: `index.html:21646-21684`), and patch state lives in `S.chainPatch`, `CH.doc`, the editor's doc, each node's `_sent` and the native song. MED / risk MED / M. Falls out of B2.

**B8. The engine file is also the host's track-effect library** (`globalThis.ChainsDSP`): a load error in …chains removes the MODFX track effects too. LOW-MED / risk MED / M. Split the modules file from the patch engine when B1 is done.

### C. Web engine vs native

**C1. Transport is implemented three times over one `tp` object.** HIGH / risk HIGH / L (first step S).
`tStart` 28061-28148, the native host's `begin` 27986-28010, `pumpRun` / `corePump` / `coreMsg`, `tStop` 28917-28963. Loop set-up and the RESUME test are copied; `tStop` tests the flags `handing` and `quiet` six times each and they change meaning by caller. 133 `tp.nc` / `tp.core` / `NCON()` checks fork behaviour inline; `corePost` hands seven ops to the native client and silently drops the rest.
*Direction:* first one `playOptions(mode, o)` for loop / resume (S), one `reason` value for stop (M), then an engine interface `{start, stop, pump}` with page / core / native implementations (L).

**C2. `beta` and `native` carry different versions of the shipped page and client.** HIGH / risk LOW-MED / S.
`git diff origin/beta origin/native`: `thunder-core-client.js` 21 lines (report counters, `recovery.drop {clean:true}`), `index.html` 6 (`sxLaneOn` requires `sectsOn`; one help text). Both are labelled `?v=49`. Fixes made on `native` were never taken back, so each sync can conflict or lose one side. The bridge spec (`docs/port/CORE-BRIDGE.md`) lives on `native` while the client is edited on `beta`.
*Direction:* take the native-side edits back to `beta` once, then a CI check that the shared files are identical on both branches.

**C3. Four hand-kept file lists decide what each app ships.** HIGH / risk LOW / S (fix) or M (one manifest).
`sw.js`, `electron/copy-app.js`, the native `copy_web.cmake`, the Android `build.gradle`. Only `sw.js` is tested. The desktop shell's list is missing folders the page loads (bug F3 in section 5). Related: about 25 hand-kept `?v=` numbers, `BUILD` and the cache name; only `CORE_REV` is generated, and nothing catches a changed file whose number was not bumped.

**C4. `thunder-core-client.js` is one 1,956-line closure with about 35 state objects** (`D PH P L MTR MET LL IFD CK LF NO LP SC TS WE CT RD RV FL DV MI LS` ...). Reset logic is listed by hand at each end-of-run site, and "note the meters" also drives MIDI clock, metronome, low latency and the idle fade (`mtrNote` calls five others). HIGH / risk MED / S for an `endRun()` plus a per-feature reset registry; L to split. 42 test files load the client, which helps.

**C5. `ncSongHost` is a bag of about 50 members** through which the native client reads and writes page globals (`index.html:27977-28060`). MED / risk MED / M. Group by concern (transport, song, meters, files, MIDI) so the web / native contract can be read.

**C6. The bridge is translated twice, with no shared test cases.** HIGH / risk LOW for the first step / M.
The Android translator (564 lines) and the desktop one (416) each map about 45 message types; `mixKeys` and the capability flags are hand-written in both; the command executors and the song / kit / pad load pipelines are duplicated too, and only the desktop copy is host-tested. A request id is read four different ways from raw text.
*Direction:* first a shared JSON case file both test suites run (low risk); later one C++ translator called from both shells.

**C7. Native parity goldens can silently test an old web.** HIGH / risk LOW to check / S.
Sequencer, live and chop goldens are generated from a pinned copy of the web (`native/tests/web-ref/BETA-COMMIT`, 15 Dec) while other generators read the repo root. Root `core/` already differs from the pin (the 0.90 SPACE cap, the live chip lanes). No test fails when the pin is behind.

**C8. Look-ahead policy differs between engines and the comment says otherwise.** LOW-MED / S. Web core 0.6 s then 0.25 s; native 0.25 s then 0.10 s, with constants inline in three places. (The 21 Dec review changed the native steady value to follow the MIDI Output delay.)

### D. Song data vs the Arrange view

**D1. There is no song-edit API.** HIGH / risk MED / L.
`setCell` (31306) is the only guarded writer. Arrange, the Song grid, generators, paste, menus and Perform write `S.song` / `S.phrases` directly (32759, 33113, 34611, 39679, 24751-24886, 25227 ...) and each must remember mute bits, `mstUniq`, the bus refusal, `saveS()` and `draw()` (135 `saveS()` and 380 `draw()` mentions in the last third of the file alone). Undo pushes are hand-written at seven sites.
*Direction:* `songSet(y, t, v)` / `songEdit(fn)` owning rules, undo, save and redraw. Arrange has 18 test files, which makes this safer than it sounds.

**D2. View state and the song cursor are one object.** HIGH for any new song view / risk MED-HIGH / L (first step S).
`cs.song` is cursor, scroll and "which song row the Pattern view shows"; `pvLines` (43277-43290) saves and restores it while Arrange has the keys, and writes it while drawing. Arrange's caches are invalidated by hand (`arrSig = ''` in 18 places, `dkFbSig` 7, `fgdSig` 7); paging flags `apReady / apF / apSong / apHold` are read on about 90 lines. The selected layer (`V().sel`) is saved inside the song file.
*Direction:* `arrInvalidate()` first (S, low risk), then a view-state object apart from the cursor.

**D3. `draw()` is one 320-line function that also changes state** (35446-35764): it builds all eight screens as HTML, clamps and moves the cursor, clears the selection, syncs loop state and calls itself again after a fit check. HIGH / risk MED-HIGH / L. Split into `normalizeState()`, one `lines` function per screen (`pvLines` shows the shape) and `syncChrome()`.

**D4. Names that hide which thing is being edited.** HIGH / risk MED (wide, mechanical) / M.
"chain" means three things: `S.chains` (song blocks, also called sect, block and pattern), `S.chainPatch` / `S.chainOn` / `b.chn` (the modular …chains) and `freshChainFx` / `tfxChain` (a track's plain FX slots). `MT` and `NT` are the same number (`const MT = NT`, 21764) and about 61 expressions convert between them for nothing. `save()` saves the kit and `saveS()` the song; `S` is also a sample object in the sample code. `mst` means auto-mastering in some names and the master column in others. `bassNode` / `bassN` / `bassOK` serve every live engine; `wl` is both wake lock and waves live.
*Direction:* rename in code only; saved keys stay as they are.

**D5. Walking and re-sending the song is repeated.** MED / risk LOW-MED / S each.
"Run the sequencer to the end" is written six times with three different time caps (render, part render, MIDI export, three length readouts); "push the whole song to the engine again" five times with different subsets (one omits `rtRoute`); Render Song and Render Part are two copies of the offline pipeline that have diverged (the part render passes no seed and no chase events).

---

## 3. Other findings, by area

### Web app
- **W1. Four engines sit outside the engine registry.** Bass, Voice, Blip and Layers are special-cased wherever the registered engines are generic (render, release, `setEngine`, three editor copies, four `norm*` functions, presets). HIGH / risk MED / L. Engine capabilities are also hard-coded by name (`padBpm` 10413 is one 900-character line deciding tempo dependence; `renderX` is a 30-branch chain): a new tempo-synced engine silently never re-renders on a tempo change. HIGH / risk LOW-MED / M.
- **W2. About 200 KB of preset and kit data sits inside the UI script** (11957-14100), plus `XUI` (975 lines), `SKINS`, `projRows` (38,000 characters in one array). HIGH for review and agent cost, not for runtime / risk LOW-MED (load order, precache) / L. Move to data scripts, as the LXR and FM import data already are.
- **W3. Each wasm module is wired by hand in about six places** (worker glue, nine init blocks, the ready reply, `rwCan`, positional parameters). MED / M. The render worker's source is a template string the linter cannot see.
- **W4. Settings rows are identified by their visible label** (`SHEETS`, `MENU_SKIP`, `MENU_NAMES`, `rowKey` all match on text): renaming a label moves or duplicates a setting. MED / risk LOW-MED / M. About 20 per-device settings each have their own read / write copy.
- **W5. Modal sheets and FX-slot panels are built by hand repeatedly** (`askSheet`, engine sheet, preset sheet, generator panel, acid line, swap dialog; FX bar against the Arrange dock). MED / M.
- **W6. Preset identity uses three schemes** (position keys, `group|name`, name look-up), so reordering or renaming a preset breaks Recent, Favourites or kits silently. MED / risk MED (stored data) / M.
- **W7. SoundFont playback has two implementations that differ** (live: envelope, filter, pan, stereo; pad render: amp envelope only, mono), and the parser has no tests. MED / risk MED / M.
- **W8. Small repeated helpers:** 16-bit conversion (six sites), file-to-mono decode (three), the file-input block (six), tail trim + fade (about nine), the pad FX chain (two). MED-LOW / risk LOW / S.
- **W9. Dead code** (confirm with the core generator before deleting): `fillPresetSel`, `presetUI` (empty, called six times), `ufSynthMeta` (empty), the engine grid behind `ENGINE_SHEET = true`, `chainsFeedChanged`, `isBassPad`, `hasTail`, `slotsNow`, `nslotsEarly`, `SFG`; core `op:'song'` and four test ops shipped in the audio thread; …waves `processHost`; stale "paste into ..." instructions in shipped files. LOW / S.

### Native core
- **N1. `LiveHost` is a god class** (see A7). Natural cuts, by moving code only: clock and Link follow; telemetry and scopes; chains / waves editing; pads, fonts and live wants. HIGH / risk MED / L.
- **N2. Shells reach past the C API into core internals.** The Android pad filler and song-fit code and eleven desktop files include engine, song, waves, chains and JSON headers directly, because there is no C API for "render this pad from voice JSON" or "does this song fit". The shared host code also lives inside the Android app folder and is compiled by desktop from there. HIGH / risk LOW (move to `native/host/`) to MED / M-L.
- **N3. Engines duplicate message and patch code** (waves `engine.cpp` against chains `cengine.cpp`); effect knob mappings are ported twice by hand with a third pad-effect table; renderer and live host each assemble the song. MED / risk MED-HIGH (bit-exact goldens) / M.
- **N4. `ChainsLive` appears unused by the product** (224 lines, tests only), and the N0 test core still ships beside the live host and is still wired into the Android message dispatcher. MED / S-M.
- **N5. Task ids as names** (`layer_u23.cpp`, `u17cores`, `test_engine_u23..u26`, about 300 tags such as U37, P3, C2 in `live_host` alone). MED / risk LOW / S per batch. A reader needs the port plan to navigate.
- **N6. The test build is one 1,884-line CMake file with about 150 executables;** the sanitizer run takes about 55 minutes. MED / M. Helper function, labels, grouping small binaries.
- **N7. Android `live_jni.cpp` is 1,514 lines with about 80 file-scope globals doing seven jobs,** untested as a whole; engine up / down is held in many flags; the background buffer "floor" policy is spread over four places. HIGH / risk MED / L.
- **N8. Stale comments in public headers:** the capability-bit list in `live.h` says bits 3 to 31 are free while bit 3 is used (the next flag could collide); `live_host.h` says the pending command list is ordered by time and the code keeps ring order. LOW / S / no risk. Worth doing at once.

### Tests and tools
- **T1. Tests are coupled to source text.** 356 test files; 318 read `index.html`; 253 cut code out of it by `indexOf` or regex; about 99 use a local `cut()` / `block()` helper with at least three incompatible signatures; about 1,250 `assert.match` calls look like code-shape pins. HIGH / risk LOW-MED / L. This is the main cost of any refactor here (the 4 Dec review's M-1 is the same root). Start with one shared `extract(name)` helper built on the parser `make-core` already uses, then convert pins when a file is touched. The 21 Dec review found most of the 18 Dec audio fixes were guarded only by such pins.
- **T2. `tools/make-core.mjs` finds its input by heuristics** (the app script is "the one over 200,000 characters"; root and stop lists by name; hand stubs). MED / risk MED / M. Mark the regions explicitly.

---

## 4. Ranking

| # | Finding | Impact | Risk | Size | Unblocks |
|---|---|---|---|---|---|
| 1 | B4 patch versioning, unknown modules kept | HIGH | MED | M | macros, any new module type |
| 2 | B2 one patch module (ops, graph, migrate) | HIGH | MED | M-L | macros, modular work, native parity |
| 3 | D1 song-edit API | HIGH | MED | L | the left-to-right song view |
| 4 | C2 + C3 + C7 one page on both branches, one file manifest, pin check | HIGH | LOW | S-M | every sync and release |
| 5 | T1 shared test extract helper | HIGH | LOW | M to start | every refactor below |
| 6 | B1 one descriptor per module | HIGH | HIGH | L | module count, macros with exposed knobs |
| 7 | B3 one editor | HIGH | MED | L | every touch / UX fix once |
| 8 | D2 view state apart from the cursor | HIGH | MED-HIGH | L | the song view |
| 9 | C1 transport: options, stop reason, engine interface | HIGH | HIGH | S, M, L | web / native parity |
| 10 | A2 generated hook block + contract | HIGH | MED-HIGH | M | new live engines |
| 11 | C4 client reset registry | HIGH | MED | S | native stability |
| 12 | C6 shared bridge cases | HIGH | LOW | M | Android / desktop parity |
| 13 | A5 pad state, `invalidatePad` | HIGH | MED | S then M | pad features |
| 14 | D4 names (code only) | HIGH | MED | M | everything, cheaply |
| 15 | A1 pure voice rules extracted | HIGH | HIGH | L | voice features once |
| 16 | W1 engine registry | HIGH | MED | L | new engines |
| 17 | N1 + N2 LiveHost split, `native/host/` | HIGH | MED | L | native features |
| 18 | D3 `draw()` split | HIGH | MED-HIGH | L | new screens |
| 19 | W2 data out of the UI script | HIGH (cost) | LOW-MED | L | cheaper reviews and agent runs |
| 20 | the MED items (A3, A4, A6, B5-B8, C5, C8, D5, W3-W8, N3-N7, T2) | MED | mixed | S-M each | |

---

## 5. Bugs found in passing (not fixed here)

These are behaviour faults, not style. Each was traced by reading unless it says "run".

| Id | What | Where | Note |
|---|---|---|---|
| F1 | Opening a patch in the …chains / …waves editor deletes every module type this build does not know and saves the stripped patch into the song. Song data loss when a newer song is opened in an older build. | `chains/index.html:3101-3107, 5798`; host `index.html:21648` | Fix with B4. Needed before macros ship. |
| F2 | IMPORT CHAINS of a …waves patch keeps only 20 hard-coded module types of 148 and drops the rest with their cables. | `index.html:21739-21745` | S, low risk. |
| F3 | The desktop shell's packaging list has no `chiplive`, no chip wasm folders, no `fm-import`, no `thunder-core-client.js`; its safety check passes anyway. The next shell release would have no chip engines. Not confirmed by a build. | `electron/copy-app.js:6` | S. Only matters if that shell is still released. |
| F4 | A patch's saved tempo overrides the song's: …waves renders run synced LFOs, sequencer and delays at the patch's tempo (default 120), and a live pad drops to it after a full reload; …chains tempo-synced modules do the same after undo, redo, import or un-bus until the next tempo change or PLAY. Run for …waves. | `waves-worklet.js:5979, 6333`; `chains-worklet.js:6290` | Audio-thread files. The live part is low risk; the render part changes how existing songs render and needs the native twin and goldens. Owner decision. |
| F5 | …waves live and rendered output stages differ (live: soft clip per channel, 8 voices; render: no soft clip, 4 voices), so a hot pad sounds different live, rendered and on the safety net. | `waves-worklet.js:6373-6381`; `index.html:5337` | Changes sound; owner decision. |
| F6 | …waves mixes two pitch scales: the quantizer passes Host In semitones through unchanged. Shared modulators reach the voices one block late. Run in Node. | see `2026-12-modular-gap.md` section 2 | For the modular work. |
| F7 | A live …waves node can shed voices during a web export on a slow device (the offline renders disable shedding; exports play live). | `waves-worklet.js:6325` | S. Audio-thread file. |
| F8 | The Synth page's "used on" line combines two scans that can disagree when a kit slot per track is on or the I column is blank. | `index.html:16795, 16811` | S, low risk. |
| F9 | Per-pad preset view state (`preAt`, `layAt`, `engUserAt`) is never reset on a kit change: the Presets button can show the previous project's preset name. | `index.html:14460`, `setKit` 17438 | S, low risk. |
| F10 | The `sxLaneOn` fix (requires `sectsOn`) exists on `native` only. | C2 | Comes with C2. |
| F11 | Android: after an interruption (a phone call), a section or loop play resumes as a whole-song play. | native shells sweep, finding 8 | S-M. |
| F12 | Android: a request id is read from raw text four ways and one is wrong for large asks; asks refused while the engine is down get no reply and hang until the timeout. | native shells sweep, findings 7 and 9 | S. |
| F13 | #943 turned macOS library validation off. The owner's 17 Dec choice was "on", with "off" as the fallback if macOS refused the chip libraries, which it did. No line records that the owner was told. | HANDOVER line 858 | For the owner to confirm. |

---

## 6. Staged fix plan

Each stage is a set of small PRs into `beta` (and `native` where named), each leaving the app behaving the same unless it says "fix". Audio-thread stages are the lead's; the rest suit cheaper agents with the lead reviewing.

**Stage 0: cheap and safe (about 1 to 2 days of agent time).** No behaviour change except the named fixes.
- C2: take the native-side page and client edits back to `beta`; CI check that shared files match. (Includes F10.)
- C3: one manifest for what ships, read by all four lists, with a test. (Fixes F3.)
- C7: a test that fails when the native web pin is behind the root.
- A6: lint the hand-written worklets.
- N8: correct the two stale header comments.
- F2, F8, F9: the small page bugs.
- W9: delete confirmed dead code.

**Stage 1: the test net (2 to 3 days).** T1: the shared `extract()` helper; convert the pins in the files stages 2 to 4 will touch; behaviour tests where a pin was the only cover. Nothing else in this plan is safe at scale without it.

**Stage 2: the patch boundary (3 to 5 days; needed before macros).**
- B4: versioned `migrate()`; unknown modules kept as placeholders. (Fixes F1.)
- B2: one patch module for ops, graph and reach; the host's two appliers and five graph walks call it.
- B5: generate the remaining DSP cores. B6: remove or wire the dead patch settings.
- F4 (owner decision), F7.

**Stage 3: the song boundary (3 to 5 days; needed before the song view).**
- D1: `songSet` / `songEdit`, one `undoPush`. D2 first step: `arrInvalidate()`, then view state out of `cs.song`.
- D5: `walkSong()`, `rtResync()`, one render pipeline.
- D4: the renames (code only).

**Stage 4: one of each (1 to 2 weeks, in any order, each optional).**
- B1 module descriptors, then B3 one editor.
- C1 transport: `playOptions`, stop `reason`, then the engine interface. C4 client reset registry. C5.
- A2 generated hook block; A3 live-node factory; A5 pad state.
- C6 shared bridge cases; N2 `native/host/`; N1 LiveHost split by moving code.

**Stage 5: larger restructures (only when a feature needs them).** A1 shared voice rules, W1 engine registry, D3 `draw()` split, W2 data files, N7.

**What to leave alone.** `makeSeq` (well tested, generated into the core, and the split would have to stay extractable); merging the two …chains / …waves engines (they differ for real reasons: voices); merging the renderer and live block loops in the native core (goldens guard it and the gain is small).
