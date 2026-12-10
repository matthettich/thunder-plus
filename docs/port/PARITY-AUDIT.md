# Web vs native parity audit

Written 5 Dec 2026 (Opus, for the owner). Web app = `beta` (build 750). Native = `native` at e614c4a8a (#582). Read-only audit: no code changed.

**The goal (owner):** Android, Mac and Windows have every feature the web app has. **Who plays what:** on Android the native engine is the default; on Mac and Windows the page plays natively only when the owner picks Settings > Sound > Sequencer "Native (beta)" (`wanted()` in `thunder-core-client.js`). Anything the native engine cannot play makes the page hand the PLAY back to the old (Web Audio) engine for the whole song, with a toast "Not using Native (beta) for this song: ...". So most gaps below show up as that toast, not as silence.

**How to read the tables.** Cell words: DONE (built, tested in CI), DONE-CI (built; only CI ran it, no hardware), PARTIAL (said what), FALLS BACK (the song or the action goes to the old engine), PAGE (the page does it with Web Audio in the WebView; the native engine is not involved), MISSING, N/A (the web app has none either), UNKNOWN (not checked: needs a check, nothing guessed). Size: S under a day, M a few days, L a week or more. "Top model": yes where the work is on the audio thread or needs a design first.

**How the evidence was gathered.** `native/android/app/src/main/cpp/songfit.cpp` (every reason code), `thunder-core-client.js` `refusal()` and `index.html` `blocked:` (line ~25595 on beta), `live.h` CAP_* bits and its "NOT IN THIS API" paragraph, `bridge_translator.{kt,cpp}` (what each shell refuses), `native/tools/census.mjs` (its FXC list matches beta's `FXC`: 116 codes, no difference), `LIVE-ENGINES-HOST-NOTES.md`, H6 to H9, `WORKPLAN.md`, `PICKUP.md` and the beta HANDOVER "PICK UP HERE" blocks of 4 and 5 Dec. Nothing was run on a device; "DONE-CI" is the most any desktop row can claim until the owner's punch list is answered.

## 0. What drops a song out of the native engine today

| Code / text (where) | When | Native state | Size | Top model |
|---|---|---|---|---|
| `no-chains`, `no-effects`, `too-big`, `unreadable` (SongFit) | build lacks the bit, song over the byte limit, JSON unreadable | not hit in normal builds (CAP_EFFECTS and CAP_CHAINS are set in every build) | none | no |
| `sidechain` (SongFit) | a chains patch has a `scin` / `scout` module | FALLS BACK. `live.h`: chains host sidechain taps and sends are C3, not built | L | yes |
| `resample` (SongFit) | a chains patch has a Resample module | IN REVIEW (9 Dec, n1/chains-resample): takes copied by `thunder_live_collect`, handed out by `thunder_live_resample_poll` (live.h 6c), sent to the page as `chains.resample.chunk` / `chains.resample` events; SongFit drops the reason when the core has `THUNDER_LIVE_CAP_RESAMPLE`. The PAGE still needs a handler for those events (it does not exist on beta) | M | yes |
| `pump-in-chain` (SongFit, `kPumpInChainServiced`) | a chains patch has a pump module (ptube psnap pgate pecho pspring pverb pgrain pvox ptune pcrush pswirl pstutter ptwang) | DONE-CI (6 Dec, n1/chains-pump-service): `thunder_live_collect` drives the pump `service()` (`ChainsHost::serviceSpares`), `kPumpInChainServiced = true`, the reason is no longer given. A build without the pump library plays the song with the modules passing the sound dry and a SongFit warning. Test: ctest `live_chains_pump`. Owner punch-list item pending (Fold) | none | no |
| `module` (SongFit) | a chains module type `chains::cdef` does not know | tables are generated from `chains-worklet.js` and drift-checked, so only a new web module can trip it | S per module | no |
| `stretch` (SongFit) | an instrument with `sync` 2 or 3, or `sx` (time-stretch) | IN REVIEW (n1/live-stretch, THUNDER_LIVE_CAP_STRETCH bit 24): the stretched pads are rendered on the control thread (stretchData / oldschoolData bit for bit) and played as pads; SongFit no longer gives the reason with the cap. Tests: ctest `stretch_web`, `stretch`, `live_stretch`. Needs Fable's review | none once merged | yes |
| `lxp` (SongFit) | live transpose (LXP) on and the song has key-follow instruments | n1/live-lxp (draft PR, needs review): thunder_live_lxp + THUNDER_LIVE_CAP_LXP; with the cap the reason is not given | M | yes |
| `clock-follow` (SongFit; page `midi.clkIn`) | the page follows an external MIDI clock | FALLS BACK | M | yes |
| `font` (SongFit) | a pad uses a SoundFont | PLAYS when the pad's font is the built-in General MIDI font (n1/live-soundfont: CAP_SF set, LiveHost font_add / pad_sf, the shells' applySfPads; bit-equal to SongRenderer, test `live_sf`). STILL FALLS BACK for a font of the page's IndexedDB (the shell cannot read it: the page would have to send the bytes) and for a preset the budget refuses (the whole piano, 191 MB, on a phone's 128 MiB) | M | yes |
| `no-lxr` (SongFit) | an LXR pad in a build without the LXR module | LXR is ON in the Android and desktop builds, so not hit in the owner's builds (it would be in a closed build: IF-SOLD.md) | none | no |
| `engine` (SongFit) | a pad's engine or layer stack the core cannot render | engine lists are generated and tested; any new web engine trips it until ported | per engine | yes |
| `pad-effect` (SongFit) | a pad effect type the core does not host (`EngFx::Kind::Other`) | UNKNOWN which types are still Other after #314 / PFX-NOTES: needs a check (run `test_android_live_engine` on the owner's kits) | S to M | no |
| twins warning (SongFit warn, not a fall-back) | pump synths' live twins (pmonol ... pbreakl) | PARTIAL: the pad plays its rendered sample, not the live synth | M | yes |
| `no-kit` (pending) / "the kit has not reached the native engine yet" (page) | PLAY before kit.load answered | transient | none | no |
| "pad memory ..." (page `NC.padProblem`) | a pad's buffers exceed `max_pad_bytes` (E_LIMIT / E_MEMORY) | FALLS BACK; live pads cost up to 10.9 MB each (Voice) because every pad gets nodes on all 33 tracks | M | yes |
| "the native engine is not running" / "stopped on this song earlier" (page) | engine down, no beat for BEAT_PLAY_MS, or the engine died on this song | by design | none | no |
| "a pattern recording take needs the old engine" (page `blocked`) | recorder window in PATTERN (sync) mode armed or starting | FALLS BACK. On the desktop native input the page forces a free take, so it is not hit there (`rcdStart`); hit whenever the input is not the native one | see 5 | no |
| "the REC count-in needs the old engine" (page `blocked`) | tracker REC on, COUNT-IN not OFF (default is 1 BAR: `recS.cnt` = 1), PLAY from stopped | FALLS BACK on every platform, by default | S to M | see 5 |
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
| Time-stretch (instrument `sync` 2 / 3, `sx`, OLDSCHOOL) | DONE | IN REVIEW (n1/live-stretch) | IN REVIEW (n1/live-stretch; the offline renderer too) | Fable's review; the owner's ear on the Fold and a computer | S | yes |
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
| Step components RST RUP RDN MUL SWP GTO SPK PUL HLD (build 704) | DONE | UNKNOWN: they are in the census list; `ENGINE-INVENTORY` said "native port not done" on 28 Nov and no later note says they were ported. Needs a check: run `seq-extra.mjs` / a golden on a song that uses them | UNKNOWN (same code) | possibly the whole group | M | yes |
| KN1..KN8 knobs, k1..k8 params | DONE | DONE (knob module and chains params) | DONE-CI | none known | none | no |
| MOD: RLF LD1..LD8 LS1..LS8, 8 LFOs, RATE SYNC / LINES, modes, triggers, PHASE, drawn shapes | DONE (builds 734 to 745) | DONE (native halves of builds 1 to 4 merged, #556) | DONE-CI | owner's Fold punch list for the MOD builds is still open (HANDOVER) | S | no |
| MUT / GEN / PRB variations (pad re-render on demand) | DONE | DONE (`buf.use kind var`) | DONE-CI | none known | none | no |
| Master column commands (`MST_FXC`) | DONE | UNKNOWN: not named in any native note I read; needs a check | UNKNOWN | possibly | S | no |

## 3. Instruments and engines

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Sampler pads: layers, one-shots, loop, reverse, choke, poly, slices / CHOP | DONE | DONE (rendered path; CHOP-NOTES) | DONE-CI | none known | none | no |
| Layered voice oscillator types, Plaits / Elements and the other rendered engines (tone modal swarm drift piano ep organ breath strings fmdrum wind phase partials skin chip table vector scanned resynth bytebeat blip) | DONE | DONE (rendered by the core; parity goldens at -80 to -100 dB) | DONE-CI | 70 cases left out of the pump-synth gate by name (TRACT, ORBIT, some GLOSS / STRIKE / FREEZE, and since PUMP-SYNTHS-8 31 PRISM / ZIP cases: structural check only) | S | yes |
| Live engines: Bass, Voice, Acid, Machine | DONE | DONE (#566: LivePool, CAP_ENGINES 0x1E0) | DONE-CI | audio-thread pool swap awaits Fable's review (`LIVE-ENGINES-HOST-NOTES.md` section 3); no swap DURING a play (CAP_LIVE_SWAP unset: an edit is heard after STOP); every live pad has nodes on all 33 tracks (about 10.9 MB for Voice) | M | yes |
| Pump synths, rendered (all 21: pmono ppoly pcoil porbit pfold pgloss ptract pstrike pboing px0x plife pfreeze pwob, and since PUMP-SYNTHS-8 pacid pkit pmodal pphase pprism pvector pzip pbreak) | DONE | DONE (U33 `XKind::Psyn`, rendered; the eight added ones: PUMP-SYNTHS-8-NOTES.md) | DONE-CI | the File sources of ZIP / PRISM / BREAK are left out (the page leaves them out too: no sound) | none | no |
| Pump synths, live twins (pmonol ... pbreakl) | DONE | PARTIAL: plays its rendered twin, with a SongFit warning (the eight added twins pacidl ... pbreakl too since PUMP-SYNTHS-8; Android's pad_filler keeps all 21 dry) | PARTIAL (same) | live lanes `PumpSynth` as LivePool kinds (the eight added ones: step C, the warm before a voice is armed) | M | yes |
| …waves, rendered (U30 graph and runner) | DONE | DONE | DONE-CI | none known | none | no |
| …waves live (`wavesl`, `WavesLiveProc`) | DONE | UNKNOWN: not a LivePool kind (LIVE-ENGINES-HOST-NOTES "Not done"); SongFit has no twins warning for it, so whether the pad plays its rendered twin silently needs a check | UNKNOWN (same) | live host kind | M | yes |
| …waves live edits while playing (build 706) | DONE | UNKNOWN (no live-host call for a waves doc) | UNKNOWN | likely missing | M | yes |
| SoundFont pads (SF2 / SF3) | DONE | GM font: PLAYS (n1/live-soundfont); user fonts: FALLS BACK (`font`) | GM font: PLAYS; user fonts: FALLS BACK | user fonts need the page to send the font's bytes (a new bridge message) | M | yes |
| LXR drum module (lxdrum lxsnare lxcym lxhat) | DONE | DONE rendered (optional GPL module ON in owner builds; 819 / 819 cases bit-identical Windows vs Linux, #476) | DONE-CI | live LXR lanes (the module's seam is rendered only; live transpose is thunder_live_lxp, n1/live-lxp) | M | yes |
| Sampler features: key-follow with LXP | DONE | n1/live-lxp: thunder_live_lxp (JS goldens equal) | n1/live-lxp | review and merge | M | yes |
| Sampler: wavetable / resynth data (`wtData`, `rsData`), bbExpr | DONE | UNKNOWN: engines are listed; per-voice data inputs (`put` kinds `wt`, `ir`, `sample`) are refused as an `err` event by Android's translator, so a voice that needs them depends on pad renders being made by the shell. Needs a check on a song with a `wtData` voice | UNKNOWN | possibly | S | no |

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
| Live swap of a pump effect during play | DONE | MISSING (D1; `psetPump` exists in C++, one command is 1.1 KB) | MISSING | a change that adds or removes a pump effect mid-song: UNKNOWN whether the page falls back or the edit waits for a STOP | M | yes |
| MODFX (modular track effect, Marbles / Tides) | DONE | DONE (U19 / U21; mods build is strict, gated at -100 dB against the fast-math wasm) | DONE-CI | Marbles / Tides re-creation after a bad value allocates inside `process` (WORKPLAN section 9) | S | yes |
| …chains: modules, patch edits (`chain.edit`), CHN on / off, knobs, MOD targets | DONE | DONE (U31, C2: `thunder_live_chain_edit`; NaN scrub #551) | DONE-CI | see the next three rows | none | no |
| …chains: sidechain taps and sends (`scin`, `scout`) | DONE | FALLS BACK | FALLS BACK | C3 | L | yes |
| …chains: Resample module | DONE | IN REVIEW (n1/chains-resample: takes bit-exact with the worklet, ctest `chains_resample` / `live_chains_resample`) | IN REVIEW | the page's handler for `chains.resample` (beta) | S | no |
| …chains: pump modules inside a chain (ptube psnap pgate pecho pspring pverb pgrain pvox ptune pcrush pswirl pstutter ptwang) | DONE | DONE-CI (6 Dec: the pump `service()` driver, `LiveHost::collect` -> `ChainsHost::serviceSpares`) | DONE-CI (same core path) | none known; device run pending | none | no |
| …chains: 20 ms CHN switch ramp | DONE | MISSING (live.h "NOT IN THIS API", C4): a click when a chain is switched on mid-song, UNKNOWN how loud | MISSING | the ramp | S | yes |
| …waves as an effect module in chains / track | DONE | DONE (shared module tables; `waves-gen.mjs`) | DONE-CI | none known | none | no |
| Pad (per-voice) effects | DONE | PARTIAL: a type the core does not host is a `pad-effect` fall-back reason; which types is UNKNOWN (needs a check) | PARTIAL / UNKNOWN | the unhosted types | S to M | no |

## 5. Recording (owner, 5 Dec: turning REC on says recording is off and drops out of the native engine)

Two different things are called recording on the web app. (A) The tracker REC button (`rec.on`: notes you play go into the track under the cursor as the song runs, with a count-in). (B) The audio recorder window (`RCD`: records the audio input into a take that becomes a sample, `rcdOpen` / `rcdStart`).

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| (A) REC with a count-in, then PLAY | DONE (old engine: the page counts in with its own clicks) | FALLS BACK ("the REC count-in needs the old engine"; COUNT-IN default is 1 BAR) | FALLS BACK (same page rule) | count-in on the native engine | S to M | yes (core) |
| (A) REC with count-in OFF, PLAY running | DONE | UNKNOWN: not blocked by `blocked()`; whether the notes land on the right step depends on the page's native playhead (PC5) and on hand-played notes sounding through the page (section 9). Needs a check on the Fold | UNKNOWN (same) | likely PARTIAL | S | no |
| (A) Metronome while recording (METRONOME: REC) | DONE | DONE (native click, `metroSync`) | DONE-CI | count-in click | see first row | yes |
| (A) Note input from a MIDI keyboard into the pattern | DONE | PARTIAL: MIDI in works (U36); notes go to the page, which writes the pattern; sound is the page's (section 9) | PARTIAL (CoreMIDI Mac; WinMM Windows, UNVERIFIED) | note.on through the core | see section 9 | yes |
| (B) Audio input device, channel pick, meters | DONE | MISSING: no `RECORD_AUDIO` permission in `AndroidManifest.xml`, no `rec.*` / `dev.*` in `BridgeTranslator.kt` (they are answered "recording is not on the live host"), hello caps `inputs` / `devices` are false, so the page's `natIn()` is null and it falls back to the browser's input, which the WebView has no permission for | DONE-CI: `rec.arm` / `rec.start` / `rec.stop` / `take` / `take.free`, 28-input capture, input meters (H7; Mac CoreAudio, Windows WASAPI #562). Hardware gates still open: 28 inputs on the Cranborne 500R8, mic prompt, unplug | Android input; desktop verification | Android L; desktop S (owner's test) | yes (Android: input callback and clock) |
| (B) Free take (Record to Stop) with the native engine playing | DONE | MISSING | DONE-CI (the page uses `rcdOpenNat`; `hostNs0` and `latencyFrames` come back for alignment) | verification of the alignment against the song | S | no |
| (B) Pattern-cut take (default mode `sync`: armed, starts at a pattern edge, ends after N patterns) | DONE | MISSING | MISSING on the native input: the page says "a take runs from Record to Stop; it is not cut at pattern edges yet"; on any other input it sets `RCD.sync`, which falls back to the old engine | pattern-edge start / stop (page side: cut the take after it arrives, using the song position and `hostNs0`) | M | no |
| (B) Monitoring the input through the output | DONE | MISSING | UNKNOWN: `rcdOpenNat` sets `mon:null`, so monitoring through the native path looks absent; needs a check | monitor path in the output callback | M | yes |
| (B) Take fetched whole after Stop (up to 64 MiB per call) | DONE | MISSING | DONE-CI | none | none | no |
| (B) Input lost mid-take (device unplugged) | DONE | MISSING | DONE-CI (`rec.done partial`) | hardware unplug test | S | no |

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
| Multi-channel input, 28 inputs | DONE (helper) | MISSING (section 5) | DONE-CI, hardware gate open | owner test | S | no |
| Output routing: several stereo outs per bus (`out` mix key) | DONE | DONE (`MixSet key 6`) | UNKNOWN: how many hardware outputs the miniaudio device opens (the shell opens a stereo output as far as I read); needs a check against the 500R8's outputs | multi-output opening | M | yes |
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
| MIDI learn / mapping in the page | DONE | UNKNOWN: page-side, depends on MIDI in events reaching it | UNKNOWN | likely none | S | no |

## 8. Rendering / export

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Offline song render to WAV, stems, MIDI file (page OfflineAudioContext) | DONE | PAGE: `render.start` / `render.cancel` are refused ("renders do not go through the live host"), so export runs in the WebView as on the web. Works the same, but on the page engine, not the native one: whether memory allows a long stem export on the phone is UNKNOWN | PAGE (same) | an export that uses the native core | L | yes |
| Native offline renderer (`thunder_render`, `thunder-render` CLI) | N/A | DONE as a library: used for pad renders; song renders in tests and the CLI | DONE (same) | no page UI path to it | see above | yes |
| Pad renders on demand (MUT / GEN, re-render a pad) | DONE (Worker) | DONE (core's pad renderer through the shell) | DONE-CI | none known | none | no |
| Freeze / bounce a track (pump BOUNCE, FREEZE warm-up) | DONE | UNKNOWN: BOUNCE and FREEZE are in the pump pin; page-side freeze of a track to a sample uses the page's render (needs a check) | UNKNOWN | possibly none | S | no |
| RENDER FROM a row | DONE | PAGE | PAGE | `chaseEvs` not wired to the offline renderer | S | no |
| Export parity: the native engine's render equals the page's | N/A | -87.4 dB or better on the corpus (WORKPLAN / PICKUP 15 Nov numbers); live vs offline bit-exact for the live engines (`test_live_engines`) | same | none | none | no |

## 9. Hand-played pads and keys (and previews)

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Tap a pad, play keys (Z..M, Q..P), Synth page keyboard, MIDI keyboard, preview | DONE (page engine, `coreTake` takes the track over from the song) | PAGE: `note.on` / `note.off` are refused (live.h "NOT IN THIS API", D16). The page makes its own `AudioContext` for them, so a hand-played note sounds through the WebView's audio path, not the native engine's output, effects, mixer or meters, and it does not take over the song's track | PAGE (same) | `note.on` / `note.off` in the live API with pad / track targeting, track takeover, and the track's effects and chains | L | yes |
| Latency of a hand-played pad (the owner plays pads live) | DONE | UNKNOWN: WebView audio latency not measured here; the N0 result was 26 ms output with the screen on for the native engine, which the owner judged high for finger drumming (WORKPLAN section 9) | UNKNOWN | measurement, then `note.on` | M | yes |
| Hand-played pads through …chains and track effects | DONE | MISSING (they bypass them: the page's own graph) | MISSING | with `note.on` | in the L above | yes |
| Pad flashes (build 719, NOTES records) | DONE | DONE for the song's notes (CAP_NOTES); a hand-played pad flashes by the page's own path | DONE-CI | none | none | no |
| Live pad re-triggering with ALT / arrows, LP.SEL (page UI) | DONE | PAGE | PAGE | with `note.on` | in the L above | yes |
| Recording hand-played notes into the pattern while the native song plays | DONE | UNKNOWN (section 5) | UNKNOWN | needs a check | S | no |

## 10. UI features that need engine support

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Track and master meters (builds 722 / 725, 70-float METERS record, 30 Hz) | DONE | DONE | DONE-CI | none | none | no |
| Per-effect level / dynamics meters, chains meters, mastering meters (M1 to M4: FXLVL, FXDYN, CHLVL, MASTERM) | DONE | DONE (CAP_METERS2) | DONE-CI | `trim` is read and ignored until M7 | S | no |
| Top bar master meter (build 725) | DONE | DONE | DONE-CI | none | none | no |
| Playhead / follow (build 708) | DONE | DONE | DONE-CI | none | none | no |
| CPU meter (build 717) | DONE | DONE | DONE-CI | none | none | no |
| Pad flashes (build 719) and dancing dogs (build 716) | DONE | DONE (NOTES record) | DONE-CI | none | none | no |
| Master scope / spectrum / oscilloscope, sound-page analysers (`createAnalyser` on the page's master at about 9151, 15069, 25029, 34152 and 34187 of `index.html`) | DONE | UNKNOWN: the native engine sends peak / RMS only, no sample tap. These analysers hear the page's own master, which is silent during a native run. Which screens use them, and what they show during a native run, needs a check by looking at each | UNKNOWN (same) | a sample tap in the METERS or a new record | M | yes |
| Chain In / Out and Track In meters (`n.an`, `n.anIn`, about 21952) | DONE | PARTIAL: CHLVL gives levels; the "Track In" analyser needs a check | UNKNOWN | possible | S | no |
| Input meters in the recorder | DONE | MISSING | DONE-CI (`rec` event, 15 Hz) | Android input | section 5 | yes |
| Latency and clock diagnostics, playback report | DONE | DONE | DONE-CI | none | none | no |

## 11. Files, save / load, Drive

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| Open / Save / Save As (`.thunder`, `.json`) | DONE | DONE ("Save first" waits for the real save: builds 713 / 714) | DONE-CI (H8: dialogs, atomic write, S-1 path rules) | none known | none | no |
| Open file from the OS (double-click, file association) | N/A | UNKNOWN: not in any note I read for Android | Mac: DONE-CI (Info-extra.plist). Windows: PARTIAL: `--register-file-type` by hand; no installer yet | Windows installer (NSIS / WiX) | M | no |
| Single instance, hand-off of a second launch | N/A | N/A | DONE-CI | none | none | no |
| Open recent (last 64 paths) | DONE | UNKNOWN | DONE-CI | owner's call S-4 on the 64-path grant | S | no |
| Export WAV / zip / MIDI to a file | DONE | PAGE (section 8); how the file is handed to Android's share / storage is UNKNOWN | DONE-CI (`out-pick`, `out-write`, `out-show`) | Android hand-off, needs a check | S | no |
| Google Drive save / load (Google Identity Services sign-in, `accounts.google.com/gsi/client`) | DONE | UNKNOWN: the sign-in popup inside the Android WebView and the desktop WKWebView / WebView2 was not examined by any native note I found | UNKNOWN | needs a check on each shell | M | no |
| Backups, helper reset, auto-save | DONE | DONE (page-side, local storage; stable/ and close data-loss waves 4 Dec) | DONE | none known | none | no |
| Check for updates / install | Electron updater | Android: check for new build (`UpdateCheck.kt`) | check-only: offers nothing from the test pre-releases; no download or install in the shells (H8) | an installing updater, and a real non-pre-release `v<n>` tag decision | M | no |
| Signed builds | Electron | signed APK on GitHub Releases | unsigned: Mac ad hoc signed, Windows no Authenticode (owner: no signed Mac build unless he sells it) | by decision | none | no |

## 12. The Perform screen (PERFORM page in `index.html`)

Not to be confused with the separate `thunder-perform-` repo (a different app).

| Feature | Web | Android native | Desktop native | Missing natively | Size | Top model |
|---|---|---|---|---|---|---|
| PERFORM scenes, crossfade, macros, FILL, parts (`perf` call: `Seq::setXf / setMac / setFill`) | DONE | DONE (`Perf` LiveCall, `thunder_live_perf`) | DONE-CI | none known | none | no |
| PERFORM parts that swap instruments (the pads a part would play count as in use) | DONE | UNKNOWN: pad rendering for parts' instruments is the page's job (PC2); SongFit judges the kit's voices, not each part's | UNKNOWN | possibly a part-only voice that is never judged | S | no |
| Playing the PERFORM pads by hand (clip-launch feel) | DONE | PAGE (section 9) | PAGE | `note.on` | in section 9 | yes |
| Perform-time mixer moves (vol / pan / mute / solo) | DONE | DONE (`MixSet`) | DONE-CI | none | none | no |

## 13. Platform items that are not features of the page

| Item | Android | Mac | Windows | Size | Top model |
|---|---|---|---|---|---|
| Builds the owner can install | signed APK 1192 | rolling zip `desktop-native-test`, ad hoc signed, arm64 only (no Intel) | rolling zip, unsigned; menus sweep is a gate (738 checks, 6 known) | none | no |
| Owner hardware pass | Fold punch list open | Mac punch list open (MacBook only) | "Windows weekend pass" open | owner | no |
| iOS | not started (open decision, default: not before Android and Mac are settled) | | | L | yes |

## Recommended order to close the gaps, most-used first

The owner makes music on the desktop mostly, every song uses …chains, he plays pads live, and he records. Order:

1. **Recording (section 5).** (a) Today: test the desktop recorder with Native on and tell me the exact toast he sees when REC is on; set COUNT-IN OFF to stop REC kicking the song out (no code). (b) S to M: count-in on the native engine (page counts in with the native click, then PLAY with a future `t0`; the core pre-roll only if the click cannot start early). (c) S: confirm what "recording is off" is. (d) M: pattern-cut takes and monitoring on the native input. (e) L, Android: `RECORD_AUDIO`, input stream and `rec.*`. Top model for (b) if the core changes and for (e).
2. **…chains completeness: C3 sidechain, C4 Resample, pump modules in chains (L / M / M, yes; pump modules in chains DONE-CI 6 Dec, n1/chains-pump-service).** Every song of his uses chains; one `scin` / `scout`, Resample or pump module in any song puts the whole song on the old engine. First run `node native/tools/census.mjs` on his own `.thunder` songs to see which of the three he actually uses; do only those. This may move to number 1 if the census says his songs already hit them.
3. **Hand-played pads and keys through the core: `note.on` / `note.off` (L, yes).** He plays pads live and records; today a hand-played note sounds through the WebView, outside the native effects, chains and meters, with unmeasured latency. Measure the latency first (S), then build pad / track targeting with track takeover, then chains and effects for hand-played notes.
4. **Pump synths' live twins and …waves live as live-host kinds (M, yes), with track masks for live pads (S to M, yes).** Removes the "plays its rendered twin" warning and the 10.9 MB per live pad. Check first whether a `wavesl` pad warns at all (UNKNOWN).
5. **SoundFont in the live host: `font_add`, `pad_sf` (M, yes).** BUILT for the GM font (n1/live-soundfont, NEEDS FABLE REVIEW). Left: user fonts (the page sends the bytes), a key list for big presets on the phone.
6. **MIDI clock follow, song position in (M, yes).** Needed for a song that follows hardware.
7. **Ableton Link in the desktop shells (M, yes).** Desktop only; the shell says `available:false`.
8. **Live pool swap during a play, CAP_LIVE_SWAP, and a live pump-effect swap (M each, yes).** So an edit is heard at once, not after STOP.
9. **Time-stretch (L, yes).** Built on n1/live-stretch (in review): pre-rendered stretched pads, as the page does; only songs using `sync` 2 / 3 or `sx`.
10. **Check-and-close list (S each, mostly no): analysers and scopes during a native run (section 10), step components RST..HLD and master-column commands (section 2), Drive sign-in in the three shells (section 11), the Windows installer and Android / Windows hardware passes (sections 7, 11, 13), pad-effect types still Other (section 0), Android device choice and multi-output opening on desktop (section 6).** Each is an UNKNOWN above: a check before any code.

Everything marked UNKNOWN is a check, not a guess; a later session should answer each by running the named test or reading the named file, and replace the word with DONE / MISSING and a date.
