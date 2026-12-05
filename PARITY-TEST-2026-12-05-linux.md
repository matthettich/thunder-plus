# Parity test report — 2026-12-05 — Linux

**Verdict in two halves.**

- **The desktop app could not be run** (window, transport UI, REC, devices, MIDI, save/load,
  meters): its shell is WebView2 (Windows) and WKWebView (macOS) only, with no Linux target, and the
  release ships Mac-arm64 and Windows-x64 zips only. See *Blocker 1*.
- **The native engine was built and compared here**, headlessly, against the web app's own code, and
  **engine-level parity holds** for everything that could be gated without a browser: pad voices
  294/294 bit-exact, sampler voices 23/23 bit-exact, sequencer goldens pass, track-effect host 0
  failures. See *Native engine: what was run*.

So "no sound / wrong sound" is **not** supported by anything measured here at engine level. The
unmeasured part is the app around the engine — and that is the part this machine cannot reach.

- Web app tested: https://matthettich.github.io/thunder-plus/beta/ — **build 751 · beta** (two reloads).
- Native app tested: **not run** (Blocker 1). Native **engine**: `origin/native` @ `d2d3d98`
  (2026-12-04), built and exercised here.
- The test release's `target_commitish` is `c5aec66b37aad390668f9dba1273d06ff8974f26`, absent from
  this clone's history, so the zips' exact commit could not be pinned; the engine below is `native`
  HEAD, which may be a few commits newer.

Environment: Ubuntu 24.04.5, x86_64, 2 cores, 3 GB RAM, no display, no audio device, no root
(`sudo` blocked), `cmake` fetched as a prebuilt tarball into `/tmp`.

---

## Blocker 1 (app level): the native desktop app cannot run here

| Evidence | What it shows |
|---|---|
| Release `desktop-native-test` assets: `thunder-plus-native-test-mac-arm64.zip` (30,323,458 B), `thunder-plus-native-test-win-x64.zip` (58,972,509 B) | Two assets. **No Linux build.** |
| `native/desktop/CMakeLists.txt`: `option(THUNDER_DESKTOP_SHELL ...)` → `if(WIN32)` WebView2 `add_executable(thunder_desktop_win ...)`, `elseif(APPLE)` WKWebView `add_executable(ThunderPlus ...)`, `endif()` | Shell executables exist for Windows and macOS only. |
| `native/desktop/` = `mac/main_mac.mm`, `win/main_win.cpp`, `shared/`, `tests/` — **no `linux/`** | No Linux shell source to build. |
| This VM: no X/Wayland, no WebView2/WKWebView runtime, no audio device, no root | Even with a hand-written shell there is nothing to render into or to play out of. |
| This chat has no access to your computer | The brief's target machine is not reachable from here. |

Consequence: transport, tracker-command entry, engine family switching on a pad, bus/master/pump FX,
…chains/…waves, MOD, REC (count-in on and off), inputs and audio devices, MIDI in/out, render/export
from the UI, save/load, meter/playhead/CPU display and hand-played keys are **all unmeasured on the
native app**. No listening test was possible for either app.

## Blocker 2: `docs/port/PARITY-AUDIT.md` does not exist

`git show origin/native:docs/port/PARITY-AUDIT.md` → `fatal: path ... does not exist`; no
`PARITY-AUDIT*` in `origin/native` or `origin/beta`; `git grep -l PARITY-AUDIT` across all remote refs
finds nothing; `git log --all -- docs/port/PARITY-AUDIT.md` is empty. The closest status documents are
`docs/port/ENGINE-INVENTORY.md`, `docs/port/TODAY.md`, `docs/port/FOLLOWUPS-*-NOTES.md`,
`docs/port/W-LXR-PARITY-NOTES.md`. **"Confirm or correct the known gaps" could not be done** — there
was no list to confirm against.

---

## Native engine: what was run (all on this Linux box)

