# Thunder Plus code audit (28 Dec 2026)

Read-only audit. Nothing in the repo was changed, committed or pushed.

- **Audited:** `beta` at build 921 (commit 3281016) and `native` at page build 920 (commit b7f2659).
- **How:** eight review agents, one per area. Lead check: 20 of the 22 items in section 1 were re-read in the code or re-run by the lead (each row says which). Section 2 items were not re-checked.
- **Result:** 59 separate findings (one was found twice). 1 is rated critical by its reviewer, 13 high, the rest medium or low. No XSS, no memory-safety fault and no audio-thread allocation or lock was found in the native core that was read.
- **Coverage is partial.** `index.html` is 47,000 lines and was audited by subsystem, not line by line. What nobody read is listed in section 3.

Status words: **reproduced** = a script was run and showed it. **checked in code** = the lead read the code path and it does what the finding says; not run in the app. **reported** = the reviewer's finding, not re-checked by the lead.

Full detail for every item (file, lines, failure steps, what was ruled out) is in section 4, under the same numbers (e.g. S1 = Sequencer finding 1).

## 1. Fix first

### Can lose a song, a file or a recording

| # | Problem | Where | Status |
|---|---------|-------|--------|
| D2 | **Save to Drive overwrites a different song with the same name, with no question.** The target is the newest Drive file with the project's name; every new project is "Song 1". | beta `index.html` `driveSave` ~32731 | checked in code |
| N1 | **Android: a failed Save as over an existing song deletes that song.** `writeNew` deletes the file on any failure, assuming it was new. | native `SongFiles.kt` 385-396 | checked in code |
| D1 / U1 | **Undo after a MONO / POLY TRACKS change (kit slot per track on) restores the notes but not the sounds.** Tracks play each other's instruments, and it is saved. Found by two reviewers. | beta `index.html` `ntrRemap` / `setTracks` 33677-33730 | checked in code |
| D3 | **Startup sample clean-up deletes audio used only by the default project.** `smpTidy` never scans the saved default song. | beta `index.html` `smpTidy` 19315 | checked in code |
| A1 | **Browser / Android web: losing the input device mid-recording throws the whole take away.** The helper and native paths keep it. | beta `index.html` 21278 → `rcdAbort` | checked in code |
| M1 | **A finished …chains Resample take re-arms after the next chains edit and records over the same pad.** The host sets `rec:0` but never tells the editor, whose next save sends `rec:1` back. | beta `index.html` `resampleApply` 26813, `thunderChains.save` 23771 | checked in code (reviewer: likely) |
| D5 | **Duplicate track can overwrite a bus's effects and mixer settings.** A track with no blocks counts as free even when it holds effects. | beta `index.html` `dupTrack` 35664 | checked in code |
| E1 | **A pushed `-beta` tag is published as a normal release**, so stable installs are offered the beta. | beta `.github/workflows/desktop.yml` 133 (`PRE`) | checked in code |

### Wrong playback

| # | Problem | Where | Status |
|---|---------|-------|--------|
| S1 | **A song row is never played when no track carries over from the row before.** Row 0 on track 1 only, row 1 on track 2 only: row 0 repeats for ever, a render ends after row 0, LOOP SEL over both rows stops. A block on the master column across both rows hides it. Same logic in native `seq.cpp`. | beta `index.html` `wake` 28203, wrap 28681 | reproduced |
| S2 | **Swing differs between Song and Phrase playback.** Song mode counts the step twice. At SWING 66 with SWING NOTE = 8ths the song has no swing and runs about 32% slow. Fixing it changes how existing swung songs sound: needs your pick of which is right. | beta `index.html` 28128, 28427; native `seq.cpp` 589, 941 | reproduced |
| S6 | **An LPB command in a track column splits the tracks**: lower-numbered tracks keep the old length for that row. | beta `index.html` 28469 | reproduced |
| S3 | **RESUME on the audio-thread sequencer drops each track's own position.** `coreO` does not pass `at` / `atRef`. HANDOVER says this was fixed; it only works on the Page sequencer. | beta `index.html` `coreO` 31193 | reported |
| S4 | **Screen-off hand-over, RESUME and PLAY from mid-song lose TPO tempo** (and LPB, groove, last instrument). Partly known (HANDOVER 1432). | beta `index.html` `chaseEvs` 30741 | reported (reviewer reproduced) |
| C1 | **Native: a MIDI device plugged in or unplugged during playback leaves hung notes.** All-notes-off goes out, then a queued note-on still plays and gets no off. | native `midisched.cpp` `releaseAll` 570 | reproduced |
| N2 | **Mac / Windows: MIDI clock follow stays off after an engine rebuild** (sleep and wake, device change, Reset audio engine). Only `hello` re-applies it. | native `bridge_session.cpp` 199, 411 | checked in code |
| U2 | **Unplugging a MIDI controller while a key is held leaves the note sounding.** `hookInputs` never calls `releaseKeys`. | beta `index.html` 22392 | checked in code |
| U3 | **Moving an effect to another slot leaves its LFO, macro and lock targets on the old slot number.** May be intended, as FXO / FXV are slot-based: your call. | beta `index.html` `fxMove` 30405 | checked in code |
| A2 | **Export cuts effect tails hard at 8 s**, and the 20 ms fade is skipped in exactly that case. | beta `index.html` `renderPipe` 32165-32180 | checked in code |
| M3 | **…chains Resample allocates its whole buffer (up to 32 s a side) on the audio thread on the downbeat.** | beta `chains/chains-worklet.js` 438 | checked in code |

### Desktop app

| # | Problem | Where | Status |
|---|---------|-------|--------|
| E2 | **If the native I/O helper crashes, the page is never told.** Audio input stays dead until reload and a take in progress records silence. | beta `electron/main.js` 250; `index.html` 23169 | checked in code |
| U4 | **Holding F5 on the Synth page reloads the app.** The handler returns on `e.repeat` before `preventDefault`. | beta `index.html` 17933 | checked in code |
| E4 | **Closing again 5 s after the "Save changes?" dialog discards the work.** This is the documented escape for a hung page, so it is a trade-off to revisit, not an accident. | beta `electron/main.js` 143 | checked in code |

## 2. Fix next (reported by the reviewers, not re-checked by the lead)

**Song data**
- D4 "Don't save" promises a backup but replaces the project even when the backup failed or was skipped.
- D6 Importing presets can pass the 24 kit-preset limit; the extras are dropped on the next load.
- D7 A saved kit that fails to read is replaced by the factory kit with no rescue copy (possible).
- D8 The "storage is full" banner is cleared by an unrelated successful write.
- D9 With two tabs, Save after a reload can write one song into the other song's file.

**Sequencer**
- S5 Every TPO change makes the beat clock jump (tempo-locked effects, LFO phase and MIDI clock shift).
- S7 PRB, CND, NTH and CHA do not apply to JMP and END.
- S8 HOP and GTO on a row with HLD are ignored.
- S9 A queued LOOP does not engage while the tracker is off screen, and a hand-over loops the wrong row.
- S10 MIDI clock out probably gaps or bursts around a TPO change (possible).
- S11 PUL / HLD can leave a track's swing inverted after the song wraps. Fix with S2.

**Page audio**
- A3 Cancelling a page render leaves its OfflineAudioContext suspended (memory grows with each cancel).
- A4 A PATTERN take with LENGTH "Until Stop" has no length limit.
- A5 The pads bus and the song bus are limited separately, then summed with no final limiter.
- A6 One failed load of an effects worklet disables effects until reload, with a misleading message.

**…chains / …waves**
- M2 Sidechain Out fed through Send / Receive is silent inside the app, and a Resample used as a side tap never records (reviewer reproduced in node).
- M4 …waves has no per-module NaN guard (…chains has one).
- M5 In …waves, "restart with the song" never happens. Known, open (HANDOVER 3408, 6047).
- M6 The standalone editors stop autosaving silently when storage is full.
- M7 A kit change can let the discarded …waves editor write the old patch over the new one.

**Desktop app and CI**
- E3 An exception during save-on-close still closes the app.
- E5 "Restart now" for an update can kill the app under its own "Save changes?" prompt (needs a real Windows / Mac check).
- E6 Quit, close or reload while native MIDI plays drops the pending note-offs (needs hardware).
- E7 macOS: opening a .thunder file while the app runs with no window does nothing.
- E8 Releases are built and published without the test job as a gate.
- E9 A navigation that `main.js` cancels still switches off the save-on-close prompt.
- E10 The path allow-list compares a normalised path but opens the raw one (narrow symlink / `..` gap).

**UI**
- U5 A cancelled touch on the pad's EDIT or ALT still performs the tap.
- U6 The FX-screen slot drag never handles `pointercancel`.

**Native**
- C2 Held MIDI notes do not follow their track when MONO / POLY TRACKS changes during playback (the web looks the same).
- C3 A pending MASTER LEARN read-back is not renumbered on a track move.
- N3 Desktop: a page reload or web-process crash leaves the native engine playing under a "stopped" page. Android already stops it.
- N4 Android: no `onRenderProcessGone`, so a WebView renderer death kills the whole app.
- N5 Crash recovery silently stops for projects over 24 M characters, and the older copy is the one offered.
- N6 Android: a save or open picker result is lost if the process was killed while the picker was up.
- N7 The Windows installer and uninstaller do not check that the app is running.
- N8 A manual CI run from any branch overwrites the rolling test downloads.

## 3. Not audited

