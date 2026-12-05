# Native review brief — next agent (5 Dec 2026)

**What this is.** A self-contained brief for a coding agent to continue the review of the native port
for **new bugs and spaghetti code**. It is written to be read cold, from a fresh clone: everything
needed to start is here, plus a set of concrete leads found while scanning, so the reviewer does not
spend its first hour re-deriving them.

**Continuation, not a restart.** Review rounds have run before; their output is in this directory
(`verify-226` … `verify-644`, `prewire-19nov.md`) and in `docs/port/REVIEW-16NOV.md`, and the open items
are recorded in the dated entries of `HANDOVER.md`. Read those first and continue; do not re-file what
is already there.

**Yesterday's round is elsewhere and is a different tree.** `docs/audits/2026-12-04-code-review.md`
(971 lines, 103 findings: 2 critical, 20 high) was taken against **`main` @ build 711** — the web app,
the Electron shell and the `io/` helper — and **it does not cover `native/core/src`** (grep it: `mix.cpp`,
`chost.cpp`, `sr_edges` do not appear). It is a work list for a fixing agent; the shape it was handed
over in is `docs/audits/2026-11-27-fix-agent-prompt.md`. Read it so you know what is already filed
somewhere else, treat its IDs (`C-1`, `H-2`, `W-1`, …) as the stable handles and its line numbers as
`main`'s and drifted, and keep your own scope: the C++ port.

- **Revision to review:** `native` @ `d2d3d98e` (4 Dec 2026, "Merge pull request #541 from
  matthettich/sync/beta-735-736-into-native"). Confirm with `git log -1 --oneline` and state the hash
  at the top of the report — a finding against a different commit is not a finding.
- **Reference for "correct":** `beta` (the web app: `index.html`, `core/`, `chains/`, `waves/`), which
  is what the native code is a port *of*. When native and web disagree, web wins unless the owner has
  ruled otherwise; where the web is also wrong, say so and tag it `WEB-BUG-TOO`.

---

## 0. Ground rules (non-negotiable)

From the owner, recorded in `HANDOVER.md` and `docs/port/PICKUP.md`. Treat them as hard constraints.

1. **Do not loosen a gate to get green. Never edit a golden to make a test pass. No `-ffast-math`
   anywhere new.** A case that is not bit-exact gets its cause found and written down; if the cause
   cannot be found, the item stays open and red with notes.
2. **Native work touches `native/` and `docs/port/` only** — not the app's own files (`index.html`,
   `core/`, `chains/`, `waves/`, the worklets, `makeSeq`).
3. **Do not change clock or timing behaviour.** The owner likes the native clock's stability; a timing
   difference is something to report, never something to "fix" by making native behave like the page.
   No change may reduce native clock stability.
4. **Generated files are not hand-edited.** `fxtable.inc` (`tools/fx-table.mjs`), `pumptable.inc`
   (`tools/pump-table.mjs`), `modfxtable.inc` (`tools/modfx-track-table.mjs`), `wtable.inc`
   (`tools/waves-gen.mjs`). Regenerate, don't patch. The same applies on `beta` (`FlexCore`,
   `StepGateCore`, `RetrigCore`, `clkSpb`, `core/seq-core.js`).
5. **Report by default, fix only when asked.** This job is findings, not a refactor. If the owner asks
   for fixes: one branch and one PR per item into `native`, each with its own notes file.
6. **No CI tricks.** No CI runs on a push to `native`, only on PRs.

---

## 1. What is already proven (do not re-litigate)

These gates exist and passed on this tree on 5 Dec. Re-run them if a finding depends on them; do not
re-derive them.

| Gate | What it proves | Result |
|---|---|---|
| `test_seq` / ctest `seq` | native sequencer event stream vs the committed goldens made from web `makeSeq` | pass |
| `test_engine` / ctest `engine` | pad engine (voice, layers, filters, envelopes, mod, pad FX) vs beta's committed `engines.json` hashes, + 183 direct cases + 1800 mod probes | 294/294 voices bit-exact, 183/183, 1800/1800 |
| `test_voice` | native sampler voice vs the web core's player (`core/seq-core.js` in Node) | 23/23 bit-exact |
| `test_fx` | native track-FX host vs the real wasm worklet: 34 effects × 2 settings + host behaviour | 91 cases, 0 failed, worst −68.5 dB (`e_pshift_def`) |
| `thunder-render` | whole render path: parse, sequencer, voices, mixer, WAV out | 143.94 s song, 2304 steps, 5154 events, 2202 notes, exit 0 |

