# PP notes: pump and modular effect knobs at once (thunder_live_fx_values)

Branch `n1/pp-pump-params`, draft PR into `native`. Only `native/` and `docs/port/` change.

## What the page sends today (index.html on beta)

- Worklet `onmessage {pset:{slot, p | mp | pv}}` (index.html ~20866): the chain entry of that slot gets the new list, then `set(chain)` again. `fxpMsg` (~23589) builds the three kinds:
  - tfx: `p` = 12 mapped values (`D.map(...)`), already covered by `thunder_live_fx_param` / `FxHost::psetAt`.
  - **pump slot: `pv`** = `pumpPv(D, f, ov)`: the slot's WHOLE value list in the plugin's own parameter order, length = the plugin's parameter count (`D.pd.length`; 32 for WIDE, 277 for EQ; native cap `kPumpMaxParams` = 280). Missing values at the slot's own / the default. The PAGE maps its controls to this list (`pumpUnbyte` / `pumpClamp`); it is stored into a Float32Array, so each value is a float32. The plugin's own bypass entry is overwritten by the slot's ON / OFF (`pumpRun`: `v[u.bi] = u.byp`).
  - **modular slot: `mp`** = `TFX[k].map(f2, sr, bpm)`: the module's values in the table's order (`fx/modfxtable.inc`), count = the effect's control count (`kModMaxParams` = 16 cap; `FxEntry::nmp`), doubles. Native's `fx_mod_map` is the same conversion; the caller (page / shell) does it, the core does not.

## What FxHost can already do

- `psetPump(at, slot, pv, n)` / `psetMod(at, slot, mp, n)` queue (`qp_` 32, `q_` 256, sorted by `at`, applied by the first block that starts within 64 samples of `at`, inside p1 after the pump gate is taken) and apply with `applyPumpPset` / `applyPset`: copy into the chain entry, then `applyEntry` for EVERY slot (the JS `set(chain)` again) and `pumpUp()`.
- Allocation, read from the code: `applyPset`, `applyEntry` (pump: memcpy + `dirty`; modular: `fx_mod_set` = a copy into a double array), `pumpUp` (`pump::latency`) allocate nothing; `pumpRun` commits with `pump::commit` (documented in fxpump.cpp REAL-TIME RULES and run under the allocation guard by `rt_harness` with `psetPump`). **The one case that allocates:** `applyEntry` on a pump slot that is RESTING (`rs == 1`: OFF by its own setting, its output is the rest delay line) with changed values sets `pch`; `pumpRest` then wakes it with a fresh plugin (`renew` = `pump_free` + `pump_new`, the accepted FX1 rule "a pump slot waking from rest may allocate"). A plugin whose output went bad is remade the same way (existing, not caused by the call).
- Another hazard in `applyPset`: a modular list handed to a slot that is not modular would be read as `p12` (writes `p[0..11]` of a tfx entry). Both are closed below.

## Decision: the C call