- **Web app:** `thunder-core-client.js`, time-stretch, latency compensation, most effect and synth DSP, sample browser and audio import, SoundFont / wavetable / MIDI / FM import, sample editor and Shape editor pointer code, Arrange FOLLOW and paging timers, preset stepping, Ableton Link, `chains/macro-ui.js`, most …chains / …waves editor UI, `pump/ui`.
- **Native core:** `src/chains`, `fxhost.cpp` and most of `fxpump.cpp`, `mix`, `master`, `voice`, `meter`, most of `modfx` and `waves`, `render/stretch.cpp`, parts of `seq`.
- **Native shells:** several C++ and Kotlin files (listed at the end of the native shells section below).
- **Not run:** the full test suites, a real browser, a phone, hardware MIDI, Windows or macOS. Everything not marked "reproduced" comes from reading code.
- Vendored code and the published `beta/` and `stable/` folders were left out on purpose.

## 4. Full findings by area

Numbering: D = song data, A = page audio, S = sequencer, U = UI and input, M = …chains / …waves, E = desktop app and CI, C = native core, N = native shells.


---

## Area D: Audit: song data safety (web app, tp-beta `index.html`, build 921)

All findings come from reading the code. Nothing was run in a browser.

### D1. Undo after changing MONO/POLY track counts leaves the track sounds moved (kit slot per track)  [severity: high] [confidence: confirmed]
- Where: beta index.html:33677-33730 (`ntrRemap`, `setTracks`), 27555-27610 (`undoStep`)
- What is wrong: With "A kit slot per track" on, `ntrRemap` permutes `kit.voices[NPAD+t]` along with the song's columns, and `growKit` saves the kit. No kit undo step is pushed and `vUndo.cur` is not rebased. Undo restores only the song (`'S'` step, `normSong`), and nothing reads `S.tid` to move the voices back.
- Failure scenario: Add a mono track (or Ctrl+D with no empty track, which calls `setTracks`), then Undo. Notes return to their old track numbers but the sounds stay shifted, and the shifted kit is saved. The next sound edit on a moved pad records another track's voice as its "previous" state, so undoing that edit puts the wrong instrument on the pad.
- Evidence checked: `setTracks` has no `undoPush('K', …)`, `kitSnap` or `kitUndoBase`. `kitUndoBase` is called only from `setKit`, `undoReset` and `kitUndoReset`. Grep for `.tid` shows only sequencer readers. The sequencer picks the pad by track when `vtrk` is on (28603), so voice position matters.
- Known?: new

### D2. "Save to Drive" silently overwrites a different song that has the same name  [severity: high] [confidence: confirmed]
- Where: beta index.html:32731-32750 (`driveSave`)
- What is wrong: The target is the newest editable Drive file named `projName()`. The only prompt is `!seen || modified > seen`, and `seen` is set by this device's own earlier save or open. Nothing checks that the current project came from that file. Every new project is "Song 1".
- Failure scenario: Save to Drive (Song 1.thunder). New project, write something else, Save to Drive. The first song is replaced with no question and only "Saved Song 1.thunder to Drive". It can be recovered only from Drive's revision history.
- Evidence checked: Read `driveSave`, `driveSeenSet`, `driveOpenFile`, `newSong` and `projName`. No per-project file id is stored, and `newSong` does not clear `seen`.
- Known?: new

### D3. Startup sample cleanup deletes audio used only by the default project  [severity: high] [confidence: confirmed]
- Where: beta index.html:19315-19327 (`smpTidy`), 32500-32505 (`defSongSave`)
- What is wrong: The default project is stored in `thunderplus-default-song-v1` with preset samples and Song IRs as `{ref}` only. `smpTidy` scans only `KEY` and `TK`, the current song's presets and IRs, recents and backup/rescue refs. It never scans the default project.
- Failure scenario: Save a project with sample presets, kit presets or a Song IR as default. Work on another project until the old one has rotated out of the 10 backups and the sample browser's recents. Reload: `smpTidy` deletes the audio. New project now gives presets and IRs with no sound.
- Evidence checked: Read `smpTidy` in full. `DSK` appears only in the default-song functions. `smpTidy` runs after `resolveSamples` at startup (19265) and from Settings (19603).
- Known?: new

### D4. "Don't save" promises a backup but replaces the project even when none was made  [severity: medium] [confidence: confirmed]
- Where: beta index.html:32476-32488 (`okToLeave`), 32846-32869 (`backupNow0`)
- What is wrong: `if (i === 1){ await backupNow(true); return true; }`. `backupNow` returns nothing useful and swallows errors. It also returns early when samples are still loading after 10 s (`smpSaveGate(10000, true)`), and it catches a failed `kvSet` with at most a one-time toast.
- Failure scenario: IndexedDB is full or blocked, or samples are still loading. Open another project and choose Don't save. The old project is replaced, the autosave is overwritten and there is no backup, although the dialog said "a backup is kept".
- Evidence checked: Followed every return path in `backupNow0`. `okToLeave` has no success check. The native `restore` hook (30590) ignores the result the same way.
- Known?: new

### D5. Duplicate track overwrites the effects and mixer of a bus or effect-only track  [severity: medium] [confidence: confirmed in code; may be partly intended]
- Where: beta index.html:35664-35682 (`dupTrack`)
- What is wrong: The destination is the next track with no blocks on the song (`S.song.every(row => row[u] < 0)`). Without notes, buses are not excluded, and tracks holding effects or mixer settings are never excluded. `S.tfx[to]`, vol, trim and pan are then overwritten.
- Failure scenario: Track 3 has notes, and track 4 is a reverb bus with no blocks. Ctrl/Cmd+D on track 3 replaces the bus's reverb chain and levels with track 3's, and the toast does not say anything was replaced. Undo recovers it, if noticed.
- Evidence checked: `trackHolds()` (33600) exists for exactly this test and is not used here. The comment restricts buses only for the with-notes variant.
- Known?: new

### D6. Importing presets can exceed the 24 kit-preset limit, and the extras are dropped on the next load  [severity: medium] [confidence: confirmed]
- Where: beta index.html:15242 (`importPresetsFile`), 15099 (`normPresets`)
- What is wrong: Import appends every kit preset with no cap. The save button caps at 24, and `normPresets` keeps only `j.kits.slice(0, 24)`.
- Failure scenario: A song with 20 kit presets imports a file with 10. The toast reports all of them imported. The next reload, open or song undo keeps 24, the next autosave removes the rest for good, and their samples become eligible for `smpTidy`.
- Evidence checked: Read the merge loop, `onKitPreset` (cap on manual save only) and `normSong`, which runs `normPresets` on every load and undo.
- Known?: new

### D7. A saved kit that fails to read is replaced by the factory kit with no rescue copy  [severity: medium] [confidence: possible]
- Where: beta index.html:10488, 19354 (`loadSaved`)
- What is wrong: Any exception in `kitFromJSON` returns null with only a `console.warn`, and `factoryKit()` is used. Unlike the song (START.held plus rescue copies), nothing stops the next `saveKit` from writing over `thunderplus-kit-v1`.
- Failure scenario: A code regression or bad field makes the stored kit unreadable at startup. The user sees the factory drums with no message, and the first pad edit destroys their kit. This class of start-up failure did happen to the song (builds 660-674).
- Evidence checked: No other handler around line 10488. `startRescue` covers only `TK`. Backups may still hold the kit.
- Known?: new

### D8. The "storage is full" banner is cleared by an unrelated successful write  [severity: low] [confidence: confirmed]
- Where: beta index.html:19332-19340 (`storeWrite`)
- What is wrong: One `storeBad` flag serves both the song key and the kit key. A successful kit write removes the banner even though the last song autosave failed.
- Failure scenario: The song autosave fails on quota, then a smaller kit-only edit saves. The banner disappears, the user thinks all is well, closes the app and loses the song edits.
- Evidence checked: `songStore` and `saveKit` both go through `storeWrite`. There is no per-key failure state. The next song edit would show the banner again.
- Known?: new

### D9. With two tabs, Save after a reload can write one song into the other song's file  [severity: low] [confidence: likely]
- Where: beta index.html:32445, 32453-32458 (`projSet`, kv key `cur`)
- What is wrong: The autosaved song (`TK`, last tab to edit) and the remembered file handle (`cur` in IndexedDB, last tab to open or save a file) are stored separately with no link between them.
- Failure scenario: Tab A has a.thunder, tab B opens b.thunder, then tab A is edited last and both are closed. On relaunch song A loads but Save targets b.thunder and, after the permission prompt, overwrites it.
- Evidence checked: `writeTo(projFile)` in `saveProj` does no name or content check. The two-tab toast says only "the last tab to save wins".
- Known?: the two-tab autosave overwrite is accepted; the wrong-file write is new

#### Areas read
- normSong / songCarry / songOut / startup load and rescue: 27199-27505
- autosave, undo, kit undo, flush handlers: 27505-27660
- sample store, smpSaveGate, smpTidy, storeWrite, saveKit, kit JSON: 19150-19400
- presets, preset import/export: 15085-15250; impulse responses and setSong: 33140-33200
- File Save/Open/backups/recent/default project/Drive: 32360-32890
- drag-drop, shared/launch files, first run: 22175-22200, 46740-46830
- track counts, copy/paste/clone/duplicate, purge: 33586-33760, 35482-35760, 36363-36480, 19608-19625
- HTML injection: grepped every innerHTML/insertAdjacentHTML site in index.html and checked the name-carrying ones (instrument list, sections, grid spans, track headers); all escaped. chains/waves editors only assign static SVG via innerHTML. No XSS found.

