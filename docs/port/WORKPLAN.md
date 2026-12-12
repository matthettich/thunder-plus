# Native port: the work plan (for the session that manages it)

Written 10 Nov 2026 by the lead (Fable) for the owner, who wants to hand the port to a managing session, possibly a
less capable model (Opus), that calls on Fable for the heavy work. **Nothing here starts until the owner says so**
("start the native spike" starts stage N0 only). Why and what: [`../NATIVE-PORT-STRATEGY.md`](../NATIVE-PORT-STRATEGY.md).
Facts this plan is cut from: [`ENGINE-INVENTORY.md`](ENGINE-INVENTORY.md) (what there is to port, units U01–U37),
[`BRIDGE-TODAY.md`](BRIDGE-TODAY.md) (today's messages), [`CORE-BRIDGE.md`](CORE-BRIDGE.md) (the new contract).

## 0. Start here (a session that has never seen this project)

**What this is, in four lines.** Thunder Plus is the owner's music app: one big web page (`index.html`) that is a
tracker, synths and effects, used on a Galaxy Z Fold 6 and on Mac / Windows (an Electron shell). On the phone, Chrome's
audio clock misbehaves whenever an effect is loaded, and no patch can fix it. The port moves the sound engine into one
C++ library that the same interface talks to from thin native apps. The interface is not rewritten.

**Lines the owner can paste to start a session:**
- Manager (Opus): "Pull thunder-plus. Read docs/port/WORKPLAN.md sections 0 to 3 and its status table, then act as the
  manager for the next unfinished task. Follow the session loop in section 0."
- Audio lead (Fable): "Pull thunder-plus, branch native, and clear the For Fable list in docs/port/WORKPLAN.md."
- To begin the port at all: "start the native spike" (stage N0; nothing before that phrase).

**Read, in this order, and no more than this before acting:** (1) this file, sections 0–3 and 7; (2) the stage you
are on in section 4 (for N0 also section 10, where each task is written out); (3) for a unit, its row in `ENGINE-INVENTORY.md` "Suggested port units" and the rows it names;
(4) `CORE-BRIDGE.md` only if the task touches the bridge. `HANDOVER.md`'s To-do section has the owner's standing
decisions about the app itself; the strategy document is background, not instructions. `CLAUDE.md` says to read
`HANDOVER.md` first: for a port session that means its To-do section only (the file is long and mostly about the app).
Where `ENGINE-INVENTORY.md` says `core/` for new C++ (unit U02), it means `native/core/`; the existing `core/` folder
is the app's JavaScript and is never edited.

**Before the very first task (A1), check two things.** (a) `git show origin/beta:docs/port/WORKPLAN.md` works: the
plan must be on `beta` before `native` is cut from it; if it is not, stop and ask the owner to merge the plan's PR.
(b) You have a tool that spawns agents. If you do not: do an unmarked or **F-review** task yourself by following its
brief exactly (then ask for the review); an **F** task goes to section 9 either way.

**Where things live once `native` exists.** `docs/port/` (this plan, its status table, the bridge spec, results) is
edited on `native` only; `beta` keeps the copy from the day the branch was cut. `HANDOVER.md` is edited on `beta`
only. The files a port session may change outside `native/` are exactly: `docs/port/**` and
`.github/workflows/native*.yml` (new workflow files; never an existing workflow). Anything else outside `native/`
needs the owner.

**Who pushes.** Workers commit in their worktree and never push. The manager creates and pushes `native`, pushes each
unit's branch, opens every PR, and reads CI. In these sessions `gh pr …` commands fail (GitHub's GraphQL is blocked):
use the REST form, for example `gh api repos/matthettich/thunder-plus/pulls -f title=… -f head=… -f base=native`,
`gh api repos/matthettich/thunder-plus/actions/runs?branch=<branch>` for CI, and
`gh api repos/matthettich/thunder-plus/issues/<n>/comments -f body="@coderabbitai review"`.

**The manager's session loop (one task or one unit per session, started fresh):**
1. `git fetch origin && git checkout native && git merge origin/beta` (N0 task A1 creates `native`; before that, work
   from `beta`). Run `npm test`: it must pass before anything else. If the merge conflicts, stop and report: nothing
   on `native` should touch the app's files.
2. Read the status table (section 7). Take the first task that is not done and whose prerequisites are done. Never
   start a stage whose previous stage has not exited.
3. If the task is marked **F** (Fable designs or builds): **owner's rule (10 Dec 2026): Opus and other models may build it
   too; Fable reviews later and fixes as needed.** Build it (the manager, or a worker with the brief), mark the PR
   title `[NEEDS FABLE REVIEW]`, list its audio-thread paths in the PR body, and add it to section 9 "For Fable".
4. Otherwise write the brief (units: the template in section 6; N0 tasks: the wrapper at the top of section 10 around
   the task's own text), spawn
   one Sonnet worker in its own worktree, and wait. One worker per unit; at most two units at a time, and only when
   they touch different folders.
5. When the worker reports: run the gate command yourself. PASS: open the PR into `native`, comment
   `@coderabbitai review`, and if the task is **F-review**, title it `[NEEDS FABLE REVIEW]` and add it to section 9 (step 3). FAIL:
   send the worker back once with the gate's output; a second fail goes to section 9 with what differs.
6. Merge when the gate passes and CodeRabbit's real findings are fixed. An F / F-review PR may merge before Fable's review
   (owner, 10 Dec); it stays in "For Fable" until Fable has read it and fixed what it finds.
7. Update the status table, add one dated line to `HANDOVER.md` on `beta` (what landed, what is next, what waits on
   the owner), and stop. Do not roll into the next task in the same session.

**When to stop and ask the owner (and nothing else needs asking):** a stage exit; a gate that Fable says is wrong;
anything needing money, an account or a device (section 11); a choice listed as open in section 12; any wish to
change a file outside `native/`.

## 1. The one rule that protects the owner's music

**The web app on `beta` / `main` keeps working exactly as it does, the whole time.** The owner makes music with it.

- All port work happens on the long-lived branch **`native`** (made from `beta` when N0 starts). Merge `beta` into
  `native` at the start of every session; never the other way without the owner.
- New code lives only in new folders the web app never loads: `native/core/` (C++), `native/android/`,
  `native/desktop/`, `native/ios/`, `native/tests/`, `native/tools/`. No edits to `index.html`, `core/`, `chains/`,
  `waves/`, `dsp/`, `electron/`, `io/`, `link/` on `native`, with two exceptions: task B3 (the `thunderCore` switch,
  off by default) and test-only additions.
- **Test-only work that helps the web app goes to `beta` by the normal PR route** (the golden harness U01, new parity
  goldens): it makes today's app safer and the port needs it there.
- Bugs found in the web app while porting: write them under "Bugs still open" in `HANDOVER.md` on `beta`; do not fix
  them on `native`.
- The owner tests only at stage exits. No stage exit is declared by opinion: each has numbers (section 5).

## 2. Who does what

| Role | Model | Does | Never does |
|---|---|---|---|
| Manager | Opus (or Fable) | Keeps this plan's status table, writes briefs from the template (section 6), spawns workers, runs the gate commands, merges PRs into `native`, reports to the owner at stage exits | Judges audio quality or real-time safety by reading; changes a gate; skips a failed gate |
| Worker | Sonnet | One unit per session: translate, build, make the gate pass. On `native`, inside `native/`, a Sonnet worker may write audio-thread code: the gate and, where marked, the Fable review are what make that safe. (The rule in `HANDOVER.md` that cheaper models never change audio code is about the app on `beta` and still holds there) | Touches anything outside its unit's folders; edits goldens to make a test pass |
| Audio lead | Fable | Reviews every **F** / **F-review** PR line by line (real-time safety, timing, numerics) after it is built, and fixes what it finds; decides when a gate itself is wrong. Owner, 10 Dec 2026: Opus and other models may build F work; Fable reviews later | |
| Chores | Haiku | Branch sync, CI reruns, release notes, status table updates | |

How the manager calls Fable: spawn an agent with `model: "fable"` if the session's agent tool offers it (untested from
an Opus session); otherwise add the item to "For Fable" at the end of this file and tell the owner, who opens a Fable
chat with: "Pull thunder-plus, branch native, and clear the For Fable list in docs/port/WORKPLAN.md". A spawned agent
starts cold: the brief must name the files to read.

**Because the manager may be less capable than the work it manages, every gate is a command with a pass / fail
result.** If a worker says "done" and the gate command fails, it is not done. If a gate cannot pass and the worker
argues the gate is wrong, that is a "For Fable" item, not a manager decision.

## 3. Rules for every unit (put these in every brief)

1. Read the unit's rows in `ENGINE-INVENTORY.md` and the JS they point at. The JS is the specification: port
   behaviour, including its quirks; do not improve the sound. A suspected bug in the JS is reported, and ported as is.
2. C++17, no framework types in `native/core/` headers, no exceptions or RTTI on the audio path. On the audio thread:
   no allocation, no locks, no file or log I/O (NATIVE-DESKTOP-PLAN 4.1). Each unit adds its files to the no-allocation
   test (task A5's harness runs the audio callback under an allocator that aborts).
3. Parity before anything else: write (or extend) the golden from the JS first, commit it, then port until the C++
   matches. Tolerance is the gate's, normally exact for event streams and −80 dB for audio.
4. One unit, one PR into `native`, with the gate's output pasted in the PR. `@coderabbitai review` on each.
5. `index.html` is 3.2 MB with very long lines: never read it whole; grep with bounded context.
6. Budget each worker (tool calls, and "stop and report after N failed attempts"). A worker that produced nothing in
   an hour is stopped and the unit is cut smaller (8 Nov's lesson: a four-hour agent that produced nothing; the
   second, with a two-step brief, took four minutes).
7. Licences: only permissive code in `native/core/`. LXR is GPL-3.0-only and stays a separate optional module (U04).
   `pump` sources come from the owner's `matthettich/pump` repo (U03: ask the owner how to bring them in: submodule
   or copy; a submodule keeps one copy). Owner, 10 Nov: asked whether the pump VSTs could just be copied over. The
   built VST files cannot (desktop-only binaries; a song would not play on the phone), but the pump DSP is already C++
   and is compiled in as it is: nothing in pump is ported, only the hosting glue around it (U18). Pin every upstream
   commit.

