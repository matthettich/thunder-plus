# Native review, first (cheaper) pass: the seven seed leads of REVIEW-BRIEF-2026-12-05, plus `adoptLivePool` and `applyLiveParams`

Date: 5 Dec 2026. Report only: no code, gate, golden or existing file was touched.

**Reviewed: `native` @ `639a9386f258386b3b8bbcbb9b69eae4de6d3af3`** ("Merge pull request #591 from matthettich/docs/parity-audit"). The brief names `d2d3d98e` (#541); the head is **118 commits later** (`git log --oneline d2d3d98e..HEAD`), with 19 files changed under `native/core/src` since. Every `file:line` below is at 639a938 unless it says otherwise. Web reference: `origin/beta` @ a8e1d81 (5 Dec, #587). `LiveHost::applyLiveParams` is not on `native`; it was read on `origin/n1/live-params` @ 6147bb4 (PR #586, open).

In scope: leads L1-L7 (section 5 of the brief), `LiveHost::adoptLivePool`, `LiveHost::applyLiveParams`. By reading code only; nothing was built or run (see Numbers). Not in scope: a line-by-line review of the whole tree; the web app's own files; anything in `docs/audits/2026-12-04-code-review.md` (it is against `main`; its IDs were not needed here).

## VERDICT: MERGE

Nothing found blocks a merge. One FOLLOW-UP (F1) is worth doing first because it breaks the audio-thread rule on a path a user can reach by dragging a slider: a Send / Receive label change delivered through `thunder_live_chain_edit` is recompiled on the audio thread. The trace is complete by reading (every hop quoted) but I did not run it; a short test would prove it. Everything else is NOTE or a test-coverage gap.

## Numbers

- `seq` gate: **skipped** (not needed to verify any lead; other agents were compiling on the 2-core box).
- `engine` gate: **skipped**, same reason.
- No other gate, no `thunder-render`, no build into `/tmp/tbuild-review`. Nothing here is "passed"; every statement below is from reading code, from diffing two source tables, or from a Node 22 script that compared `native`'s lower-casing table with the JS `toLowerCase` for every UTF-16 unit below U+D800 (F4).
- Function-length survey (L6): a throwaway brace-matching script over `native/core/src`, not committed; 2961 functions found, heuristic (it can miss a function, and it counts lines, not bytes; bytes are given where it matters).

## The seven leads, one line each

| Lead | Result | Where | Thread | New? |
|---|---|---|---|---|
| L1 duplicated Send/Receive + label rule | **confirmed as maintenance debt; no live disagreement found** (F2, F3, F4, F5, F6) | `mix/mix.cpp:105-153` vs `waves/graph.h:117-175`, page `index.html:21798` | control | partly known (HANDOVER 3 Dec: "local srWs / srLower copies"); the gaps in F2, F4, F6 are NEW |
| L3 chost warm-up | **dropped as a stall risk; NOTE** (F7) | `chains/chost.cpp:52` | control | NEW (nobody wrote it down) |
| L2 recompile on the setter's thread | **dropped for the path the brief names; found a different path that does it** (F1) | `chains/cengine.cpp:140-144`, `chains/clive.cpp:128`, but `live/live_host.cpp:1192` | audio | NEW |
| L5 exception policy | **dropped** for native builds (F8) | `core/CMakeLists.txt:9-14` | control | known for wasm (`U37-P1-NOTES.md` open question 1); the stale comment is NEW |
| L7 harnesses that pass on nothing | **confirmed, narrower than the brief says** (F9) | `tests/test_mix.cpp:72` etc. | n/a | NEW |
| L4 plan computed twice | **needs the expensive pass** (F2): the code matches today by reading; the port rule has no cross-check | `mix/mix.cpp:141-153`, `chains/cdiff.cpp:294` | control | NEW |
| L6 largest functions | **confirmed as measured; the brief's guess about `live_host.cpp` is wrong** (F10) | `seq/seq.cpp:811` | audio | NEW |

## Findings

### F1 FOLLOW-UP (do this one first): `chain.edit` of a Send / Receive `lab` is recompiled on the audio thread

Not the path the brief's L2 names (that one is guarded), but the same hazard through a door the guard does not cover.

- **The guarded path (why L2 is dropped).** `chains/cengine.cpp:140` `if (rt && paramNeedsRecompile(id, name)) return;` and `chains/clive.cpp:128` `if (E.paramNeedsRecompile(...)) { ctr_.droppedEvents.fetch_add(1, ...); break; }` and `clive.cpp:129` passes `rt = true`. `setText` (`cengine.cpp:152`) is only reached from `handleMessage` (control). The live-runner (`ChainsLive`) is sound; a Send / Receive label there is a patch swap.
- **The unguarded path.**
  1. Page: `index.html:19470` (`param(id, name, value)` of the chains editor) `if (NCON()) NC().chainParam(id, name, value);` for any slider, no filter on module type. The web's own diff (`chnDiff`, `index.html:21913`) likewise emits `{ op:'param', id, name:k, value }` for any changed param.
  2. Native control: `live/live_host.cpp:760` is the only module-type filter in `LiveHost::chainEdit`: `if (ty == "trackIn" || ty == "chainOut" || ty == "scin" || ty == "scout") return THUNDER_LIVE_E_ARG;`. A `send` / `recv` with `name == "lab"` passes and is pushed to `chainParams_`. (The publish path at `live_host.cpp:688-700` then re-adds every `chEdited_` pair to `d.params` and sets `d.kind = Params`, so the same record is re-sent on the next publish even though `chains/cdiff.cpp:294` would have called a `lab` change structural.)
  3. Audio: `live_host.cpp:969` `applyChainParams(nChainParams)` (step 1 of the quantum) -> `live_host.cpp:1192` `if (chains_) chains_->param(r.id, r.name, r.v);` -> `chains/chost.cpp:132` `node_[t]->engine().setParam(id, name, v)` with the default `rt = false` -> `chains/cengine.cpp:144` `if (name == "lab" && (... "send" ... "recv")) { p_->compile(); p_->sync(true); prepareDerived(*p_); }`, whose own comment says "this allocates on the calling thread".
- **Thread / rate:** audio callback, once per label edit, on every chains node that has the module (up to 33 tracks). `compile()` builds adjacency vectors and `sync(true)` can build module slots; allocation and an unbounded amount of work inside a quantum: a dropout, the thing the owner would hear.
- **Web:** the worklet recompiles on its own audio thread too (`chains/chains-worklet.js` `srKey` / `srResolve`), where the JS runtime has no allocation rule. The native rule is the one that is written down (`chains.h:94-95`: "it never recompiles on the audio thread").
- **Not tested:** no test sends `lab` for a Send / Receive through `chain_edit` (`grep` of `native/tests` finds none). `docs/port/`, `docs/audits/`, HANDOVER: no mention.
- **Proof I did not run:** a 30-line addition to `tests/test_live_chains.cpp` (a patch with a `send` and a `recv`, `chain_edit` `[{"op":"param","id":"s","name":"lab","value":2}]`, then count allocations in the quantum with the existing allocation counter of `test_live_chlvl_alloc.cpp`). Confidence: high from reading, because each hop is a quoted line.
- Not a fix proposal beyond naming the symmetry: the clive path drops, the host path does not; the cdiff path says structural, the chain_edit path does not. Four places hold the rule "a `lab` change on a Send / Receive needs a recompile" (F3).

### F2 FOLLOW-UP: the Send / Receive port rule in `sr_edges` is the part of L4 with no cross-check

- `mix/mix.cpp:140-146`: `carries = [&](sId, r) { return (rOut.count(r) && sIn.count(sId)) || (rOutR.count(r) && (sInR.count(sId) || sIn.count(sId))); };`. Read against the page's `index.html:21800-21807` (`const carries = (sId, r) => (rOut.has(r) && sIn.has(sId)) || (rOutR.has(r) && (sInR.has(sId) || sIn.has(sId)));`): **identical**. The cable endpoint collection is also identical (any module, `to[1]` / `from[1]` string compare).
- But no test would catch a divergence. `tests/golden/bus-into-bus-native.json` (28 cases, 8 of them pairs): its ports are only `in` and `out` (a count of `inR` / `outR` in the file is 0). The live reference `busplan_ref` (`tools/mix-dump.mjs --busplan`) has no Send / Receive module in its hand-made patches (its "send" cases are bus sends). The commit that added the port rule (7bbfaa7) touched `mix.cpp` and `mix-dump.mjs` only, no fixture. The web side has `tests/busplan-sendrecv.test.js`, which does use `outR` / `inR`, but it checks the page, not native.
- Thread: control (`bus_plan` at planning). Rate: per patch change.
- Web wins; today they agree by reading. The gap is a missing fixture, not a bug. **Needs the expensive pass**: add stereo and `inR`-only Send cases to `tools/make-bus-fixtures.mjs` on beta (the page owns the generator) and copy to `native/tests/golden/`.

### F3 NOTE: the Send / Receive rule exists in six hand-synced places (L1 count)

1. page `index.html:21798` `srEdges` (key rule inline: `m.text.slice(0, 200).trim().toLowerCase()`);
2. `chains/chains-worklet.js` `srKey` / `srResolve` (and the same in `waves-worklet.js`, per `graph.h:114`), which is what `waves/graph.h` ports;
3. `waves/graph.h:117-175` (`srWs`, `srLower`, `srKey`, `srResolve`), used by both …waves and …chains engines;
4. `mix/mix.cpp:105-153` (second copy: `srWs`, `srLower`, `srKeyOf`, `sr_edges`), with the comment "keep them in step";
5. the predicate "a `lab` change on a `send` / `recv` needs a recompile", at `chains/cengine.cpp:136, :144, :152`, `waves/engine.cpp:96, :101` and `chains/cdiff.cpp:294`;
6. (F1) the one that forgot it: `live/live_host.cpp:760`.

Do they agree today? Items 3 and 4: `diff` of the `srWs` / `srLower` text (after `uint16_t` -> `char16_t`) shows only a comment differing: **identical**. Key rule (`lab` 1-8 = A-H, else `t:` + trimmed lower-cased first 200 UTF-16 units, empty pairs nothing) matches the page in `mix.cpp:130-138` and `graph.h:167-175`. What test fails if one changes: for 3 vs 4 against each other, **none**; `busplan_bib` exercises 4 against the page's output for ASCII + U+2217 + spaces/case only (golden text `"  A ∗ K2 "` / `"a ∗ k2"`); the case folding of Latin-1 / Greek / Cyrillic is never exercised for `mix.cpp`. So a change to `graph.h:118` `srLower` leaves every `mix` test green. Not a live bug today. Known in part (HANDOVER 3 Dec evening, item 2); the "six places" list is new.

### F4 NOTE: the label case-fold table is not the JS `toLowerCase` (applies to both native copies equally)

- `waves/graph.h:118-130` and `mix/mix.cpp:106-118`: "ASCII, Latin-1, Latin Extended-A, Greek and Cyrillic letters" (the comment says so). A Node 22 comparison over every UTF-16 unit below U+D800 found **964 units** whose JS lower-case differs from the table, plus U+0130 (JS gives two units `i` + U+0307, the table gives U+0131) and the Greek final-sigma rule (`"AΣB".toLowerCase()` is `aσb` but `"AΣ"` is `aς`; the table cannot see context). Examples, JS vs native: U+0181 -> 0253 vs 0181; U+0386 (Ά) -> 03AC vs 0386; U+0388 -> 03AD vs 0388; U+0531 (Armenian) -> 0561 vs 0531; U+10A0 (Georgian) -> 2D00 vs 10A0; U+1E00 -> 1E01 vs 1E00; U+2160 -> 2170 vs 2160; U+FF21 -> FF41 vs FF21. The Greek range covers U+0391-03A9 only, so accented capitals are missed even though "Greek" is claimed.
- Effect: a Send labelled `Ά` and a Receive labelled `ά` pair on the web and not in native. Audible only for a user who writes labels in those scripts. Thread: control. Web: `index.html:21816` / `chains-worklet.js` use the engine's `toLowerCase`. Web wins; this is a documented limitation (comment) with no measured list until now. Known: the limitation, from the comments; the 964 / examples are new.

### F5 NOTE: `sr_edges` emits edges in a different order from the page

- `mix/mix.cpp:142` `std::map<std::u16string, ...> snd, rcv` iterates by sorted key; the page's `Map` iterates by first insertion (`index.html:21803`). The edge list therefore comes out in a different order, which changes the order of `nx[from].push_back(to)` in `bus_plan` (`mix.cpp:179`). The traversals that use `nx` (`outs` bitmask at `mix.cpp:200-205`) are set-valued, so I expect no effect, and the golden "pair closes a loop" is the case that would show one. I did not run it. Control thread. NEW; **needs the expensive pass only if** a golden ever fails on loop-drop order.

### F6 NOTE: the Send / Receive fixture lives partly outside `native/` and differs from `beta`

- `git show 145a363 --stat`: besides `native/`, it edited `tools/make-bus-fixtures.mjs` (+8 lines: 8 "pair" cases) and `tests/fixtures/bus-into-bus-native.json` (+2245). Brief ground rule 2 says native work touches `native/` and `docs/port/` only. `origin/beta` has the 20-case fixture without them; `native/tests/golden/bus-into-bus-native.json` has 28 (every beta id is present in it). HANDOVER 3 Dec evening, item 2 said to "copy the regenerated fixture"; what was copied is a superset made by editing the page's generator on `native`.
- Consequence: the next `native` <- `beta` sync touches these two files; `beta`'s own `make-bus-fixtures --check` passes on `beta` and the 8 cases exist only on `native`. The cases are generated from the page's own functions (good: not hand-edited golden), but the generator change should live on `beta` first. NEW.

### F7 NOTE (L3): the warm-up in `ChainsHost::planImpl` is partial and mostly cosmetic; no first-note stall found

- `chains/chost.cpp:52`: `(void)chains::cinfo_count(); (void)chains::chainsTable(); (void)chains::cdef("trackIn"); (void)chains::cdef("chainOut"); (void)chains::cdef("smixer");` with "so the audio thread never meets a first call".
- What it warms: `cdef` returns from `ownDefs()` (`chains/cmods.cpp:349`, a magic static) for those three types, so it never reaches `pumpDef`, `waves::wdef`, or `modfx::find` / `regAll()` (`modfx/modfx.cpp:21, :30`, magic statics) for any other type.
- Why that does not matter: type lookup is **control-thread only**. `tab->def(type)` is called in `waves/graph.h:293` (`addNode`, from `preparePatch` on the control side) and `tab->info` in `graph.h:289`; the audio thread only calls `E.swapPatch(p)` (`chains/clive.cpp:138`, a pointer exchange of a patch built and `sync(true)`-ed earlier). Module objects and their tables (`bdTable`, `lifeTable`, `bbProgs`, FFT tables via `FFTR::get` under a mutex, `mod_convolve.cpp:65` "made now rather than on the audio thread") are made by constructors in `buildSlots` (`graph.h:318-333`) on the control side. The one non-magic lazy (`static bool init` in `modfx/mod_misc.cpp:324`) is only reached from inside `reg()`'s one-time lambda.
- So: the set is incomplete, but nothing on the audio side meets a first call. The comment overclaims; it should say "the module tables". NEW. Not proven by a run; proven by call-graph reading of the lookups.

### F8 NOTE (L5): in native builds the `try` / `catch` is live, `bad_alloc` does not abort; the header comment is stale

- `core/CMakeLists.txt:9-14`: on non-MSVC, `render_api.cpp`, `pads_snap.cpp`, `live_api.cpp`, `live_host.cpp`, `midi_api.cpp` (and the rest of the list) get `-fexceptions`; MSVC has exceptions on. The Android build adds the same `core` directory (`android/app/src/main/cpp/CMakeLists.txt:12`), so the phone is covered. The macros (`TR_TRY`, `TL_TRY`, `PS_TRY`) are live everywhere except the wasm build. `midi_api.cpp:101,118` uses bare `try` / `catch` (no macro; the brief's list is slightly off).
- `render/pads_snap.cpp:169-190`: on `bad_alloc` `PS_CATCH_NOMEM { delete s; return kNoMem; }`; `~PadsSnap` (`pads_snap.cpp:26`) drops the references taken so far (`addRef` at `:172-178`), so nothing leaks. `pads_snap.h:45` ("a failure there may leak the partial copy") is stale. A phone out of memory: a throw is only caught if the OS lets the allocation fail (Android's low-memory killer usually acts first); not testable here.
- `tests/CMakeLists.txt:1215-1221` (`render_api_noexc`) proves `render_api.cpp` still compiles with exceptions off; it does not prove behaviour. wasm: aborts on exhaustion, already listed as `U37-P1-NOTES.md` open question 1. NEW only as to the stale comment.

### F9 NOTE (L7): which tests pass while checking nothing

- The brief is out of date for `test_fx`: `tests/test_fx.cpp:115-118` now returns **77** (`SKIP_RETURN_CODE`) for "no reference directory". `test_fxclk`, `fxidm`, `fxu17`, `modfx`, `engine*` return 1 (fail).
- Still exit 0 with nothing checked when no directory is given: `test_mix.cpp:72`, `test_eq.cpp:64`, `test_master.cpp:91`, `test_busplan.cpp:21` ("not run"), `test_beat.cpp:57-58` (prints "the cases were not run", then exits by `bad`), `test_voice.cpp:108` (empty `dir`; notChecked counted, not tested for exit). They are registered with no argument in the **no-Node `else()` branches** of `tests/CMakeLists.txt` (`:315-316 mix/busplan`, `:337 pdc`, `:371 beat`, `:562 master`, `:721 eq`). `pdc` returns `chainFail`, so it is not silent. A machine without Node therefore gets a green ctest that proves little.
- CI is not in that state: `native.yml:38,122,158,178,242` install Node 22 in the Linux, Windows and macOS jobs, and `native.yml:51,53,61,68,75` run plain `ctest`. I did not check the Android job's ctest (it builds an APK; no ctest line was found).
- `thunder-render` with a pads directory whose `index.json` has `"pads": []`: `tools/thunder-render/main.cpp:64` loops over zero pads, the render proceeds, `main.cpp:93` prints `no pad N`, and it returns 0 unless the song does not end (`:101`, exit 3). Not part of any ctest (I found no `add_test` that runs it with an empty directory). Verified by reading, not by running. NEW (the `thunder-render` part was named in the brief; the Node-less `else()` list is new).
- The `*_golden_current` checks run on Linux only (`CMakeLists.txt:43,53,260,312,334,368,382,...`): a golden going stale is detected on one OS.

### F10 NOTE (L6): the genuinely large function is `Seq::step`, not anything in `live_host.cpp`

- Survey (lines, then bytes): `seq/seq.cpp:811` `Seq::step` **323 lines, ~27 KB**; next real hand-written ones: `fx/clkcores.cpp:88` `FlexCore::ext` 129 lines / 12.9 KB (generated from the page per CLAUDE.md), `engine/xeng_resynth.cpp:47` 190 lines, `fx/fxmap.cpp:41` `fx_map` 57 lines but 10.6 KB, `engine/xeng_vector.cpp:74` 112, `song/song.cpp:143` `Song::load` 108, `modfx/mod_convolve.cpp:344` `setup` 108, `modfx/mod_spectral.cpp:73` `frame` 103. `rt/fdlibm.cpp` (`__kernel_rem_pio2` 201) and `rt/jsmath.cpp` (`js_pow` 168) are ports of libm and are not spaghetti.
- `live/live_host.cpp` is 1621 lines but its longest function is `LiveHost::play` at 86 lines (`:443`), then `songPublish` 71, `chainsDecide` 53, `applyOne` 50. The brief's guess that `live_host.cpp` hides bugs because of function size does not hold; the file is large, not the functions. (The risk there is cross-function ordering, which F1 shows: `chainEdit` and `applyChainParams` are 450 lines apart and must agree on what may be sent.)
- `Seq::step` is a port of `makeSeq`'s `api.step()` (one job: one step of the pattern engine), pinned by the `seq` golden (not run by me). It is the one function I would call error-prone by size; I do not propose a split.

### F11 NOTE: `LiveHost::adoptLivePool` (native head) and `LiveHost::applyLiveParams` (n1/live-params @ 6147bb4), read for audio-thread rules

- `adoptLivePool` (`live/live_host.cpp:400-408`): relaxed load first (cheap exit), requires `stateA_ == IDLE`, no stalled play and `players_->live().active() == 0` before swapping; `liveBack_` must be empty (control has taken the last one back) or it retries next quantum; `livePend_.exchange(nullptr, acq_rel)` then `players_->adoptLive(p)` (`render/players.h:69`, pointer swap) and `liveBack_.store(..., release)`. No allocation, no lock, no free (the old pool goes back via `liveBack_`; `collect()` frees it on the control side, `live_host.cpp:151`). Single audio-side writer, control exchanges `livePend_` / `liveBack_`: I found no race. By design a pool offered while a song plays waits until the next stop (documented at `live_host.h:177`).
- `applyLiveParams` (branch only): bounded per quantum (`kLiveParamsPerQuantum`), no allocation, hand-back through `liveParamsBack_` with a held message if the return ring is full, a message older than the pool in use is skipped by tag. I specifically looked for the lost-update race (an update applied to the old pool while a newer pool is pending, then the new pool adopted without it): the control side closes it, `padLiveSet` reads `pend` before the push and rebuilds the offer with the new values first (`live_host.cpp` branch lines ~370-380, with the comment "read before the push"). Reads as correct. Not confirmed by a run: whether `set()` on a **sounding** Bass voice (it "redoes 64 partials" per the code comment) clicks; that is **needs the expensive pass** (a listening / render test), not a code defect.

## What I could not check, and why

- Any gate result (`seq`, `engine`, `busplan`, `busplan_bib`, ...): nothing was built (a shared 2-core machine with other agents compiling; none of the leads needed a run to be classified).
- F1 by execution (the 30-line allocation-counting test is described above, not written: report-only).
- F2's port rule against the page's output: needs new fixture cases generated by the page's `make-bus-fixtures.mjs`, which lives on `beta`.
- F5 (edge order) by execution; a failing golden would be the only sign.
- The Android CI job's test step; whether the `wasm` build compiles `pads_snap.cpp` / `render_api.cpp` at all (assumed from `render_api_noexc` and `U37-P1-NOTES.md`).
- `thunder-render` with an empty pads directory by running it (read only).
- Sound of `set()` on sounding live voices (F11).
- `docs/audits/2026-12-04-code-review.md` was not read for overlap (it does not cover `native/core/src`, per the brief; a grep of it for `sr_edges`, `chost`, `mix.cpp` was not repeated).

## The `HANDOVER.md` line this review would add (not added: the branch sync overwrites HANDOVER.md)

`- **5 Dec: native review, first pass (report only, no builds), native 639a938 (118 commits past the brief's d2d3d98e).** Verdict MERGE; one FOLLOW-UP waiting on the owner: a Send / Receive \`lab\` edit sent through \`thunder_live_chain_edit\` is recompiled on the audio thread (\`live_host.cpp:760 -> :1192 -> chost.cpp:132 -> cengine.cpp:144\`; the clive path already drops it). Also: the Send / Receive port rule in \`sr_edges\` has no fixture with stereo ports, and native-only fixture cases live in \`tools/make-bus-fixtures.mjs\` outside \`native/\`. Report: \`docs/port/reviews/verify-639a938.md\`.`