The C++ core and its comparison gates build on Linux in CI, and they build here. Nothing below is an
app-level test; each is the native code compared with the web app's own JavaScript or wasm.

| Gate | What it compares | Result |
|---|---|---|
| `seq` (`test_seq`) | the C++ sequencer's event stream against the committed goldens made from the web `makeSeq` (four seq-electro cases, every row hash) | **Passed** (0.10 s) |
| `engine` (`test_engine`) | the pad **engine** (voice, layers, filters, envelopes, mod, pad FX) against beta's committed `engines.json` hashes, plus 183 direct cases and 1800 mod probes | **294 of 294 voices bit-exact**; 183/183 direct cases bit-exact; 1800/1800 mod probes match. The test's exit code is non-zero only because the **locally rebuilt Node reference** differs for 2 voices (`Toms · Mid tom (808-ish)`, `case021`) — a libm/Node-version artefact of this box, not a native mismatch (every one of those cases matched beta's committed golden bit-exactly). |
| `voice` (`test_voice`) | the native sampler voice player against the web core's player (`core/seq-core.js` run in Node): pan, stereo, gain ramps, tremolo/pan, mid-block automation, overlap, stop, stop message, tiny blocks | **23 of 23 cases bit-exact** |
| `fx` (`test_fx`, reference from `tools/fx-dump.mjs` with the committed `tfx.wasm`) | the native track-effect host against the **real web worklet**: the 34 wasm effects each at default and one alt setting, slots in series, slot off/on fade, FXO/FLX/GAT/RTG, fxreset, FXV mid-block, resting/sleeping, block sizes, telemetry, junk samples | **91 cases, 0 failed**, 47 bit-exact, worst `-68.5 dB` (`e_pshift_def`, gate -80 dB with its documented -66 dB allowance) |
| `thunder-render` on `sounds/ELECTRO.thunder` | the whole native render path: song parse, sequencer, voices, mixer, WAV out | **Rendered 102.54 s**: 1792 steps, 3707 events, 1823 notes, 20 mixer events, song over, pool emptied, exit 0. Peak `0.0000` because a host-supplied pad is required: all 1823 notes reported `no pad`. That is the harness's design (pads come from `song-ref.mjs` in the web app), **not** a native bug — and it means the full-song audio comparison still needs a Chrome-made reference. |

Commands (all from a clean `/tmp` build, `-DCMAKE_BUILD_TYPE=Release`, `-j2`):

```
cmake -S native -B /tmp/tbuild -DCMAKE_BUILD_TYPE=Release -DTHUNDER_BUILD_TESTS=ON
cmake --build /tmp/tbuild -j2 --target thunder-render test_seq test_engine test_voice test_fx
node native/tools/voice-dump.mjs /tmp/voice-ref && /tmp/tbuild/tests/test_voice /tmp/voice-ref
npm i --no-save acorn@8                       # fx-dump slices the worklet source out of index.html
node native/tools/fx-dump.mjs /tmp/fx-ref && /tmp/tbuild/tests/test_fx /tmp/fx-ref
ctest -R '^(seq|engine)$'
```

Not run, and why: `render-compare.sh` and `--master`/`--fx` whole-song figures need the web render
made in **headless Chrome** (playwright), which this VM cannot install (no root; `libnss3` and
`libgbm` absent). MODFX / pump-synth / LXR gates were not built in this pass.

### The owner's own song (a build-750 save, 2026-12-05)

Supplied as an attachment; it arrived **cut at 1,000,000 characters** (the save is ~1.5 MB), so the
tail — `chains`, `phrases`, `insts`, `mix` and later — is missing and the exact file could not be fed
to the native tools. What the retained header does show:

- It is **not a new song**: it is this repo's `sounds/BETA-TESTING-ELECTRO.thunder` (a build-634
  save of the same demo), re-saved by **build 750**. Name, `bpm` 120, `swing` 50/2, `flx256`,
  `gat00`, `limiter`, `master` 255, song rows and phrase rows match the committed file.
