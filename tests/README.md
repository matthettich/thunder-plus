# Tests

No dependencies and no build: `npm test` (Node 20+). It loads the app's own files into a Node `vm` with no browser and no audio
device, so it runs in about 15 seconds.

| File | What it covers |
|---|---|
| `chains.test.js` | every chains module through the real engine, plus the `ChainsProcessor` / `ThunderChains` wrappers and the output limiter |
| `waves.test.js` | every waves module in its real voice chain, plus `WavesProcessor` and the output limiter |
| `master.test.js` | the mastering chain (suppressor, compressor, limiter), including what each stage must *do* |
| `hangs.test.js` | renders that once froze the audio thread, run in a child process with a time limit |
| `app-logic.test.js` | logic cut out of the HTML/JS: logger, PatchStore dirty flag, sample prune, `esc()`, phrase/pattern sizing and layout, CSP header, service-worker file list, shared-block sync |
| `song-name-from-file.test.js` | a default-named song takes the file's name on every load path and on Save as; a user's name is kept; no unsaved mark; names with dots, spaces, non-ASCII |
| `key-repeat-default.test.js` | a held key the app uses (F5, Space, arrows…) is cancelled on every repeat and acts once: Synth page, waves / chains screens |
| `updater.test.js` | the desktop updater's SHA-256 check; a stable install is never offered a pre-release |
| `release-workflow.test.js` | desktop.yml: which versions publish as pre-releases; publishing waits for the tests |
| `pump-synth.test.js` | the …pump synth engines (MONO, POLY, COIL from `pump/synth/`): every factory preset renders finite and below full scale, hold / release / Tune, golden output; the live worklet's notes as MIDI (retrigger, legato, bend, chords), live = render for the same note, sleeping in silence |
| `usability.test.js` | the usability audit's Phase 1 fixes (`docs/USABILITY-AUDIT.md`): toast timing and queue, wheel step accumulation (host sliders and pump windows), AltGr, F8 panic, row insert/remove inside a phrase's LEN, Delete on a selection, and source guards for KEYS-mode modifiers, Synth-page keys, dialogs over Settings, unsaved-change marks, Open's fresh undo, leaving the page, and the key docs |
| `perform.test.js` | the 1 Nov Perform block (targets, scenes and the crossfader, macros, parts, LFO shapes, the song fields), latency compensation's plan, and source guards for the sequencer's new commands (CND, NUD, RTV, SLC, XFD, MAC, LK1–LK4, PRT, the track LFO) |
| `mono-poly-counts.test.js` | MONO / POLY track counts, stage 1 (`docs/MONO-POLY-PLAN.md`): `S.nmono` / `S.hmono`, `ntrPlan` / `ntrPerm` (the old songs renumber exactly as before), hidden tracks keeping their kind, `trackHolds`, `tracksHiddenBy`, the refuse rule, `setTracks` / `setNtr`, load / save, undo |
| `pad-inuse-outline.test.js` | the Synth page's in-use outline (build 654): which pads and instruments a note on the song plays (solid), only an unplaced phrase plays (dotted), a PERFORM part, a kit slot per track; cache invalidation; source pins for the classes and CSS |
| `gain-staging.test.js` | the 27 Oct gain staging (`docs/GAIN-STAGING.md`): TRIM's scale, `applyMix` (TRIM, VOL, the PRE tap with mute and solo), the CHN crossfade's ramps and node lifetimes, `busPlan().pre`, and source guards for the per-track graph, the master OUT (live and in renders), the Mixer rows and the song file |

