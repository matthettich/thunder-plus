# TSan triage of the engine / live host / desktop session teardown (9 Dec 2026)

HANDOVER said "TSan shows ~180 reports in engine / host teardown (not looked at)". This is that pass.

## Setup

- CI's "Core (Linux, sanitizers)" job is ASan + UBSan only (`-DTHUNDER_SANITIZE=ON`); nothing ran ThreadSanitizer.
- Ubuntu's clang 18 package has no `libclang_rt.tsan`, so the run used GCC 13 `-fsanitize=thread -g -O1` (libtsan 2). `native/tools/tsan.sh [BUILD_DIR]` reproduces it (configure, build the targets below, run each with `halt_on_error=0`, print the unique reports). It is NOT a CI job: a full ctest under TSan is too slow, and see "left" below.
- Targets run: desktop live_host, audio_session, session, start_rollback, desktop_api, thread_guard, input_capture, midi_manager, pump; chains_host, chains_threads, live_threads, live_chains_threads, live_capi, live_capi_dead, live_free, live_pool, live_reset, live_idle, live_midi, live_events, live_transport, midi_api, midiport.

## Counts

| | raw TSan reports | unique (pair of first in-repo frames, by line) | distinct causes |
|---|---|---|---|
| before | 196 (160 in desktop audio_session, 36 in desktop session; every other target 0) | 67 | 3 |
| after | 0 | 0 | 0 |

## Table

| # | Unique race (sides) | Reports | Classification | Fix / reason |
|---|---|---|---|---|
| 1 | `thunder_live_destroy` / `~LiveHost` / `~Mixer` / `~PadsHost` / `~LivePool` / `~MasterProcessor` ... (the session worker, `teardownLocked()` / `rebuild()`) vs the whole of `thunder_live_process` (`quantum`, `applyCommands`, `adopt`, `publish`, `Suppressor::step`, `rtlog_*` ...) called from `ManualOut::tick` / `ConfigOut::tick` on the test's device thread | 64 line pairs, ~190 raw | TEST-ONLY | The fake outputs in `desktop/tests/test_audio.h` did not do what every real backend does: `close()` returns only when no callback is still running (`ma_device_uninit` joins the audio thread; `NullOut::close` joins its thread). The host's order is right (`out_->close()`, then `stopThreads`, then destroy), but a test device thread could still be inside `tick()` while the engine was freed: a use-after-free in the harness, not in the product. Fix: `close()` and `tick()` share a mutex held across the callback (the join a real device does), and `started_` / `open_` are atomics. |
| 2 | `ManualOut* mo` written by the session worker (the factory) / read by the device thread (`test_session.cpp:30` vs `:35`) | 1 | TEST-ONLY | `std::atomic<ManualOut*>`. |
| 3 | `rtlog_reset` (`LiveHost::rtReset`, the page's `rt.reset`, session worker) vs `rtlog_begin` / `rtlog_end` (audio callback): the plain `begin_ns`, `sample_rate`, `settle_frames` fields | 2 line pairs (+3 as the second side) | BENIGN-BUT-UB | Real in the sense of the C++ memory model (a reset while the callback runs), harmless in effect (a statistic restarts a callback late). Fix: the three fields are `RT_ATOMIC` and accessed relaxed (`RT_LD` / `RT_ST`); same code on x86 / ARM64 (plain mov / ldr / str). New `rtlog_sr()` for the readers (Android `jni.cpp` x3, desktop `rtSnapshotJson`). |
| 4 | `test_chains_host` crashed silently under TSan | n/a | TEST-ONLY | The test replaces `malloc` / `free` to count allocations; with libtsan that is fatal. 14 alloc-counting tests had the guard `!defined(__SANITIZE_ADDRESS__)` only: `&& !defined(__SANITIZE_THREAD__)` added (the audit is skipped there, as under ASan). |
| 5 | `test_live_events` "polling thread sees > 500 records" failed once (484) | n/a | not a race | A 4 s wall-clock count; TSan slows the poller. Passed on the next run. Left. |

## The rare quit / device-switch crash

Nothing in the product teardown order was wrong: the host and the miniaudio / null backends already stop the callback before the engine is destroyed (`LiveHost::teardownLocked`, `LiveEngine::destroy` takes `lifeM_` exclusively). All ~190 reports came from the fake outputs. So TSan gives no lead for the rare real crash; it only shows that the harness could not have exposed one. Not covered by these tests: the CoreAudio / WASAPI backends (macOS / Windows), whose `close()` semantics are the OS's.

## Audio-thread lines touched

Only `core/include/thunder/rtlog.h` (`rtlog_begin`, `rtlog_end`, called from `LiveHost::audioCb`): plain loads / stores of three fields became relaxed atomic loads / stores. No allocation, lock or log added.

## Left / not done

- No TSan job in CI: after the fixes the listed targets are clean, but a full ctest under TSan was not run (the set above is the engine / host / session part); `test_live_capi` (clean, 0 reports) takes over 5 minutes under TSan. `tsan.sh` is the documented way to re-run.
- `test_live_events` 4 s count (row 5).