Full `ctest` is about 204 tests (see `verify-274.md` for a recent full run). Two known non-findings:
the `engine` gate's non-zero exit on a Linux box with a locally rebuilt Node reference is a libm
artefact for 2 voices (every case still matched beta's committed golden), and `thunder-render` reports
every note `no pad` because pad samples come from a live web page — a property of the harness, not a
bug.

---

## 2. Build it (recipe that works on a 2-core Linux box)

```bash
# cmake: no root on this class of machine; take a prebuilt tarball into /tmp
cmake -S native -B /tmp/tbuild -DCMAKE_BUILD_TYPE=Release -DTHUNDER_BUILD_TESTS=ON
cmake --build /tmp/tbuild -j2 --target thunder-render test_seq test_engine test_voice test_fx
ctest --test-dir /tmp/tbuild -R '^(seq|engine)$' --output-on-failure
```

- `test_fx` needs a reference directory: `npm i --no-save acorn@8`, then
  `node native/tools/fx-dump.mjs /tmp/fx-ref && /tmp/tbuild/tests/test_fx /tmp/fx-ref`.
- `test_voice` needs `node native/tools/voice-dump.mjs /tmp/voice-ref`.
- Without `argv[1]` both print "not run: no reference directory" and **exit 0**. That is a skip, not a
  pass; do not count it as one.
- `thunder-render <song.thunder> <padsDir> <out.wav> [--chains] [--master] [--fx] [--pdc]` — see L7
  for why `<padsDir>` matters.
- 2 cores: build with `-j2`, and only one compiling agent at a time.

---

## 3. State of the branch (4 Dec 2026)

From the newest `HANDOVER.md` entry: merged into `native` are #521 (clock event carries `fxLat` and
`nowNs`), #517 (native PLAY from a middle row chases FX commands; `seq_chase_fx`), #523 (sync of
`beta` 730–732) and #541 (sync of 735–736), plus the MOD builds (#533–#536) and the #525 `-j` cap.
Signed Android beta 1139 is out; the rolling `desktop-native-test` Mac/Windows build is dispatched
from `native`.

**Open questions the lead owns, not the reviewer:** PHASE FREE (whether a real FREE needs a beat clock
that survives STOP, paused while stopped) and the "raise the 20000-step CHASE limit on page and native
together" follow-up from CodeRabbit on #527.

**Known-live defects — confirm or clear, do not re-file as new:**

- `android_render_ahead` failed 1 of 3 local reruns (a 40 ms hold timing check) — judged flaky,
  unconfirmed.
- RENDER FROM does not chase on native (`chaseEvs` at `index.html` ~26889 is not wired).
- The CHASE silent run stops after 20000 steps on both page and native.
- AAudio timestamp read errors (error −895, 5 of 358) — harmless while reads mostly succeed.
- macOS runner flakes: `desktop_audio_session`, `desktop_midi_manager`.
- `docs/port/DESKTOP-RELEASE-NOTES.md`: pump (MASTER) absent from the Windows build (W-PUMP).

---

## 4. Where the risk actually is

76,453 lines of C++/ObjC/ObjC++ outside `core/third_party`. Spend the time proportionally, not
alphabetically.

**Biggest hand-written units** (largest first): `core/src/live/live_host.cpp` 1554,
`android/app/src/main/cpp/live_jni.cpp` 1152, `core/src/seq/seq.cpp` 1130,
`core/src/waves/wmods.cpp` 842, `core/src/midi/midisched.cpp` 695,
`core/src/modfx/mod_convolve.cpp` 587, `core/src/render/render_api.cpp` 539,
`android/app/src/main/cpp/midi_out.cpp` 525, `desktop/shared/bridge_session.cpp` 519,
`core/src/mix/mix.cpp` 477, `core/src/fx/fxpump.cpp` 470, `core/src/fx/fxhost.cpp` 441,
`core/src/engine/live_pool.cpp` 431, `core/src/master/master.cpp` 420.
Test-side, worth reading because they show what is *not* covered: `tests/rt_harness.cpp` 1455,
`core/src/rt/fdlibm.cpp` 1468.

**Where the port is a re-implementation rather than a translation** — the places a divergence hides:

- `core/src/chains/` (`cengine.cpp` 390, `cmods.cpp` 392, `cmods2.cpp` 271, `cdiff.cpp` 326,
  `chost.cpp` 211, `clive.cpp` 224) — must match the `chains` worklet and the page's chain editor.
- `core/src/waves/` and `wmods.cpp` — the same for `waves`.
- `core/src/mix/mix.cpp` — the bus plan, which the page also computes (`busPlan`); a whole class of
  bugs lives in the two plans disagreeing.
- `core/src/modfx/` — the MOD effects, shared with both editors.