#### Not covered
Sample recorder, sample browser and audio import; SoundFont, wavetable and waves/chains patch import; MIDI and FM patch import; render/export; Android quick-save and recovery shell code; Electron and native file bridges; the save/load code inside the chains and waves editors.

---

## Area A: Page-side audio engine audit (tp-beta, branch beta, build 921)

Read-only code reading. Nothing was run or tested, so "confirmed" means confirmed from the code.

### A1. Losing the input device mid-recording throws the whole take away (browser path)  [severity: high] [confidence: confirmed]
- Where: beta index.html:21278 (rcdOpen2), 21433 (rcdAbort)
- What is wrong: the track's `ended` handler runs `toast('Audio input lost'); rcdAbort(); rcdClose(); rcdUi();`, and rcdAbort clears `RCD.chunks = []` and `RCD.onDone`. The desktop helper path (23431-23437) and the native shell path (23502-23508) both keep the take ("the take so far is kept").
- Failure scenario: minutes into a FREE or PATTERN take in the browser / Android web app, the USB interface or headset is unplugged (or the browser ends the track). The toast says "Audio input lost" and everything recorded is gone.
- Evidence checked: read rcdAbort, rcdClose, rcdStop, both other loss handlers. Nothing saves the chunks first. grep of HANDOVER.md and the two audit docs for the toast text, rcdAbort and rcdOpen2 showed no accepted decision.
- Known?: new

### A2. Song / part export cuts effect tails hard at 8 seconds  [severity: medium] [confidence: confirmed]
- Where: beta index.html:32165-32180 (renderPipe)
- What is wrong: the tail is a fixed `? 8 : 0` seconds. If sound is still above threshold at the end, `len` becomes N, and `cut` returns early (`if (len === N) return c;`), so the 20 ms fade is skipped in exactly the case that needs it.
- Failure scenario: a long reverb or high-feedback delay still ringing 8 s after the last note. The WAV ends mid-tail at non-zero level: an audible chop or click.
- Evidence checked: read pass() and renderPipe to the end; no later fade or tail extension. The native render path was not compared.
- Known?: new

### A3. Cancelling a page render leaves its OfflineAudioContext suspended for good  [severity: medium] [confidence: likely]
- Where: beta index.html:32121-32122 (pass)
- What is wrong: the progress stop does `if (rprog.cancelled) return;` and never resumes, and pass() leaves through `Promise.race([oc.startRendering(), rprog.cancelP])`. The unresolved rendering promise normally keeps the context, its full-length buffer, nodes and worklets alive.
- Failure scenario: start a long song render (up to 1200 s is about 460 MB of stereo float at 48 kHz), Cancel, repeat. Memory rises each time and a phone may kill the tab.
- Evidence checked: no other resume or close of `oc` on the cancel path. The retention is browser behaviour that was not measured here.
- Known?: new (the comment "CANCEL: stays suspended" shows the stop is intended; the memory cost is not addressed)

### A4. PATTERN recording with LENGTH "Until Stop" has no length or memory limit  [severity: low] [confidence: confirmed]
- Where: beta index.html:21311 (rcdMsg), 21559-21567 (rcdKeep), 23501
- What is wrong: the SMP_MAX (300 s) cap is guarded by `!RCD.sync`, so pattern takes are excluded, and rcdKeep passes the whole take to assignSample without trimming. The native shell path (23501) does cap (it tests only `RCD.on`, which a pattern take sets).
- Failure scenario: Until Stop on a looping song left running: chunks grow by about 23 MB per minute at 48 kHz, and Keep can create a sample longer than the 5-minute maximum, which pad renders cap near SMP_MAX.
- Evidence checked: read rcdStart / rcdStop / rcdEndAt; only the song stopping or Stop ends it. grep of SMP_MAX shows no other cap on this path.
- Known?: new

### A5. Pads bus and song bus are limited separately, then summed with no final limiter  [severity: low] [confidence: likely]
- Where: beta index.html:11147 (padOut), 29939 (rtInit)
- What is wrong: `lim = safeLim(ctx, master)` for hand-played pads and `safeLim(ctx, mo)` → `mo.connect(master)` for the song are independent; `master` goes straight to the device.
- Failure scenario: play loud pads over a song already near the limiter ceiling: the sum can pass 0 dBFS and hard-clip at the output (only if the master level is high).
- Evidence checked: read padOut / padRoute / rtInit / audio(). docs/GAIN-STAGING.md grep for limiter describes the song chain only; no statement that this summing is accepted.
- Known?: new

### A6. One failed load of an effects worklet disables effects until the app is reloaded, with a misleading message  [severity: low] [confidence: likely]
- Where: beta index.html:26435-26447 (chainsReady), 26901-26911 (tfxReady), 30301 (mwReady), 29797 (resetAudio)
- What is wrong: the failed promise is cached per AudioContext (`})().catch(() => false));`) and never deleted; the chains fetch also does not check `.ok`. Reset audio engine keeps the same context, so it cannot retry.
- Failure scenario: a flaky or offline fetch at first load: track effects or chains stay silent for the session and the toast says "need a newer browser".
- Evidence checked: grep found no `.delete` on chnLoaded / tfxLoaded / mwLoad. How often the service worker makes this fetch fail was not checked.
- Known?: new

#### Areas read
- index.html (approx.): 10770-11500, 14556-14620, 19013, 20753-20815, 21187-21600, 23425-23512, 25902-27012, 28711-29630, 29797-29960, 30226-30400, 30780-30942, 31082-31175, 31504-31534, 32040-32200 (plus greps elsewhere)
- master-worklet.js (whole): NaN guards, reset and latency look sound, no findings
- chiplive/chip-live-worklet.js (whole): no findings
- core/core-processor.js (most of ~1-859, parts of some outputs truncated): no clear finding

#### Not covered
- thunder-core-client.js (function names only)
- Time-stretch internals, latency compensation and MIDI latency measurement, most of the effect DSP inside the ThunderFx worklet and the live synth cores (no long-run NaN / feedback testing)
- Native renderNative / renderScope parity
- No runtime tests: no browser, no device, no memory or CPU measurement

---

## Area S: Sequencer audit (tp-beta, build 921). Read-only.

Drift check: `node tools/make-core.mjs --check` reports core/seq-core.js and CORE_REV up to date, so page and audio-thread `makeSeq` are the same code. The differences found are in how they are called (finding 3).

