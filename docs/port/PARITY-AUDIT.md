# Web vs native parity audit

**Percent complete (owner, 10 Dec 2026): always from this file, never by hand.** Run `python3 native/tools/parity-score.py`: it scores the Android and Desktop columns of sections 1 to 12 (DONE / DONE-CI / PAGE 1, PARTIAL and UNKNOWN 0.5, FALLS BACK / MISSING / IN REVIEW 0, N/A left out) and prints a range and a "proven on hardware" figure. Keep each gap in ONE row and change its word when it lands, so a fixed item is never counted twice and the number only moves when a row does. A new web feature adds a row (the number can then fall: say so when reporting).

Updated 10 Dec 2026 (native 21ebea3). Rows changed on 10 Dec say so; the rest is as written on 5 Dec. Source for the changes: beta's HANDOVER.md, 10 Dec 14:15 and 05:45 and the 9 Dec entries.

Written 5 Dec 2026 (Opus, for the owner). Web app = `beta` (build 750). Native = `native` at e614c4a8a (#582). Read-only audit: no code changed.

**The goal (owner):** Android, Mac and Windows have every feature the web app has. **Who plays what:** on Android the native engine is the default; on Mac and Windows the page plays natively only when the owner picks Settings > Sound > Sequencer "Native (beta)" (`wanted()` in `thunder-core-client.js`). Anything the native engine cannot play makes the page hand the PLAY back to the old (Web Audio) engine for the whole song, with a toast "Not using Native (beta) for this song: ...". So most gaps below show up as that toast, not as silence.

**How to read the tables.** Cell words: DONE (built, tested in CI), DONE-CI (built; only CI ran it, no hardware), PARTIAL (said what), FALLS BACK (the song or the action goes to the old engine), PAGE (the page does it with Web Audio in the WebView; the native engine is not involved), MISSING, N/A (the web app has none either), UNKNOWN (not checked: needs a check, nothing guessed). Size: S under a day, M a few days, L a week or more. "Top model": yes where the work is on the audio thread or needs a design first.

**How the evidence was gathered.** `native/android/app/src/main/cpp/songfit.cpp` (every reason code), `thunder-core-client.js` `refusal()` and `index.html` `blocked:` (line ~25595 on beta), `live.h` CAP_* bits and its "NOT IN THIS API" paragraph, `bridge_translator.{kt,cpp}` (what each shell refuses), `native/tools/census.mjs` (its FXC list matches beta's `FXC`: 116 codes, no difference), `LIVE-ENGINES-HOST-NOTES.md`, H6 to H9, `WORKPLAN.md`, `PICKUP.md` and the beta HANDOVER "PICK UP HERE" blocks of 4 and 5 Dec. Nothing was run on a device; "DONE-CI" is the most any desktop row can claim until the owner's punch list is answered.

## 0. What drops a song out of the native engine today

| Code / text (where) | When | Native state | Size | Top model |
|---|---|---|---|---|
| `no-chains`, `no-effects`, `too-big`, `unreadable` (SongFit) | build lacks the bit, song over the byte limit, JSON unreadable | not hit in normal builds (CAP_EFFECTS and CAP_CHAINS are set in every build) | none | no |
| `sidechain` (SongFit) | a chains patch has a `scin` / `scout` module | DONE-CI (merged 10 Dec, #737: Mixer taps and chains sends, CAP bit 21 CHAINS_SC; 33 of 33 `chains_song` goldens bit-exact; Fable reviewed, one fix in `ChainsHost::detach()`). A track / master effect with an External Source also plays now (merged 10 Dec, #738, CAP bit 22 FX_SC; SongFit reason `fx-sidechain` for builds without the cap) | none | no |
| `resample` (SongFit) | a chains patch has a Resample module | DONE-CI (merged 10 Dec, #734, CAP bit 23 RESAMPLE; Fable reviewed): takes copied by `thunder_live_collect`, handed out by `thunder_live_resample_poll` (live.h 6c), sent to the page as `chains.resample.chunk` / `chains.resample` events; SongFit drops the reason when the core has the cap. The page's handler for those events is on beta since build 798 (10 Dec) and is in native since #742. Owner's check pending: a Resample take on native reaches its pad as on the web | none | no |
| `pump-in-chain` (SongFit, `kPumpInChainServiced`) | a chains patch has a pump module (ptube psnap pgate pecho pspring pverb pgrain pvox ptune pcrush pswirl pstutter ptwang) | DONE-CI (6 Dec, n1/chains-pump-service): `thunder_live_collect` drives the pump `service()` (`ChainsHost::serviceSpares`), `kPumpInChainServiced = true`, the reason is no longer given. A build without the pump library plays the song with the modules passing the sound dry and a SongFit warning. Test: ctest `live_chains_pump`. Owner punch-list item pending (Fold) | none | no |
| `module` (SongFit) | a chains module type `chains::cdef` does not know | tables are generated from `chains-worklet.js` and drift-checked, so only a new web module can trip it | S per module | no |
| `stretch` (SongFit) | an instrument with `sync` 2 or 3, or `sx` (time-stretch) | DONE-CI (merged 10 Dec, #740, CAP bit 24 STRETCH; Fable reviewed, one fix: `LiveHost::stretchAdd` budgets with `budgetHeld()` so #736's fonts count): the stretched pads are rendered on the control thread (stretchData / oldschoolData bit for bit) and played as pads; SongFit no longer gives the reason with the cap. Tests: ctest `stretch_web`, `stretch`, `live_stretch` | none | no |
| `lxp` (SongFit) | live transpose (LXP) on and the song has key-follow instruments | DONE-CI (merged 10 Dec, #735, CAP bit 19 LXP; Fable reviewed, no change): `thunder_live_lxp(L, st)` applied to key-follow notes when booked, as the web. The page tells the engine on a LIVE TRANSPOSE mode change since build 798. It was the only fall-back the repo's own songs hit | none | no |
| `clock-follow` (SongFit; page `midi.clkIn`) | the page follows an external MIDI clock | FALLS BACK | M | yes |
| `font` (SongFit) | a pad uses a SoundFont | PLAYS when the pad's font is the built-in General MIDI font (DONE-CI, merged 10 Dec, #736: CAP_SF set, LiveHost font_add / pad_sf, the shells' applySfPads; bit-equal to SongRenderer, test `live_sf`; Fable reviewed, no change). STILL FALLS BACK for the owner's own fonts (they live in the page's IndexedDB; the shell cannot read them: the page would have to send the bytes) and for a GM preset the budget refuses (the whole-keyboard piano, about 191 MB, on a phone's 128 MiB) | M | yes |
| `no-lxr` (SongFit) | an LXR pad in a build without the LXR module | LXR is ON in the Android and desktop builds, so not hit in the owner's builds (it would be in a closed build: IF-SOLD.md) | none | no |
| `engine` (SongFit) | a pad's engine or layer stack the core cannot render | engine lists are generated and tested; any new web engine trips it until ported | per engine | yes |
| `pad-effect` (SongFit) | a pad effect type the core does not host (`EngFx::Kind::Other`) | UNKNOWN which types are still Other after #314 / PFX-NOTES: needs a check (run `test_android_live_engine` on the owner's kits) | S to M | no |
| twins warning (SongFit warn, not a fall-back) | pump synths' live twins (pmonol ... pbreakl) | DONE-CI (6 Dec, #649 step C, CAP_PSYN bit 17, in Android beta 1267): all 21 live twins play live as LivePool kind 5; no SongFit warning. Owner punch-list item pending (Fold) | none | no |
| `no-kit` (pending) / "the kit has not reached the native engine yet" (page) | PLAY before kit.load answered | transient | none | no |
| "pad memory ..." (page `NC.padProblem`) | a pad's buffers exceed `max_pad_bytes` (E_LIMIT / E_MEMORY) | FALLS BACK; live pads cost up to 10.9 MB each (Voice) because every pad gets nodes on all 33 tracks | M | yes |
| "the native engine is not running" / "stopped on this song earlier" (page) | engine down, no beat for BEAT_PLAY_MS, or the engine died on this song | by design | none | no |
| "a pattern recording take needs the old engine" (page `blocked`) | recorder window in PATTERN (sync) mode armed or starting | Pattern takes on the native input are built (9 Dec, beta #712, build 794: the take is cut at pattern edges and placed by `hostNs0`); the Android shim's `take()` gap is closed in the client. Still FALLS BACK whenever the input is not the native one. Owner's checks pending (Android 1338, desktop PATTERN take) | see 5 | no |
| "the REC count-in needs the old engine" (page `blocked`) | tracker REC on, COUNT-IN not OFF (default is 1 BAR: `recS.cnt` = 1), PLAY from stopped, in a build without the count-in cap | DONE-CI (5 to 6 Dec: native #623 count-in on the native clock, CAP bit 15; page #625, build 771; merged). Falls back only with an app build that lacks the cap (the page checks `countInOk()`). Owner's checks pending (Fold, Mac) | none | no |
| "Ableton Link needs the old engine" (page `blocked`) | Link on | FALLS BACK. The desktop shell reports `link.available:false` (H8 not done); Android has no Link on the web either | M | yes |
| "MIDI clock follow needs the old engine" (page `blocked`) | `midi.clkIn` | FALLS BACK (same as `clock-follow`) | M | yes |

Not in the code, as asked: the owner reported on 5 Dec that turning REC on says recording is off and drops out of the native engine. I could not find that wording in `index.html` or `thunder-core-client.js` on beta. The nearest real causes are the count-in refusal above (default setting) and, on Android, an input that does not exist (section 5). UNKNOWN which message he saw: ask him for the exact toast, or the playback report line "native engine: old engine plays this song: ...".

## 1. Transport and sequencing

| Feature | Web | Android native | Desktop native (Mac / Windows) | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| PLAY / STOP / HOLD, song / phrase / section modes, loop, play-from-row | DONE | DONE | DONE-CI (needs the owner's pick of Native) | nothing known | none | no |
| BPM / LPB / swing changes while playing | DONE | DONE (`bpm`, `loop`, `perf` calls) | DONE-CI | nothing known | none | no |
| Sample-exact timing, PDC (plugin delay compensation), lead time | DONE (page player) | DONE (core's rule: first sample at or after the note's time; owner approved 15 Nov) | DONE-CI | none; a deliberate difference from the page player | none | no |
| PLAY from a middle row chases effect commands (`chaseEvs`) | DONE | DONE (`seq_chase_fx`, 3 Dec) | DONE-CI | RENDER FROM is not wired to the offline renderer; chance rolls use the default random stream, not Math.random | S | no |
| Song sections, PERFORM parts, macros, XF, FILL | DONE | DONE (`perf` call) | DONE-CI | nothing known | none | no |
| Playhead follows the song (PC5, build 708 / 731) | DONE | DONE | DONE-CI | none | none | no |
| Screen off, background, fold / unfold | N/A on desktop | PARTIAL: Android hidden-core work (SCREENOFF-NOTES): fold while hidden still gives a little stutter the owner accepted | N/A | the stutter, if it can be solved | M | yes |
| Auto-resume of a run the shell restarts (build 718) | DONE | DONE | DONE-CI | none | none | no |
| Time-stretch (instrument `sync` 2 / 3, `sx`, OLDSCHOOL) | DONE | DONE-CI (merged 10 Dec, #740, CAP bit 24) | DONE-CI (same; the offline renderer too) | the owner's ear on the Fold and a computer | S | no |
| External MIDI clock follow, song position pointer in | DONE | FALLS BACK | FALLS BACK | clock-in driving the core's tempo (live.h: "MIDI clock in" not in the API) | M | yes |
| MIDI clock out and start / stop / SPP out | DONE | DONE (U35 MidiHost, midi.cfg A..D) | DONE-CI (CoreMIDI Mac; WinMM Windows, UNVERIFIED on hardware) | hardware loopback jitter test on both | S | no |
| Ableton Link | desktop only (Electron) | N/A (the web app has none on a phone) | MISSING (`link.available:false`; native Link calls refused with `link.set`) | Link session in the shell and a live-host tempo / start hook | M | yes |
| Metronome click (build 724) | DONE | DONE (CAP_METRO, rendered by the core) | DONE-CI | no count-in and the click is not delayed by PDC (CLICK-NOTES GUESS 1 / 2); count-in is what REC needs, section 5 | M | yes |

## 2. Tracker commands

The census list `FXC` in `native/tools/census.mjs` equals beta's `FXC` exactly (116 codes, checked by diff on 5 Dec). A command that is in the list is one the sequencer sees; it does not prove the C++ acts on it the way the JS does. The sequencer is a port of `makeSeq` with goldens (`seq-golden-web.mjs`, `seq-dump.mjs`).

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Note / timing commands (ARP ARC CHA DEL GRV GGR HOP INS KIL OFF NTH RET REP RND RNL PLY STA TIC SKP JMP END LPB ...) | DONE | DONE (golden-matched) | DONE-CI | none known | none | no |
| Pitch / volume / pan commands (PSL PBN PVB TPO TSP VOL PIT FIN PAN WOB TVL TPN ...) | DONE | DONE | DONE-CI | none known | none | no |
| Effect commands (FXO FXS FXV FLX FLY GAT RTG BYP CUT RES DEC ...) | DONE | DONE | DONE-CI | none known | none | no |
| MIDI commands (CCA..CCD PGM MPB MAT) | DONE | DONE | DONE-CI | none known | none | no |
| Step components RST RUP RDN MUL SWP GTO SPK PUL HLD (build 704) | DONE | DONE-CI: ported in the core sequencer (`seq.cpp` 53 enum, 944 SWP, 961 RST, 999 SPK, 1008 PUL / HLD, 1011 GTO, 1049 MUL, 1053 RUP / RDN). The `steps` edit golden (`seq-golden-web.mjs` 223, `seq-edit-cases.json`; the pinned JS has all nine) is played by `seq_takeover`; `seq`, `seq_live`, `seq_edit_current`, `seq_takeover`, `seq_extra` and `live_step_dump` all passed here (checked 10 Dec). Only that one golden covers them: `seq_extra` draws from FXC0 only (`seq-extra.mjs` 21, 34). `ENGINE-INVENTORY` "not done" is stale | DONE-CI (same core code and tests) | none known (a wider random case would only deepen the test) | none | no |
| KN1..KN8 knobs, k1..k8 params | DONE | DONE (knob module and chains params) | DONE-CI | none known | none | no |
| MOD: RLF LD1..LD8 LS1..LS8, 8 LFOs, RATE SYNC / LINES, modes, triggers, PHASE, drawn shapes | DONE (builds 734 to 745) | DONE (native halves of builds 1 to 4 merged, #556) | DONE-CI | owner's Fold punch list for the MOD builds is still open (HANDOVER) | S | no |
| MUT / GEN / PRB variations (pad re-render on demand) | DONE | DONE (`buf.use kind var`) | DONE-CI | none known | none | no |
| Master column commands (`MST_FXC`) | DONE | DONE-CI: `MST_FXC` is only the page's picker list (`index.html` 30217, 30360); the engine reads the master column's rows in the same Seq (`t <= MT` loops `seq.cpp` 456, 891; master VOL 749, SED / TCH 460). `seq_extra` x-jmp puts JMP / END in the master column's phrase (`seq-extra.mjs` 115, 144) and passed (checked 10 Dec) | DONE-CI (same) | none | none | no |

## 3. Instruments and engines

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Sampler pads: layers, one-shots, loop, reverse, choke, poly, slices / CHOP | DONE | DONE (rendered path; CHOP-NOTES) | DONE-CI | none known | none | no |
| Layered voice oscillator types, Plaits / Elements and the other rendered engines (tone modal swarm drift piano ep organ breath strings fmdrum wind phase partials skin chip table vector scanned resynth bytebeat blip) | DONE | DONE (rendered by the core; parity goldens at -80 to -100 dB) | DONE-CI | 70 cases left out of the pump-synth gate by name (TRACT, ORBIT, some GLOSS / STRIKE / FREEZE, and since PUMP-SYNTHS-8 31 PRISM / ZIP cases: structural check only) | S | yes |
| Live engines: Bass, Voice, Acid, Machine | DONE | DONE (#566: LivePool, CAP_ENGINES 0x1E0) | DONE-CI | audio-thread pool swaps (adoption, and the swap during a play, n1/live-swap) await Fable's review (`LIVE-ENGINES-HOST-NOTES.md` section 3 and the end); an edit during a play is heard on the next note (DONE-CI 10 Dec); every live pad has nodes on all 33 tracks (about 10.9 MB for Voice) | M | yes |
| Live-engine pad edits heard while a song plays (Bass / Voice / Acid / Machine and the pump synths' live twins; added 10 Dec) | DONE | DONE-CI 10 Dec (n1/live-swap: CAP_LIVE_SWAP set; a knob / preset is a parameter update heard on sounding notes, a kind / mask / lyrics change swaps the pool and is heard on the next note, the old notes ring out as a tail; the page cuts them) | DONE-CI 10 Dec (same core) | owner ear test on the Fold and the Mac; a swap waits while a tail sounds; other live pads restart fresh nodes at their next note | M | yes |
| Pump synths, rendered (all 21: pmono ppoly pcoil porbit pfold pgloss ptract pstrike pboing px0x plife pfreeze pwob, and since PUMP-SYNTHS-8 pacid pkit pmodal pphase pprism pvector pzip pbreak) | DONE | DONE (U33 `XKind::Psyn`, rendered; the eight added ones: PUMP-SYNTHS-8-NOTES.md) | DONE-CI | the File sources of ZIP / PRISM / BREAK are left out (the page leaves them out too: no sound) | none | no |
| Pump synths, live twins (pmonol ... pbreakl) | DONE | DONE-CI (6 Dec, #649 step C, CAP_PSYN bit 17, Android beta 1267: all 21 twins play live as LivePool kind 5, no SongFit warning) | DONE-CI (same core) | the owner's Fold check | none | no |
| …waves, rendered (U30 graph and runner) | DONE | DONE | DONE-CI | none known | none | no |
| …waves live (`wavesl`, `WavesLiveProc`) | DONE | FALLS BACK: `wavesl` is `XKind::Other` (`xeng_voice.cpp` 125), so SongFit adds the `engine` reason "pad N (wavesl) is an instrument the new engine cannot render" (`songfit.cpp` 124) and the whole song goes to the old engine; it does not play a silent twin (checked 10 Dec) | FALLS BACK (same `songfit.cpp`; `test_pad_set.cpp` 143 shows the shell drops such a pad) | live host kind | M | yes |
| …waves live edits while playing (build 706) | DONE | FALLS BACK: a song with a `wavesl` pad is refused at PLAY (row above), so there is no native run to edit. A pad switched to `wavesl` during a native run is dropped from the shell (empty slot, `test_pad_set.cpp` 143); whether the page then ends the run was not shown by the code I read (checked 10 Dec) | FALLS BACK (same) | live host kind (same gap as the row above) | M | yes |
| SoundFont pads (SF2 / SF3) | DONE | GM font: DONE-CI (merged 10 Dec, #736); the owner's own fonts: FALLS BACK (`font`); a GM preset the budget refuses (whole-keyboard piano, about 191 MB, on 128 MiB) also falls back | GM font: DONE-CI; own fonts: FALLS BACK | user fonts need the page to send the font's bytes (a new bridge message) | M | yes |
| LXR drum module (lxdrum lxsnare lxcym lxhat) | DONE | DONE rendered (optional GPL module ON in owner builds; 819 / 819 cases bit-identical Windows vs Linux, #476) | DONE-CI | live LXR lanes (the module's seam is rendered only; live transpose is thunder_live_lxp, merged 10 Dec, #735) | M | yes |
| Sampler features: key-follow with LXP | DONE | DONE-CI (merged 10 Dec, #735: thunder_live_lxp, JS goldens equal) | DONE-CI | none known | none | no |
| Sampler: wavetable / resynth data (`wtData`, `rsData`), bbExpr | DONE | DONE-CI: `wtData`, `rsData` and `bbExpr` travel inside the voice JSON of `kit.load` / `pad.set` (`voiceToJSON` copies the voice, only layers lose samples: `index.html` 15282-15285) and the core reads them (`xeng_voice.cpp` 249, 254, 255). They do not use the refused `put` kinds. `engine_xeng2` (renders table / resynth / bytebeat against the JS, with `wtData` / `rsData` cases, `test_engine_xeng2.cpp` 50) passed (checked 10 Dec) | DONE-CI (same core code) | none known | none | no |

## 4. Effects

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Track effects (tfx library: eq, comp, delay, reverb, etc.), per slot, up to the web's slots | DONE | DONE (U14 host, CAP_EFFECTS) | DONE-CI (Windows dsp built with clang-cl, #345) | none known | none | no |
| Track-effect edits while playing (`fx.plan`, `fx.param`, `fx.commit`) | DONE | DONE (PC4) | DONE-CI | none known | none | no |
| Flex, Step gate, Retrigger (U15, from FlexCore) | DONE | DONE (matched on 510 FLX / FLY patterns) | DONE-CI | none | none | no |
| Bus effects / bus into bus | DONE | DONE (BUS-INTO-BUS-NOTES) | DONE-CI | none known | none | no |
| Master chain and mastering processor (EQ, limiter, safety) | DONE | DONE (CAP_MASTER_SWAP: swap while playing) | DONE-CI | none known | none | no |
| Pump effects (27 types, WARBLE last) as track / master / bus effects | DONE | DONE (pump pin c034b67) | DONE-CI (Windows since #397) | none; pump spare instances (#472) so a resting slot wakes without allocating | none | no |
| Pump effect knobs live (`fx.values`, PP) | DONE | DONE (CAP_FXVALUES) | DONE-CI | none | none | no |
| Live swap of a pump effect during play | DONE | DONE-CI (11 Dec, n1/live-fx-swap; the row was stale: `fx.plan` + `fx.commit` already swap pump effects live, with the 5 ms swap fade since beta 1271; the page's `edit()` sends `fx.plan` for any structural change, so it neither falls back nor waits for STOP. New ctest `live_fxswap` at the live host: add, retype, re-add, remove on the master slot list, heard, no click, no audio-thread allocation. NEEDS FABLE REVIEW) | DONE-CI (same core) | none known; the owner's ear on a pump swap mid-song | none | no |
| MODFX (modular track effect, Marbles / Tides) | DONE | DONE (U19 / U21; mods build is strict, gated at -100 dB against the fast-math wasm) | DONE-CI | Marbles / Tides re-creation after a bad value allocates inside `process` (WORKPLAN section 9) | S | yes |
| …chains: modules, patch edits (`chain.edit`), CHN on / off, knobs, MOD targets | DONE | DONE (U31, C2: `thunder_live_chain_edit`; NaN scrub #551) | DONE-CI | see the next three rows | none | no |
| …chains: sidechain taps and sends (`scin`, `scout`) | DONE | DONE-CI (merged 10 Dec, #737, CAP bit 21; sends are one quantum late, as the page's DelayNode) | DONE-CI | none known; the owner's ear on a sidechained song | none | no |
| …chains: Resample module | DONE | DONE-CI (merged 10 Dec, #734, CAP bit 23: takes bit-exact with the worklet, ctest `chains_resample` / `live_chains_resample`; the page's handler is on beta since build 798) | DONE-CI | the owner's check that a take reaches its pad | none | no |
| …chains: pump modules inside a chain (ptube psnap pgate pecho pspring pverb pgrain pvox ptune pcrush pswirl pstutter ptwang) | DONE | DONE-CI (6 Dec: the pump `service()` driver, `LiveHost::collect` -> `ChainsHost::serviceSpares`) | DONE-CI (same core path) | none known; device run pending | none | no |
| …chains: 20 ms CHN switch ramp | DONE | DONE-CI (11 Dec, n1/chn-ramp, NEEDS FABLE REVIEW: `ChainsHost::commit(.., ramp)` from a PLAYING publish crossfades dry / chain return / a leaving node over round(0.02 x sr) frames, linear as the page's chnIn / chnOut; ctest `chains_chn_ramp`: click-free against the hard switch, bit-identical steady state, no allocation on the audio side) | DONE-CI (same core path) | a switch twice within 20 ms cuts the older fading node (the page keeps both); a mono track's pan law changes when the hook comes / goes, as on the page | none | no |
| …waves as an effect module in chains / track | DONE | DONE (shared module tables; `waves-gen.mjs`) | DONE-CI | none known | none | no |
| Pad (per-voice) effects | DONE | PARTIAL: a type the core does not host is a `pad-effect` fall-back reason; which types is UNKNOWN (needs a check) | PARTIAL / UNKNOWN | the unhosted types | S to M | no |

## 5. Recording (owner, 5 Dec: turning REC on says recording is off and drops out of the native engine)

Two different things are called recording on the web app. (A) The tracker REC button (`rec.on`: notes you play go into the track under the cursor as the song runs, with a count-in). (B) The audio recorder window (`RCD`: records the audio input into a take that becomes a sample, `rcdOpen` / `rcdStart`).

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| (A) REC with a count-in, then PLAY | DONE (old engine: the page counts in with its own clicks) | DONE-CI (native #623, page #625, build 771; in Android beta 1247 and later) | DONE-CI (desktop test build da3b0b1 and later) | the owner's checks (Fold, Mac) | none | no |
| (A) REC with count-in OFF, PLAY running | DONE | PAGE: not blocked (`blocked()`, `index.html` 25913 only blocks a count-in); the page places each note on the step the native playhead reports (`recHistNat` 26915, fed by the engine's `row` hook 25981; `recKey` 38447), the same code as the count-in case. `tests/native-rec.test.js` (press lands on the step heard, STEP and TICKS timing) passed 11 of 11 (checked 10 Dec). The sound of the played key is the page's (section 9) | PAGE (same) | none known; how close the notes land on a real device is part of the owner's REC test (the count-in row) | none | no |
| (A) Metronome while recording (METRONOME: REC) | DONE | DONE (native click, `metroSync`) | DONE-CI | count-in click | see first row | yes |
| (A) Note input from a MIDI keyboard into the pattern | DONE | PARTIAL: MIDI in works (U36); notes go to the page, which writes the pattern; sound is the page's (section 9) | PARTIAL (CoreMIDI Mac; WinMM Windows, UNVERIFIED) | note.on through the core | see section 9 | yes |
| (B) Audio input device, channel pick, meters | DONE | DONE-CI (REC (c): #708 AAudio capture, merged 9 Dec; #713 reroute and range fixes; #728 hot-plug and the foreground service's microphone type; #731 capture side, pacing and `latIn` from `AAudioStream_getTimestamp`; hello `inputs` and `inDevs` true, `devices` false on purpose). Not tried on a device until the owner's checks (Android 1338 to 1392) | DONE-CI: `rec.arm` / `rec.start` / `rec.stop` / `take` / `take.free`, 28-input capture, input meters (H7; Mac CoreAudio, Windows WASAPI #562). Hardware gates still open: 28 inputs on the Cranborne 500R8, mic prompt, unplug | Android input; desktop verification | Android L; desktop S (owner's test) | yes (Android: input callback and clock) |
| (B) Free take (Record to Stop) with the native engine playing | DONE | DONE-CI (#708; the Android shim's `take()` gap closed by build 794 via `take.chunk` events) | DONE-CI (the page uses `rcdOpenNat`; `hostNs0` and `latencyFrames` come back for alignment) | verification of the alignment against the song | S | no |
| (B) Pattern-cut take (default mode `sync`: armed, starts at a pattern edge, ends after N patterns) | DONE | DONE-CI (9 Dec, beta #712, build 794: cut at pattern edges, placed by `hostNs0`) | DONE-CI (same page code; the desktop placement changed to `hostNs0`) | the owner's checks (Android 1338; desktop PATTERN take on a loopback); on any non-native input `RCD.sync` still falls back | none | no |
| (B) Monitoring the input through the output | DONE | MISSING | MISSING: `rcdOpenNat` sets `mon:null` (`index.html` 19361) and `rcdMonSet` returns at once with no monitor node (19388), so the Monitor ON switch does nothing on the native input; no monitor or pass-through code in `native/desktop` or `live.h`; `REC-NATIVE.md` B3 says "missing on native; the 500R8 has direct monitoring" (checked 10 Dec) | monitor path in the output callback (or a page note "use the interface's direct monitoring") | M | yes |
| (B) Take fetched whole after Stop (up to 64 MiB per call) | DONE | DONE-CI (`take.chunk`, build 794) | DONE-CI | none | none | no |
| (B) Input lost mid-take (device unplugged) | DONE | DONE-CI (#728: the take ends as partial, the input closes, `{t:dev,kind:lost,which:in}`; not tried on a device) | DONE-CI (`rec.done partial`) | hardware unplug test | S | no |

**Status 10 Dec:** items 2 and 3 below are built. The count-in is native #623 with page #625 (build 771). The Android input is #708, #713, #728 and #731; pattern-cut takes are beta #712 (build 794). Monitoring is not mentioned in the HANDOVER, so its row stays as written. The list below is the 5 Dec text.

**What native recording needs (the minimum, in order), without leaving the native engine:**
1. **Desktop audio recorder (B): nothing to build to try it.** `bridge_translator.cpp` already routes `rec.arm` / `rec.start` / `rec.stop` / `take` / `take.free` (H7, `input_capture.cpp`), `hello.caps.inputs` and `devices` are true there, and the page's `rcdOpenNat` uses them with the Native engine on. So the owner can test today: Settings > Sound > Sequencer "Native (beta)", open the recorder, choose the interface's inputs, Record, PLAY. What is unproven is hardware: the 28-input capture on the 500R8, the macOS microphone prompt, and the take's alignment. If it says recording is off, the likely cause is the input not opening (`RCD.ioWhy` text in the recorder window).
2. **Tracker REC (A): count-in is the one thing that kicks it out.** Smallest fix: when the native engine is wanted, the page keeps the song stopped, plays the count-in bars itself with the native metronome (`thunder_live_metro` already renders the click), then sends PLAY with a future `t0` (the Play call already takes `t0`). That is a page change on beta plus a check that the click can run before the song's first step; if it cannot, the core needs a pre-roll bar count on the click (CLICK-NOTES). Interim, no code: set COUNT-IN to OFF (Settings > REC) and REC no longer blocks native.
3. **Android input (B): build it.** `RECORD_AUDIO` permission and a runtime request, an AAudio / Oboe input stream (or miniaudio, as on the desktop) feeding the same platform-neutral `input_ring.h` / `input_capture.{h,cpp}` (they compile in place in the Android build), `rec.*` / `take` handlers in `BridgeTranslator.kt` and `live_jni.cpp`, `inputs` and `devices` caps true in hello, and `dev.list` / `dev.open` for the input choice. Audio-thread work (input callback, clock relation to the output) so the top model writes or reviews it.
4. **Pattern-cut takes** and **monitoring** after that.

## 6. Inputs and audio devices

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Output device list and choice, sample rate, buffer size | DONE (browser / helper) | PARTIAL: the shell owns the output (H1c); `dev.list` / `dev.open` refused; no choice in the page | DONE-CI (`dev.list`, `dev.open`, saved to `audio.json`, hot-plug, fall-back to default) | Android device choice | M | no |
| Output latency report | DONE | DONE (`outLat` in `clock`) | DONE-CI (real Windows latency #568) | none | none | no |
| WASAPI exclusive mode (Windows) | N/A on web | N/A | DONE-CI (#568; falls back to shared and says why) | owner test | S | no |
| Multi-channel input, 28 inputs | DONE (helper) | DONE-CI for the phone mic and a USB interface by name (section 5); 28 inputs is a desktop figure | DONE-CI, hardware gate open | owner test | S | no |
| Output routing: several stereo outs per bus (`out` mix key) | DONE as the master OUT level only: the page has no per-bus hardware output choice (no `maxChannelCount` in `index.html`, checked 10 Dec) | N/A: `MixSet key 6` is the master OUT level (`mix.h` 78-82, `mix.cpp` 332), not a hardware output; no routing to several outputs exists on the web either | N/A: the web app has none either; the shell opens a stereo output (`audio_miniaudio.cpp` 208, `playback.channels = 2`) and the core writes one stereo pair, so nothing is lost (checked 10 Dec) | none (a new feature, not a gap) | none | no |
| Device lost / reopened / engine rebuilt | DONE | DONE (engine up / down events) | DONE-CI | none | none | no |
| A5 real-time log (underruns, drift) | N/A | DONE | DONE-CI | none | none | no |

## 7. MIDI in / out / clock / Link

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| MIDI out: notes per instrument, CC, PGM, pitch bend, SysEx, Gear delay, four ports A..D | DONE | DONE (U35 / U36 T9, `midi.cfg`) | DONE-CI (CoreMIDI; WinMM: UNVERIFIED on hardware) | hardware loopback jitter | S | no |
| MIDI clock out | DONE | DONE | DONE-CI | as above | S | no |
| MIDI in (notes, CC, port list, hot-plug) | DONE | DONE (`midi.in`, `midi.ports`) | DONE-CI | as above | S | no |
| MIDI thru: a played key sounds the instrument and goes to MIDI out | DONE | PAGE (the page plays it, D16) | PAGE | note.on through the core | see section 9 | yes |
| MIDI clock in / SPP follow | DONE | FALLS BACK | FALLS BACK | section 1 | M | yes |
| Ableton Link | desktop | N/A | MISSING | section 1 | M | yes |
| MIDI learn / mapping in the page | DONE | PAGE: the page does learn and CC mapping itself from raw `midi.in` bytes (`N2-NOTES.md` 91: the shell forwards every channel message; `midi_in.cpp` 55 emits `midi.in`). Hardware not tried (checked 10 Dec) | PAGE (Mac CoreMIDI; Windows WinMM `midi_winmm.cpp` is UNVERIFIED on hardware) | none known | none | no |

## 8. Rendering / export

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Offline song render to WAV, stems, MIDI file (page OfflineAudioContext) | DONE | PAGE: `render.start` / `render.cancel` are refused ("renders do not go through the live host"), so export runs in the WebView as on the web. Works the same, but on the page engine, not the native one: whether memory allows a long stem export on the phone is UNKNOWN | PAGE (same) | an export that uses the native core | L | yes |
| Native offline renderer (`thunder_render`, `thunder-render` CLI) | N/A | DONE as a library: used for pad renders; song renders in tests and the CLI | DONE (same) | no page UI path to it | see above | yes |
| Pad renders on demand (MUT / GEN, re-render a pad) | DONE (Worker) | DONE (core's pad renderer through the shell) | DONE-CI | none known | none | no |
| Freeze / bounce a track (pump BOUNCE, FREEZE warm-up) | DONE | DONE-CI: the page has no "freeze a track to a sample" feature to port (nothing in `index.html`; its FREEZE is the pump synth, its BOUNCE the pump bouncing-ball delay, builds 707 and 790). Pump FREEZE: the core builds its spectra before play, `psyn_warm_type` (`pumpsynth.h` 49), and `pumpsynth_pads` (FREEZE and FREEZE live, `test_pumpsynth_pads.cpp` 114-115) passed. Pump BOUNCE as a track effect: `fx_swapfade` (`test_fx_swapfade.cpp` 98-100: VERB to BOUNCE, no click) passed (checked 10 Dec) | DONE-CI (same core code) | none known | none | no |
| RENDER FROM a row | DONE | PAGE | PAGE | `chaseEvs` not wired to the offline renderer | S | no |
| Export parity: the native engine's render equals the page's | N/A | -87.4 dB or better on the corpus (WORKPLAN / PICKUP 15 Nov numbers); live vs offline bit-exact for the live engines (`test_live_engines`) | same | none | none | no |

## 9. Hand-played pads and keys (and previews)

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Tap a pad, play keys (Z..M, Q..P), Synth page keyboard, MIDI keyboard, preview | DONE (page engine, `coreTake` takes the track over from the song) | PAGE (10 Dec update: the core call exists (`thunder_live_note_on` / `note_off`, #753) and both shells' page bridges now carry `note.on` / `note.off` (hello `caps.noteOn`, schema in `NOTE-ON-BRIDGE.md`; BRIDGES DONE 10 Dec, tests: desktop translator + session, Android translator unit test; the Android JNI is built by CI only); THE PAGE CLIENT IS NEXT, so until it sends them the following still holds). The page makes its own `AudioContext` for them, so a hand-played note sounds through the WebView's audio path, not the native engine's output, effects, mixer or meters, and it does not take over the song's track | PAGE (same) | `note.on` / `note.off` in the live API with pad / track targeting, track takeover, and the track's effects and chains | L | yes |
| Latency of a hand-played pad (the owner plays pads live) | DONE | UNKNOWN: owner test: on the Fold, native engine ON, tap a pad hard with a phone beside it recording both the tap sound on the glass and the speaker (or headphone) output, 20 taps, once with the song stopped and once with it playing; the number is the median gap from the tap thump to the pad sound. A pass is the owner's call (his N0 note was that 26 ms output was too high for finger drumming); I could not measure it from code | UNKNOWN: owner test: the same on the Mac and on Windows with the 500R8 as the output | measurement, then `note.on` | M | yes |
| Hand-played pads through …chains and track effects | DONE | MISSING in the page (it still uses its own graph); the core and both bridges are DONE 10 Dec (note.on goes through the track strip, effects and chains), page client next | MISSING | with `note.on` | in the L above | yes |
| Pad flashes (build 719, NOTES records) | DONE | DONE for the song's notes (CAP_NOTES); a hand-played pad flashes by the page's own path | DONE-CI | none | none | no |
| Live pad re-triggering with ALT / arrows, LP.SEL (page UI) | DONE | PAGE | PAGE | with `note.on` | in the L above | yes |
| Recording hand-played notes into the pattern while the native song plays | DONE | PAGE: same as section 5 (A): the page records on the native playhead's steps (`recHistNat`, `recKey`); `tests/native-rec.test.js` passed (checked 10 Dec); the played sound is the page's own (`note.on` is not in the API) | PAGE (same) | none known (hand-played sound outside the core stays under section 9) | none | no |

## 10. UI features that need engine support

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Track and master meters (builds 722 / 725, 70-float METERS record, 30 Hz) | DONE | DONE | DONE-CI | none | none | no |
| Per-effect level / dynamics meters, chains meters, mastering meters (M1 to M4: FXLVL, FXDYN, CHLVL, MASTERM) | DONE | DONE (CAP_METERS2) | DONE-CI | `trim` is read and ignored until M7 | S | no |
| Top bar master meter (build 725) | DONE | DONE | DONE-CI | none | none | no |
| Playhead / follow (build 708) | DONE | DONE | DONE-CI | none | none | no |
| CPU meter (build 717) | DONE | DONE | DONE-CI | none | none | no |
| Pad flashes (build 719) and dancing dogs (build 716) | DONE | DONE (NOTES record) | DONE-CI | none | none | no |
| Master scope / spectrum / oscilloscope, sound-page analysers (`createAnalyser` on the page's master at about 9151, 15069, 25029, 34152 and 34187 of `index.html`) | DONE | MISSING: the scope and spectrum screens read the PAGE master with `createAnalyser` (sound page `sndAnalyser` 15154-15158, drum-deck scope `specAnalyser` 34766-34769, stage spectrum 33845); a native run makes no page `AudioContext` or master sound, and the core has no sample tap (`live.h` METERS record is peaks / RMS; `N2-PAGE-CLIENT.md` G7 "N2 leaves the spectrum panel blank in native mode"). The header meter and track meters do work natively (`hmFrame` 34711) (checked 10 Dec) | MISSING (same) | a sample tap in the METERS or a new record (`spec` event) | M | yes |
| Chain In / Out and Track In meters (`n.an`, `n.anIn`, about 21952) | DONE | DONE-CI: with a native run the chains screen is fed CHLVL peaks for both Chain Out and Track In (`chNativeWant` 37440, `chNativeFeed` 37448-37451 passes `peaks` and `peaksIn`); `live_chlvl` passed (checked 10 Dec). Not fed natively: the live modulated-slider values, Meter / Limiter module read-outs, jack meters and bypass lights (next row) | DONE-CI (same) | none for these meters | none | no |
| Chains screen live read-outs: modulated slider values, Meter / Limiter module displays, jack meters, bypass lights (`mods`, `shows`, `jacks`, `byp`, `load`) | DONE (`index.html` 37460-37486) | MISSING: `chNativeFeed` sends only `peaks` and `peaksIn` (37450); `CORE-BRIDGE.md` 217 "Not metered, by ruling ... phase 2" (checked 10 Dec) | MISSING (same) | a telemetry record for the chains | M | no |
| Input meters in the recorder | DONE | DONE-CI (#708: `rec` meters drained by LiveBridge's pump; owner check pending) | DONE-CI (`rec` event, 15 Hz) | none | none | no |
| Latency and clock diagnostics, playback report | DONE | DONE | DONE-CI | none | none | no |

## 11. Files, save / load, Drive

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Open / Save / Save As (`.thunder`, `.json`) | DONE | DONE ("Save first" waits for the real save: builds 713 / 714) | DONE-CI (H8: dialogs, atomic write, S-1 path rules) | none known | none | no |
| Open file from the OS (double-click, file association) | N/A | MISSING: the shell is built (manifest VIEW / SEND filters 44-67, `SongFiles.onIntent` 384) but it holds the file until the page says `file.ready`, and nothing in the page or `thunder-core-client.js` says it or listens for `file.opened` (0 hits in beta `index.html`; `N2-NOTES.md` 30 Nov: "the page does not use `file.*` on Android"). A tapped `.thunder` opens the app without the file (checked 10 Dec) | Mac: DONE-CI (Info-extra.plist). Windows: PARTIAL: `--register-file-type` by hand; no installer yet | page side: send `file.ready`, load `file.opened` text (Android only) | S (Windows installer M) | no |
| Windows installer (Start menu entry, `.thunder` association without `--register-file-type` by hand; added 10 Dec) | DONE (web: nothing to install) | N/A | MISSING on Windows (NSIS / WiX); Mac: DONE-CI (zip, Info-extra.plist) | an installer | M | no |
| Single instance, hand-off of a second launch | N/A | N/A | DONE-CI | none | none | no |
| Open recent (last 64 paths) | DONE | MISSING: the page adds a recent entry only for a desktop path or a File System Access handle (`recentAdd` 27626, 27949; `DESK` 27554; `canFS` 27545), and an Android WebView has neither, so the list stays empty and the menu entry is hidden (`index.html` 15960). `SongFiles` `file.list` is not called by the page (checked 10 Dec) | DONE-CI | owner's call S-4 on the 64-path grant (desktop); Android: a page list of opened URIs, or `file.list` | S | no |
| Export WAV / zip / MIDI to a file | DONE | PAGE (section 8); how the file is handed to Android's share / storage is UNKNOWN | DONE-CI (`out-pick`, `out-write`, `out-show`) | Android hand-off, needs a check | S | no |
| Google Drive save / load (Google Identity Services sign-in, `accounts.google.com/gsi/client`) | DONE | UNKNOWN: owner test: on the Fold open Drive in the app and tap sign in; a pass is the Google account sheet appearing inside the app and a file listing after you accept. The code gives no popup handling: no `onCreateWindow`, `setSupportMultipleWindows` or `javaScriptCanOpenWindowsAutomatically` (`MainActivity.kt` 67-86), and Google refuses sign-in in embedded browsers, so a fail is likely (checked 10 Dec) | MISSING: both shells send a popup to the system browser and give the page no window (`main_win.cpp` 283-287 `NewWindowRequested` handled; `main_mac.mm` 325-328 returns nil), so the GIS popup cannot report back to the page; expected toast "Google sign-in didn't open (popup_failed_to_open)" (`index.html` 27809). The script itself is allowed (the CSP is report-only, `app_scheme.cpp` 46-48). One click on a Mac or Windows build confirms it (checked 10 Dec) | a native OAuth path (system browser and loopback, or paste a token) | M | no |
| Backups, helper reset, auto-save | DONE | DONE (page-side, local storage; stable/ and close data-loss waves 4 Dec) | DONE | none known | none | no |
| Check for updates / install | Electron updater | Android: check for new build (`UpdateCheck.kt`) | check-only: offers nothing from the test pre-releases; no download or install in the shells (H8) | an installing updater, and a real non-pre-release `v<n>` tag decision | M | no |
| Signed builds | Electron | signed APK on GitHub Releases | unsigned: Mac ad hoc signed, Windows no Authenticode (owner: no signed Mac build unless he sells it) | by decision | none | no |

## 12. The Perform screen (PERFORM page in `index.html`)

Not to be confused with the separate `thunder-perform-` repo (a different app).

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| PERFORM scenes, crossfade, macros, FILL, parts (`perf` call: `Seq::setXf / setMac / setFill`) | DONE | DONE (`Perf` LiveCall, `thunder_live_perf`) | DONE-CI | none known | none | no |
| PERFORM parts that swap instruments (the pads a part would play count as in use) | DONE | DONE-CI: SongFit judges every voice of the kit, in use or not (`songfit.cpp` 104-107), and the shell renders every kit voice (`pad_filler.cpp` 210), so a part-only voice is judged and rendered; the sequencer plays parts and PRT (`seq.cpp` 384-409, 968) and `seq_extra` plays parts with their own instruments (`seq-extra.mjs` 69) and passed (checked 10 Dec) | DONE-CI (same `songfit.cpp`, `pad_filler` logic through the desktop pad set) | none known | none | no |
| Playing the PERFORM pads by hand (clip-launch feel) | DONE | PAGE (section 9) | PAGE | `note.on` | in section 9 | yes |
| Perform-time mixer moves (vol / pan / mute / solo) | DONE | DONE (`MixSet`) | DONE-CI | none | none | no |

## 13. Platform items that are not features of the page

| Item | Android | Mac | Windows | Size | Top model |
|---|---|---|---|---|---|
| Builds the owner can install | signed APK 1413 (10 Dec, native 21ebea3) | rolling zip `desktop-native-test`, ad hoc signed, arm64 only (no Intel) | rolling zip, unsigned; menus sweep is a gate (738 checks, 6 known) | none | no |
| Owner hardware pass | Fold punch list open | Mac punch list open (MacBook only) | "Windows weekend pass" open | owner | no |
| iOS | not started (open decision, default: not before Android and Mac are settled) | | | L | yes |

## Recommended order to close the gaps, most-used first

The owner makes music on the desktop mostly, every song uses …chains, he plays pads live, and he records. Order:

1. **Recording (section 5).** (a) Today: test the desktop recorder with Native on and tell me the exact toast he sees when REC is on; set COUNT-IN OFF to stop REC kicking the song out (no code). (b) S to M: count-in on the native engine (page counts in with the native click, then PLAY with a future `t0`; the core pre-roll only if the click cannot start early). (c) S: confirm what "recording is off" is. (d) M: pattern-cut takes and monitoring on the native input. (e) L, Android: `RECORD_AUDIO`, input stream and `rec.*`. Top model for (b) if the core changes and for (e). **10 Dec: (b) and (e) are built (#623 / #625; #708, #713, #728, #731), and pattern takes too (#712). Left: monitoring, and the owner's device checks.**
2. **…chains completeness: C3 sidechain, C4 Resample, pump modules in chains. DONE-CI: sidechain #737 and Resample #734 merged 10 Dec; pump modules in chains 6 Dec (n1/chains-pump-service).** The text below is the 5 Dec reasoning. Every song of his uses chains; one `scin` / `scout`, Resample or pump module in any song puts the whole song on the old engine. First run `node native/tools/census.mjs` on his own `.thunder` songs to see which of the three he actually uses; do only those. This may move to number 1 if the census says his songs already hit them.
3. **Hand-played pads and keys through the core: `note.on` / `note.off` (L, yes).** He plays pads live and records; today a hand-played note sounds through the WebView, outside the native effects, chains and meters, with unmeasured latency. Measure the latency first (S), then build pad / track targeting with track takeover, then chains and effects for hand-played notes. **10 Dec: the core call (#753) and both shells' bridges (`note.on` / `note.off`, `NOTE-ON-BRIDGE.md`) are done; the page client (send them while the native engine plays the song, hello `caps.noteOn`) is next, then the latency measurement.**
4. **Pump synths' live twins and …waves live as live-host kinds (M, yes), with track masks for live pads (S to M, yes).** The pump twins are DONE-CI (6 Dec, #649), so the "plays its rendered twin" warning is gone for them. Left: …waves live, and the 10.9 MB per live pad. A `wavesl` pad does not warn: it puts the whole song on the old engine (SongFit `engine` reason, checked 10 Dec), so …waves live is a fall-back, not a silent twin.
5. **SoundFont in the live host: `font_add`, `pad_sf` (M, yes).** DONE-CI for the GM font (merged 10 Dec, #736). Left: the owner's own fonts (the page sends the bytes) and a GM preset the budget refuses (whole-keyboard piano, about 191 MB, on the phone's 128 MiB).
6. **MIDI clock follow, song position in (M, yes).** Needed for a song that follows hardware.
7. **Ableton Link in the desktop shells (M, yes).** Desktop only; the shell says `available:false`.
8. **Live pool swap during a play, CAP_LIVE_SWAP, and a live pump-effect swap (M each, yes).** So an edit is heard at once, not after STOP. First half DONE-CI 10 Dec (n1/live-swap, the live pool); the pump-effect swap (D1) is left.
9. **Time-stretch (L, yes).** DONE-CI (merged 10 Dec, #740): pre-rendered stretched pads, as the page does; only songs using `sync` 2 / 3 or `sx`.
10. **Check-and-close list (S each, mostly no). 10 Dec: the analysers (section 10), step components and master-column commands (section 2), Drive sign-in (section 11), parts that swap instruments, freeze / bounce and MIDI learn were checked and are answered in their rows. Still open: the Windows installer and Android / Windows hardware passes (sections 7, 11, 13), pad-effect types still Other (section 0), Android device choice (section 6), and the two owner tests marked UNKNOWN (hand-played pad latency, Drive sign-in on the Fold).**
11. **Android file handling in the page (S, no).** The shell side exists (`SongFiles`, manifest filters) but the page never says `file.ready` or reads `file.opened`, and its Open recent list stays empty in a WebView: a `.thunder` tapped in a file manager does not open, and there is no recent list (section 11).
12. **Drive sign-in on the desktop shells (M, no).** The GIS popup goes to the system browser with no window handed back, so sign-in cannot finish; needs a native OAuth path (section 11).
13. **Spectrum and scope in a native run (M, yes) and the chains screen's live read-outs (M, no).** Both screens are blank or partial while the native engine plays (section 10).

Everything marked UNKNOWN is a check, not a guess; a later session should answer each by running the named test or reading the named file, and replace the word with DONE / MISSING and a date.