## 4. Order of work

Unit numbers (U..) are defined, with their inventory rows and done-tests, in `ENGINE-INVENTORY.md` "Suggested port
units". Tasks A, B and H are new here. **F** = Fable designs or builds; **F-review** = Sonnet builds, Fable reviews
line by line; no mark = Sonnet builds, the gate decides, manager merges.

### Stage N0: spike, the go / no-go gate (owner says "start the native spike")

| Task | What | Who | Gate |
|---|---|---|---|
| A1 | Make branch `native`; `native/` skeleton; CMake builds an empty `thunder_core` static library for the host machine | Sonnet | `cmake --build` green in CI on Linux |
| A2 | CI targets: wasm (wasi-sdk as `dsp/build.sh`), Windows x64, Mac universal, Android arm64 (NDK); artefacts uploaded | Sonnet | all four jobs green on a push to `native` |
| A3 | Android shell v0: Kotlin app, WebView loading the real `index.html` from app assets, miniaudio (already in `io/vendor`) or Oboe opening the output; a C++ test core that plays a sequenced sample pattern at a set tempo from its own sample clock; foreground service | Sonnet, **F-review** of the audio callback | Debug APK attached to a GitHub pre-release; installs and makes sound on the Fold |
| A4 | Bridge transport proof on Android: `thunderCore.send` / `on` round trip at 60 messages a second for 5 minutes with no loss; `put` of a 53 MB buffer by both candidate paths, timed | Sonnet | a results table in `native/tests/RESULTS-N0.md`; Fable picks the path |
| A5 | Real-time test harness: runs the core's callback offline under an allocator that aborts on allocation, and a clock-drift logger (frames rendered vs wall time, underruns) the app shows on a debug screen | **F** | harness fails on a deliberate `new` in the callback; passes on the test core |
| A6 | Owner test on the Fold: 5 minutes screen on, 5 screen off, 5 in the background, with A5's logger | Owner | **Clock reads 1.00 s in 1.00 s (±0.1 %) in all three, 0 underruns after the first second; output latency recorded.** If not: stop the port and report |
| A8, A9 | Checks written out in section 10: libremidi's Android / iOS backends; whether a saved song always carries its samples | Sonnet | findings in `native/tests/RESULTS-N0.md` |
| A7 | Usage census: a Node tool that reads the owner's `.thunder` files and counts which engines, layer types, effects, pump types, chains / waves modules and commands they use | Sonnet | a table in `native/tests/CENSUS.md`; the manager reorders units inside a stage by it (most used first) |

**Owner decision at the end of N0: go or stop.** Also confirm: Android before desktop; permissive parts, not JUCE.

### Stage N1: the playback core (pads still rendered by the page)

