# Fable review of the "For Fable" list, 14 Dec 2026

Reviewer: Fable 5.2. Base: `native` at 1c3726b (batch #805; Android beta 1483, `desktop-native-test`).
Branch: `n1/fable-review-1214` (this file, the fixes, and the cleared list in `docs/port/WORKPLAN.md` section 9).

**STATE, 14 Dec: every row is reviewed; WORKPLAN section 9 is cleared on this branch. What is left is in "Left to do" at the end.**

**How to pick this up (another session or agent).** Take the first row below whose state is `pending`, read its
entry in WORKPLAN section 9 (or, once cleared, in git history at 1c3726b) and the audio-thread paths it names, write the
verdict under "Findings", set the row to `reviewed`, commit and push this branch. Fixes go on this branch too (one commit
each, named by finding id). When every row is `reviewed`: remove the rows' entries from WORKPLAN section 9, open one PR
into `native`, merge when every job is green. Permissions (owner): push, branch, open PRs, merge when checks pass,
dispatch `native-android.yml` / `native-desktop.yml` with release=true after the merge.

## State

| # | Item | State | Verdict |
|---|------|-------|---------|
| 1 | n1/note-on | reviewed | OK |
| 2 | n1/note-on-bridge | reviewed | OK |
| 3 | n1/note-on-chop | reviewed | OK |
| 4 | n1/live-swap | reviewed | OK; answers (a)-(d) below; F2 built (n1/f2-tail-release) |
| 5 | n1/live-fx-swap | reviewed | OK |
| 6 | n1/live-pad-masks | reviewed | OK |
| 7 | n1/chn-ramp | reviewed | OK |
| 8 | n1/chains-readouts | reviewed | OK |
| 9 | n1/chains-show | reviewed | OK |
| 10 | n1/chains-scope | reviewed | OK (it had NOT been reviewed before: the 11 Dec review covered #805 only) |
| 11 | n1/waves-live | reviewed | OK |
| 12 | n1/waves-live-edits | reviewed | **F4 fixed on this branch** (old runners freed under a fading tail) |
| 13 | n1/spectrum-tap | reviewed | OK; F1 fixed on this branch |
| 14 | n1/track-analysers | reviewed | OK; F1 fixed on this branch |
| 15 | n1/link-engine | reviewed | engine OK; **F3 fixed on the page: build 809, beta PR #813** |
| 16 | n1/link-tempo-reapply | reviewed | OK |
| 17 | n1/android-devices | reviewed | OK (read only: no Android build here; CI compiled it) |
| 18 | n1/live-pad-note-on | reviewed 11 Dec (#805) | cleared |
| 19 | n1/native-render | reviewed 11 Dec (#805) | cleared |
| 20 | Older backlog (Auto sizes, pow / sin, Android buffer, 16 Nov queue) | sorted | settled items and `kSkipShipped` removed; the rest kept in WORKPLAN section 9 as "Backlog" |

## Findings

Method: the audio-thread paths each entry names were read at 1c3726b; the item's ctests were built (Release, GCC) and run
locally: `live_noteon live_swap live_fxswap chains_chn_ramp scope_tap track_scope live_waves live_waves_edit live_chtel
live_pad_masks link_follow live_c`: 12 / 12 pass.

**Nothing found allocates, locks or logs on the audio callback, and no memory-safety defect.** Four findings (F1-F4). F4 is the one that matters: a use-after-free window, fixed here with a test.

### Items 1-3: hand-played notes (note-on, bridges, note-on-chop): OK
- `applyOne` NoteOn / NoteOff: a stack `SeqEvent`, `Players::handNote` / `handOff`; no allocation or lock. The 0.01-sample
  early start is right: the voice starts at the first frame with `t >= v.t0`, and `atF / sr` can round a hair above the
  frame's own time; 0.01 of a sample (2e-7 s) is far above double rounding even after days of uptime and far below a frame.
  The lateness rule cannot drop it (0.15 s). `cut` / `rel` are 0.01 sample early too: inaudible.
- Mono takeover is the song note's own path (`takeAll` / `capPoly` / `liveTake`). `ii = -1` never indexes `song.insts`.
- A note queued for a later frame is dropped by a STOP or a starting PLAY (`clearWaiting`): fine for hand notes (sent "now").
- `LiveCmd` at 128 bytes: acceptable (two cache lines, one copy in, one out; the ring is fixed). No side pool needed.
- Commands before the pads snapshot in one quantum (`notes_no_pad`): acceptable; the page sends pads long before a key.
- Bridges: both shells call the core from the control side; ranges are checked twice; `pan -1` and 128 both give centre.

### Item 4: live-swap: OK
- Ownership is sound: `livePend_` exchanged on both sides; `liveBack_` stored by audio only when it read null and control
  only exchanges it to null; the tail is audio-owned and leaves through `liveBack_`; nothing is freed on the audio thread.
- `inheritState` copies only PODs (clock, engine targets, built-in sequencer bookings). A Psyn engine holds a pointer to
  its OWN pool's `sclk_`, so the copy keeps both pools consistent.
- (a) Ring-out instead of the web's cut: keep it (no click while editing; the web's cut is an artefact, not a feature).
- (b) Waiting while a tail sounds: fine as built. **F2 (suggestion, not built):** a held note with a long release keeps
  later rebuilds waiting; if the owner ever notices an edit "not taking" while a note is held, release the tail's held
  voices (`releaseHeld`) once an offer has waited more than about a second.
  **F2 built (n1/f2-tail-release):** `adoptLivePool` counts kLiveQuantum frames per quantum while an offer waits on a tail; at >= 1 s (sample rate) it calls `Players::releaseTailHeld` once
  (`releaseHeld` on the tail only: normal release, no cut); the counter and the once-flag reset when no offer waits, no tail exists, or a pool is adopted. Test: `live_swap` section (2b).
- (c) Unchanged pads restarting on fresh nodes: acceptable; parameter edits go through `setParams` in place anyway.
- (d) Two pools during a tail: bounded by the budget check in `rebuildLive` (the estimate is of the new pool only, so the
  peak can pass the budget by one pool for the length of a tail: accepted).

### Item 5: live-fx-swap: OK (no engine change; `FxHost::commit` ghost hand-over re-read: a ghost cell is taken only in
state 0, handed to control in state 2, never touched again by audio; with all cells busy the old slot is retired at once.)

### Item 6: live-pad-masks: OK
- `livePadTracks` reads the song with the core's own loader and marks, per track, every instrument an instrument column or
  an INS can select on any phrase the track's column (or the section / phrase being played) reaches, plus instrument 0 for
  a bare note (`T.inst` starts at 0, `seq.cpp:220`), through every part's `insts`. That is a superset of `makeSeq`.
  A miss would be a silent, counted note (`noNode`), never a fault.

### Item 7: chn-ramp: OK
- The scratch pair is checked by `valid()` (a host without it never plans). The hand-off ring is single producer / single
  consumer; a full ring keeps the node (silent) and retries. The destructor frees node, old node and ring.
- An old node running without feeds or sends for 20 ms: right (its bus is gone; the page's node is disconnected the same way).
- Cutting an older fading node on a second switch-off inside 20 ms: accepted (a click at most at -inf..the old gain; rare).

### Items 8-9: chains read-outs and show: OK
- Triple buffer: back -> mid with the fresh bit, the consumer exchanges front; `bufGen` is written before the publish and
  checked after; a re-watch drops the frame. `telCollect` runs on the audio thread on the patch it owns.
- The watched run list running more modules is the worklet's behaviour; `live_chtel` proves the output bit for bit.
- `Eff::process`: one branch for every effect but comp / transient / ott; the two peak scans there are cheap enough.

### Items 13-14: spectrum tap and track analysers: OK, one consumer-side fix
- Audio side: 128 relaxed stores a quantum per watched tap, nothing else. The zeroing (16384 / 8192 stores) is once per
  watching. `postL / postR` are the meters' blocks.
- **F1 (FIXED on this branch).** `scopePoll` / `trackScopePoll` accept a window when `w2 - w1 + n <= RING`, but the writer
  may already be storing the NEXT quantum (not yet in `w`), which overwrites the oldest 128 slots. A reader stalled for
  almost the whole ring could hand out a window whose first 128 samples are new ones. The test must leave one quantum:
  `w2 - w1 + n + kLiveQuantum <= RING`. Consumer thread only; a picture glitch at worst.
- The track scope's re-make guard (`trk = -1` around the zeroing) is right for a track change; a same-track length change
  can pass one mixed window: harmless, left.
- A page client: 512 points, post-pan, smoothing 0.8 is the page's `an`: yes.

### Item 15: link-engine: engine OK; one page-side fix
- `linkAudio` / `linkTake` on the callback thread between process calls; `linkBlock` reads plain fields; requests to
  control through a fixed ring; no allocation. A peer's stop runs the STOP command's own code with `peerStop` set, so no
  request goes back. The catch-up rate is bounded (+-4 %, never under 0.3 s). `LinkCfg` starts from nothing, so the first
  sample after enabling can never read as a start.
- **F3 (FIXED: page build 809, beta PR #813, tests `native-link-follow` +3).** `link.follow` stays on while the PAGE's own engine plays a song the core could
  play (a PLAY the client refuses for that play only: "the native engine stopped on this song earlier", a stale clock,
  `o.page` / `_nf` / `rz`). With start / stop sync on, the page's own Link start then reaches the core as a peer's start
  (state IDLE, `playing` false -> true) and `linkService` plays the song on the native engine as well: both engines sound.
  Fix: the client sends `link.follow {on:false}` before the page's engine takes a PLAY and keeps it off until that run ends.


### Items 11-12: …waves live and its live edits: one real defect, fixed
- `runWaves`, `WavesEng::process` / `post`, the bind-at-a-note rule and the latency mapping read as described; the pre-roll
  of a swap is one extra 127-sample run per bound lead of ONE pad (a held message blocks the next), so its cost is bounded
  to about one more quantum of that pad. 5 ms is a fine fade for re-sounded notes.
- A module that allocates at its first block (Marbles / Tides) is the old U21 item; nothing new here.
- **F4 (FIXED on this branch; test `live_waves_edit` section 2c, which fails without the fix).** A structural edit's
  message owns the OLD runners while the swapped lead crossfades out of them; `applyLiveParams` held the message while
  `players_->live().wavesFading(pad)`. If a rebuilt pool was adopted inside those 5 ms (any `pad_live` / mask rebuild while
  a note sounds on the waves pad), the swapped pool became the TAIL, the test looked at the NEW pool (not fading), the
  message went back at once and `collect()` could free the old runners while the tail's lead still ran them in that same
  quantum: a use-after-free on the audio thread. Narrow (a rebuild within two quanta of a structural edit, and the control
  thread collecting inside one quantum), but real. Fix: `Players::wavesFading(pad)` looks at both pools.

### Item 10: chains Scope: OK
`Scope::process` is the worklet's sweep line for line (`chains-worklet.js` 1618-1641: Time change, Freeze, the three trigger
modes, the timeout, the per-column min / max, the back / front flip); fixed arrays, no output written. `picture()` is read by
`telCollect` on the audio thread, the same thread that draws it.

### Item 16: link-tempo-reapply: OK
Control side only, under `m_`. One re-apply inside the first second, dropped when a peer is seen: right (a session's tempo
must win). 0.01 BPM tolerance is fine. If macOS CI ever shows the wrong tempo again, the cause is elsewhere.

### Item 17: android-devices: OK (source reading; compiled by Android CI only)
`initOutput`: `ma_device_init` zeroes the device first and undoes its own work on failure, so the second try starts clean;
the stream is never left half-open; the fall-back is reported once. `nativeSetOutput` is three atomics. A forced callback
size keeps the tuner's room (capacity = 3 periods).

### Not checked here
- Nothing was run on a phone or on macOS / Windows; the Kotlin and JNI sides were read, not built.
- The beta page builds 799-808 marked for review: only the Link question of build 805 (F3) was followed through. Their
  other "For Fable" notes (HANDOVER entries of 10-11 Dec) are observations about choices, not suspected defects; they
  still stand as written there.

### Left to do
1. PR #814 (this branch into `native`): merge when every job is green (core change: Mac jobs too).
2. Beta PR #813 (build 809): merge when its test job is green; then sync beta into `native` (merge commit) and dispatch
   `native-android.yml` and `native-desktop.yml` with release=true so the apps carry F1, F4 and build 809.
3. HANDOVER (beta): the 14 Dec entry gets the result and the new build links.

## Second pass, 14 Dec night (Fable): #830, #829, #823, #834

Asked by the owner at 22:16 MST. Read at native f89305a / beta 0d71348. **No finding; nothing to fix in these four.**

| PR | What | Verdict |
|---|---|---|
| #830 (native) | `Seq::settle` loop branch: every track follows the row where ANY track has a block; its own empty cell waits (`wr`), `wake()` brings it back | OK |
| #829 (beta, build 816) | page client: first edit of a quiet spell sent within 20 ms (`schedPublish`); `syncLoop` arms LOOP SEL on a running song play; `makeSeq.settle` (the web core) the same change as #830 | OK |
| #823 (beta, build 813) | Pattern view: only changed `.ln` lines swapped per cursor move, bus frames kept, `scrollTop` reset in the next frame | OK (no audio path) |
| #834 (beta, build 819) | Pattern view: `pvSongUsed()` memo on `S` + `songVer` | OK (no audio path) |

- **#830, audio thread (`native/core/src/seq/seq.cpp`, `Seq::settle`, called from `step`):** line for line the JS (`core/seq-core.js` settle; same `anyAt`, same `k` bound, same `wr = min(f, 256) + 1`). No allocation, lock or log; the lambda captures by reference and is not stored. Bound: the `while` runs at most (loop rows + 1) x 17 cell reads and the branch then returns (own cell empty) or falls to the `cid >= 0` return, so one `settle` is at most about 4.4 k reads and a row boundary with all 17 tracks about 75 k (tens of microseconds; the old search was 256 per track). `wake()` already skips its `wr` test under a loop (`!hasLoop_ && T.wr && y < T.wr`), so a waiting track comes back on the next pass: that is what `seq_loop_sparse` shows over three passes. `o_.only >> u` with u <= 16 is in range. A track with no block anywhere in the loop now waits with `wr` set instead of going off for good: harmless (wake finds nothing).
- **`seq_loop_sparse` under UBSan:** the failure was the known vptr false positive of a `shared_ptr` control block made in the `-fno-rtti` core (as `test_seq_takeover`); the test now builds its Seq through a session and has `-fno-sanitize=vptr`. Not a defect in `settle`.
- **#829:** page side only. `lastPubAt` is set where a publish is sent and the wait is `max(20, lastPubAt + gap - now)`, so the least gap between two sends is unchanged (120 / 300 ms) and a burst cannot flood the bridge. Known and stated in the PR: events already booked inside the runner's 0.25 s look-ahead are not re-timed (the owner's "typed less than ~0.25 s before its step" item; a design question, in the plan below).
- **#823 / #834:** UI only; the memo keys (`S`, `songVer`) are the ones every other song cache in the page uses.

### Older items still on the list (state after tonight)
- B1-2, B1-5, B1-7: **already fixed on 17 Nov** (`docs/port/HARDENING-NOTES.md`, ctest `hardening`); the three lines in WORKPLAN section 9 were stale and are removed.
- U21 (Marbles / Tides re-created inside `process`): **already fixed by U31 (#680, 8 Dec)**: `ModsWrap` (mod_mods.cpp) allocates its storage once in the constructor and recovery is `kill()` + `mods_*_make_at(mem_)`, a placement-new into the same memory; the stale line is removed. Left as a small to-do: no test drives the recovery under the allocation guard.
- F2 (release a tail's held notes when an offer has waited about a second): **built** on `n1/f2-tail-release` (merged with #838); diff read by the lead (Opus; Fable unavailable after midnight), so it stays `[NEEDS FABLE REVIEW]` in WORKPLAN section 9.
- U18, the `pump_new` gate passing one block unprocessed (a click when an effect is added mid-song): **plan, not built.** Keep the gate; make the first processed block fade in: hold the bypass for the block(s) while the instance is built, then crossfade dry to wet over one quantum (128 frames, linear) when the instance arrives, with a per-slot `fadeIn` counter owned by the audio thread. Test: add an effect mid-render, assert no sample-to-sample step above the signal's own slope at the switch, and that a slot present from the start renders bit for bit as now (goldens unchanged). One unit of work, about half a day with CI.
- U18, `pump_io` process-global / no ThreadSanitizer run: **plan.** Add a TSan CI pass limited to the rt_* and pump tests (a fourth Linux job, about 20 minutes) before touching the global; if it is clean and every host stays on one audio thread, document the rule in `pump.h` and assert it in debug builds (thread id captured at first `process`).
- U21, the 257 MB `modfx-ref` fixture: **plan.** Generate the inputs in C++ from the seeds the Node tool uses (same xorshift), keep only the JS outputs' hashes; no audio code changes.
- Web item 4 (both instruments sound when a note's instrument number changes during playback): deferred by the owner on 16 Nov; needs the design first (drop and re-book the edited cell's booked-but-unstarted notes). The same mechanism would answer the "note typed less than ~0.25 s before its step" item: do them as one design.
