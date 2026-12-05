# Parity test report — 2026-12-05 — Linux

**Verdict: the comparison could not be made.** The web beta was exercised; the native desktop app
could not be started in this environment at all (no build for this platform, no access to a Mac or
Windows machine). Everything the brief asks to compare is therefore unmeasured on the native side.

- Web app tested: https://matthettich.github.io/thunder-plus/beta/ — **build 751 · beta**
  (Settings search `build` / the `App` section; two reloads as instructed).
- Native app tested: **none**. See Blocker 1.
- Native branch read: `origin/native` at `d2d3d98` (2026-12-04 12:43 MDT,
  "Merge pull request #541 from matthettich/sync/beta-735-736-into-native").
- The release's own `target_commitish` is `c5aec66b37aad390668f9dba1273d06ff8974f26`, which is not
  in this clone's history, so I could not pin exactly which commit the published zips came from.

---

## Blockers (read these first)

### 1. The native desktop app cannot run here — hard blocker, nothing routed around it

| Evidence | What it shows |
|---|---|
| Release assets for tag `desktop-native-test` (GitHub API, 5 Dec): `thunder-plus-native-test-mac-arm64.zip` (30,323,458 B) and `thunder-plus-native-test-win-x64.zip` (58,972,509 B) | Two assets only. **There is no Linux build to download.** |
| `native/desktop/CMakeLists.txt`: `option(THUNDER_DESKTOP_SHELL ...)`, then `if(WIN32)` → WebView2 shell, `elseif(APPLE)` → WKWebView shell; no `else` branch | The shell executable exists for Windows and macOS only. |
| `native/desktop/` contains `mac/main_mac.mm`, `win/main_win.cpp` and `shared/` — **no `linux/` directory** | There is no Linux shell source to build. |
| This session: Ubuntu 24.04.5 x86_64, 2 cores, 3 GB RAM, no X/Wayland display, no audio device, `cmake` absent, no root (`sudo` blocked by `no_new_privs`) | Not a platform the app supports, and no way to stand up WebView2/WKWebView or a real audio backend here. |
| The brief's target is "the native desktop app **on this computer**" | This chat runs in a cloud Linux VM and has **no access to your computer**. Even a Windows build running under Wine would have no WASAPI device, no MIDI ports and no WebView2, so any result would be about Wine, not about the app. |

So: transport, tracker commands, engine families, FX, …chains/…waves, MOD, REC, inputs/devices,
MIDI, render, save/load, meters and hand-playing **were not tested on the native app**. I did not
substitute a guest, an emulator or a re-implementation — that would have produced a fiction.

### 2. `docs/port/PARITY-AUDIT.md` does not exist

The brief says to read it on branch `native` as the list of known gaps so they are not re-reported.
It is not there, and not anywhere else:

- `git show origin/native:docs/port/PARITY-AUDIT.md` → `fatal: path 'docs/port/PARITY-AUDIT.md' does not exist in 'origin/native'`.
- Filename search across `origin/native` and `origin/beta`: no `PARITY-AUDIT*`.
- `git grep -l PARITY-AUDIT` across all remote refs: no hits in any `.md`.
- `git log --all -- docs/port/PARITY-AUDIT.md`: no commits.

The closest existing status/gap documents on `native` are `docs/port/ENGINE-INVENTORY.md`,
`docs/port/TODAY.md`, `docs/port/FOLLOWUPS-19NOV-NOTES.md`, `docs/port/FOLLOWUPS-20NOV-NOTES.md`
and `docs/port/W-LXR-PARITY-NOTES.md`. None of them is that audit, so **"confirm or correct the
known gaps" could not be done as instructed** — there was no canonical list to confirm against.

---

## Mismatches, most serious first

No web-vs-native mismatch could be established, because the native side produced no observations.
The two items above are the only findings of this run:

1. **The native app is not runnable on Linux / from a cloud Linux session** (Blocker 1) — the whole
   test is blocked. Severity: test-blocking.
2. **`docs/port/PARITY-AUDIT.md` is missing** (Blocker 2) — the "don't re-report known gaps"
   instruction cannot be followed. Severity: process, but it invalidates the intended scope.

---

## Areas

`web` = what I actually saw in the cloud browser; `native` = not run. "Not verified" means I did not
exercise it, which is different from "passed".