| Step | Units | Who | Gate (besides each unit's own done-test) |
|---|---|---|---|
| 1 | U01 golden harness for engines (to `beta`), U02 build of existing C++ with pinned upstreams, U03 pump sources, U04 LXR module | Sonnet | `npm test` on `beta` fails on a one-bit change of any factory voice; CMake wasm hashes equal today's `tfx.wasm` |
| 2 | B1 bridge design review against N0 results; B2 freeze `BRIDGE_V = 1` in `CORE-BRIDGE.md` | **F** | document change only |
| 3 | U05 core runtime (callback contract, queues, snapshot swap, `Auto`) | **F-review** | C++ port of `tests/core-auto.test.js` passes; A5 harness green |
| 4 | U06 song / kit reader | Sonnet | loads `sounds/ELECTRO.thunder` and every test song; unknown fields round-trip |
| 5 | U07 sequencer | Sonnet, **F-review** | the four `seq-electro*.json` goldens match exactly |
| 6 | U08 sampler voices, U09 mixer, U10 latency compensation | Sonnet, **F-review** each | renders within −80 dB of today's for ELECTRO and two census songs |
| 7 | U11 master, U12 master EQ and safety limiter, U13 meters | Sonnet, **F-review** U11–U12 | `tests/golden/master.json` within −80 dB; EQ within 0.01 dB |
| 8 | U14 track-effect host, U15 tempo-locked effects, U18 pump hosting | Sonnet, **F-review** U14 | effect hashes match; pump parity passes |
| 9 | U16, U17, U19, U20, U21: the JS effects (28 of them live in the shared …chains / …waves block), in census order | Sonnet | golden entries match. An effect not yet ported is listed absent in `caps.fx` and shows "bypassed in this build" |
| 10 | U34 (song / stems render through the core; pad renders stay with the page), U35 MIDI scheduling | Sonnet, **F-review** U35 | rendered ELECTRO WAV within −80 dB; `midi-ledger` cases pass on a fake port |
| 11 | B3 / U37: `window.thunderCore` on the web copy (core.wasm in the worklet) behind Settings › Audio › Engine: Native core (test), **default off** | Sonnet, **F-review** | `seq-golden --core` equal across Page, Audio-thread and core.wasm; `npm test` on `beta` unchanged with the switch off |

**N1 exit (numbers):** every gate above green in CI; A5 harness green over the whole core; ELECTRO and three census
songs render within −80 dB through `core.wasm`; CPU of core.wasm on the reference song no higher than today's engine in
headless Chrome. Then the owner listens to three of their songs with the switch on (desktop, web copy).

### Stage N2: Android beta

| Task | What | Who | Gate |
|---|---|---|---|
| H1 | Android shell: bridge per `CORE-BRIDGE.md`, audio out, device change and headphones, audio focus (calls, other apps), foreground service + notification with Play / Stop | Sonnet, **F-review** of the audio and focus code | BrowserStack run installs and plays ELECTRO; A5 logger 1.00 ±0.1 % for 10 minutes |
| H2 | MIDI through AMidi (USB, Bluetooth), mapped onto `midi.cfg` / `midi.in` | Sonnet | loopback test on a device with a USB MIDI interface (owner) |
| H3 | Songs / samples folder (Storage Access Framework, permission kept), `.thunder` open from a file manager, newest-first list, changed-underneath warning | Sonnet | open, edit, save, reopen on desktop: identical song JSON |
| H4 | Signed release APK from CI, in-app new-build check against GitHub Releases | Sonnet / Haiku | install over the previous build keeps songs and settings |
| H5 | The Fold: fold / unfold, back gesture, keyboard, screen-off behaviour of the web view (interface may stop; audio must not) | Sonnet | checklist in `native/tests/ANDROID-CHECKLIST.md` ticked on BrowserStack, then by the owner |

**N2 exit:** the owner's normal song with effects plays 10 minutes screen-off on the Fold with no rush, no gaps and 0
underruns; battery drain per hour no worse than the web app on the same song (owner measures both).

### Stage N3: live engines, the editors' engines, pad rendering in the core

U22–U25 (engine foundation and layer types), U26–U27 (bass, vox, acid, machine, blip; live and rendered), U28–U29
(rendered-only engines), U30 …waves engine, U31 …chains engine, U32 SoundFont player (decoder licence check first),
U33 pump synths and LXR glue, the rest of U34 (pad renders in the core), U36 Link / recording / inputs.
Sonnet builds each; **F-review** on U26, U30, U31, U36 (live paths and graph runners). Order inside by the census.
**Feedback cables (web build 589):** a cable with `fb:true` is left out of the graph sort and read one block late through the guard `fbAdd` (untouched in −1..1, `1 + tanh(|x| − 1)` above, non-finite → 0); the C++ graph runners must do exactly the same (`tests/feedback.test.js` is the reference).

**N3 exit:** U01's goldens pass for every factory voice from the C++ core; no JS DSP is loaded when the switch is on;
`caps.engines` and `caps.fx` list everything; then, and only with the owner's word, the switch becomes the default on
the web copy and the JS engine is deleted in a separate PR.

### Stage N4: Windows and Mac shells

| Task | What | Who | Gate |
|---|---|---|---|
| H6 | Shell skeleton: WebView2 (Windows) / WKWebView (Mac), the app served from `app://thunder/`, `thunderCore` bridge, `window.thunderDesktop.*` with today's 31 channels (BRIDGE-TODAY section 4) | Sonnet | every channel answers; `tests/sweep/menus.mjs` equivalent passes in the shell |
| H7 | Audio and MIDI: move `io/src` device, clock and MIDI code in; Settings › Audio (driver, device, buffer, rate, channels); WASAPI shared and exclusive (ASIO only if free to use) | Sonnet, **F-review** | A5 logger 1.00 ±0.1 % for 30 minutes at 128 and 256 frames; MIDI loopback jitter recorded |
| H8 | Files, single instance, `.thunder` association, updater (Sparkle / WinSparkle or the current GitHub check), Mac menu, signing (Apple Developer membership needed here) | Sonnet / Haiku | NATIVE-DESKTOP-PLAN phase 4 parity checklist ticked |
| H9 | WKWebView pass: every screen on a Mac, pointer / keyboard / fonts / canvas differences listed and fixed behind feature checks | Sonnet | `tests/sweep/layout.mjs` and `keys.mjs` equivalents pass in WKWebView |

**N4 exit:** the checklist ticked on the PC and a Mac, the owner has made music on it, then Electron is retired
(owner's word).

### Later: N5 (plugin hosting, audio tracks, the synth-engine plugin) and N6 (iOS) get their own plans when reached.

## 5. Gate commands (the manager runs these; a stage is not done until they pass)

To be created by the named tasks; until a command exists, the stage that needs it cannot exit.

| Command | Made by | Proves |
|---|---|---|
| `npm test` (on `beta` and on `native`) | exists | the web app is unchanged |
| `node tools/seq-golden.mjs` and `--core` | exists (needs headless Chrome) | sequencer event streams equal |
| `native/tools/parity.sh <unit>` | U01, extended by each unit | the unit's C++ output equals its JS golden within tolerance |
| `native/tools/rt-check.sh` | A5 | no allocation or lock in the audio callback |
| `native/tools/render-compare.sh <song>` | U09 | a whole-song render within −80 dB of today's |
| the debug screen's clock log | A5 | 1.00 s in 1.00 s on a device |

## 6. Brief template (the manager fills one per unit)

```
You are porting one unit of Thunder Plus's sound engine to C++. Repo /home/claude/thunder-plus, branch native
(run: git fetch origin && git checkout native && git merge origin/beta). Work only in native/.
UNIT: <U.. name>. Read first: docs/port/ENGINE-INVENTORY.md rows <…>; docs/port/WORKPLAN.md section 3 (the rules);
<CORE-BRIDGE.md sections, if the unit touches the bridge>.
SOURCE OF TRUTH: <files and function names>. index.html is 3.2 MB: never read it whole, grep with bounded context.
DO: 1) extend the golden for this unit from the JS and commit it. 2) Port. 3) Make the gate pass.
GATE: <exact command> must print PASS. Paste its output in your report.
DO NOT: change files outside native/ (except the golden under tests/golden via its tool), edit a golden to match
your output, change behaviour you think is a bug (report it instead), push, or open a PR.
BUDGET: <N> tool calls. After <M> failed gate runs with no progress, stop and report what differs and where.
REPORT (under 300 words): commit hashes, the gate output, anything ported "as is" that looks like a bug, anything
you could not port and why.
```

## 7. Status (the manager keeps this current)

| Stage | State | Notes |
|---|---|---|
| N0 | **done, passed** (15 Nov; `native/tests/RESULTS-N0.md`) | A1 to A9 done; A6 (the owner's Fold): all three runs pass. A4's phone timings were not run (see CORE-BRIDGE section 6, point 7) |
| N1 | **started 15 Nov** (the owner: "prioritize the native porting work") | Done and merged: step 1 U01 (on `beta`), U02 (#159); step 2 B1 / B2 (`BRIDGE_V = 1`); step 3 U05 (#156, the lead); step 4 U06 (#158); step 5 U07 the sequencer (#162: four goldens exact, 19 extra cases); step 6 U08 voices (#163: 22 cases bit-exact) and U09 the mixer with the first whole-song render (ELECTRO within −87.4 dB of Chrome's render, effects off: see section 12). U03 pump (#165) and U10 latency compensation and the beat clock are done too (U10: `pdc` 26 cases and `beat` 15 cases bit-exact; the master-side latency still has to come from U11, U12 and U18). Step 7 is done: U11 the master processor (54 cases against `master-worklet.js`, 52 bit-exact, all 18 hashes of `tests/golden/master.json`), U12 the master EQ (bit-exact against a model checked in Chrome to 1.5e-4 dB) and the safety limiter (it is the worklet's limiter with `SAFE_LIM`: ported with U11; on by default in a song), U13 meters. Order: MASTER VOL → master FX → mastering (EQ → suppressor / compressor / limiter) → safety limiter → OUT. Not ported: the live glide of EQ bands. An independent review of the core (`/home/claude/progress/review-n1.md` in the session; its fixes are branch `n1/review-fixes`) found five must-fix items before this runs on a phone. Step 8 is complete: U14 (#175), U15 (#180) and #190 (master effects get the beat clock, whole-song U15 test) merged; U18 pump hosting merged as #182, with the gate the lead decided on 16 Nov: -100 dB against the pin-built wasm, the exact list kept, no native hashes for pump. Marbles / Tides switched on (#203). Reviewed by the lead: `REVIEW-16NOV.md` read, engine diffs not read. Still to be read line by line by the lead before wiring: U07, U08, U09, `fxpump.cpp`, `fxhost.cpp`. Step 9 done: U16 (#181), U17 (#183), U19 (#184), U20 (#185) and U21 (#186) merged, CI green on every platform. On 16 Nov Fable accepted #187, #188, #189, #191, #192 and #193 on the gates plus the independent verifiers (engine diffs not read by the lead); U16, U17, U19, U20 and U21 (#181, #183, #184, #185, #186) are not in that list. `native` at 16 Nov 10:30: 79053de. Not started: U04. Next: steps 10 and 11 (the lead's). 10 Dec: Fable reviewed and merged #737 (…chains sidechain), #738 (effect sidechain Sources), #735 (LXP), #736 (GM SoundFont live pads), #734 (…chains Resample) and #740 (time-stretch) into `native` (21ebea3 includes #742, the sync of beta 798). CAP bits: 19 LXP, 20 LOWLAT, 21 CHAINS_SC, 22 FX_SC, 23 RESAMPLE, 24 STRETCH; the next free bit is 25. Still falling back: MIDI clock follow, Ableton Link, the owner's own SoundFonts, a GM preset the budget refuses; pump NOTES FROM is still left out silently. |
| N2 | **exit test PASSED 9 Dec 22:44** (owner, Fold 8 SM-F971U1, Android 17, Android beta 1374) | A5 gate, 10 minutes with the screen off: ratio 1.0000 s/s (-0 ppm), 0 underruns, 0 late callbacks, longest gap 3.2 ms, longest callback 1.23 ms, output latency 18.8 ms (ELECTRO). Battery per hour is not reported yet. While hidden the renderer ran mostly on cpus 1, 4 and 5 and the load average was 65% (9% shown); not a blocker. The newest Android beta is 1413 (10 Dec, native 21ebea3). Signed Android betas go out after each native change (the newest: see the latest "PICK UP HERE" in beta's HANDOVER.md). State: `docs/port/PICKUP.md`; shell tasks H1 to H5 and their owner tests: `docs/port/N2-NOTES.md`. |
| N3 | **started 16 Nov** (early, ahead of the stage's start) | Merged: U22 (#189: 294 of 294 factory voices of the covered families equal beta's `engines.json` hashes), U23 (#192: 61 of 61 factory voices), U24 (#193: 110 of 110 factory voices, 13 of them mixing U23 types), U28 (#195: 1068 of 1068 factory voices over the 15 engines). #200 mirrors web build 635 (wavetable spare entry; the 61 factory-voice hashes unchanged). #196: the Linux CI job is three parallel jobs (GCC, clang, sanitizers). In progress from 17 Nov: U29 (`n3/u29`), U25 (`n3/u25`). Not started: U26, U27, U30, U31, U32, U33, U36, and the rest of U34 (the unit list above). Live engines (PR #566, merged 4 Dec on the owner's word): bass, vox, acid and machine now play in the real-time host, not only in the offline renderer (`docs/port/LIVE-ENGINES-HOST-NOTES.md`); Fable's review of the audio-thread part is still open. 10 Dec: #734, #735, #736, #737, #738 and #740 merged after Fable's review (the same CAP bits as in the N1 row; see PARITY-AUDIT.md for the rows). |
| N4 | **built; owner's hardware checks open** | H6 shell skeleton: every one of the 31 channels answers in CI. H7 audio and MIDI: CoreAudio and CoreMIDI on the Mac; on Windows WASAPI shared and exclusive, device list and input (#562, #568) and WinMM MIDI (`docs/port/WINMM-NOTES.md`). H8: files, single instance, `.thunder` association, check-only updater (Sparkle / WinSparkle not used). H9: WKWebView pass, sweeps in CI again after #564. Open: the owner's hardware checks (`docs/port/H7-NOTES.md`, `H8-NOTES.md`, `H9-NOTES.md`), no signing (the owner's decision), no Windows installer. |

## 8. Known gaps in this plan (found by the inventory; settle before the stage that needs them)

- `GAIN-STAGING.md` predates latency compensation and the bus plan: U09 / U10 must take the code, not the document, as
  the specification, and update the document.
- The engines have no golden renders today: U01 comes before any engine or effect port.
- `core/seq-core.js` is generated from `index.html`; the sequencer goldens need headless Chrome, so `npm test` alone
  does not prove sequencer parity.
- A sample layer still loading from IndexedDB at save time is written as a reference only; whether Save waits for it
  was not verified. Check before promising cross-device songs (H3).
- SoundFonts are not in the `.thunder` file (the GM font is a 24 MB app file; user fonts live in IndexedDB): U32 and
  H3 must say how a song finds its font on another device.
- The strategy's N1 size (6–10 weeks) was set before the inventory: about 17,000 lines of JS DSP are to be ported,
  6,150 of them in the …chains / …waves block whose 28 effects N1 also needs. Re-estimate after N1 step 3, from
  the real time the first five units took.

## 10. Stage N0, written out (so the first sessions need no design work)

**Brief wrapper for an N0 task** (the manager sends this with the task's paragraph below pasted in as TASK):

```
You are building one task of the Thunder Plus native spike. Repo /home/claude/thunder-plus, branch native
(git fetch origin && git checkout native && git merge origin/beta; npm test must pass before you start).
READ FIRST: docs/port/WORKPLAN.md sections 1, 3 and the top of section 10 (layout and C API)<, and CORE-BRIDGE.md
sections 2 and 4 for A4 / A5>.
TASK: <the task's paragraph from section 10, whole>
YOU MAY CHANGE: native/**, docs/port/** results files named in the task, .github/workflows/native*.yml. Nothing else.
DO NOT: read index.html whole (3.2 MB), edit any existing workflow, add a dependency that is not pinned, push,
or open a PR. Commit in your worktree on a branch named n0/<task>.
LOCAL CHECK: whatever of the gate can run here (cmake configure / build / ctest for A1, A5; node for A7). The CI part
of the gate is checked by the manager after pushing.
BUDGET: <the task's number> tool calls. After 3 failed attempts at the same step, stop and report.
REPORT (under 250 words): commits, local check output, what the manager must verify in CI, anything unclear.
```

Builds happen in GitHub Actions, not in the session's sandbox (no Android SDK there, and package installs may be
blocked): a task is "built" when its CI job is green and its artefact is attached. Folder layout from A1:

```
native/
  CMakeLists.txt            top-level; options THUNDER_BUILD_TESTS, THUNDER_WITH_LXR (off)
  core/include/thunder/     public C API (core.h): create, destroy, process(float** out, int frames), post(msg), poll(evt)
  core/src/                 the core; one folder per unit as they land (seq/, voice/, mix/, master/, fx/, engines/ …)
  core/third_party/         pinned upstreams (miniaudio and libremidi are reused from io/vendor by path, not copied)
  tests/                    C++ tests, RESULTS-N0.md, CENSUS.md, checklists
  tools/                    parity.sh, rt-check.sh, render-compare.sh, census.mjs
  android/                  Gradle project (app/, src/main/cpp/ JNI glue, assets/ filled by a copy step from the repo root)
  desktop/  ios/            empty until N4 / N6
```

The core's public surface is a small **C** API (not C++ classes) so Kotlin / Swift / wasm bind to it the same way:
`thunder_create(sample_rate, max_block)`, `thunder_process(core, out_l, out_r, frames)`, `thunder_post(core, bytes, len)`
(a command, JSON as UTF-8 for N0), `thunder_poll(core, buf, cap)` (next event or 0), `thunder_put(core, id, meta,
data, frames)`, `thunder_destroy(core)`. `thunder_process` is the only function called on the audio thread.

**A1. Branch and skeleton** (Sonnet, about 30 tool calls). Create `native` from `beta`. Add the layout above with a
`thunder_core` static library whose `thunder_process` writes silence, one test that calls it, and
`.github/workflows/native.yml` running CMake configure, build and `ctest` on `ubuntu-latest` for pushes to `native`
and PRs into it. Gate: the workflow is green. Do not touch any existing workflow.

**A2. CI targets** (Sonnet, about 50). Extend `native.yml`: wasm with wasi-sdk (download a pinned wasi-sdk release in the job; `dsp/build.sh` shows the compiler flags the
repo's wasm is built with but does not fetch the SDK, it expects `SYSROOT` / `RESDIR` in the environment; output
`thunder_core.wasm` as an artefact, not committed), Windows x64 (MSVC), macOS universal (arm64 +
x86_64), Android arm64-v8a (the runner's preinstalled NDK through CMake's Android toolchain file). Gate: four green
jobs with artefacts. If a runner lacks a tool, install it in the job with a pinned version; never vendor a toolchain
into the repo.

**A5. Real-time harness and clock logger** (**Fable**; before A3 so A3 can use it). In `native/core/src/rt/`: a
debug allocator hook (replace global `operator new` / `malloc` in the test binary; a thread-local "in audio callback"
flag makes any allocation abort with a message), `native/tools/rt-check.sh` that runs a test rendering 60 s through
`thunder_process` with the flag set, and a clock logger in the core: counts frames rendered, takes the host's
monotonic time at each callback, and ten times a second emits `clock {f, wallNs, sr, outLat, under}` exactly as
CORE-BRIDGE section 4 defines it (the Android overlay in A3 prints one summary line a second from these).
Gate: `rt-check.sh` prints PASS on the test core and FAIL when a deliberate allocation is compiled in
(`-DTHUNDER_RT_SELFTEST=1`).

**A3. Android shell v0** (Sonnet, about 90; Fable reviews the audio callback and service). `native/android/`:
- Kotlin, one activity, minSdk 29, target the current SDK; a `WebView` with JavaScript and DOM storage on, loading
  `https://appassets.androidplatform.net/index.html` through `WebViewAssetLoader` (the repo's `index.html`, `chains/`,
  `waves/`, `core/`, `dsp` wasm, `fonts/`, `icons/`, `sounds/`, `wavetables/`, `pump/`, `lxr/`, `*.js` copied into
  assets by a Gradle task: copy, never move or edit). The service worker and "install" prompt are irrelevant here;
  leave the page as it is.
- Audio: miniaudio (the single header already in `io/vendor`) with the AAudio backend, device opened at the device's
  native rate, float output; the data callback calls `thunder_process` and nothing else.
- The N0 test core: holds one mono sample (a short click generated at start-up, no file), a 16-step pattern, a tempo
  set by `{"t":"bpm","v":120}`, started and stopped by `{"t":"play"}` / `{"t":"stop"}`; it schedules hits on its own
  frame counter. This proves "sequenced from native code"; it is thrown away in N1.
- A foreground service (type `mediaPlayback`) with a notification started on play and stopped on stop, so playback
  survives screen-off and backgrounding; `WAKE_LOCK` is not needed for audio, do not add it.
- A debug overlay in the native layer (not in the page) showing the last ten `clock` lines and total underruns, with
  a "Copy" button.
- CI: a job that assembles the debug APK and attaches it to a GitHub pre-release tagged `native-n0-<run>`.
Gate: the APK installs on a BrowserStack Android 14+ device, the page loads, and tapping the overlay's Play makes the
click pattern audible (BrowserStack session video / audio capture noted in the report). The real gate is A6.

**A4. Bridge transport proof** (Sonnet, about 60). In the same app: inject `window.thunderCore` (CORE-BRIDGE section
2) from Kotlin. `send` / `on` over a `WebMessagePort` pair (`WebViewCompat.postWebMessage`), JSON strings in N0.
A test page under `native/android/app/src/debug/assets/bridge-test.html` (not the app's page) that: sends 60
messages a second for 5 minutes and counts echoes and their round-trip time; then `put`s a 53 MB Float32Array by
(a) `WebMessageCompat` ArrayBuffer if `WebViewFeature.WEB_MESSAGE_ARRAY_BUFFER` is supported, (b) writing chunks to a
file through a `WebViewAssetLoader` POST handler or `addWebMessageListener`, timing both. Gate:
`native/tests/RESULTS-N0.md` holds a table (messages sent / received / lost, median and worst round trip, seconds per
path for the buffer, device model, WebView version). Fable picks the path and updates CORE-BRIDGE sections 2 and 6.

**A7. Usage census** (Sonnet, about 40; needs the owner's songs, section 11). `native/tools/census.mjs`: Node, no
dependencies; reads every `.thunder` under a folder given on the command line and counts per song and in total:
engines and layer oscillator types used by pads (`kit.voices[]`), track and master effect types (`S.tfx`, `S.mfx`),
pump types, whether …chains / …waves patches are present and their module types, tracker commands (`FXC` codes) in
the phrases, SoundFont use, sample count and total sample seconds. Field names are in ENGINE-INVENTORY section 8;
where a field is uncertain, print the raw key so nothing is silently skipped. Gate: `native/tests/CENSUS.md` with the
totals table sorted by use; a unit test on `sounds/ELECTRO.thunder`. The songs themselves are not committed.

**A6. The owner's test** (owner, about 20 minutes). Install the APK from the pre-release link (Android asks once to
allow installs from the browser). In the app: Play on the overlay. Five minutes with the screen on, five with it off,
five with another app in front. Copy the overlay's log and paste it to the manager. Pass: every `clock` line reads
frames / sample-rate within ±0.1 % of the wall time elapsed, and underruns stay at 0 after the first second. Also
note by ear: no rushing, no gaps. The manager records the numbers in `RESULTS-N0.md` and asks for go / stop.

**A8. MIDI library check** (Sonnet, about 25; no code in the app). Establish from libremidi 5.4.3's source in
`io/vendor` and its documentation whether it has working Android (AMidi) and iOS (CoreMIDI) backends at that
version; if Android is missing or experimental, the plan for H2 is AMidi through a small JNI layer. Gate: half a page
in `native/tests/RESULTS-N0.md` with the files and lines that show it, and the recommendation.

**A9. Does a saved song always carry its samples?** (Sonnet, about 30; read-only on the app, runs on `beta`.) The
inventory found that a sample layer still loading from IndexedDB at save time is written as a reference only. Find
the save path (`songOut` / the kit's sample serialising; grep `b64`), establish whether Save waits for loading
samples, and write a headless test that saves during a slow sample load and checks the file. Gate: the finding in
`RESULTS-N0.md`; if a save can drop a sample, an entry under "Bugs still open" in `HANDOVER.md` on `beta` marked for
the owner (it is an app bug today, independent of the port). Also note there that SoundFonts are not in the file.

Order: A1 → A2 → A5 → A3 → A4, with A7, A8 and A9 any time after A1. A6 last.

## 11. What the port needs from the owner, and when

| When | Needed | Why |
|---|---|---|
| Before A7 | A folder of the owner's own `.thunder` songs, attached to a chat or put in a private location the session can read | The census orders the work by what the owner actually uses; N1 and N2 exits name "the owner's songs" |
| A6 | 20 minutes with the Fold; installing an APK from a GitHub link | The go / no-go measurement |
| Before U03 | How to bring in `matthettich/pump` (submodule suggested) and the session given access to that repo | pump's C++ is compiled in, not ported |
| N1 exit | Listen to three songs with Settings › Audio › Engine: Native core (test) on, desktop web copy | Sound parity by ear, after the numbers pass |
| N2 | The Fold with a USB MIDI interface for H2; a battery comparison (same song, web app vs native, an hour each) | Things no emulator shows |
| N4 start | Apple Developer Program membership ($99 a year) | Signed, self-updating Mac app; required for iOS |
| N4 | A Mac and the Windows PC with the audio interface, for the checklist | Driver and device behaviour |
| Optional | Google Play account ($25 once) only if the app should be in the store | Not needed for APKs from GitHub |

## 12. Decisions: settled, and open with the default a session uses until the owner says otherwise

| Decision | State | Value / default |
|---|---|---|
| The web app stays fully working during the port | **Settled** (owner, 10 Nov) | `native` branch, `native/` folders only |
| A plan a less capable manager can run, Fable for heavy work | **Settled** (owner, 10 Nov) | Sections 0 and 2 |
| pump: compile its C++ in, do not port, do not load the VST files | **Settled** (10 Nov) | U03, U18 |
| Linux native build | **Settled** (owner, Nov: low priority) | CI builds the core on Linux for tests only; no Linux shell |
| ASIO on Windows | **Settled** (owner, Nov) | Not unless free to use; WASAPI shared and exclusive |
| Licensing | **Settled** | Permissive only in the core; anything with limits removable (LXR optional) |
| Go ahead at all | Open | Nothing starts before "start the native spike"; after N0, a second explicit go |
| Android before desktop | Open | Default: Android first (N2 before N4); swapping costs nothing, both wait on N1 |
| Framework | Open | Default: miniaudio + libremidi + system web views (option A); JUCE only if A's glue fails in N0 |
| Keep the web copy afterwards | Open | Default: yes, as demo, development copy and fallback |
| iOS | Open | Default: not before Android and Mac are settled |
| MOD's remaining engine-side steps | Open | Default: no new engine features on `beta` once N1 step 3 starts; build them in N3 |
| How `matthettich/pump` comes in | **Settled** (15 Nov, U03) | The pinned fetch script (one mechanism with the other upstreams; the GPL folder `plugins/machine/` is never on disk) |
| Voice timing: the page player's or the core's | **Settled** (the lead, 15 Nov, U09; the owner, 15 Nov 14:23: "I like sample exact") | The core's, for live play AND renders: a note starts on the first sample at or after its time and a slide's rate is read per sample. The page player (Web Audio) starts on `ceil(t·sr − 1e-6)` and reads `playbackRate` once per 128 frames, so a render made by the page and one made by the core differ in waveform (−3.7 dB on ELECTRO as a difference signal: phase, not level) while each is right by its own rule. `VoicePool::setPageTiming` exists only so `render-compare.sh` can prove the mixer and voices against Chrome's render (−87.4 dB); it is never on in an app. One engine for live and render is the point of the port (the owner, 14 Nov: "renders should sound like the playback") |
| Distribution on Android | Open | Default: signed APK on GitHub Releases, no Play Store |

## 13. What can go wrong, and what the manager does

| Sign | Do |
|---|---|
| A worker's output passes its own tests but the gate fails | The gate wins. Send back once; then section 9 |
| A parity gate fails by a tiny, constant amount (denormals, `float` vs `double`, a different `sin`) | Section 9: Fable decides whether the tolerance or the port is wrong. Never loosen a tolerance yourself |
| `git merge origin/beta` conflicts on `native` | Something edited the app's files on `native`: stop, report, do not resolve by hand |
| `npm test` fails on `native` after the merge | The failure came from `beta` or from a rule-breaking change: stop and report |
| A unit turns out much bigger than "one session" | Split it in the status table into a, b, c with a gate each; do not let one worker run long |
| The JS behaves in a way that looks wrong | Port it as it is, list it under "Bugs still open" in `HANDOVER.md` on `beta`, carry on |
| N0's clock test fails on the Fold | Stop the port. Record the numbers. The decision returns to the owner and Fable |
| CI minutes or a missing runner tool block a build | Report; do not move builds into the session's sandbox |

## 9. For Fable (items waiting for the audio lead; kept last in the file so it is easy to find)

- **n1/track-analysers (11 Dec, parity row 'Track-level analysers').** Audio-thread paths: `LiveHost::applyTrackScopeSet` (step 1: zeroes a slot's 8192-float ring when it comes on or changes track / length) and `LiveHost::trackScopeTaps` (end of step 8, one branch when no slot is on; per watched slot 128 float stores + a release store, reads `Mixer::postL / postR`, the block the meters read). Control side: `trackScopeSet` picks the slot under `tsMu_` (E_LIMIT at 4 watched tracks). Please check the consumer's re-make guard (`trk` store -1 around the zeroing) and that the page's `an` (post-pan, 512, smoothing 0.8 default) is what a page client should build from this.

- **Sizes of the `Auto` lists (from U05).** `AutoN<N>` refuses an event when full and counts it in `dropped`. U07 / U08 / U09 must run the census songs with `dropped` asserted 0 and report the largest list seen, so N is set from a measurement (U05's tests use 64).
- **`pow` and `sin` to match V8 exactly** (fdlibm's, beside `js_exp` in `native/core/src/rt/jsmath.cpp`): needed by the first unit whose golden compares a value made with them exactly (the glide and vibrato curves of U08; anything in U07 that uses `Math.pow` for a time). Until then curves use the platform's and are compared at −80 dB.
- **Android: a smaller buffer and exclusive mode** (N0's 26 ms output latency with the screen on): try in N2 with the real voices, watching for underruns.
- **From TONIGHT.md's review queue (16 Nov; the items labelled for Fable or Fable's own):**
  - Web item 4 (both instruments sound when a note's instrument number changes during playback): not fixed; the fix is in `core/seq-core.js` (`node tools/make-core.mjs`); the diagnosis is in TONIGHT.md's review queue.
  - #182 U18: the audio thread can allocate when a resting pump slot wakes or a plugin's output runs away (the JS does `pump_free` + `pump_new` there; kept). SETTLED 16 Nov: JS behaviour kept for now; spare instances in U31 (Fable's decision (e)).
  - #182 U18: the gate that keeps the audio thread from waiting on `pump_new` passes the sound unprocessed for a block now and then (a click when an effect is added mid-song).
  - #182 U18: `pump_io` is process-global, so every host must run on one audio thread (not enforced); no ThreadSanitizer run.
  - #182 U18: whether the web app's `pump.wasm` is rebuilt from the pin. SETTLED 16 Nov: the owner answered (23:02: "the most up to date and fixed version should be what we use"); web build 638 (#204) takes `pump.wasm` and `pump-meta.js` from the pin deb07d3, on `beta` only.
  - #182 U18: a value list longer than the plugin's parameter count wrote past `pump_values` (found and clamped): check whether the web app can do the same. SETTLED 16 Nov: web build 635 made `pumpRun` never write more floats than `pump_nparams`, and a test checks that `pump-meta.js` and `pump.wasm` agree on every plugin's parameter count.
  - #184 U19: confirm the `SeedCounter::next` inline change and `-fno-sanitize=vptr` for `test_modfx` and `rt_harness`, or move the virtual calls into the core. SETTLED 16 Nov (the `-fno-sanitize=vptr` part only; the manager's decision, confirmed): the vptr check needs RTTI and the core is `-fno-rtti`. `SeedCounter::next` is not settled here.
  - #186 U21: the Marbles / Tides wrapper (`mod_mods.cpp`, behind `-DTHUNDER_MODFX_MODS=ON`, default OFF, not registered, not gated) differs at ULP scale from the fast-math golden; the cause is not proved sample by sample. SETTLED 16 Nov (the fast-math decision): no rebuild of the web wasm with `-fno-associative-math`; the native build of mods stays strict; gated at -100 dB against the fast-math wasm, with committed native hashes; switched on and merged as #203.
  - #186 U21: re-creating a Marbles / Tides object after a bad value allocates inside `process`.
  - #186 U21: the `modfx-ref` fixture is 257 MB with its inputs written as files; shrink it next (generate the inputs in C++).
  - Web item 4 (both instruments sound when a note's instrument number changes during playback): deferred by the owner on 16 Nov ("the dual sound bug can wait"); it needs a design first (booked-but-unstarted notes of an edited cell dropped and re-booked, in the core and in the page's player).
  - Hardening, B1-2: `kTup[-1]` (16 Nov review queue, none blocking).
  - Hardening, B1-5: `sinT` index 4097 (16 Nov review queue, none blocking).
  - Hardening, B1-7: NaN-to-int casts are C++ undefined behaviour where the JS gives NaN; make them defined (16 Nov review queue, none blocking).
  - Hardening, B3-3: a `ctx.block <= 128` check (16 Nov review queue, none blocking).
  - Hardening: the swarm and drift runaway flag (`xeng_swarm.cpp:48`, `xeng_drift.cpp:51`) is tested only at the next control block, so a voice of 32 samples or fewer would render (16 Nov review queue, none blocking).
  - `kSkipShipped` in `test_pump` to be removed once `native` takes web build 638's pump files.
- **n1/note-on (parity item 3, first slice; NEEDS FABLE REVIEW): hand-played notes in the live host.** Audio-thread paths touched: (1) `LiveHost::applyOne` cases `NoteOn` / `NoteOff` (`native/core/src/live/live_host.cpp`, step 1 of a quantum): builds a `SeqEvent` on the stack and calls `Players::handNote` / `handOff`, no allocation or lock; (2) `Players::note` (`native/core/src/render/players.cpp`) now takes `(arp, bpm)` instead of a `Seq&` (song playback passes `seq.arp(e)` / `seq.bpm()`: same values, the song goldens and `live_equals_render` pass); `handNote` passes a null arp table (the event has no `SH_ARP`); (3) the note's time is `(atF - 0.01) / sr`, 0.01 of a sample early, so that the voice's `t < v.t0` test (`voice.cpp:300`, doubles) starts it ON frame `at`, not one late (a song's own notes keep the old rounding); (4) a `Song` is made in `create()` (`handSong_`, never read for a note with `ii = -1`). Check: that a hand-played mono note is the right takeover for the song's track (it calls the same `takeAll` / `capPoly` path as a song note; the song keeps stepping and its next note plays); that the one-quantum order (commands before the pads snapshot is adopted) is acceptable: a note sent in the same quantum as `pads_publish` finds no pads and is counted in `notes_no_pad`.
- **n1/live-swap (10 Dec, PR `[NEEDS FABLE REVIEW] Live-engine pad edits heard during play`): the live pool is swapped DURING a play (CAP_LIVE_SWAP).** Audio-thread paths to read line by line: `LiveHost::adoptLivePool()` (`live_host.cpp`: tail retire, offer exchange, hand-back, no state test any more), `Players::swapLive / retireTail / liveSounding / seqGo` and every `tail_` use in `players.cpp` (render, off / mod / stp / eng / tempo, takeover, stopAll, stopTrack, songOver, stamp), `LivePool::inheritState` (`live_pool.h`: copies the quantum clock, the per-track engine targets and the sequencer bookings; a note's first wake reads `qEnd_`). Ownership: a pool pointer has one owner at a time (`livePend_` exchanged; `liveBack_` stored by audio only when empty; the tail is audio-owned and goes back through `liveBack_`). Questions: (a) the old pool keeps its sounding notes as a TAIL (the web's `bassDrop` cuts them at once); is ring-out the right choice? (b) a second rebuild waits while a tail sounds or `liveBack_` is full (control's `collect()` must run); is waiting fine, or should a tail be force-released after N seconds? (c) the swap rebuilds EVERY wanted pad, so the other live pads' nodes restart fresh at their next note (a held note of a pad whose config did not change rings out in the tail, its next note is on a fresh node: engine state such as the filter / oscillator phase restarts); (d) two pools exist during a tail: memory is up to twice the live nodes. The pump-effect live swap (D1) is not in this PR.
- **n1/note-on-bridge (parity item 3, bridges; NEEDS FABLE REVIEW): `note.on` / `note.off` through both shells.** No audio-thread code of its own: the shells call the core's `thunder_live_note_on` / `note_off` from the control side (desktop `BridgeSession::execute` via `LiveHost::call`; Android `LiveNative.nativeNoteOn` / `nativeNoteOff` -> `live_jni.cpp` `eng->call`). Check: the schema and the when-to-send rules in `docs/port/NOTE-ON-BRIDGE.md` (esp. "if the song fell back, the page keeps playing keys on its own graph"); that `hello caps.noteOn` is the build capability only (not 'a song is playing'); that note.on is allowed while the engine is up with no song; the Kotlin and JNI changes were never built locally (CI only).
- **n1/live-fx-swap (parity item 8, second half; NEEDS FABLE REVIEW): live swap of a pump effect during play.** No new engine code: the swap is the existing `thunder_live_fx_plan` + `fx_commit` (`FxHost::commit` with the swap fade, `FxHost::reapGhosts`). Read the audio-thread side once with the new test in hand: `FxHost::commit` ghost hand-over (`fxhost.cpp` ~247-285), `LiveHost` FxCommit apply, `collect()` freeing the plan; new ctest `live_fxswap` (`native/tests/test_live_fxswap.cpp`); its click limit is loose because ELECTRO's mix has 0.66 steps on its own. Re-check live.h wording against #754 (CAP_LIVE_SWAP) on merge.
- **n1/chn-ramp (PARITY-AUDIT "…chains: 20 ms CHN switch ramp"; NEEDS FABLE REVIEW, 11 Dec).** Audio-thread paths touched (`native/core/src/chains/chost.cpp`): (1) `ChainsHost::commit(p, mix, ramp)`: with `ramp` (LiveHost's `ChainsCommit` only; never a play's plan, never offline) a node that comes starts a wet 0 -> 1 / dry -> 0 ramp, a node that goes is kept as the track's OLD node (not put in the plan) with old -> 0 / dry -> 1, and the track keeps its mixer hook while it fades; a hard commit ends every ramp and puts an old node back in its plan (`oldNode_` is now 2 x kSongNT); (2) `ChainsHost::hook`: unchanged path when no ramp runs (steady state bit-identical); while ramping it copies the input to a scratch pair made with the host (4 x kBlock floats), runs the old node (no feeds, no sends) and the node, and mixes dry / wet / old with per-sample linear gains; (3) `ChainsHost::beginBlock`: an old node whose ramp ended is pushed to a fixed `Spsc<ChainsNode*, 64>` and its hook dropped (`Mixer::setChain`, between blocks); the control thread deletes it in `serviceSpares` (after draining its Resample takes). Please check: the hand-off ring and the destructor, the old node running without feeds / sends while its bus is gone, and the choice to cut an older fading node when a track is switched off twice within 20 ms. Tests: ctest `chains_chn_ramp` (normal and sanitizer), `-R chains` unchanged.
- **n1/spectrum-tap (parity item 13, first half; NEEDS FABLE REVIEW): the master sample tap in the live host (`docs/port/SCOPE-TAP.md`).** Audio-thread paths touched: (1) `LiveHost::render` calls `scopeTap` (`native/core/src/live/live_host.cpp`) after the metronome click, only while `scopeOn_`: 128 relaxed `std::atomic<float>` stores into a 16384-frame ring plus a release store of the write count and a counter bump per window; no allocation, no lock, no event record; off is one branch. (2) `LiveHost::applyScopeSet` (step 1, command `ScopeSet`) zeroes the 64 KiB ring when the tap goes on or the window length changes (stores only, once). Consumer: `scopePoll` re-checks the write count after the copy and retries from the newest window if the writer lapped the ring (`lapped`). Please check the memory orders (base written relaxed before the release store of the count; the reader's fence and re-load), that the tap point (after the click, before the output copy) is what a page master's analyser would hear, and that the `LiveCmd` ring cost of a re-send is acceptable. Tests: `scope_tap`, `scope_tap_alloc`.
- **n1/waves-live (parity item 4; NEEDS FABLE REVIEW): …waves live (`wavesl`) as live-host kind 6.** Audio-thread paths (docs/port/WAVES-LIVE-NOTES.md "Audio-thread code paths"): `LivePool::runWaves` (bind / give back of the pad's four `waves::WavesLive` runners, the lane merge, the pre-roll, C4, the idle skip, `mixOut`), `WavesEng::process` (posts to the runner's queue at the event's sample; a held lane's pitch once a quantum), `WavesLive::process`, `WavesEng::setParams` (hash compare), `LivePool::knob` (KN1-KN8 also routed from `SEV_CHC` in `LiveHost::dispatch` / `SongRenderer::dispatch`), the Waves branches of `note` / `polyPs` / `startNote` / `tempo`. Check: the latency mapping (events at `hostPos() + offset`, runner latency 127 = the node's `latency()`), the bind-at-a-note rule, the budget table (`waves_module_extra_bytes`, measured), and that the live edits while playing (`{ed}`, row 88) are left for a later step.
- **n1/waves-live-edits (parity row 88; NEEDS FABLE REVIEW; stacked on #765): the waves screen's edits heard while playing.** Audio-thread paths (docs/port/WAVES-LIVE-NOTES.md "Live edits"): `LiveHost::applyLiveParams` (the edit messages share `liveParams_`; `wavesFadeHeld_` holds a structural edit until its crossfade ends), `LivePool::wavesParams` -> `WavesEngine::setParamAt` (index + id check, `repin`, `slot` re-cull), `LivePool::wavesSwap` / `wavesFading`, `WavesEng::swapTo` (the new runner primed and run kLiveLatency samples of pre-roll inside the quantum), `WavesEng::process` / `post` (events to both runners, the 5 ms linear crossfade). Check: the pre-roll's cost in one quantum (four runners x pads); a module that allocates at its first block (Marbles) now also runs first inside a swap; whether 5 ms is the right fade for re-sounded notes.
- **n1/chains-readouts (parity item 13, second half; NEEDS FABLE REVIEW): the chains screen's live read-outs (`chains.tel`).** Audio-thread paths touched: (1) `LiveHost::applyChainsTel` (step 1, new `LiveCmdType::ChainsTel`) and `ChainsHost::telWatch` -> `ChainsEngine::setTelRt` (an `atomic<bool>`, relaxed): **a watched node uses the page's telemetry run list (`actTel`), so modules a Sidechain In / probe feeds now run while the chains screen watches** (the worklet does the same; check it cannot change a track's output: `live_chtel` compares the audio bit for bit); (2) `ChainsEngine::render`: `telJacks` after each module's run, only while watched (one relaxed load per block, one branch per module unwatched), writing `PatchImpl::tpk`; (3) `LiveHost::postChainsTel` (step 9) -> `ChainsHost::telCollect` -> `ChainsEngine::telCollect` / `telEnd`: reads each watched node's `Slot::pm` / `inMo`, `Module::show()` (accumulators reset, as the worklet's), `tpk`, into the back frame of a triple buffer (`ChainsTelBank`, the `FxTelSub` pattern); (4) `Meter::process` (`mod_stereo.cpp`) now also accumulates the VU / peak (output unchanged: check the `chains_song` goldens and the Meter's bits); `ChainsEngine::sizeTel` allocates `tpk` on the control thread only (preparePatch / addModule / removeModule). Check: the triple-buffer ordering against `fxTelPoll`, that `telCollect` never touches a patch the audio thread does not own, the merge by index with the id check (`mismatch`), `dropped` limits, and the choice that `mods` / `shows` ignore a module the node's run list does not run. Tests `live_chtel`, `live_chtel_alloc`; schema `docs/port/CHAINS-TELEMETRY.md`. Left: the beta page client; native `show()` for the Scope (the others: n1/chains-show, below).
- **n1/android-devices (parity row "Output device list and choice"; NEEDS FABLE REVIEW, 11 Dec): the Android output stream is opened on the page's chosen device.** Audio-thread / stream-restart paths touched (`native/android/app/src/main/cpp/live_jni.cpp`): (1) `initOutput` replaces the bare `ma_device_init` in `nativeStart` and `nativeReopenStream`: tries the wanted AAudio device id, then the system default (`tpa::outTries`, `out_select.h`), sets `g_openOutId` / `g_outFell`; (2) `applyCallbackSize` forces `periodSizeInFrames` = the page's `buf` (3 periods, `allowSetBufferCapacity`: kForceCallback's own settings) when `buf` is 16..8192, so the F4d burst-sized default is unchanged for `buf` 0; (3) `nativeStart` opens at `g_wantSr` when the page chose a rate (0 = device's own, as before). New JNI: `nativeSetOutput` (three atomics, no lock) and `nativeOutState`. Kotlin: `OutDevices.kt` (list, plan, saved choice, hot-plug fall-back through `LiveEngine.reopenStream`), `RecInput.devOpen` / `devList`, `LiveBridge` (engineReset returns a Boolean). Check: a forced `buf` with the buffer tuner (`nativeStatus` still grows the buffer on xruns), a reopen onto a device that went away (falls back inside `initOutput`, the stream is NOT left uninitialised on the first failure), and that `ma_device_init` leaves `g.device` clean after a failed first try.
- **n1/live-pad-masks (parity "pad memory" + item 4 "track masks for live pads"; NEEDS FABLE REVIEW, 11 Dec).** Every live-engine pad used to get nodes on all 33 tracks (a vox pad 10.8 MB); the shells now give each pad only the tracks the song can play it on. No new audio-thread code: an unmasked note takes the existing `LivePool::note` no-node branch (silent, `st_.noNode++`) and `Players::note` counts it (`notesLive` but not `notesLivePlayed`, now published as `stats.notes_live_played`). Read: (1) the core's batch call `LiveHost::padLiveMasks` (`live_host.cpp`; `thunder_live_pad_live_masks`, live.h): one rebuild for every mask change, adopted through the existing `adoptLivePool` swap (CAP_LIVE_SWAP), restore on E_LIMIT / E_MEMORY; (2) `THUNDER_RENDER_LIVE_NO_TRACKS` (render.h, bit 63 alone: a pad with no node) through `live_pad_config` and `live_pad_bytes_estimate` (`render_api.cpp`: the count now masks bits 0..32); `LivePool::addPad` and `wavesEdit`'s `tracksOf` see no track for it (a structural waves edit on such a pad sends an empty runner set: `wavesSwap` refuses it, the want keeps the edited patch for the next rebuild); (3) the shells' rule (`pad_filler.cpp` `livePadTracks`: instrument column, INS, instrument 0 for a bare note row, parts, vtrk, section / phrase plays) against `seq.cpp` makeSeq: is it a superset everywhere? (4) widen-only while playing (`liveMaskFor`), a refused widen retried with the song's own tracks. Test: ctest `live_pad_masks` (bit-exact masked vs unmasked with bass, acid, vox, mach, pump twin on two tracks; no audio allocation while unmasked notes are dropped and a widened pool is adopted). Stats grew to 368 bytes (`notes_live_played`, `live_bytes`).
- **n1/link-engine (parity item 7; NEEDS FABLE REVIEW; stacked on #767): Ableton Link drives the native engine (`docs/port/LINK-FOLLOW-NOTES.md`, live.h section 13).** Audio-thread paths touched: (1) `LiveHost::linkAudio` (called by the shell between process calls on the audio thread: plain stores into `la_`) and `LiveHost::linkTake` (the request FIFO of 8); (2) `LiveHost::linkBlock`, step 1c of `quantum()` right after `clockBlock`: the tempo rule (`Seq::setBpm`), the start/stop-sync transitions (a peer's STOP runs the STOP command's code through `applyOne` inside the step, as the clock's FC does; a peer's START is pushed on `linkReq_` for `collect()`), the CATCH-UP after a tempo change (NOT the page's: a per-step rate that closes the error left by the steps booked at the old tempo within 3 beats, at most +-4 %) and the once-a-second drift PI (`LinkDrift`, bit-equal to the page's lkDrift); (3) `tryStartPlay` -> `linkStart` (the play's Seq set to Link's tempo, t0 moved onto Link's bar / 100 ms ahead alone, a START request); (4) the STOP command in `applyOne` pushes a STOP request when Link is followed and sync is on. Desktop shell, audio callback (`native/desktop/shared/live_host.cpp` `audioCb`): `LinkSession::audioSample` (the `LinkClockFilter` least-squares over 128 points, a fixed array recomputed every callback: ~128 multiply-adds) + `AbletonBackend::audioCapture` (Link's `captureAudioSessionState`), `audioRequest` -> `commitAudioSessionState`; the `linkUsers_` count that lets `setLinkSession(nullptr)` wait for a callback inside the session. Check: (a) whether the catch-up should exist at all or the page's plain behaviour be kept; (b) the 0.25 s staleness rule; (c) `Link::numPeers` / `isStartStopSyncEnabled` are read from atomics the app thread keeps, not on the audio thread (conservative; Link may make them safe); (d) the request frame -> Link time mapping uses the same filter + output latency as the sample; (e) the hello `liveCaps` is now above 2^31 (bit 31: the caps word is full).
- **n1/chains-show (11 Dec; NEEDS FABLE REVIEW; follows n1/chains-readouts): native `Module::show()` for the other …chains display modules.** Every change accumulates display values beside the output, which is unchanged (`live_chtel` compares the audio bit for bit watched and not, on a patch with every one of these modules). Audio-thread paths: (1) `process()` of `Mixer`, `StereoMixer`, `SidechainIn`, `SidechainComp`, `SidechainOut` (`native/core/src/chains/cmods.cpp`): peak / lowest gain / envelope accumulators read from what was written; (2) `Morph::process` (`cmods2.cpp`) keeps `fz_`; (3) `BlipDrum::process` (`modfx/mod_misc.cpp`) keeps `hit_[8]` (set to 1 on a trigger, x 0.9 in float per block, as the JS's Float32Array); `Life` and `Expression` (`waves/wmods.cpp`) only read state they already hold; (4) `Eff::process` (`waves/wmods.cpp`, shared by …waves and …chains) is now a wrapper: for ids 7 / 26 / 28 (comp, transient, ott: the worklet's `withLevels`) it takes the peak of the input before and of the output after the old body (`Eff::run`); every other effect pays one branch. (5) `show()` itself is called from `ChainsEngine::telCollect` (unchanged); each resets what the JS's resets. Public change: `THUNDER_LIVE_CHTEL_SHOWV` 8 -> 10 (Life's display is 10 values; `thunder_live_chtel_show` 36 -> 44 bytes, the frame grows 512 bytes). Not done: the Scope (515 values and its native module is a stub; CHAINS-TELEMETRY.md section 6). Check: the `x < 8` exclusion in the withLevels port, that `Eff`'s extra pass is cheap enough on the …waves side (which never calls `show`), and Blip drum's `hit_` decay order. Tests `live_chtel` (section 5), `live_chtel_alloc` (second song).
- **n1/chains-scope (11 Dec; NEEDS FABLE REVIEW; follows n1/chains-show): the …chains Scope's picture natively (CHAINS-TELEMETRY.md section 4, "The Scope").** Audio-thread paths: (1) `Scope::process` (`native/core/src/waves/wmods.cpp`): the worklet's sweep ported line for line into two fixed 512-float pictures in the object; no output written (a probe), no allocation; check the trigger / timeout / Time-change / Freeze logic against `chains-worklet.js` 1618-1641 (`live_chtel` (6) matches the real worklet's `show()` value for value at 10 checkpoints). (2) `ChainsEngine::telCollect` (`cengine.cpp`, inside the show branch): `Module::picture()` (new virtual, `modfx.h`) of the first node that ran the Scope, a 2 KB memcpy into `F.scopes[]` only when the sweep number changed, the watching is new (`TelMerge::gen`) or 16 frames passed (`ModNode::tPicGen / tPicSeq / tPicAt`, `graph.h`). (3) `LiveHost::postChainsTel` sets `B.merge.gen / fseq` before `telBegin`; `chainsTelPoll` copies `n_scopes` / `scopes` (consumer). The frame grew to 76728 bytes (size check, no cap bit); JSON in `live_events.cpp` (`apThousandths`, `apShortest`; control side). Bit-equal audio watched / not and 0 allocations: `live_chtel` (5), `live_chtel_alloc`.
- **n1/link-tempo-reapply (NEEDS FABLE REVIEW, 11 Dec): `LinkSession::enable` re-applies the app's tempo once after Link's first tick.** No audio-thread code: `LinkSession::tickLocked` / `enable` / `setTempo` (`native/desktop/shared/link_session.cpp`, control side, under `m_`). If Link was alone (peers 0) and its tempo differs from the last one the app set, within the first second after enable, it commits the tempo again once; any peer seen drops it (the session's tempo wins, as in `electron/link-session.js`). Read: the 0.01 BPM tolerance (Link rounds to whole us per beat), that `be_->setTempo` from the poll thread is safe under `m_`, and whether one re-apply is enough on macOS (the cause of #783's 97.5 was not seen directly).
- **n1/note-on-chop (PARITY-AUDIT row 'Hand-played notes that stay on the page'; NEEDS FABLE REVIEW, 11 Dec): a hand-played note with a SHAPE (slice / sync / start offset / gate), caps2 bit 0 `THUNDER_LIVE_CAP2_NOTE_CHOP`, `thunder_live_note_on_x`, hello `caps.noteChop` (NOTE-ON-BRIDGE.md "The shape"; page side beta build 806).** Audio-thread paths touched: (1) `LiveHost::applyOne` case `NoteOn` (`native/core/src/live/live_host.cpp`): when `c.nx.has` is set it stores the shape into the stack `SeqEvent` as `Seq::applyChop` does for a song's note: `ofs` (NX_OFS), `SH_CHOP | SH_CUT` with `ofsSec` / `durSec` and `cut = e.t + durSec / rate` (NX_CHOP), `SH_ST` + the nine `st*` key members (NX_ST), `SH_REL` with `rel = e.t + rel` (NX_REL); then the unchanged `Players::handNote` -> `Players::note` -> `VoicePool::note` / the stretch lookup (`findStretch` / `nearStretch` / `stAsk_` push), the same code a song's chopped / stretched note runs. Plain stores; nothing allocates (ctest `live_noteon` section 8 audits note_on_x too). (2) **`LiveCmd` grew from 56 to 128 bytes** (`LiveNoteX nx`, 72 B, carried in the command so a timed note waiting in `pend_` keeps its shape and a stop that clears `pend_` drops it: no side ring, nothing to give back): the ring of 256 is 32 KB (was 14 KB), `pend_` 8 KB; every command copy in `applyCommands` (the pend_ compaction loop, the ring pop) moves 128 B instead of 56. Check that this is acceptable or prefer a side pool. (3) The control side (`LiveHost::noteOnX`) checks every member (finite, ranges, NX_ST only with NX_CHOP) before the push; the page computes the shape with its own `applyChop` (the specification), so the core does not look the instrument up (a hand note's shape does not depend on the song or the chop table). Points to judge: the rate travels as the note (`48 + 12 log2(rate)`, `e.mn` is then that note + 12: harmless for the sampler, the only route a shaped note uses in practice); the cut is relative to the hand note's own `e.t` (0.01 frame early, as note_on's sample-exact rule): the test matches the song's sliced note to correlation 1.0 and its end to 2 frames.
- **n1/live-pad-note-on (PARITY-AUDIT row 'Hand-played notes that stay on the page'; NEEDS FABLE REVIEW, 11 Dec): live-engine pads played by hand through `note.on`, caps2 bit 1 `THUNDER_LIVE_CAP2_LIVE_PAD`, `thunder_live_live_ready`, hello `caps.livePad`, the `live.ready` event / message (NOTE-ON-BRIDGE.md "Live-engine pads"; page: beta build 807).** No new audio-thread code: the report is control-side (`LiveHost::rebuildLive` records each offered pool's masks and, from the offer slot's exchange, when the previous offer was taken; `LiveHost::liveReady` reads the slot once). Audio-thread paths now REACHED by the page that were not before: `LiveHost::applyOne` NoteOn -> `Players::handNote` -> `Players::note` live branch -> `LivePool::note` / `book` / `deliver` for hand-played notes of live pads (built in #757, never sent by the page until now; `live_noteon` section 10: equal to the song's own note, no allocation). Look at: (1) a NOW hand note on a live pad is booked inside the engine's run-ahead and plays at its clock, 32 frames late for the bass (stats `live_late` counts each one): acceptable, or should NoteOn give live pads their own path (book at `max(at, clock)` without counting late)?; (2) the report lags an adoption by up to one control look (5 ms): a track a pool REMOVES reads ready for that moment (silent key); the shells only narrow masks at a song load, not while playing; (3) not reported: a node whose core latched a failure (`live_failed`), a fifth track at once on a pump-synth / …waves pad (four instances); (4) `LiveEngine::readyTick` runs after every control task (one `live_ready` call with masks NULL: a 256-entry count) - cheap, but it is on the control thread of both shells. **REVIEWED by Fable, 11 Dec (PR #805): OK.** The report cannot claim a pad the audio side does not hold for longer than one control look: the audio side empties the offer slot and swaps the pool in the same quantum, before that quantum's commands, so an empty slot means every later note.on meets the pool reported; the other direction (a pool adopted, not yet reported) only withholds a key for <= 5 ms (the page plays it). (1) 32 frames late (127 for …waves) for a NOW note is accepted: on and off are booked in time order on one timeline and delivered in that order (a late pair lands on the same sample, on first), a note-off always wins a full timeline (L5), nothing is dropped at a block edge (`deliver` takes everything before the block's end); `live_late` simply counts hand notes now. (2), (3) accepted as written. Changed: `LiveEngine::create` resets the gen it last sent (`readyGen_` / `readyHave_`): a host made again on the same LiveEngine counts from 0, and a report with the old host's number and other masks would have been swallowed if the page's own `live.ready` ask were ever missing.
- **n1/native-render (PARITY-AUDIT row 'Offline song render to WAV, stems, MIDI file'; NEEDS FABLE REVIEW, 11 Dec): the app's export (RENDER SONG / RENDER STEMS) on the native core, caps2 bit 2 `THUNDER_LIVE_CAP2_RENDER`, hello `caps.nativeRender`, bridge `render.start` / `render.cancel` (CORE-BRIDGE 7.4).** NO live-audio-thread code: the render is the offline `SongRenderer` (the `thunder_render` C API) on the shells' own worker thread. Paths to read: (1) `LiveHost::renderSnap` (`native/core/src/live/live_host.cpp`, CONTROL, inside the shell's engine call): copies the builder's PadBufs (samples, variations), the staged kit / route / chop, takes the SoundFont pads' `shared_ptr<const sf::Font>` / `PresetPcm` (the same ones the PadBuf holds: `reapFonts`' `use_count() == 1` may now see a render's reference, and the last drop of a removed font can happen on the render thread), copies each live want's JSON and mask; `songPublish` now keeps the song / vars TEXT (`songText_`, `varsText_`, made before the commit point); (2) `render_from_snap` (`native/core/src/render/render_api.cpp`): a `thunder_render` whose `RenderPads` BORROW the snapshot (the handle holds a `shared_ptr` to it), variations sorted, chop copied, SoundFont `SfPad`s pointing into the shared presets (epoch 0), live pads through `thunder_render_set_pad_live` with the want's track mask and ROUTE_LIVE (the live host plays a live pad whatever its route; an offline render needs the route): is the route rule right for a live pad whose mask is `NO_TRACKS`?; (3) new `thunder_render_song_end` (the sequencer end that `length_estimate` gives, also for a `use_frames` render); (4) the shells' `tpa::RenderJobs` (`native/android/app/src/main/cpp/render_job.cpp`, compiled by both shells): the page's `renderOut` rules for the length (the render's own end test + 0.05 s, + 8 s with `tail`, then the page's silence trim and 20 ms fade), the gain (float32 products as the page's `Float32Array`), the WAV encoding (`Math.round`) and the stored zip; the mix goes through a float32 temp file (2 x 4 bytes a frame: 230 MB for 10 min at 48 kHz) so the gain is known before the WAV is written; stems stream straight into the zip. Memory: a snapshot is a SECOND copy of the sampler pads (not in the live budget). The end is found at a 512-frame read block (the page's `end` is per sample: up to 10.7 ms more silence at the end). Tests: ctest `live_render` (snapshot render = direct C API render bit for bit, mix and every stem, flags 0 and effects + master; isolation after the host changes a pad and is destroyed; two threads; stems sum to the mix without master processing), `desktop_render_session` (the WAV / zip the session writes = the snapshot's render encoded as the page's wavN, bit for bit; cancel; busy), `desktop_translator`, `desktop_session`; Kotlin `BridgeTranslatorTest.renderStartAndCancel`. The Kotlin / JNI side (`LiveBridge.renderStart`, `renderPump`, `WebFiles.saveFile`, `live_jni.cpp` `nativeRender*`) was not built locally (CI only). **REVIEWED by Fable, 11 Dec (PR #805): three real bugs fixed, one decision left for the owner.** (a) **pump was run by two threads at once.** fxpump.cpp's rule is ONE AUDIO THREAD (pump_io and the handle table are process-wide); the render job's thread ran its effects / master chain beside the live audio thread (and beside a second render), each overwriting the other's block: wrong samples in the FILE and in the live sound, and a render block that met a control thread's pump_new went into the file dry. ctest `live_render` (4) showed it (two renders at once differed from one, effects on; 2.7 M of 5 M samples, on this 2-core box every run). Fix: `PumpOffline` (new `fx/pump_offline.h`; opened in `createImpl`, `thunder_render_read`, `thunder_render_drain`): on such a thread a `PumpGate` WAITS for and holds pump's control gate (now re-entrant on its thread), so a render's pump block excludes the audio thread, control threads and other renders, and is never left dry. The live audio thread still never waits. **Cost, for the owner to accept or not: while an export is running, the live host's pump effects and master chain pass their sound dry in every quantum that meets a render block (stats pumpGated), so playing during an export sounds wrong (the limiter drops out). Options: stop the transport for the export (page), or change pump so pump_io is per thread and the handle table is locked (the pump repo), then drop the wait.** The live audio path's own code is unchanged apart from one thread-local test in `PumpGate`'s constructor. (b) **live-engine pads could be silent in the file.** The snapshot's track masks are the live host's, which follow the last PLAY (a section / phrase audition, then the export's own song.load while stopped, leaves a pad on the auditioned track only). New `thunder_live_render_snap_texts` / `thunder_live_render_snap_live_masks`; the render job gives every pass the song-mode masks (`livePadTracks` of the snapshot's song; ctest `live_render` (7)). The ROUTE_LIVE rule itself is right, also for NO_TRACKS (the live host's override sends every pad the pool has to the pool; silent and counted in both). (c) **a stems zip over 4 GB was written corrupt** (32-bit offsets, no zip64): refused before anything is written. Smaller: `RenderJobs::start` / `shutdown` raced on the thread object (desktop: the session's worker against the closing thread): one mutex, nothing starts after a shutdown; the job's last event is never dropped by the 4096-event cap; `modfx` `defs()` used an unguarded `static bool init` two threads can now reach (language static instead); live.h said staged pads are not in the snapshot (they are). SoundFont references: safe. The copies are made on the control thread; off it the count only falls, so `reapFonts`' `use_count() == 1` stays exact; the last drop can be on the render thread (frees a LiveFont / PresetPcm, plain memory) and never on the audio thread, which holds raw pointers only. The end per 512-frame block: accepted (deterministic; with `tail` the trim decides the length anyway). **Still open:** the pump-synth warm caches (`psyn_warm_for`, pumpsynth.cpp) are now reached from the render thread too (`thunder_render_set_pad_live` kind 5) while the live control thread may be in them: not read line by line; no cancel check inside `thunder_render_song_end` (seconds on a huge song); a …waves live pad whose runners took `waves.edit` param edits renders from the pad's last JSON, not the edited runner; Android memory: the snapshot is a second copy of the pads (up to the 128 MiB budget) plus the render's own nodes, and the mix's temp file is 460 MB for 20 min.