- One structural change in the chain patch: a **send/recv pair** (`mmx8i65m9jr` `send`,
  `mmx8i69to83` `recv`, both `lab 0`, text `a * k2`) sits between the 7-channel stereo mixer
  `mmvohebij95` and the chain output `toumvohdvso9da` (track 8, bus 1). That is **11 modules / 18
  cables** vs the committed file's 9 / 16. Otherwise only the canvas view, `chainPatch.meta.modified`
  and `build` differ.
- Because the twin is in the repo, that save was reproduced locally (committed song + its send/recv
  chain + `build` 750) and rendered: **6,909,056 frames (143.94 s), steps 2304, events 5154, notes
  2202, peak 0.0000, exit 0**, WAV **byte-identical** to the build-634 twin's render. So on the native
  side the send/recv hop parses, compiles and changes nothing — no crash, no silent re-route, no
  fallback to another engine.
- Caveat: the repo carries no pad samples, so all 2202 notes report `no pad` and both renders are
  silence. This checks the graph, the chain compile and the transport, **not** the sound.

To finish this with the real file, send it whole (see *To finish this test*).

---

## Areas

`web` = seen in the cloud browser (build 751). `native` = the **app** never ran; where the engine
gates above cover the same code, that is stated in *notes*, not in the `native` column.

| Area | Check | Web | Native app | Match? | Notes / message text / report |
|---|---|---|---|---|---|
| 1 Transport | Play the ELECTRO demo | Played: button became **Stop**, progress 50%, `LEFT` `2:24 → 1:59`, master `-2.0 dB`, track meter moving; tooltip `TUBE on track 10 looks 2 ms ahead, so other tracks wait 2 ms to stay in time. Settings → Sound → Delay compensation turns this off.` | not run | **unmeasured** | Sequencer timing is covered at engine level by `seq` (goldens pass); clock stability/jitter was not measured on either side. |
| 1 Transport | Stop | Back to **Play**, `LEFT` `2:24`, `peak -10.8 dB` | not run | **unmeasured** | — |
| 1 Transport | LOOP | label `OFF` before and after my click — **not verified** | not run | **unmeasured** | My click may have hit the wrong element; not filed as a bug. |
| 1 Transport | LOOP SEL | cycles `OFF → ARM → OFF` | not run | **unmeasured** | — |
| 1 Transport | Play from row | not verified | not run | **unmeasured** | — |
| 2 Tracker commands | Command handling | not verified in the UI | not run | **unmeasured** | `seq` goldens (the web `makeSeq`'s own event streams, command handling included for ELECTRO) pass natively. |
| 3 Engines on a pad | Synth page, Pad 00 | Pad 00 `Kick`, Engine **Tone drum** (`tone drum, rendered`), `1.117 s peak -10.8 dB`; pad grid 00–17 incl. `LXR` and `SYN` pads | not run | **unmeasured** | Engine-level: 294/294 factory voices bit-exact vs beta's hashes; sampler voices 23/23 bit-exact. Family switching in the UI (Layers / Bass / Voice / Acid / Machine / pump / SoundFont / LXR) not exercised. |
| 4 Track FX | Effect list | `Add effect` dropdown: 67 options = `+ Add effect` + **66** effects | not run | **unmeasured** | Engine-level: 91 host cases vs the real worklet, 0 failed (worst -68.5 dB). |
| 4 Bus / master FX, pump FX, auto master | — | not verified | not run | **unmeasured** | Master chain and pump gates not built in this pass. |
| 5 …chains / …waves | — | not verified | not run | **unmeasured** | Tabs present. |
| 6 MOD | Open MOD tab | `MOD TRACK 01`, `no LFOs`, `TARGET`; hint `Ctrl+arrows change (on TARGET they step through the list) · Enter on TARGET picks one, on SHAPE / RATE steps on, on DEPTH types hex · Del removes the LFO · [ ] other track · Alt+← fx · Alt+→ project` | not run | **unmeasured** | — |
| 7 REC | Record, count-in on/off | header `REC OFF`, `CLICK OFF`; recorder not opened | not run | **unmeasured** | — |
| 8 Inputs and audio devices | Device choice | Settings search `device` returns only `App › Updates & help: Install app` — no output-device picker in the web app (browser-owned), as expected | not run | **unmeasured** | Settings search `report` → `Sound › Fix problems: Reset audio engine / Copy playback report / Reset audio settings`. |
| 9 MIDI in / out | — | not verified | not run | **unmeasured** | — |
| 10 Render / export | Menu present | `File ▾ → Render → Render song (WAV)`, `Render stems (.zip)`, `Export`, `Import`, `Import, export & kit`, `Samples…` | not run | **unmeasured** | Not executed. Full-song render comparison blocked on a Chrome reference. |
| 11 Save / load | Menu present | `New project`, `Open project…`, `Save project` (Ctrl+S), `Save project as…`, `Save to Drive`, `Open latest from Drive`, `Open from Drive…`, `Restore a backup…`, `Examples ▸`, `Record a sample…` | not run | **unmeasured** | Not executed. |
| 12 Meters / playhead / CPU | During playback | master meter + `peak` live, playhead moving; the percentage beside Play moved `24%`–`215%` (not identified on this 2-core VM) | not run | **unmeasured** | — |
| 13 Hand-played pads and keys | key on Synth page | sent `a`; **no visible change captured** | not run | **unmeasured** | Inconclusive both ways. |

### Intended difference, not a bug

The web copy does not list `Native (beta)` under Settings › Sound › Engine. `beta/index.html` ~16248
builds the segment as `[['core','Tight timing'],['page','Classic']].concat(window.thunderCore ? [['native','Native (beta)']] : [])`
with the comment *"'native' is listed only where the shell gave the page window.thunderCore (hidden on
the web copy until core.wasm exists)"*. `window.thunderCore` is `false` on the web beta, so this is by
design.