```
int thunder_live_fx_values(thunder_live* L, int track, int slot, int kind /* THUNDER_LIVE_FXV_PUMP 1 | THUNDER_LIVE_FXV_MOD 2 */, const double* v, int n, int64_t at);
```
Differences from the first sketch: `v` is `const double*`, not `float*` (a modular value is a double in `FxEntry::mp`; a float would break "equals the plan with that value"; pump values are cast to float32 on the control side, exactly what the page's Float32Array does). The record is fixed-size (float[280] + double[16] + header, about 1.2 KB, copied) on a ring of 16 (`THUNDER_LIVE_FXVALUES_RING`; a knob drag is drained every quantum, E_BUSY is the caller's retry). Capability `THUNDER_LIVE_CAP_FXVALUES` = 0x800 (bit 11; 0x400, bit 10, is M1's `CAP_METERS2`).

- Control side (`LiveHost::fxValues`): judged against `ppKind_[track][slot]`, filled by `ppNote` from the plan's entries (fx_plan, and the plan play() makes for the tracks and the master): E_ARG if the slot is not a hosted pump / modular slot of that kind in the LAST PLANNED chain, n is not the planned count (`npv` / `nmp`), a value is NaN / infinite (pump: or not a float32), bad track / slot / kind / `at` / NULL; E_STATE without F_EFFECTS; E_BUSY when the ring is full (counted in cmd_busy).
- Audio side: `quantum()` step 1 reads `fxValues_.avail()` before the command loop (the P3b rule), `applyFxValues` runs right after `applyFxParams` and pops at most that many records into the host's queues with `psetPumpRt` / `psetModRt` (same `at` conversion as fx_param).
- FxHost: `Q` / `Qp` get an `rt` flag; the consumption lines call `applyPumpRt` / `applyModRt` for flagged records. These write only the one slot, and only if the chain in force holds a pump / modular slot there (else nothing is written: covers a later-timed commit that changed the slot). `applyPumpRt` on a resting slot stores the values (chain entry and `u.pv`) and returns: no `pch`, no fresh instance. Nothing is audible from a resting slot, and when it is switched on it is made with the stored values.

## Covered / rides in the song

Covered live (allocation sweep `live_fxvalues_alloc`, below): every pump type's whole value list on a running (or warming) slot, except the EQ cases under "rides in the song"; every modular effect's value list; a resting pump slot stores without waking. Rides in the song (not changed): the slot's ON / OFF (plan change: fx_plan + fx_commit), COMP / VOX external sidechain and NOTES FROM (refused at planning), a slot's pump state texts (MASTER / TUNE), a song's own FXV lanes for the slot (`FxBank::event` still computes from the planned bytes `mb`, so an FXV event after a live change moves the slot back to the planned values for the rows it touches; pump FXV is still refused), and values for a slot whose plan is staged but not committed when the record is drained at an earlier quantum (they meet the chain in force; a later-timed commit loses them: send them after the commit).
Not caught on the audio side: `FxHost` queues are 32 (pump) / 256 (modular) records by `at`; records far in the future beyond that are dropped and counted (`queueDropped()`; the pump counter has no getter).

## Tests and results (Release, GCC, this head)

`live_fxvalues` (48 checks): the judgement (every E_ARG case, E_STATE, E_BUSY at 16 then the retry lands, refused calls leave the run bit-equal); a pump slot (PWIDE out_gain 0 to 9): first differing sample inside the quantum the call was made for, 0 bit-different samples against the plan made with 9 from the start after settling, zero allocations over every quantum; a modular slot (UTILITY gain): same quantum, settled max difference 1.2e-7 of peak 1.43 (the module smooths its gain: 5407 samples differ in the first 40 quanta); a timed record lands in the quantum holding `at`; the P3b seam for both kinds (bit-equal to the same sends before the quantum); FxHost level: a resting pump slot is not woken by `psetPumpRt` (remakes 0, allocations 0) while the old `psetPump` wakes it (control), no allocation for a running pump + modular slot, records aimed at a slot of another kind change nothing.
Mutations, each seen to fail then reverted: drain everything (`applyFxValues(qStart, 0xFFFFFFFF)`): the two seam checks fail (17086 / 15807 samples); resting guard removed: "psetPumpRt does not wake a resting slot" fails (remakes 1, allocations 112).
Also green: `live_fxparams`, `live_fx`, `pump`, `fxsong`, `live_c`, `rt_core`, `rt_harness`. Not run: full ctest, sanitizers (CI).
Not done: the Android JNI / wasm bindings for the new call (the shells add it as they did fx_param).

## Allocation sweep (`live_fxvalues_alloc`) and what it found

Every pump type (25) and every modular effect (29): a running slot, then for each value index the list with that value at its min, max and default (pump: the table's; modular: lo / hi of a mapped control, bmin / bmax of a choice, and the planned value), 3 blocks each, then back to the planned list. malloc / calloc / realloc / free / posix_memalign / aligned_alloc / memalign / operator new are counted around `FxHost::process` only (the sends go through `psetPumpRt` / `psetModRt`). Result: 24 pump types and all 29 modular effects: 0 allocator calls and no remake / dead slot for any value. **Pump EQ allocates** (pump_commit builds the linear-phase engine), so:
- **Rides in the song (E_ARG from `fxValues`, one table: `fx_pump_live_fixed` / `fx_pump_live_locked` in fxsong.cpp):** EQ `phase` and `lin_quality` may not change from the planned value (changing `phase` to 1 allocated 143 calls); and an EQ PLANNED in linear phase (`phase` != 0, any lin_quality 0..3) takes no live values at all (measured: nearly every change allocates, 80 to 316 calls). A list that repeats the planned `phase` / `lin_quality` is fine on a minimum-phase EQ. Tested: `live_fxvalues` (refusals), `live_fxvalues_alloc` (the locked variants are skipped and checked to be locked).
- Limits of the sweep: one index changed at a time from the planned list, three values each (not every combination, not every value in between); 3 blocks after each change; slot ON and running (a resting slot is covered by `psetPumpRt`'s store-only rule).

---

# PS: pump spare (branch `n1/pump-spare`, 1 Dec): a resting slot wakes without allocating on the audio thread

(PP-NOTES.md already existed for the pump knobs; this section is the pump-spare builder's notes, as the brief asked for this file.)

## Status (kept current; newest first)
- 2 Dec (the lead's review of #472): ONE prepare per collect(). `FxHost::serviceSpares(int maxMake = no limit, int* prepared = nullptr)`: the hand-back loop always runs in full, the request loop stops BEFORE consuming a request once the prepares of the call reach `maxMake` (the request stays in the ring); requests that need no prepare (dead, old gen, woken, same hash) are still consumed and do not count. `FxBank::serviceSpares()` makes at most ONE instance per call over all 33 hosts (budget 1, then 0, still calling every host so the hand-backs are freed) and starts its scan at a rotating host (`spareFrom_`, control thread only) so host 0 cannot starve host 32. Why: `collect()` ran every queued prepare in one call (a stopping song rests every pump slot at the same moment, so dozens back to back) and a control task (PLAY, a pad, a knob) that arrived meanwhile waited for all of them; now it waits for at most one. Cost: a slot that rests needs N collect() calls (N = resting slots) until its spare is ready; a wake before that falls back to the old path (bit-identical, one audio-thread remake). New in `pump_spare`: the budget cases (FxHost maxMake 1 / 0 and FxBank), every scenario at 44100 Hz as well as 48000, and the timing table below.
- 2 Dec, measured: wall time of ONE `pump::prepare` (what serviceSpares makes: default values, FTZ on) + `pump::discard`, per type, 48000 Hz, median and max of 5 (first run of each is the cold one), Release, GCC 13, 2 cores, Linux x86-64; printed by `pump_spare`, not asserted. Sum of the 27 medians 13.9 ms; the worst single max 3.2 ms (CHOP). A caveat: these are prepares of default values; what a prepare does lazily on the first process() is not in the number. Table below ("Prepare + discard time per type").
- 1 Dec 21:00: built and tested locally (see Test results). Draft PR #472 open. TSan clean. Waiting on CI.
- 1 Dec 19:55: worktree made, files read, third_party fetched, globals audit.

### Prepare + discard time per type (2 Dec; `pump_spare`, 48000 Hz, median and max of 5, ms)
| type | key | median ms | max ms |
|---|---|---|---|
| 0 | eq | 0.454 | 1.055 |
| 1 | comp | 0.066 | 0.106 |
| 2 | limit | 0.098 | 0.263 |
| 3 | calm | 0.452 | 0.554 |
| 4 | tone | 0.546 | 0.566 |
| 5 | band | 0.841 | 0.906 |
| 6 | wide | 1.237 | 1.339 |
| 7 | heat | 0.946 | 1.211 |
| 8 | meter | 0.035 | 0.045 |
| 9 | tube | 0.062 | 0.082 |
| 10 | snap | 0.007 | 0.013 |
| 11 | gate | 0.003 | 0.007 |
| 12 | echo | 0.687 | 1.368 |
| 13 | spring | 0.099 | 0.137 |
| 14 | verb | 0.596 | 0.737 |
| 15 | grain | 1.186 | 1.646 |
| 16 | vox | 0.198 | 0.294 |
| 17 | tune | 0.055 | 0.106 |
| 18 | crush | 0.064 | 0.082 |
| 19 | swirl | 0.050 | 0.072 |
| 20 | stutter | 0.437 | 0.495 |
| 21 | chop | 1.834 | 3.185 |
| 22 | twang | 0.785 | 1.085 |
| 23 | master | 1.383 | 1.404 |
| 24 | strip | 0.153 | 0.173 |
| 25 | bounce | 0.944 | 1.008 |
| 26 | warble | 0.721 | 0.842 |

## The design as built
**Library (host builds only, `third_party/prepare-pump.sh`, the PS block at its end).** The host copy of the pin gets: `pump_prepare(type, sr, values, n)` (pump_new's body, values handed in, NaN = default, no stage, no handle table; try/catch returns nullptr), `pump_prepare_state(inst, key, value)` (setState with the texts as arguments; `pump_text` untouched), `pump_adopt(h, inst)` (`HandleTable::swapAt`: unique_ptr release/reset, allocation-free), `pump_discard(inst)`. Two thread-safety changes: `shimRate()` thread_local, and `dacErrors()` built by a static initialiser appended to wasm/fx/crush.cpp. Every edit is checked by the script's `need` (exactly once or it fails). The pin (c034b67) and the committed pump.wasm are untouched; wasm builds (`IS_WASM` in core/pump/CMakeLists.txt) use the checkout as it is, never the prepared copy, so pump.wasm stays byte-identical. I could not build the wasm here (no wasi-sdk); the CI `wasm` job's `Parity u03` / `build-wasm.sh` check is the proof. GUESS: nothing in the wasm path reads the copy.

**Host (`fxpump.cpp`, `pumpfx.h`, `fxhost.h/.cpp`).**
- `PumpSlot::box` (`SpareBox`, shared_ptr): `spare` (atomic `SpareRec{inst, hash}*`), `gen`, `resting`, `dead`, and the state texts + their hash (copied at make(); never written again).
- Per FxHost (`SpareCtl`, made by `setSpares(true)`, null otherwise = offline = old path): request ring (8 x ~1.2 KB: shared_ptr<box>, gen, type, sr, npv, bi, a copy of pv) and hand-back ring (64 x {instance to pump_discard, record to delete}), both SPSC audio -> control. Fixed size, no allocation, no lock on the audio side (a shared_ptr copy is an atomic increment; the consumer resets the slot's pointer before freeing the place, so the audio thread never drops a reference).
- Ask: rest begins (rs becomes 1), and the `u.rs == 1` store-only line of `applyPumpRt`. Ring full: `spareDue` makes the slot ask again at its next resting block (a bad-luck wake meanwhile just takes the old path); `spareDropped()` counts refusals.
- Deviation from the brief, deliberate: the request does NOT copy the state keys/values (each can be 64 KB: a copy would allocate on the audio thread). They never change after `make()` and live in the box, which the control side reads; the audio side compares a hash of them (`stHash`). Everything the audio thread writes IS copied.
- Service (`FxHost::serviceSpares`, control, one at a time via try_lock): frees hand-backs, then for each request (skipped if the slot is dead, a newer request for the slot is queued (gen), the slot has woken (`resting`), or the box already holds a spare with the same hash) fills a 512-float stage copy exactly as `stagedNew` does (pv, bypass = 1), `pump::prepare`, state, publishes `{inst, hash}` by atomic exchange; a replaced spare is discarded there. No CtlGate: audio keeps running.
- Wake (`pumpRest`, after `u.byp = true`): `spareAdopt`: needs room in the hand-back ring (else nothing is touched and the old path runs); takes the spare by exchange; if its hash equals `stageHash(sr_, byp)` of the slot NOW, `pump_adopt`, the old instance goes back; else the refused spare goes back and the old path runs. Counters: `remakes_`/`audioRemakes()` only real audio-thread pump_new; new `spareAdopts()`, `spareDropped()`.
- hotBad renew unchanged (no standing spare).
- Slot destroyed: `~PumpSlot` sets `dead`; queued requests hold the box so they never see a freed slot; the last holder (control side) discards the spare (`~SpareBox`). `~FxHost` drains both rings.
- Live host: `FxBank::setSpares(true)` at creation (F_EFFECTS), `LiveHost::collect()` calls `FxBank::serviceSpares()` (the shells already call thunder_live_collect from their poller). Stats: `thunder_live_stats` gained `fx_spare_adopts`, `fx_spare_dropped` (appended; size 320 -> 328; the two size asserts in test_live_h*.c(pp) changed); Android `statsJson` prints `fxRemakes`, `fxAdopts`, `fxSpareDropped`. I did NOT change the 40-byte LATE record (fixed layout).
- Cost: a RESTING slot holds two instances (the live one and the spare); a running slot holds one (a spare whose slot woke during the prepare is discarded, not published (re-checked after the prepare); one that races in is replaced at the next rest). A knob dragged on a resting slot makes the control side prepare once per request it has time for (stale ones are skipped).

## Globals checked for `pump_prepare` (from `nm` over libthunder_pump.a at the pin c034b67, plus reading the sources)
Data symbols of the pump library (host build, `nm -C core/pump/libthunder_pump.a`, symbol types b B d D u V):
- `pumpwasm::slots` (handle table), `pumpwasm::stage`, `pumpwasm::io`, `pumpwasm::tel`, `pumpwasm::ringBuf`, `pumpwasm::text`: shared mutable. `pump_prepare` touches NONE of them (no stage, no table; `make()` itself reads none). `pump_prepare_state` takes key and value as arguments, not through `text`.
- `pumpshim_<name>::shimRate()::r` (18 creative effects, one `static double` per plugin shim, written by `RunnerOf::RunnerOf(sr)` in wasm/fx/Runner.hpp, read by `Plugin::Plugin()` in wasm/shim/DistrhoPlugin.hpp): SHARED MUTABLE, written by every constructor. A control thread's `pump_prepare` would race with an audio-thread `pump_new` (the fallback path / hotBad renew). FIX (host copy only): `static thread_local`. Both write and read are in the one constructor call on one thread.
- `pump::crush::dacErrors()::{e, init}`: a hand-rolled lazy init (a `static bool`, not a magic static): NOT thread-safe. Read at run time (CRUSH's DAC model), so the audio thread may be the first caller while a control thread is too. FIX (host copy only): initialised at program start by a static initialiser appended to wasm/fx/crush.cpp (same values, same Rng seed), before any thread exists.
- Guarded function-local statics (`params()`, `presets()`, `edgeTable()`, `brickwallProto()`, `norms()`): C++11 magic statics, thread safe; const after first init. A type's first instance is always made by `PumpSlot::make` (control thread) before a spare of that type can exist.
- No `rand`/`srand`/`time`/`random_device` in any compiled DSP (`fx::Rng` instances are seeded by constants); no `thread_local` in the DSP; no worker threads are started with `PUMP_SYNC_KERNELS=1` (host builds define it).
- pffft: no static data (`nm` shows none); `posix_memalign`/`free` only.
- Floating-point environment (FTZ/DAZ): the audio thread runs with FTZ/DAZ (rt/ftz.h). FIXED (lead's review): `serviceSpares` holds a `ScopedFtz` around prepare + state, restored on every exit. TESTED: `pump_spare` services on a separate std::thread (joined before the wake) and renders under `ScopedFtz` as the live renderer does: all 27 types bit-identical in all scenarios. Only x86 SSE and aarch64 FPCR.FZ are covered by ScopedFtz; others unchanged.
- Publish race (lead's review): after the prepare, `serviceSpares` re-checks dead / gen / resting and discards the instance instead of publishing. What remains: a wake between that re-check and the exchange leaves a second instance in a running slot until its next rest; harmless (hash-gated at any wake, replaced at the next rest).
- collect() period: all shells go through `tpa::LiveEngine::controlLoop` (android/app/src/main/cpp/live_engine.cpp:424-433): when no task is queued it waits at most 5 ms (line 428) then calls `thunder_live_collect` (line 433), so about every 5 ms (and after each E_BUSY retry, line 443). The desktop shell uses the same LiveEngine (desktop/shared/live_host.cpp `eng->call`); I found no separate collect call there. So a spare is ready about 5 ms plus the prepare time after the request.

## Results of the audit that changed code
- `shimRate()` and `dacErrors()` as above. Everything else in `nm` is const or a magic static.
- Not covered: a plugin whose constructor reads wall-clock or the FPU mode (none found by grep; FTZ/DAZ guess above).

## Test results (local, GCC 13, Release, Linux x86-64; 2 cores)
- `pump_spare` (new, `tests/test_pump_spare.cpp`): 27 types x 6 scenarios (plain, fxo, values-changed-while-resting + refreshed spare, stale, stale-by-plan, no-service) each rendered with the spare path and with it off: 1126 checks, 0 failed, outputs bit-identical in all 162 pairs. METER (no bypass) never rests: no wake in either run. All 26 other types adopt in plain / fxo / values and fall back in stale / stalePlan / noService. Threads case: audio thread cycling 8 light slots through rest and plan-switched wake, a control thread servicing in a tight loop and making other pump slots (CtlGate) now and then, host destroyed with work in flight: finite output, 19 adoptions + 5 fallbacks in the TSan run.
- `rt_core` (rt_harness): new block in `run_pump`: for each of the 26 types with a bypass, plain and FXO: the wake under `rt_guard` (aborts on any allocation) with a ready spare: 52 of 52 adopted, 0 audio-thread remakes.
- 2 Dec (one prepare per collect): `pump_spare` 2260 checks, 0 failed (27 types x 6 scenarios at 48000 and at 44100 Hz, the budget cases, the timing table); `ctest -R 'pump|rt_core|live_|fx' -j2`: 113 tests, 112 passed, 0 failed, 1 skipped (pumpsynth_refused, as designed). No live test needed a change (none of them depended on all spares being ready after one collect()). Not rerun: the whole-suite ctest, TSan, clang, ASan/UBSan.
- Full ctest (`ctest -j2`, Release GCC 13, whole `native` build, after my last C++ change except the test file's thread-case edit): 292 tests, 100% passed (0 failed; pumpsynth_refused skipped as designed). I did NOT run the clang or ASan/UBSan passes locally (CI does).
- ThreadSanitizer (`-fsanitize=thread`, RelWithDebInfo, thunder_core + `test_pump_spare` only, not the whole suite): 0 warnings, `pump_spare` 1126 checks passed. The repo has no TSan CMake switch; flags passed by hand. Not run under TSan: the live host tests (collect() -> serviceSpares is covered by logic, not by a TSan run of live_*).
- Not verified: Android / Windows / macOS builds (clang-cl thread_local, bionic); the device. `statsJson` edit compiled only by the host test build of live_engine (test_android_live_engine passes).