| `reset-track.test.js` | Reset track (build 650, `docs/RESET-TRACK-NOTES.md`): `resetTrackData` on ELECTRO and a shared-block song with the real `makeSeq` (other tracks' events unchanged), one undo step, mixer / effects / CHN / PERFORM / parts defaults, which track on which screen, the key mapping (Mac and not), text fields, menu rows; opt-in real-page run |

| `patch-placeholders.test.js` | modules of a type this build does not know (build 861): both editors' real pages, run in Node with a stand-in DOM (`helpers/editor-page.js`), keep them with their cables through load, save, undo, setDoc, copy and custom modules and draw an inert box; known patches migrate as before (`fixtures/normalize-before-861.json`); the host's appliers; both engines; opt-in real page |

| `startup-song.test.js` | the start-up song (build 674, 24 Nov): a guard that nothing `normSong` / `demoSong` / `freshSong` reach is a const / let / class declared below the saved-song load (the build-660 bug); the start-up block run on its own (saved / first run / unreadable song kept, never autosaved over, copied aside); wiring pins; opt-in real page with songs from older builds and odd fields |
`tests/sweep/` holds slower headless-Chrome sweeps (every engine, preset and effect through the app itself), not run by
`npm test`: see `tests/sweep/README.md`.

## Golden hashes

Audio tests hash the exact float bits of what a module renders and compare to `tests/golden/*.json`. A refactor that changes any
output, even by one bit, fails. **A golden hash says "unchanged", never "correct"**: it cannot tell you a change sounds worse, and
modules that need a gate or clock are rendered without one (so for those it proves "does not crash, no NaN, idle output unchanged").
Listening is still the only test of how it sounds.

When a change to the sound is intended, review it, then accept it with `npm run test:golden:update` and commit the golden diff.
Never update goldens to make a failing run pass without knowing why it changed.

## Engine goldens

`engine-golden.test.js` (renderer: `tools/engine-golden.js`) renders every factory voice and preset of the JavaScript sound
engines in Node, at 48 kHz, exactly as the app's pad render does (`renderVoice`, one render at the pad's own pitch; drum voices
with no hold, synth voices held 1 s), and compares a SHA-256 of the float bits plus peak, RMS and the RMS of 8 time slices with
`tests/golden/engines.json`. It covers the preset sheet's factory voices (drum kits, drum types, synth groups, engine presets),
the layer presets, every layer oscillator type, every engine's own presets (Bass, Blip, Vox, Acid, Machine, Tone, Modal, Swarm,
Drift, Piano, EP, Organ, Table, Breath, Strings, FM drum, Wind, Phase, Partials, Skin, Chip, Vector, Scanned, Resynth, Bytebeat),
the starter kit and the voices of `sounds/ELECTRO.thunder`.

It does **not** cover (listed in the golden's `notCovered`): the wasm engines (…pump synths, which `pump-synth.test.js` hashes
already; LXR; the Plaits / Elements layers), waves layers and waves live, SoundFont, sample / grains / pwm layers and imported
wavetables or analyses, the live (worklet) paths, effects, the sequencer and the mixer. A voice that renders differently
twice in one process is listed in `notDeterministic` and skipped.

`npm test` renders a fixed subset (every 6th voice, all layer types, the first preset of each engine) so it adds about 20 s, but
it checks the whole list of names: a voice that disappears or appears without the golden being updated fails. `ENGINE_GOLDEN=all
npm test` renders and compares every voice. The golden records the Node version; a different version is named in the failure
message, since `Math.sin` / `Math.pow` can differ in the last bit between versions.

To update on purpose: `UPDATE_GOLDEN=1 node --test tests/engine-golden.test.js` (or `UPDATE_GOLDEN=1 npm test`) and commit the diff.

`engine-presets.test.js` (measuring: `tools/engine-preset-check.js`, skips in `tools/engine-preset-skip.json`, loudness windows in `engine-presets-windows.json`) checks the 14-15 Nov 2026 preset pass: every non-drum engine has its minimum of new presets, unique names, parameters inside their ranges, and a sample of the new presets renders finite, not silent, below full scale, in the engine's loudness window and in pitch.
**Never update to make a failing test pass unless the change in sound is intended**: the failure message gives the old and new
peak and RMS (and the dB difference) so you can tell a tiny numeric drift from a real change.

## Things worth knowing

- `chains/` is the source of truth for the **shared** blocks; `tools/sync-shared.py` copies them into `waves/`. A test fails if
  the two differ. Edit `chains/`, then `npm run sync`.
- The worklet files wrap everything in one closure. `tests/helpers.js` `load(ctx, file, [names])` publishes internals by editing the
  text it runs in memory; the files on disk are never touched.
- The waves oscillator uses `Math.random()` for its start phase, which the engine's `seed` does not control. The test scope
  replaces `Math.random` with a deterministic one (`freezeClock` in `helpers.js`), so renders repeat.
- The engine sheds to "draft" quality when a block runs slowly, which changes the DSP. Renders that detect this throw rather than
  record a hash, so a very slow machine fails loudly instead of corrupting a golden.
- macOS has no `timeout` command; use `perl -e 'alarm N; exec @ARGV' node --test ...` to bound a run.