---

## Clock timing: do not level the native clock down

Owner's ground rule, recorded so a later reader does not "fix" parity the wrong way: **the native
app's clock stability is liked and must not be reduced.** A clock/tempo/jitter difference found on a
later run is an observation to report, not a defect to close by making the native side behave like the
web app, and no change should be made to anything that keeps its clock steady. Nothing in this run
measured clock stability — the native *app* never ran — so no timing row above is a finding either way.

## To finish this test (needs your machine, not this one)

0. If you want your own song walked through the areas, get the whole file here: attachments are cut at
   1,000,000 characters, so a ~1.5 MB `.thunder` loses its tail. A `.zip` of it, or the file committed
   to a branch, arrives complete.
1. Run each area on **Windows x64 or Apple-silicon macOS** with the zip from
   `releases/tag/desktop-native-test`, `Settings › Sound › Engine = Native (beta)`.
2. On any failure use `Settings › Audio › Copy report` (or type `report` in the Settings search box;
   in the web app the row is `Sound › Fix problems › Copy playback report`) and paste the text into
   `notes`.
3. Fill the `native` column; only then can `match?` be answered.
4. Known CI gap, not a new bug: `docs/port/DESKTOP-RELEASE-NOTES.md` — *"Pump (MASTER, pump effects)
   is NOT in the Windows build yet (task W-PUMP is in progress)"*.

## Limitations

- No listening test for either app (no audio device here); web "sound" is inferred from meters and the
  audio clock, native "sound" from bit-exactness against the web's own code.
- The engine gates are offline comparisons of the same code the app uses, not the app's live path:
  they cannot show a UI wiring fault, a device fault, or a dropout.
- The engine figures come from `native` HEAD, not necessarily the exact commit behind the zips.
- The web clipboard report could not be read back (clipboard permission in the cloud browser), so
  there is no captured report text for the web side.
- Screenshots were taken in the session but are not committed; this PR contains the report only.