| Area | Check | Web | Native | Match? | Notes / message text / report |
|---|---|---|---|---|---|
| 1 Transport | Play the ELECTRO demo | Played: header button became **Stop**, progress 50% and `LEFT` counted `2:24 → 1:59`, master meter `-2.0 dB`, track 1 meter moving, tooltip `TUBE on track 10 looks 2 ms ahead, so other tracks wait 2 ms to stay in time. Settings → Sound → Delay compensation turns this off.` | not tested | **unknown** | Engine audibly unverifiable here (VM has no audio device) but the graph ran: meters and sample clock advanced. |
| 1 Transport | Stop | Returned to **Play**; `LEFT` back to `2:24`; peak hold `peak -10.8 dB` | not tested | **unknown** | Clean, no error. |
| 1 Transport | LOOP | Label read `OFF` before and after my click; **not verified** | not tested | **unknown** | My click may have hit the wrong element; not reported as a bug. |
| 1 Transport | LOOP SEL | Cycles `OFF → ARM`, and `ARM → OFF` | not tested | **unknown** | Verified by label text both ways. |
| 1 Transport | Play from row | not verified | not tested | **unknown** | — |
| 2 Tracker commands | Any command entry / playback | not verified | not tested | **unknown** | Content editing deliberately untouched. |
| 3 Engines on a pad | Synth page, Pad 00 `Kick` | Engine = **Tone drum** (`tone drum, rendered`), waveform drawn, `1.117 s peak -10.8 dB`, pad grid 00–17 visible incl. `LXR` pads and `SYN` pads | not tested | **unknown** | Did not cycle Layers / Bass / Voice / Acid / Machine / pump / SoundFont / LXR. |
| 4 Track FX | Effect list opens | The `Add effect` dropdown has 67 options: a `+ Add effect` header plus **66** effects (Air, Bus Comp, Compressor, EQ, Glue Comp, Limiter, … Flex (beat re-sequencer), Retrigger, Step gate, Trance gate) | not tested | **unknown** | List read from the page; no effect inserted. |
| 4 Bus / master FX, pump FX, auto master | — | not verified | not tested | **unknown** | — |
| 5 …chains / …waves | — | not verified | not tested | **unknown** | Tabs present in the header. |
| 6 MOD | Open the MOD tab | `MOD TRACK 01`, `no LFOs`, `TARGET` column; hint `Ctrl+arrows change (on TARGET they step through the list) · Enter on TARGET picks one, on SHAPE / RATE steps on, on DEPTH types hex · Del removes the LFO · [ ] other track · Alt+← fx · Alt+→ project` | not tested | **unknown** | Rendered fine. |
| 7 REC | Record, count-in on/off | Header shows `REC OFF`, `CLICK OFF`; did not open the recorder | not tested | **unknown** | — |
| 8 Inputs and audio devices | Device selection | Settings search `device` returns **only** `App › Updates & help: Install app` — the web app exposes no output-device picker (browser-owned), as expected | not tested | **unknown** | Settings search `report` returns `Sound › Fix problems: Reset audio engine / Copy playback report / Reset audio settings`. |
| 9 MIDI in / out | — | not verified | not tested | **unknown** | — |
| 10 Render / export | Menu present | `File ▾` → `Render` → `Render song (WAV)`, `Render stems (.zip)`, plus `Export`, `Import`, `Import, export & kit`, `Samples…` | not tested | **unknown** | Not executed. |
| 11 Save / load | Menu present | `File ▾` → `New project`, `Open project…`, `Save project` (Ctrl+S), `Save project as…`, `Save to Drive`, `Open latest from Drive`, `Open from Drive…`, `Restore a backup…`, `Examples ▸`, `Record a sample…` | not tested | **unknown** | Not executed. |
| 12 Meters / playhead / CPU | During playback | Master meter and `peak` readout live; playhead moved through the song grid | not tested | **unknown** | The percentage readout beside Play moved between `24%` and `215%` during the session; I did not establish what it measures on this 2-core VM. |
| 13 Hand-played pads and keys | Press a key on the Synth page | Sent `a`; **no visible change captured**, not verified | not tested | **unknown** | No conclusion either way. |

### One "known difference" confirmed as intended, not a bug

The web copy does **not** list `Native (beta)` in Settings › Sound › Engine. From `beta/index.html`
line ~16248 the segment is built as `[['core','Tight timing'],['page','Classic']].concat(window.thunderCore ? [['native','Native (beta)']] : [])`,
with the comment *"'native' is listed only where the shell gave the page window.thunderCore (hidden
on the web copy until core.wasm exists)"*, and `window.thunderCore` is `false` on the web beta. So
"the web app has no Native (beta) option" is by design; do not file it as a parity bug.

---

## What was run, and the evidence

- Loaded the beta page twice in the cloud browser (fresh build), read `build 751 · beta`.
- Default song `bETA tESTING eLECTRO · 72 rows · 62 muted` was already open.
- Play → Stop → LOOP SEL toggle; Synth page; MOD page; Settings search (`report`, `device`); File menu.
- Console log during the whole session: **no errors**; only three Chromium `beforeinstallprompt`
  notices. All worklets, wasm and fonts returned 200 (`chains-worklets`, `thunder-dsp.wasm`,
  `pump.wasm`, `lxr.wasm`, `pump-synth.wasm`, …).
- App state was put back: LOOP SEL returned to `OFF`, LOOP left `OFF`, no project edits, no settings
  changed (the two Settings searches were only typed into the search box, which changes nothing).
- Screenshots were taken in the session (initial, playing, LOOP/LOOP SEL, Synth page, Settings,
  report group) but are **not** committed — this PR contains the report only.

---

## Clock timing: do not level the native clock down

Owner's ground rule for this test, recorded here so a later reader does not "fix" parity the wrong
way: **the native app's clock stability is liked and must not be reduced.** A clock/tempo/jitter
difference found on a later run is an observation to report, not a defect to close by making the
native side behave like the web app (or by relaxing anything that keeps its clock steady). Nothing
in this run measured clock stability — the native app never ran — so no timing row above is a
finding either way.

## To finish this test (needs your machine, not this one)

1. Run each area's check on **Windows x64 or Apple-silicon macOS** with the zip from
   `releases/tag/desktop-native-test`, `Settings › Sound › Engine = Native (beta)`.
2. On any failure, use `Settings › Audio › Copy report` (or type `report` in the Settings search box)
   and paste the text into the `notes` column — the row is `Sound › Fix problems › Copy playback report`.
3. Fill the `native` column of the table above; only then can `match?` be answered.
4. Note the known CI gap already recorded in `docs/port/DESKTOP-RELEASE-NOTES.md`: *"Pump (MASTER,
   pump effects) is NOT in the Windows build yet (task W-PUMP is in progress)"* — a missing pump on
   Windows is expected, not a new bug.

## Limitations

- No listening test was possible for either app (VM has no audio output); web "sound" is inferred
  from meters and the audio clock only.
- No native observation of any kind, so no severity ordering by symptom (no sound / wrong sound /
  crash / fallback to the old engine / cosmetic) could be applied.
- The clipboard-based report could not be read back here (clipboard permission blocks in the cloud
  browser), so there is no captured report text for the web side either.