Repro scripts: /tmp/seqa/*.js (load core/seq-core.js through tests/helpers.workletScope; h.js builds the songs).

### S1. A song row whose tracks all differ from the row before is never played; under a loop, playback just stops  [severity: critical] [confidence: confirmed]
- Where: beta index.html:28134-28172 (`settle`), 28203 (`wake`), 28681-28686 (song wrap). Native mirrors the `wake` logic (native/core/src/seq/seq.cpp:631-640).
- What is wrong: a track that reaches a row where its own cell is empty turns itself off (`T.wr`). `wake()` only brings tracks in from the row of a track that is still on (`if (!L) return`). If no track is on, the wrap restarts from the top of the section, so the next row is never looked at.
- Failure scenario: row 0 has a block on track 1 only, row 1 on track 2 only (intro then verse on different tracks). Play: row 0 repeats for ever and track 2 is never heard. Render (`once`): the output ends after row 0. With LOOP SEL over rows 0-1: playback stops after row 0 (`alive()` false).
- Evidence checked: all three reproduced (live: track 2 notes `[]`; render: 4 steps; loop: alive false after 4 steps). tests/song-wrap.test.js and loop-sparse-track.test.js always keep one track running across the boundary. The wrap is skipped under `loop` and `once`, so nothing else recovers. A master-column block spanning both rows would mask it.
- Known?: new

### S2. Swing in song playback counts the step twice: wrong groove, and some SWING NOTE settings slow the song  [severity: high] [confidence: confirmed]
- Where: beta index.html:28128-28130 (`offInSong` already returns `k + T.step`), 28427 (`slot = step + offInSong(T,t) + xs`). Same in native seq.cpp:589 and 941.
- What is wrong: in song mode the slot is `2*step + k`, in phrase mode it is `step`. With an odd SWING NOTE value the parity or phase of `2*step` is wrong.
- Failure scenario (SWING 66): "8ths" (1): every step is the long one, no swing at all, and the song runs 32% slow. "Triplet" (3): long, long, short, about 11% slow. "16ths" (2, default): the song swings every other step, while playing the same phrase on its own swings pairs of steps. Renders use song mode, so they have it too.
- Evidence checked: ran song vs phrase mode for swingB 1/2/3; song notes at swingB 1 are evenly spaced 0.165 s where 0.25 s per pair of 0.125 s steps is correct on average. No other correction of `dur`. The same line is in stable/. Note for the fix: existing swung songs on the default setting will sound different if song mode is changed to match phrase mode; the owner should pick which is right.
- Known?: new

### S3. RESUME on the audio-thread sequencer drops each track's own position  [severity: high] [confidence: confirmed by reading]
- Where: beta index.html:31193 (`coreO`), 30660 (`tStart` sets `at`/`atRef`), core/core-processor.js `play` / `prep` (`makeSeq(S, ..., d.o)`).
- What is wrong: `coreO` copies only `row, loop, once, only, track, phrase, sect, fx0`. `at` and `atRef` never reach the audio thread, so its replay starts every track on the reference track's song row.
- Failure scenario: a song with tracks of different pattern lengths (some have run ahead). RESUME on, Stop, Play with the default Audio-thread sequencer: tracks jump back to the reference row, while the page's playhead logic (which used `at`) computed something else. The 12 Nov "each track where it was" fix therefore only works on the Page sequencer.
- Evidence checked: every `coreO` caller (`corePrep`, `coreStart`); the `rs` argument carries only ref/row/step. No test runs `at` through the core.
- Known?: new (HANDOVER:5241 and 6317 say it was fixed)

### S4. Screen-off hand-over, RESUME and PLAY from mid-song lose tempo (TPO) and other running state  [severity: high] [confidence: confirmed]
- Where: beta index.html:30741-30754 (`CHASE_T`, `chaseEvs`), 30664 (new `makeSeq` starts at `S.bpm`), 31332 (`seqHandover`), 31355 (`coreFail`).
- What is wrong: the new sequencer starts from the start row. Only effect-node, mixer and chance state is chased; TPO, LPB, TIC, GRV/GGR, TSP, scale, CUT/RES and each track's last instrument are not.
- Failure scenario: a TPO on row 0 sets 240 BPM, song base is 120. Lock the phone during row 5: the hand-over carries on at 120 BPM. Rows that leave the instrument column blank play instrument 00.
- Evidence checked: reproduced (start at row 1 plays at 120; from the top, 240). No TPO handling in `tStart`, `coreFail` or `seqHandover`.
- Known?: partly known (HANDOVER:1432 "tempo is not chased" for PLAY/RESUME and chains); the mid-song jump on hand-over is new.

### S5. Every TPO change makes the song's beat clock jump  [severity: medium] [confidence: confirmed]
- Where: beta index.html:28321 (`api.bt += (t0 - api.btT) * api.bpm / 60`); native seq.cpp:919.
- What is wrong: `api.bpm` is replaced at the end of the TPO row, but that row's length was computed at the old tempo. The next step converts the elapsed time at the new tempo.
- Failure scenario: 120 to 240 BPM on row 1: the beat at row 2 is 0.75 instead of 0.5. Tempo-locked effects (Flex, gate, retrigger), LFO phase and MIDI clock position shift by a fraction of a beat on each TPO, and tempo ramps accumulate it.
- Evidence checked: ran it: beats 0, 0.25, 0.75, 1.0. No later correction of `bt`.
- Known?: new

### S6. An LPB command splits the tracks: those before it in track order keep the old length for that row  [severity: medium] [confidence: confirmed]
- Where: beta index.html:28469 (`api.lpb = ...` inside the per-track loop; each track's `line` is computed earlier, at the top of its own iteration).
- What is wrong: tracks with a lower number than the one carrying the command (and that track itself) have already sized this row with the old LPB; higher-numbered tracks use the new one. TPO is deferred to the end of the step, LPB is not.
- Failure scenario: LPB 08 on track 2, row 2: track 3 and above run half a line ahead of tracks 1-2 until the song wraps.
- Evidence checked: reproduced (track 1 notes 0, 0.4375 vs track 3 notes 0, 0.375). An LPB in the master column (processed last) applies to all from the next row and is unaffected.
- Known?: new

### S7. PRB, CND, NTH and CHA have no effect on JMP and END  [severity: medium] [confidence: confirmed]
- Where: beta index.html:28308-28311 (the END/JMP pre-scan reads the raw row).
- What is wrong: the jump is taken before any condition on the row is evaluated.
- Failure scenario: `JMP 00` + `PRB 00` still jumps every time; a "loop back 3 times then carry on" with NTH loops for ever.
- Evidence checked: reproduced with PRB 00. The manual says PRB controls the command to its left and does not exclude JMP/END; HOP and GTO do obey conditions.
- Known?: new

### S8. HOP and GTO on a row with HLD are ignored  [severity: low] [confidence: confirmed]
- Where: beta index.html:28435 (`r = T.phh && T.phv ? null : ...`), 28653-28657.
- What is wrong: `hop`/`gto` are read on the first pass, which only counts down the hold; on the repeat where the track would move on, the row is not read, so `hop = -1`.
- Failure scenario: `HOP 02` + `HLD 02`: the phrase plays on to row 1, 2, 3. The same with PUL jumps correctly.
- Evidence checked: reproduced both.
- Known?: new

### S9. A queued LOOP does not engage while the tracker is not on screen, and a hand-over loops the wrong row  [severity: low] [confidence: likely]
- Where: beta index.html:36021-36028 (`syncLoop`, called only from `draw()`), 43431 (`frame` returns when `view !== 'tracker'`), 31505 (`tStop` clears `loopQ`), 30652 (`tStart` loops `o.row`).
- What is wrong: the queued loop is applied by screen drawing, not by the sequencer. A hand-over calls `tStop` then `tStart` with `loopPat` still on and no loop, so it loops the row now playing instead of the queued one.
- Failure scenario: press LOOP (queued, "Q004"), switch to the Synth screen or lock the phone: the song plays past row 004; after a lock it loops whatever row it was on.
- Evidence checked: all `loopQ` and `syncLoop()` references; not run in a browser.
- Known?: new

### S10. MIDI clock out likely gaps or bursts around a TPO change  [severity: low] [confidence: possible]
- Where: beta index.html:22803-22810 (`moClock`).
- What is wrong: it extrapolates backwards from the newest `beat` event (booked up to 0.25 s ahead, 1.2 s hidden) using the newest tempo, so ticks before the tempo change are placed with the new tempo.
- Failure scenario: a large TPO change with clock out on: external gear sees a short stall or a burst of clocks. Finding 5 adds a position offset on top.
- Evidence checked: read `moClock`, `moEv` (beat) and `pumpRun` order; not measured.
- Known?: new

### S11. PUL / HLD can leave a track's swing inverted after the song wraps  [severity: low] [confidence: likely]
- Where: beta index.html:28653 (`T.xs++`), 28681-28686 (wrap resets step, cnt, g but not `xs`).
- What is wrong: `xs` compensates for the extra rows inside one pass, but survives the wrap where all tracks restart together.
- Failure scenario: swing above 50 and one `HLD 02` on a track: from the second pass that track's long and short steps are swapped against the others. Fix together with finding 2.
- Evidence checked: `xs` is only reset by `fresh()` (PLAY, JMP, wake).
- Known?: new

#### Areas read
- index.html: `makeSeq` 28065-28710 (nearly all); transport: native host and `tStart` 30540-30740, `chaseEvs` 30742, `pump`/`pumpRun`/resync 30928-31060, core page side 31060-31340, hand-over / clock watch / `coreMsg` 31300-31560, `tStop` start, loop controls 35890-36100, `frame`/`playTick` 43412-43470; MIDI out and clock in/out 22520-22990.
- core/core-processor.js: messages, chase/prep/play, event dispatch, voices, `process1` (most of the file). core/seq-core.js: drift check, mute helpers.
- Checked and found sound: M.PAT (master block mute) reaches the core; same-seed chance keys; song clock float precision; STOP's MIDI note-off / outbox handling.

#### Not covered
- thunder-core-client.js (the native-engine client) was not read.
- Ableton Link follow, REC / pattern recording, metronome, count-in, `moLfo` against the sequencer's LFOs.
- MIDI file export and render pipeline beyond `walkSong`.
- Nothing was run in a real browser or on a device. Native C++ was only spot-checked for the parity notes on findings 1, 2 and 5.

---

## Area U: UI and input logic audit (web app, tp-beta, build 921)

All findings come from reading the code. Nothing was run in a browser.

### U1. Undoing a MONO / POLY TRACKS change does not move the per-track voices back  [severity: high] [confidence: confirmed (code trace)]
- Where: beta index.html:33697-33700 (ntrRemap, vtrk block), 33703-33731 (setTracks), 27555-27598 (undoStep)
- What is wrong: with "a kit slot per track" on, `ntrRemap` permutes `kit.voices` (`V[NPAD + t] = v`) and `growKit()` saves the kit. `setTracks` records only the song undo step (`songEdit` -> `saveSong` -> `snap`, which stringifies `S`). It never calls `kitStep()` / `undoPush('K', ...)`, and the `'S'` branch of `undoStep` does not touch the kit.
- Failure scenario: voice per track on, 16 tracks. Raise MONO TRACKS to 9 (the poly tracks move up one number), then press Ctrl+Z. Song rows, mixer and FX return to the old numbers, but the voices stay shifted: track 9 plays the new mono voice and each later poly track plays its neighbour's instrument. This is persisted. Redo, or setting the count by hand, is the only way back. Older per-pad sound undo entries (`k:'V', i`) also keep the pre-move pad index, so undoing one writes that sound onto a different track.
- Evidence checked: setTracks, ntrRemap, growKit, setTracks' callers (tracksRowSet, setNtr, dupTrack: none push a kit step), undoStep, and every `.tid` use (sequencer state only). tests/mono-poly-counts.test.js "undo" asserts only on `S`.
- Known?: new (HANDOVER.md and docs/MONO-POLY-PLAN.md call it "one undo step")

### U2. Unplugging a MIDI controller while a key is held leaves the note sounding  [severity: medium] [confidence: confirmed (code trace)]
- Where: beta index.html:22392-22396 (hookInputs), 22419/22424/22431 and 23236/23304 (`onstatechange = hookInputs`), 22409-22412 (midiAccessDrop)
- What is wrong: the state-change handler only re-attaches `onmidimessage` and refills the port lists. `releaseKeys()` is never called, so `midiHeld`, `kb.held`, `kb.susd` and `kb.sus` keep entries whose note-off can no longer arrive. Switching MIDI Engine (`midiEngineSet` -> `midiAccessDrop`) also skips `releaseKeys()`.
- Failure scenario: hold a note on a synth pad (or press the sustain pedal) and pull the USB cable. The synth voice sustains until the window loses focus, the view changes, Notes in / Keys play is changed, or the same key is pressed again.
- Evidence checked: every caller of releaseKeys (window blur, setView, the three Settings selects). None is tied to device removal.
- Known?: new

### U3. Dragging an effect to another slot re-points its LFOs, macros and locks at a different effect  [severity: medium] [confidence: confirmed code, possible that it is intended]
- Where: beta index.html:30405-30415 (fxMove); ids built at 27918 (tgtRowId: `'fx:' + t + ':' + k + ':' + p`)
- What is wrong: MOD LFO, scene, macro and lock targets name an effect by slot number. `fxMove` splices the chain and shifts the slots, but never renames the `fx:t:k:*` ids in `S.perf` or `S.parts` (`perfRemap` does this for track moves only). SLOT MEMORY and STEM are handled; targets are not.
- Failure scenario: an LFO on FX1 filter cutoff, then drag the filter to slot 2. The LFO now drives parameter number p of whatever slid into slot 1, or shows "no such setting" and does nothing. Macros and scenes change the wrong knob.
- Evidence checked: fxMove, fxChanged, stemMoved, perfRemap, tgtParse / tgtFx. The code notes that FXO / FXV phrase commands are deliberately slot-based (comment above mstToPump), so the owner may want the same here, but I found nothing saying so for LFOs or macros.
- Known?: new

### U4. Holding F5 (or F6-F9) on the Synth page reaches the browser, so F5 reloads the app  [severity: medium] [confidence: likely]
- Where: beta index.html:17933 (synth keydown), F-key block at 17951-17960
- What is wrong: the handler starts with `if (view === 'tracker' || typing(e) || e.repeat) return;`, so auto-repeat keydowns return before `preventDefault()`. The tracker path handles the same keys correctly (`if (e.repeat) return true;`, which prevents the default).
- Failure scenario: on the Synth page, hold F5 a fraction of a second too long. The first press starts the song and the first repeat reloads the page: playback and the undo history are lost. A "leave site?" prompt appears only if the project file has unsaved changes. Holding Space also scrolls the page.
- Evidence checked: no capture-phase keydown listener cancels F-keys first; trackerKeyDown returns early for `view !== 'tracker'`. Not reproduced in a browser.
- Known?: new

### U5. A cancelled touch on the on-screen EDIT or ALT key still performs the tap  [severity: low] [confidence: confirmed code, likely in practice]
- Where: beta index.html:43518-43519 (pad key handlers), 37012-37025 (release)
- What is wrong: `pointercancel` runs the same `up` -> `release(b)` as a real lift, and `release` calls `editTap()` for an unused EDIT (copy for ALT with a selection, latch for SHIFT / ALT).
- Failure scenario: a system gesture (Android edge or home swipe) or palm rejection starts on EDIT and the browser cancels the pointer. A note or block is still inserted, or picked up, at the cursor.
- Evidence checked: release() has no event-type test. Other handlers do check it (arrUp and mselEnd ignore or revert on pointercancel).
- Known?: new

### U6. The FX-screen slot drag never handles pointercancel  [severity: low] [confidence: possible]
- Where: beta index.html:38156-38169 (tGrid FX SCREEN DRAG)
- What is wrong: it adds window `pointermove` / `pointerup` listeners and removes them only in `up`. There is no `pointercancel` handler and no pointerId check; only touch is excluded, so a pen can use it.
- Failure scenario: a pen drag is cancelled (the browser takes it for a pan). The listeners stay, hovering keeps highlighting drop rows, and the next click or tap release anywhere performs `fxMove` to the stale target.
- Evidence checked: no other removal path in the block. The header drag at 40491-40496 does handle cancel. Whether a pen actually gets cancelled depends on the grid's touch-action, which I did not check.
- Known?: new

#### Areas read
- sw.js and manifest.webmanifest in full; scripted check that sw.js precache `?v=` versions match what the pages load (they do, apart from regex noise).
- index.html: global keydown/keyup/blur for Synth, tracker and PAD/KEYS modes (~17750-17995, 20025-20080, 44053-44510, 44975-45030); on-screen pad and keypad (36955-37070, 43505-43535, 44508-44560); MIDI input, learn, hot-plug, settings (22222-22465, 23314-23345, 23569-23572); Arrange and grid pointer handlers (38150-38182, 38840-38972, 42510-42640, 43690-43745); slider and bar drags; dialog, sheet and preset-browser key handling and cleanup; undo (27511-27600); track counts and FX move/delete (30405-30420, 33565-33765, 35795-35830); Synth page pad/layer copy, paste, slots (11940-12060); update flow and service worker registration (46700-46760).
- Service worker caching, rAF loops and panel timers: the panel open/close pairs checked (preset browser, LFO editor, CPU panel, value pop-up) clean up after themselves.

#### Not covered
- The Sampler and recorder overlay, the sample editor and the Shape editor pointer code.
- The waves/ and chains/ sub-pages' own input handling, pump/ui/*.
- Arrange FOLLOW and paging timers, Phrase / Pattern view selection maths beyond selRect / songCells.
- Preset stepping (presetStep) and engine switching for stale parameters.
- File open / drop / share / launchQueue paths.

---

## Area M: Audit 05: the modular system (…chains / …waves), tp-beta build 921

### M1. A finished Resample take re-arms itself after the next chains edit and overwrites the pad  [severity: high] [confidence: likely]
- Where: beta `index.html:26813-26818` (`resampleApply`), `index.html:23771-23783` (`thunderChains.save`), `chains/index.html:3002-3017` (`PatchStore.save`), `chains/chains-worklet.js:431-432` (Resample)
- What is wrong: after a take, the host sets `rec:0` in `S.chainPatch` and on the running nodes, but never tells the open (or hidden) chains editor, whose document still has `rec:1`. There is no `chApi().setParam` call in `resampleApply`. The editor's next autosave does `S.chainPatch = d`, and `chnDiff` sends `rec=1` back to the node, which was reset by `rec=0` (`done=false`) and so arms again.
- Failure scenario: in the chains screen set Resample to Armed, play, take lands in the pad. Make any later edit in chains (move a box, turn a knob, pan). About 1 s later Resample is Armed again, and at the next bar while playing it records and replaces the same pad's layers, name and sample, plus the slice settings on instruments using that pad.
- Evidence checked: every `resample` reference in `index.html` and `chains/index.html`; the only host-to-editor mirrors are `setParam` (bottom panel), `setDoc` (undo, un-bus) and frame drop, none used here. Traced by reading; not run in a browser.
- Known?: new

### M2. Sidechain Out fed through Send/Receive, and Resample used as a side tap, never run inside Thunder Plus  [severity: medium] [confidence: confirmed]
- Where: beta `chains/chains-worklet.js:6214-6236` (`ChainsEngine._active`)
- What is wrong: each track node only runs modules upstream of its Chain Outs, plus Sidechain Outs whose *drawn-cable* component holds a Chain Out (`for (const c of g.cables)`). Send/Receive pairs are not drawn cables, so a `Receive → Sidechain Out` island has no Chain Out and is skipped. A Resample whose outputs are not cabled onward is also never in the set, so it never records, with no message.
- Failure scenario: Track In 1 → Chain Out 1 and → Send A; Receive A → Sidechain Out. It works in the standalone editor; in the app Send 1 is silent and the duck on the other track does nothing. Track In → Resample (tap only), Armed: nothing is ever recorded.
- Evidence checked: ran the real worklet in node with `focus:0`: direct cable gives send peak 0.5 (`active ti,co,so`); via Send/Receive gives 0 (`active ti,co`); side-tap Resample is not in `active`. The "Sidechain Out needs a Chain Out" limit is documented (HANDOVER 4957/6180); here the track has one. Resample's help says "what passes through it", so the tap case may be intended use in line only, but it fails silently.
- Known?: new (the related no-Chain-Out case is known)

### M3. Resample allocates its whole recording buffer on the audio thread on the downbeat  [severity: medium] [confidence: confirmed]
- Where: beta `chains/chains-worklet.js:438` (Resample `process`)
- What is wrong: `st.L = new Float32Array(st.len); st.R = new Float32Array(st.len)` runs inside `process()`, with `st.len` up to 32 s of samples per side (about 6 MB each at 48 kHz). The zeroing and possible GC happen in the block where recording starts.
- Failure scenario: arm an 8-bar take on a phone; a click or dropout can occur on the first beat of the take, and it can be recorded into the sample.
- Evidence checked: `create()` allocates nothing; `L/R` are dropped after each take or stop, so every arm allocates again. The audible effect was not measured.
- Known?: new

### M4. …waves has no per-module NaN/Infinity guard (…chains does)  [severity: low] [confidence: possible]
- Where: beta `waves/waves-worklet.js:6095-6117` (`_render`); compare `chains/chains-worklet.js:6377-6394` (`_scrub`/`_nan`)
- What is wrong: chains zeroes and rebuilds any module that emits a non-finite sample. Waves only replaces non-finite samples at the final output (6288, 6393), so a filter or reverb state that latches NaN stays NaN.
- Failure scenario: if any module produces NaN once (e.g. an out-of-range value in a hand-made patch, since `addModule` does not clamp), that waves pad goes silent until the patch is reloaded, with no error shown.
- Evidence checked: no `isFinite`/scrub in `_render` or `_gather`; only feedback cables are guarded (`fbAdd`). I found no normal-use NaN source: a fuzz of every module with extreme in-range params and noise/gate input (wasm not loaded) produced no non-finite output in either engine.
- Known?: new

### M5. In …waves, "restart with the song" never happens  [severity: low] [confidence: confirmed]
- Where: beta `waves/waves-worklet.js:5953` (`setTransport`), `6358` (live node sends only `tempo`)
- What is wrong: waves never increments `transport.startN` and the live node never sets `playing`, while shared modules restart on `startN` (`restarted()`, line 867). Clock, Steps, Euclid, synced LFOs and so on free-run.
- Failure scenario: a waves pad with a synced Step or Clock pattern starts at a different phase each time the song is played; a fresh render starts it from step 1, so live and export can differ.
- Evidence checked: `chains` `setTransport` (chains-worklet.js:6261) counts starts; no host message supplies `startN` to waves nodes.
- Known?: known, open (HANDOVER.md:3408 and 6047)

### M6. Standalone editors stop autosaving silently when localStorage is full  [severity: low] [confidence: possible]
- Where: beta `chains/index.html:3002-3013`, `waves/index.html:2929-2940` (`PatchStore.save`)
- What is wrong: the backup list (up to 10 full patches) is written before the patch itself, in one `try` with an empty `catch`. A quota error on the backup write skips the patch write, and every later save retries the same failing backup.
- Failure scenario: the origin's storage (shared with the main app) is near full; you keep editing in the standalone editor, close it, and lose everything since the last successful save. No warning.
- Evidence checked: no fallback or toast in `save()`. Embedded use is unaffected (`TW.save` is outside this `try`). Quota exhaustion was not reproduced.
- Known?: new

### M7. Changing kit can let the discarded waves editor write the old patch over the new one  [severity: low] [confidence: possible]
- Where: beta `index.html:19365` (`setKit`), `waves/index.html:5220` (`pagehide` → `store.save()`)
- What is wrong: `setKit` removes the waves iframe with no "dropping" guard. Chains has one (`CH.dropping`, index.html:23734-23736) precisely because removal fires `pagehide`, which saves the stale patch.
- Failure scenario: the kit is replaced while the waves frame still has an unsaved change (within 1.2 s of an edit or pan, or after a failed hand-off); the old kit's waves patch replaces the new kit's.
- Evidence checked: leaving the waves screen flushes first (`pause()`), and editor undo flushes first, so the window is narrow. `thunderWaves.save` (23707-23713) has no kit identity check. Not reproduced.
- Known?: new

#### Areas read
- `chains/chains-worklet.js`: Graph, ChainsEngine, both processors (6067-6658); Resample, Sidechain Out; `setTransport`/`restarted`.
- `waves/waves-worklet.js`: Send/Receive resolve, VoicePool, Graph, WavesEngine, WavesProcessor, WavesLiveProc (5630-6404); MathExpr/mxRun/Expression and control maths (1669-1900); Sequencer.
- The SHARED MODULES blocks of the two worklets diff as identical; VCF, VCA, Mixer, ADSR, effect wrapper and wasmInit differences reviewed (no defect beyond the items above).
- `core/patch-macro.js`: whole file.
- `index.html`: thunderWaves/thunderChains bridges, live edits, chnDiff, patchApply/patchBatch, srEdges/busPlan, busSync, Resample apply, chain on/pairs/un-bus, waves renders, undo of W/S steps, setKit.
- Editors (selected parts): PatchStore, undo/redo, import, normalize/patchMigrate/fbFix, connect/disconnect, embed API.
- Node scripts in /tmp/aud: module fuzz (both engines) and the focus-node test.

#### Not covered
- `chains/macro-ui.js` (only its use of `ThunderMacro.diff`), macro expand/detach behaviour under test input.
- DSP inside the wasm modules and most individual effect/pump/convolution/spectral modules beyond the fuzz (which ran them without wasm).
- Editor UI code for drag, groups, delete confirmations, MIDI learn, custom modules; most of both editor HTML files.
- The native (C++) chains/waves engines.
- No browser run.

---

## Area E: Audit 06: Electron desktop app, native helpers, CI (branch `beta`, build 921)

### E1. A pushed `-beta` tag publishes a normal release, so stable users are offered the beta  [severity: high] [confidence: confirmed]
- Where: beta `.github/workflows/desktop.yml:23, 34, 131-133` (release job, `PRE`)
- What is wrong: `PRE: ${{ (github.event_name == 'workflow_dispatch' && inputs.prerelease) && '--prerelease' || '' }}` is empty for a tag push. `THUNDER_BETA` (line 34) and its comment do treat a pushed tag like `v1.3.14-beta.1` as a beta, so the build gets the beta icon but is released as a normal release.
- Failure scenario: `git tag v1.3.17-beta.1 && git push origin v1.3.17-beta.1` -> GitHub marks it "latest" -> installed stable copies (electron-updater and the `releases/latest` fallback) download or announce the beta. The same happens with Run workflow if a `-beta.N` version is typed and the Beta box is left unticked.
- Evidence checked: whole workflow; `gh release create` gets no other prerelease or latest flag; `updater.js` `ghCheck` compares `releases/latest` with `newer()`, which ranks 1.3.17-beta.1 above 1.3.16.
- Known?: new

### E2. If the native I/O helper dies, the page never notices: audio input stays dead and a running take records silence  [severity: high] [confidence: confirmed]
- Where: beta `electron/main.js:250`; `index.html:23169-23183` (`iohStart`, `iohReset`), `23215`, `23266` (`nmLost`)
- What is wrong: on the helper's exit, main.js only nulls `ioChild` and counts a death; nothing is sent to the page. The page's `IOH.state` stays `'ready'` with the dead port. Only `nmLost()` (native MIDI connected, two unanswered scans) or `iohReset()` (only from `'unavailable'`) reset it, and `iohStart()` returns early unless the state is `'off'`.
- Failure scenario: with MIDI off or set to Browser, the helper crashes (driver fault on unplug, say). `onGone` is never called, so a take in progress carries on as silence. Later opens fail with "didn't answer" until the app is reloaded. Settings → Reset audio engine does nothing, and main's "restart once" never happens.
- Evidence checked: grep of every `IOH.state` assignment; no port `close` handler and no IPC on child exit; the staleness check at `index.html:21228` only closes `RCD.io`, then reopens through the same dead port.
- Related (possible): a helper that is only busy (over about 10 s in a device call) makes `nmLost()` request a new port, and `helper.shutdown()` then closes the open audio input.
- Known?: new

### E3. The close handler fails open: an exception while saving closes the app anyway  [severity: medium] [confidence: confirmed (logic), possible (trigger)]
- Where: beta `index.html:32882` (`DESK_APP.onCloseAsk`)
- What is wrong: `let ok = true; try { ok = await okToLeave('closing the app'); } catch(e){} DESK_APP.closeReply(ok);`. Any throw leaves `ok` true, and main then force-closes. `saveProj` (32550) has `try/finally` with no `catch`, so its errors reach this.
- Failure scenario: close with unsaved changes, choose "Save project"; something throws before the write (for example `projText()` hitting `RangeError: Invalid string length` on a very large sample set, or an IPC invoke rejecting) -> the window closes, no file is written and no error is shown.
- Evidence checked: `okToLeave` 32476-32492 and `saveProj` 32550-32599 have no catch on this path. The localStorage working copy survives, but the project file and possibly new sample references do not.
- Known?: new

### E4. Pressing close / Cmd-Q again after 5 s discards unsaved work while the "Save changes?" dialog is still up  [severity: medium] [confidence: confirmed]
- Where: beta `electron/main.js:143` (`win.on('close')`), `97`, `279`
- What is wrong: `if (closeAsk && Date.now() - closeAsk > 5000){ closeOk = true; ...; return; }` does not look at whether the page acked, so a healthy page showing its dialog is treated like a hung one. The 5-minute ack watchdog also closes without saving.
- Failure scenario: click ✕, read the dialog for more than 5 s (or wait while a big project encodes after "Save project"), click ✕ again -> the app closes at once, with no save and no backup.
- Evidence checked: `closeAsk` is cleared only by `close-reply`, navigation or a crash. The code comment intends this for "a page that acked and then hung", but nothing tells that apart from a waiting dialog.
- Known?: new (the force-close is intentional, this consequence is not noted)

### E5. "Restart now" for an update can kill the app under its own "Save changes?" prompt  [severity: medium] [confidence: likely]
- Where: beta `electron/updater.js:137, 166` (`au.quitAndInstall()`); `electron/main.js:140-150`
- What is wrong: `quitAndInstall()` starts the installer first and only then quits. The close handler holds the quit to ask about unsaved changes, while electron-builder's NSIS installer (`--updated`) waits about 1 s, sends `taskkill /im`, then `taskkill /f`.
- Failure scenario: Windows, unsaved project, press Restart now -> the save dialog appears and the app is force-killed a few seconds later, before the user can answer; a save in progress is cut off.
- Evidence checked: electron-builder 26.0.12 `allowOnlyOneInstallerInstance.nsh`; install-before-quit order is from my knowledge of electron-updater's `BaseUpdater`, not re-read; nothing in the app asks before calling it. Not reproduced on Windows.
- Known?: new

### E6. Quitting, closing or reloading while native MIDI plays drops the pending note-offs (stuck notes on hardware)  [severity: medium] [confidence: likely]
- Where: beta `electron/io-helper.js:29-35, 123` (`closeMidi`); `electron/main.js:157, 283` (`ioStop`); `index.html:27627`
- What is wrong: future messages, including booked note-offs, sit in the helper's queue. A reload runs `midiClear(0)` and closes the ports; window close or quit just kills the process. No `pagehide`/unload handler calls `moStop()`/`panic()`, and the helper sends no All Notes Off.
- Failure scenario: play a song to an external synth (saved, so no prompt), press Cmd-Q or "Apply (reload)" -> notes that were on keep sounding on the synth.
- Evidence checked: the only `pagehide` handlers (27627, 31427) save state and logs; `moRelease` is called only from stop, panic and settings changes.
- Known?: new

### E7. macOS: opening a .thunder file while the app runs with no window does nothing  [severity: medium] [confidence: likely]
- Where: beta `electron/main.js:99-100, 157`
- What is wrong: `win.on('closed')` sets `win = null` but leaves `pageReady` true. `sendPath` then stores `pendingPath` (`pageReady && win` is false) and the `open-file` handler never creates a window.
- Failure scenario: close the window (the app stays in the Dock), double-click a song in Finder -> no window appears. The file loads only if the user then clicks the Dock icon.
- Evidence checked: `createWindow` is called only from `whenReady` and `activate`. Not run on a Mac.
- Known?: new

### E8. Releases are built and published without any test gate  [severity: low] [confidence: confirmed]
- Where: beta `.github/workflows/desktop.yml` (jobs `build`, `release`); `tests.yml:4-7`
- What is wrong: `release` needs only `build`, and neither job runs tests or lint. `tests.yml` does not run on tag pushes, and Run workflow accepts any branch.
- Failure scenario: tag a commit whose tests are red (or not finished) -> it is published and auto-updates to installed copies.
- Evidence checked: both workflows in full.
- Known?: new

### E9. A navigation that main.js cancels still switches off the save-on-close prompt  [severity: low] [confidence: possible]
- Where: beta `electron/main.js:136, 154`
- What is wrong: Electron fires `did-start-navigation` before `will-navigate`, so a main-frame navigation that is then `preventDefault()`ed has already set `pageReady = false` and turned Link off. The page is not reloaded, so it never sends `page-ready` again.
- Failure scenario: any script- or link-initiated top-level navigation -> from then on the window closes with no "Save changes?", and double-clicked songs stay queued.
- Evidence checked: Electron 44 `web-contents.md` event order. I found no ordinary in-app trigger (links use `target="_blank"`, file drops are prevented, reload goes over IPC); the `location.reload()` fallback at `index.html:46720` would be one.
- Known?: new

### E10. The path allow-list compares a normalised path but opens the raw one  [severity: low] [confidence: possible]
- Where: beta `electron/path-allow.js` (`norm`, `has`); `electron/main.js` (`readProj`, `writeProj`, `out-write`)
- What is wrong: `path.normalize` collapses `..` as text, then `fs` receives the page's original string, where `dir/link/..` follows the symlink first. So an approved `/A/x.json` also approves `/A/<symlink>/../x.json`, which is a different file.
- Failure scenario: a script injected in the page reads or overwrites a same-named `.thunder`/`.json` next to the symlink's target. It needs an existing directory symlink beside an approved file, so the exposure is small. Fix direction: pass the normalised path to `fs`.
- Evidence checked: no `realpath` anywhere; the tests cover only textual `..`.
- Known?: new

#### Areas read
- `electron/`: `main.js`, `preload.js`, `path-allow.js`, `updater.js`, `io-helper.js`, `link-session.js`, `package.json`, `copy-app.js`, `scripts/adhoc-sign.js` (all in full).
- `io/`: `src/thunder_io.cc`, `src/midi.cc`, `src/ring.h`, `build.js`, `binding.gyp` (in full). `link/`: `src/thunder_link.cc`, `build.js`, `binding.gyp`, `fetch-sdk.sh`.
- CI and release: all four workflows, `.coderabbit.yaml`, `sw.js`, `tools/make-channel.sh`, `sync-shared.py`, `precache-check.mjs`, `ship-check.mjs`, `lint.mjs` (start).
- `index.html` (parts): updates ~19898, Link ~23000-23130, native input/MIDI ~23130-23450, render save ~19440, file safety / save / close / recent ~32370-32600 and ~32830-32885, Drive ~32640-32790, drop ~22160.
- Checked with no finding: window settings (context isolation and sandbox on, no node integration), sender checks on IPC handlers, `app://` handler traversal, `window.open` / frame navigation, permission handlers, updater checksum on self-download, no client secret or API key in the files grepped, no `pull_request_target` or event-text injection in workflows, Link SDK pinned by commit, ring buffer bounds. CSP is report-only by stated design.

#### Not covered
- `io/test`, `io/vendor`, the Link SDK, the other `tools/*` scripts (only `seq-golden.mjs` exit codes grepped).
- Native desktop-shell client code (`thunderCore` paths) and XSS via song/patch names in the page's `innerHTML` uses.
- Nothing was built or run: no Electron, addon or Windows/macOS behaviour was reproduced.

---

## Area C: 07: native C++ engine core (tp-native/native/core)

### C1. Plugging or unplugging a MIDI device during playback leaves hung notes  [severity: high] [confidence: confirmed]
- Where: native native/core/src/midi/midisched.cpp:503-541 (MidiSched::releaseAll, playing = true), reached from cableChanged :598-605 and release(now, true); caller src/midi/midiport.cpp:132
- What is wrong: With playing = true the outbox is kept (`if (!playing) { nPend_ = 0; ...`), but `nHeld_`, `cnt_` and `wire_` are cleared anyway. A note-on that is still queued (not yet due) then plays after the release, and no later OFF row can find it. The web's moRelease covers this: `if (h.t > now) msend([0x80 ...], h.t + 0.001, ...)`; the native port has no such second note-off.
- Failure scenario: A song is playing notes to gear on port A with no NOTE LEN limit. The user plugs a second MIDI device into port B (releaseAll releases every port, not only B). A note booked inside the lead window (60 ms plus block; up to 1.2 s with a long lead) starts after the All Notes Off and sustains through its OFF row, until STOP, PANIC or the same pitch is played again.
- Evidence checked: Built midisched.cpp with a small harness in /tmp/nc7 (note booked at t=1.05, cableChanged on port 1 at t=1.001, OFF row at 1.5). Output was only `B0 7B 00` then `90 3C 7F`: no note-off. The same code path serves OUTPUT / PORT / CH edits through thunder_midi_release(playing=1); that second path was read, not run. A note already pushed to the ring with a future frame has the same hole (wire_ is restored, held is not).
- Known?: new

### C2. MIDI held notes do not follow their track when tracks are renumbered during playback  [severity: medium] [confidence: likely]
- Where: native native/core/src/live/live_host.cpp:2764-2776 (LiveHost::tracksMoved); src/midi/midisched.h (held_ / pendRet_ are indexed by track; no move function)
- What is wrong: When MONO / POLY TRACKS changes while the song plays, `tracksMoved` moves the mixer lanes, voices and effects to the new numbers, but never touches the MIDI scheduler. Its held notes stay under the old index, while the moved track's later OFF and note events arrive with the new one.
- Failure scenario: A track is holding a note on external gear; the user changes MONO TRACKS so that track shifts. Its OFF row does not end the note, so it hangs until STOP, unless whatever now occupies the old number sends a note or OFF (which then cuts it at an unrelated time).
- Evidence checked: Read tracksMoved, commitMove, takeMove and adopt; grep of live_host.cpp for midi_sched / midi_stop_now / midi_panic_now shows no call on a track move. MidiSched::onEvent ends notes by e.track only. Not run. The web (beta index.html setTracks / tracksMovedLive) has no MIDI handling either, so it appears to share the defect (web not run).
- Known?: new (no mention found, search of HANDOVER.md / docs was brief)

### C3. A pending MASTER LEARN read-back is not renumbered when tracks move  [severity: low] [confidence: likely]
- Where: native native/core/src/live/live_host.cpp:1462-1471 (moveCtlTables); learn_ entries written at :1551-1558, read at :1572-1600
- What is wrong: moveCtlTables renumbers ppKind_, ctlPdc_, stagedFx_ and fxDirty_ for a track move, but not `learn_`, which stores `track` and `slot`.
- Failure scenario: Start LEARN on a MASTER pump effect, then change the track counts so that track shifts before the analysis is read back. serviceLearn asks the old number: with no MASTER there the entry is dropped (`x.r == -3`) and the learned analysis is never saved to the song; with a MASTER in the same slot there, that other plugin's analysis is read and reported under the old track number.
- Evidence checked: grep of all learn_ uses (only learnNote and serviceLearn touch it). Not run.
- Known?: new

#### Areas read
- src/live: live_host.cpp ~1-1760, 1856-2105, parts of 2105-3403 (some chunks cut by output limits); live_api.cpp ~1-440; dry_player.h ~1-93
- src/midi: midisched.h/.cpp and midi_api.cpp (nearly all); midiport.cpp ~105-200
- src/rt/json.cpp, num.h, spsc.h, snap.h; src/song/*; src/core.cpp
- src/seq: seq.h ~120-389, seq.cpp ~1-480 and 700-1000
- src/modfx/bbexpr.cpp; src/sf: sf_parse, sf_decode, sf_live ~1-300
- src/engine: live_pool.h, live_pool.cpp (most of 1-1039, parts cut)
- src/render: render_api.cpp ~180-540, render.cpp ~110-194, players.cpp ~40-123
- src/waves/engine.cpp parts; spot greps only of voice.cpp, master/*, fxpump.cpp

No memory-safety crash or audio-thread allocation/lock defect was found in what was read.

#### Not covered
src/chains/*, src/fx/fxhost.cpp and most of fxpump.cpp, src/mix/mix.cpp, src/master/*, src/voice/voice.cpp (beyond greps), src/meter/*, src/waves/wmods.cpp and live.cpp, src/modfx/* other than bbexpr, src/render/stretch.cpp and pads_snap.cpp, src/seq/runner.h, session.cpp and the rest of seq.cpp. Vendored code was excluded. No project build or test suite was run.

---

## Area N: Native app shells audit (tp-native, branch `native`)

Method: code reading only. Nothing was built or run, and nothing in the checkouts was changed. "Confirmed" below means confirmed from the code, not reproduced.
Paths: A = native/android/app/src/main/java/app/thunderplus/nativetest; D = native/desktop.

### N1. Android: a failed save over an existing file deletes or truncates it  [severity: high] [confidence: likely]
- Where: native A/SongFiles.kt:385-396 (writeNew; reached from onResult REQ_CREATE, ~182), A/SongFiles.kt:293-303 (overwrite); A/WebFiles.kt:365-370, 431-450 (savePicked, copyOut)
- What is wrong: writeNew assumes the save picker returned a new empty file and runs `finally { if (!ok) deleteNew(ctx, uri) }`. The picker can return an EXISTING file the person chose to overwrite, and overwrite() opens it with "wt" without any backup. The download-path save (copyOut) does the same "wt" with no backup (only the in-place quick save, save(), backs up and restores).
- Failure scenario: Save as, pick an existing song, "overwrite"; the write fails (storage full, cloud provider error, process killed). writeNew path: the old song file is deleted outright. It is also deleted if the write worked but the provider still reports the old size (`st0.size != bytes.size`). copyOut path: the old file is left truncated, and the cache copy of the new bytes is dropped.
- Evidence checked: read saveAs, onResult, writeNew, overwrite, save, savePicked, copyOut. No size or existence check before the delete. WebFiles.kt's own comment (367) says the system save dialog returns existing files after asking "replace?". docs/port/N2-NOTES.md:244 (H3-5) intends the delete only for "the file the shell just made".
- Known?: new

### N2. Desktop: external MIDI clock follow stops working after any engine rebuild  [severity: high] [confidence: confirmed]
- Where: native D/shared/bridge_session.cpp:199 (execute, ClockFollow), rebuild() (~line 450), 411 (hello)
- What is wrong: a rebuilt engine starts with clock follow off, but only hello() re-applies it; rebuild() does not. The page resets its "sent" flag on `engine up` and sends `clock.follow {on:true}` again, but the shell ignores it: `if (on != followOn_.load()) { followOn_ = on; applyClockFollow(); ... }` and followOn_ is still true.
- Failure scenario: Mac/Windows app following a drum machine's clock. The computer sleeps and wakes, the default output changes, a device is changed in Settings, or Reset audio engine is used. The song no longer follows the external clock, with no message, while SongFit still counts follow as active (fitFlags bit 4). Toggling follow off and on, or a restart, brings it back.
- Evidence checked: all callers of applyClockFollow (only hello and the change branch); thunder-core-client.js:574-582 and 1236-1238; LiveHost::start has no clock enable. Android does re-apply (live_jni.cpp:657). test_clock_follow_session.cpp:58 only covers the new-hello case.
- Known?: new

### N3. Desktop: a page reload or web-process crash leaves the native engine playing under a fresh "stopped" page  [severity: medium] [confidence: likely]
- Where: native D/shared/bridge_session.cpp hello() (~395-430); D/mac/main_mac.mm (webViewWebContentProcessDidTerminate); D/win/main_win.cpp (add_ProcessFailed, Reload)
- What is wrong: hello() on an already running engine never stops the transport. The Android shell added exactly that stop (A/LiveBridge.kt:340-341 `stopIfSounding()`, with a comment that the next PLAY would otherwise layer over the old run). Desktop has no equivalent.
- Failure scenario: while a song plays, the page reloads (the app's own reload via DESK_APP.reload, a web-process crash, or possibly Ctrl+R in WebView2, whose browser accelerator keys are not disabled). The song keeps sounding while the new page shows stopped, and the next PLAY can stack a second run on top. An open recording input and MIDI clock out also carry on.
- Evidence checked: hello(), LiveHost::start (returns early when already open), DesktopApi::onLoadStart (Link and transfers only), thunder-core-client.js (no stop at hello, no pagehide/beforeunload handler).
- Known?: new

### N4. Android: no onRenderProcessGone, so a WebView renderer death takes down the whole app  [severity: medium] [confidence: confirmed]
- Where: native A/MainActivity.kt (the WebViewClient)
- What is wrong: the WebViewClient does not override onRenderProcessGone. Android's default then kills the app process. Both desktop shells handle the equivalent event and reload.
- Failure scenario: the renderer is killed for memory (big project, backgrounded while playing). Playback, the foreground service and any recording take die with the app. Unsaved state comes back only as far as the last recovery.put.
- Evidence checked: grep for onRenderProcessGone / RenderProcess across the Android sources and HANDOVER.md: none.
- Known?: new

### N5. Crash recovery silently stops for projects over 24 M characters, and the stale older copy wins  [severity: medium] [confidence: confirmed]
- Where: native thunder-core-client.js:2058-2090 (rcvTick, RCV_MAX); A/Recovery.kt (RecoveryStore.meta/text); D/shared/recovery_store.cpp
- What is wrong: above RCV_MAX the client only logs "project too big for recovery.put". It does not drop the earlier put or tell the user. Android prefers that old put over the newer song.load copy written on swipe-away (`putMeta() ?: ...`); desktop has no second copy at all.
- Failure scenario: a project is 20 MB; adding a sample makes it 30 MB; more editing; then a crash or swipe-away. "Restore unsaved changes?" offers the state from before the sample (Android), or the same old state is all there is (desktop). After Restore the copies are dropped, including the newer swipe copy.
- Evidence checked: rcvTick/rcvClean (drop only when not dirty), Recovery.kt precedence, docs/port/H6-NOTES.md:96 (desktop keeps the put only). The cap is commented in the client ("the shell's own song.load copy stays"), but not the precedence or the desktop gap.
- Known?: new

### N6. Android: a save or open picker result is silently lost if the process was killed while it was up  [severity: low] [confidence: likely]
- Where: native A/SongFiles.kt:163-165 (onResult, `val p = pending ?: return`); A/WebFiles.kt:355-357 (savePicked, `saving == null`)
- What is wrong: the pending request lives only in memory. A recreated process receives the picker result and returns without writing, deleting the new document, or showing a message.
- Failure scenario: low-memory phone, Save as, the app is killed behind the picker, the user taps Save. A 0-byte file with the song's name is left behind and nothing says the song was not saved.
- Evidence checked: both handlers; no saved-instance-state or persisted pending request.
- Known?: new

### N7. Windows installer and uninstaller do not check that the app is running  [severity: low] [confidence: likely]
- Where: native D/win/installer/thunder-plus.nsi (Install and Uninstall sections)
- What is wrong: neither section detects or closes a running "Thunder Plus.exe". Uninstall's Delete commands fail silently on locked files, then the uninstall registry keys and shortcut are removed anyway.
- Failure scenario: uninstall with the app open: the exe and DLLs stay on disk and the entry is gone from Settings > Apps. Upgrading with the app open hits "error opening file for writing", and Ignore leaves a mix of old exe and new web files.
- Evidence checked: whole .nsi; the CI installer check never runs with the app open.
- Known?: new

### N8. CI: a manual run from any branch overwrites the public rolling test downloads  [severity: low] [confidence: confirmed]
- Where: native .github/workflows/native-android.yml (android-beta-test-link, `if: github.event_name != 'pull_request'`); native-desktop.yml:418-421 (desktop-test-link, same condition)
- What is wrong: the comments say only `native` builds replace the fixed URLs, but workflow_dispatch from a feature branch passes the condition. On Android that build is also debug-key signed, because the owner's key is only read on `native`.
- Failure scenario: "Run workflow" on a work branch: the fixed phone and desktop links now serve unreviewed code, and the Android one will not install over the owner-signed app.
- Evidence checked: both job conditions and the signing step's `if`.
- Known?: new

#### Areas read
- Android: AndroidManifest.xml; app/build.gradle.kts (all); MainActivity, Bridge, WebFiles, SongFiles (most), Recovery, ThunderService, LiveSession, LiveBridge (most), LiveEngine, DriveAuth (most), MidiPorts (30-212); thunder_bridge.js; cpp/live_engine.cpp; cpp/live_jni.cpp ~460-1320 (parts).
- Desktop: mac/main_mac.mm (most); win/main_win.cpp (all but small parts); win/installer .nsi; shared/desktop_api.cpp, app_scheme.cpp, shell_core.cpp, put_store.cpp, recovery_store.cpp; bridge_session.cpp (most; middle section partly); bridge_translator.cpp (up to meters.want); live_host.cpp (most); audio_miniaudio.cpp (80-370); js/desktop_bridge.js (1-120).
- CI: native-android.yml (all); native-desktop.yml (jobs, packaging, publish).
- Page side only where needed: thunder-core-client.js (recovery, engine up/down), index.html (save and reload paths).

#### Not covered
- cpp/pad_filler.cpp, render_job.cpp, midi_out.cpp, midi_jni.cpp, jni.cpp, rec_jni.cpp, live_events.cpp, audio_in_aaudio.cpp; most of live_jni.cpp outside the range above.
- Android BridgeTranslator.kt, OutDevices.kt, RecInput.kt range checks; audio route/focus behaviour (needs a device).
- Desktop midi_manager.cpp (only spot-checked), midi_winmm.cpp, drive_auth.cpp, update_check.cpp, link_session, input_capture; cmake/; native/tools; native.yml and the other workflows. native/ios is empty.
- No tests were run.