**Threading.** Locks and atomics by file: `midi/midiport.cpp` 12, `live/live_host.h` 11,
`fx/pumpfx.h` 7, `chains/chains.h` 7, `fx/fxpump.cpp` 5, `midi/midi_api.cpp` 4, `chains/cmods2.cpp` 4,
`modfx/fftr.cpp` 3, `waves/waves.h` 2, `core.cpp` 2, `chains/clive.cpp` 2, `rt/spsc.h` 1. The question
is never "is there a lock" but "can this path run on the audio callback". Anything that locks,
allocates, formats a string or parses JSON inside a `process` / `render` / `tick` needs justifying.

**Allocation density** (`new`, `std::string`, `push_back` occurrences, per directory): `fx` 50/24/0,
`engine` 36/53/30, `render` 30/0/1, `modfx` 26/25/44, `chains` 20/138/21, `seq` 19/45/29,
`mix` 18/26/16, `waves` 8/160/40. A concentrated allocation is fine at a preparation boundary and a bug
in a callback; the job is to say which each one is.

---

## 5. Seed leads (verify each, then keep or drop it)

From a scan, not a full review. Each is a question with a place to look; some will be non-issues — say
so and move on. A lead that turns out to be sound is a useful result, not a wasted one.

**L1 — duplicated string/label helpers, hand-synced between files.** `core/src/mix/mix.cpp:104` says
*"A local copy of srWs / srLower / srKey (waves/graph.h's are internal to the audio graph): keep them
in step."* The copies are at `mix.cpp:105-137`; `sr_edges` (`mix.cpp:141`) is the port-aware
Send/Receive rule that went into the **page** first (#507) and into native second (#510), with the port
rule landing in one place; `chains/cdiff.cpp:294` carries the same `lab`/`send`/`recv` special case
again. **Ask:** how many copies of the Send/Receive and label-normalisation rule exist, do they agree
today, and what test fails if one changes? This is the clearest spaghetti in the tree and the one most
likely to be a live bug (a bus fed through a pair routed differently in the mixer than in …chains).

**L2 — recompile and allocation on the setter's thread.** `chains/cengine.cpp:144` (and `:136`, `:152`):
setting `lab` on a `send`/`recv` module runs `p_->compile(); p_->sync(true); prepareDerived(*p_);` with
the comment *"the JS recompiles; this allocates on the calling thread"*. **Ask:** which thread can reach
that setter — UI/bridge (fine) or the audio callback through a queued parameter change (a dropout, and
exactly the kind of click the owner would hear)? Trace the call path; do not reason from the comment.

**L3 — warm-up calls that exist only to move a first-call cost.** `chains/chost.cpp:49-51`:
`(void)chains::cinfo_count(); (void)chains::chainsTable(); (void)chains::cdef("trackIn"); …` with the
comment *"so the audio thread never meets a first call"*. **Ask:** is the set complete — does any other
module type get registered lazily on first use, and can a patch that uses it reach the audio thread
before that? Registering three types by hand and not the rest is the shape of a latent first-note
stall.

**L4 — the plan computed twice.** `mix.cpp` `bus_plan` vs the page's `busPlan`, and `cdiff.cpp` vs the
page's chain diff. **Ask:** is there any input where the two plans differ, and would a fixture catch it?
`tests/fixtures/bus-into-bus-native.json` exists and is generated from the page-side fixture — check
that it is regenerated rather than edited, and that it covers send/recv with ports.

**L5 — exception policy by translation unit.** `render_api.cpp`, `live_api.cpp`, `pads_snap.cpp` /
`pads_snap.h` and `midi_api.cpp` each define their own `TRY` / `CATCH` macros, and the wasm build
compiles them away (`TR_TRY`, `TL_TRY`, `PS_CATCH_NOMEM`). `pads_snap.h:45` admits *"a failure there
may leak the partial copy"*. **Ask:** in the no-exceptions build, what does a `bad_alloc` do on each of
these paths, and is "leaks a partial copy" acceptable or an OOM crash on a phone?

**L6 — the largest functions.** `live_host.cpp` (1554) and `seq.cpp` (1130) are where a bug hides from a
reader. **Ask:** list the functions over ~150 lines in `native/core/src` and say for each whether it is
one coherent job or several. That is the honest spaghetti metric here; do not propose a split as a fix,
just name the one or two that are genuinely error-prone.

**L7 — harnesses that can pass while checking nothing.** `thunder-render` with an empty `padsDir`
renders silence and exits 0 (`no pad` for every note); `test_fx` / `test_voice` with no reference
directory print "not run" and exit 0. **Ask:** which other tests can pass without exercising the thing
they name, and is any CI job in that state? A green that checks nothing is a bug in the review's own
instruments.

---

## 6. How to make a claim stick

A finding without a repro is a rumour. Each one should carry:

1. **`file:line` at the reviewed hash**, with the offending line quoted.
2. **The path that reaches it** — who calls it, on which thread, at what rate.
3. **A minimal demonstration.** Two ways that work here: a throwaway `native/tests/verify_<n>.cpp`
   (precedent: `verify_274.cpp`, which compared two render paths record by record), or a tiny
   `.thunder` / patch JSON driven through `thunder-render` or a dump tool. Give the one-line command.
4. **What the web does** at the same point, with `beta`'s `file:line`. Native/web disagreement is the
   definition of a parity bug.
5. **Whether it is new.** Search this directory, the `docs/port/Uxx-NOTES.md` files and the dated
   `HANDOVER.md` entries before filing. Re-filing a known gap is the one thing that makes a review
   worthless.

---

## 7. Output

Write **`docs/port/reviews/verify-<hash>.md`** in the same shape the existing files use, because the
lead reads these as a series:

- Header: date, hash reviewed, what was in scope, what was not.
- `## VERDICT:` — `MERGE` / `MERGE AFTER FIXES` / `BLOCK`.
- `## Numbers` — the gates actually run, with counts, and anything skipped (say "skipped", never
  "passed").
- Findings numbered `F1…Fn`, each tagged **FIX BEFORE MERGE** / **FOLLOW-UP** / **NOTE**, each with the
  five items in §6.
- A short "what I could not check, and why" list.

Then add one dated line to `HANDOVER.md` under To-do — what was reviewed, the verdict, what is now
waiting on the owner — in the style of the existing entries. Nothing else: no code, no gate changes, no
golden edits.

---

## 8. The prompt

Paste this into the agent, together with this file's path:

```text
Continue the native-port code review for matthettich/thunder-plus. The brief is
docs/port/reviews/REVIEW-BRIEF-2026-12-05.md on branch rev/brief-2026-12-05 — read it first; it is the
whole context. Short form of the job:

1. Review branch `native` at the hash the brief names, looking for (a) real bugs, (b) code that will
   grow a bug — duplicated rules that must be kept in step, plans computed twice, parse/allocate paths
   reachable from the audio thread.
2. Report only. Do not fix, do not refactor, do not touch goldens or gates. One branch, one notes file.
3. Start cold:
     git fetch origin native
     git worktree add ../native-review origin/native
     git -C ../native-review switch -c rev/<today>-a
     cmake -S native -B /tmp/tbuild -DCMAKE_BUILD_TYPE=Release -DTHUNDER_BUILD_TESTS=ON
     cmake --build /tmp/tbuild -j2 --target thunder-render test_seq test_engine test_voice test_fx
     ctest --test-dir /tmp/tbuild -R '^(seq|engine)$' --output-on-failure
   Report the hash and what actually ran. A skipped test is not a pass.
4. Before filing anything, grep docs/port/reviews/, docs/audits/, the docs/port/Uxx-NOTES.md files and
   the dated entries in HANDOVER.md, and say for each finding whether it is NEW or already known.
   (docs/audits/2026-12-04-code-review.md is 103 findings against `main`, not `native/`, so it tells you
   what is filed elsewhere, not what this port has been checked for.) Re-filing known gaps is the
   fastest way to make this review worthless.
5. Work the seed leads in this order: L1 (duplicated Send/Receive + label rule in mix.cpp and
   chains/cdiff.cpp — the likeliest live bug), L3 (chain module registration warm-up — the likeliest
   first-note stall), L2 (compile+allocate on the setter's thread — prove which thread), then L5, L7,
   L4, L6. Keep or drop each with a reason.
6. Every finding: file:line at the reviewed hash with the line quoted, the call path and thread, a
   minimal repro (a throwaway native/tests/verify_<n>.cpp, or a tiny .thunder through thunder-render),
   what the web does at the same point with beta's file:line, and new-vs-known.
7. Deliver docs/port/reviews/verify-<hash>.md in the existing shape: VERDICT, Numbers, F1..Fn tagged
   FIX BEFORE MERGE / FOLLOW-UP / NOTE, then "what I could not check and why". Add one dated line to
   HANDOVER.md. Nothing else.

Hard constraints, repeated because they are easy to break by accident: never loosen a gate, never edit
a golden, no -ffast-math, do not change clock or timing behaviour (the owner likes the native clock's
stability), native work stays in native/ and docs/port/.

Finish with: the verdict, the findings you would act on first and why, and anything you wanted to check
but could not.
```

**For a cheaper first pass**, give a low-cost agent only §4 and §5 and ask for one line per lead —
confirmed / dropped / needs the expensive pass — with the `file:line` it checked. That is enough to
triage which leads deserve the full treatment.
