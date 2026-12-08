# Thunder Plus native review — 2026-12-06

**Status:** Interim handoff; review remains in progress  
**Reviewed branch:** `native`  
**Handoff branch:** `review/native-2026-12-06`  
**Method:** Read-only source inspection. No source, test, build, or configuration files were changed. No builds, tests, sanitizers, or device runs were performed.  
**Independent verification:** see "Verification (7 Dec 2026)" at the end of this document (disposition table and prioritised action list).

This report is for independent verification and prioritisation. Confidence describes what static inspection establishes; it is not a claim of runtime reproduction.

## Findings

| ID | Priority | Finding | Confidence |
|---|---|---|---|
| NAT-001 | P1 | Recording gap-fill allocates before applying the take-size cap | Confirmed |
| NAT-002 | P2 | Android startup exceptions can bypass audio-device cleanup | Confirmed source-level exception-safety gap |
| NAT-003 | P1* | Multiple live handles on separate audio threads can race shared FX pump state | Confirmed conditional API risk |
| NAT-004 | P2 | Stopping a take can discard frames still queued in the capture ring | Confirmed |
| NAT-005 | P2 | Allocation exceptions can escape the desktop capture drain thread | Confirmed source-level gap |
| NAT-006 | P2 | Exceptions can escape Android LiveEngine worker threads | Confirmed source-level gap |
| NAT-007 | P2 | Desktop output rerouting leaves cached latency/device identity stale | Confirmed source-level gap |
| NAT-008 | P2 | Android MIDI parser and device backlog survive engine stop | Confirmed |
| NAT-009 | P2 | Desktop MIDI input ring backlog and parser state cross engine restarts | Confirmed |
| NAT-011 | P2 | Tempo-locked MODFX consumers read beyond the published beat-clock length | Confirmed source-level contract mismatch |
| NAT-012 | P1 | Host pad/variation bridges allocate caller-sized buffers before core limits and budget checks | Confirmed source-level resource-amplification gap |
| NAT-013 | P2 | Pad upload leaks its raw sample block if shared-holder allocation fails | Confirmed source-level ownership gap |
| NAT-014 | P2 | Desktop MIDI startup can leave a partially attached engine and reader after thread creation fails | Confirmed conditional lifecycle gap |
| NAT-015 | P2 | Desktop MIDI scan and reader workers can terminate the process on uncaught exceptions | Confirmed source-level exception-boundary gap |
| NAT-016 | P2 | Android MIDI input reader can terminate the process on uncaught exceptions | Confirmed source-level exception-boundary gap |
| NAT-017 | P2 | Android MIDI attach can leak opened AMidi ports if ownership allocation fails | Confirmed source-level ownership gap |
| NAT-018 | P2 | Desktop bridge event-pump and device-watcher threads lack exception boundaries | Confirmed source-level exception-boundary gap |
| NAT-019 | P2 | Desktop PutStore converts untrusted JSON numbers before range validation | Confirmed source-level undefined-conversion gap |
| NAT-020 | P2 | Android kit.load ignores renderPads failure and can publish an empty kit | Confirmed source-level destructive failure path |
| NAT-021 | P2 | Android song-load timeout can leave SongFit's cached song stale after publication succeeds | Confirmed timeout/cache contract mismatch |
| NAT-022 | P2 | Android kit.load caches a kit when its control task was dropped before execution | Confirmed source-level cache inconsistency |
| NAT-023 | P2 | Malformed put.header leaves the previous chunk header armed in both shells | Confirmed cross-platform protocol-state bug |
| NAT-024 | P2 | Android PutStore offset arithmetic can wrap and falsely accept an out-of-range chunk | Confirmed source-level integer-wrap path |
| NAT-025 | P2 | Android pad-chop and tuner JNI readers bypass the device-state lock | Confirmed unsynchronized source-level reads |
| NAT-040 | P2 | Android MIDI host startup can publish a half-started host if sender-thread creation fails | Confirmed conditional startup rollback gap |
| NAT-041 | P2 | Native shell CI does not run when packaged root web assets change | Confirmed workflow path-filter gap |

`P1*` marks findings whose impact requires a specific execution condition: NAT-003 requires multiple live handles with pump effects on distinct audio threads. The inspected shell paths use one live engine.

### NAT-001 — Gap-fill allocation bypasses recording-size cap

**Location:** `native/desktop/shared/input_capture.cpp:124-139`

When a capture-frame gap is detected, the drain thread inserts zero samples into every channel and increments the take frame count before calculating bytes and checking `maxTakeBytes_`. The cap therefore does not bound the potentially large gap-fill allocation. A long dropped-callback interval can allocate beyond the configured take limit and exhaust memory.

**Coverage gap:** `native/desktop/tests/test_input_capture.cpp:54-62` attempts to overfill the ring but does not assert that a drop or nonzero gap actually occurred. Lines 64-74 test the cap with contiguous callbacks, not a gap crossing the cap.

**Suggested verification/fix:** Deterministically create a known gap that exceeds the remaining budget; calculate projected size including gap and incoming samples before growing vectors; account for omitted frames without allocating silence beyond the cap.

### NAT-002 — Android startup exceptions bypass audio-device cleanup

**Locations:** `native/android/app/src/main/cpp/live_jni.cpp:489-560`; `native/android/app/src/main/cpp/live_engine.cpp:53-95`

`nativeStart()` initializes miniaudio and sets `g.deviceInit` before creating/starting the engine. Explicit cleanup exists for ordinary error returns, but no encompassing exception boundary or RAII owner protects the initialized device. Engine vector assignments, MIDI setup, callback/function construction, and `std::thread` construction can throw. Such an exception skips cleanup; a later start may return the stale device sample rate because `g.deviceInit` remains true, despite incomplete engine startup.

**Suggested verification/fix:** Inject failures after device initialization; use RAII or a single cleanup path; catch at the JNI boundary, reset partial global state, and verify a subsequent start recovers.

### NAT-003 — Public live API does not enforce the pump's process-wide single-audio-thread requirement

**Locations:** `native/core/src/fx/fxpump.cpp:8-18, 152-168`; `native/core/src/live/live_api.cpp:90-105`; `native/core/include/thunder/live.h:8-12, 80-84`; `native/tests/test_pump.cpp:153-184`

The pump implementation documents process-wide shared, non-thread-safe state and requires all pump hosts to run on one audio thread. However, `thunder_live_create()` allows independent live handles; the public API does not enforce a singleton or a process-wide audio-thread owner. `PumpGate` checks audio-vs-control access but does not exclude a second audio thread. Two live handles processing pump effects on separate audio threads can therefore race shared pump buffers/state.

The inspected desktop and Android shells each use one live engine, so this is not evidence of failure in their ordinary path. The offline renderer explicitly does not use pump effects; this finding concerns concurrent live handles. Existing pump tests cover one audio thread versus a control thread, not two audio threads.

**Suggested verification/fix:** Test two live handles with pump slots on separate audio threads under TSan. Either enforce/document one process-wide audio-thread owner or redesign pump state per handle; do not block the real-time callback on a mutex.

### NAT-004 — Stop can discard frames still queued in the capture ring

**Locations:** `native/desktop/shared/input_capture.cpp:78-101, 109-148`; `native/desktop/tests/test_input_capture.cpp:54-74`

`InputCapture::stop()` immediately disables recording, publishes the take, and clears the active take. The drain thread consumes the ring asynchronously. If accepted frames remain queued when stop occurs, the drain later consumes them while recording is false, so they are not appended. This can truncate the take tail, and the missing frames may not be reflected in take gap/lost counters. There is also a start-boundary question: `start()` does not flush or watermark queued frames, so pre-start queued frames may enter the new take.

**Coverage gap:** Existing tests wait for the ring to empty before stopping.

**Suggested verification/fix:** Define start/stop frame watermarks; drain through the stop watermark before publishing; define whether pre-start queued frames are excluded or intentional pre-roll; test stop with known queued frames.

### NAT-005 — Allocation exceptions can escape the desktop capture drain thread

**Location:** `native/desktop/shared/input_capture.cpp:47, 109-152`

The capture worker is launched as `std::thread([this] { drain(); })`. The drain path performs potentially throwing allocations, including scratch-buffer resize, silence insertion, and per-channel vector growth. There is no exception boundary at the thread entry point. An exception escaping a `std::thread` entry function invokes `std::terminate`.

**Suggested verification/fix:** Add a thread-boundary catch and explicit failed/full take state; surface the error to the host; add allocator-failure injection tests. This is separate from NAT-001: bounded growth can still fail under memory pressure.

### NAT-006 — LiveEngine worker threads have no exception containment

**Locations:** `native/android/app/src/main/cpp/live_engine.cpp:91-95, 437-460 and poller/renderer loops thereafter`

The control, poller, and optional renderer loops run directly as thread entry functions. The control loop invokes queued `std::function` tasks without a catch boundary. The poller constructs JSON strings, pushes events, and may resize state buffers; renderer hooks invoke host callbacks. These operations can throw. An exception escaping any worker entry function can invoke `std::terminate`. A control-task exception can additionally leave its caller waiting until timeout if completion/notification is skipped.

**Suggested verification/fix:** Catch at each worker boundary; complete throwing control tasks with an error and notify waiters; report terminal poller/renderer failures and shut down cleanly; add fault-injection coverage.

### NAT-007 — Desktop output rerouting leaves cached latency and device identity stale

**Locations:** `native/desktop/shared/audio_miniaudio.cpp:230-280`; `native/desktop/shared/live_host.cpp:78-88, 307-310`

The miniaudio output backend refreshes latency during open/start. Its reroute notification increments a reroute counter but does not refresh cached latency or device name. The live host notices the reroute and remaps MIDI, but continues using the cached `latencyFrames()` and output name. After OS rerouting (for example, speakers to Bluetooth), reported device identity and latency compensation can still describe the previous output.

**Suggested verification/fix:** Schedule a non-real-time refresh after reroute; refresh device identity and hardware/queued latency; publish refreshed values before updating MIDI latency mapping; test with fake outputs having different names and latencies.

## CI and test context

The repository has meaningful existing coverage. The native core workflow builds across compilers and runs core tests, including ASan/UBSan. The desktop workflow builds Windows/macOS shells and runs desktop tests. The Android workflow builds the native library/APK, but its CMake configuration disables native tests and the workflow does not exercise JNI startup on a physical device. These findings are missing scenarios within existing coverage, not a claim that the project has no tests.

This review did not run CI or local tests. Findings are based on source inspection and should be independently verified before changes are made.

## Suggested verification order

1. NAT-001: deterministic gap crossing the take cap.
2. NAT-004: stop with accepted frames queued.
3. NAT-002: injected post-device-init failure and successful subsequent restart.
4. NAT-003: two live handles/pump effects on separate audio threads under TSan.
5. NAT-005 and NAT-006: allocation/callback fault injection in worker threads.
6. NAT-007: simulated output reroute with changed latency and identity.

## Scope and handoff

This is an interim handoff, not a complete native audit. Continue reviewing native MIDI, desktop device lifecycle, Android lifecycle integration, and remaining native DSP/host paths. This report authorizes review and prioritisation only; it does not authorise source changes.

### NAT-008 — Android MIDI input parser and device backlog survive engine stop

**Location:** `native/android/app/src/main/cpp/midi_jni.cpp:73-145`

Each attached `InPort` owns a persistent `MidiInParser`. `midiInStop()` stops and joins (or detaches after its timeout) the polling thread, but does not reset those parsers, drain or flush the AMidi output-port receive queue, or detach the ports. A later `midiInStart()` resumes polling the same ports and parser instances. Consequently, a channel message split across the stop/start boundary can be completed and emitted to the new engine, and messages buffered by the device before/during the stopped interval can be delivered after restart. This can create stale or unintended MIDI events in a newly started session. The exact amount of queued data retained is device/AMidi dependent.

**Coverage gap:** The inspected Android MIDI tests exercise parser behavior and engine sink integration, but do not exercise the actual AMidi reader's stop/restart boundary with a partially received message or queued input.

**Suggested verification/fix:** Add a testable reader/port abstraction and simulate a partial message followed by stop/start, plus queued pre-restart events. Define the desired session boundary explicitly; reset each parser and discard or deliberately timestamp/filter pre-start queued input before enabling delivery to the new engine. Ensure the sink is installed before accepting any post-start messages.

### NAT-009 — Desktop MIDI input ring backlog and parser state cross engine restarts

**Locations:** `native/desktop/shared/midi_manager.cpp:56-61, 190-217`; `native/desktop/shared/midi_manager.h:49-53`; `native/desktop/shared/midi_rx.h:20-50`

`engineStopping()` stops and joins the reader thread, then clears only the engine pointer. It does not stop the backend's input callbacks, drain/reset the per-port `MidiRxRing`, or reset the `MidiInParser` held by each persistent `InPort`. The CoreMIDI/WinMM input callbacks therefore continue enqueueing while no engine reader is running. When `engineStarted()` starts a new reader, it reuses those same rings and parser objects and forwards their contents to the new engine. This can deliver stale pre-restart MIDI messages into a new session and can complete a partial channel message across the engine boundary. The fixed ring eventually drops packets if enough input arrives while stopped, but that does not establish a clean session boundary.

**Coverage gap:** `native/desktop/tests/test_midi_manager.cpp` tests normal MIDI input delivery, ring overflow, hot-plug and teardown, but does not assert behavior for queued input or partial parser state across stop/restart.

**Suggested verification/fix:** Add a deterministic fake-backend test that queues complete and partial MIDI input, stops the engine, queues more input while stopped, then starts a new engine. Define whether input during the stopped interval is intentionally discarded or buffered; for session isolation, reset parser state and flush/watermark each ring at the stop/start boundary before the new reader can emit events. Ensure the callback/ring lifecycle and parser lifecycle use the same boundary.

## Review pass update — core live-engine path

**Additional files inspected on `native`:**
- `native/core/src/engine/live_pool.cpp` and `.h`
- `native/core/src/engine/live_shell.cpp` and `.h`
- `native/core/src/engine/xeng_live.cpp` and `.h` (AcidCore, MachCore, renderLiveCore)
- `native/core/src/engine/vox_core.cpp` and `.h` (reset, live note/phoneme plan, idle/idleBlocks, parameter updates)
- `native/tests/test_live_u26.cpp`, `test_live_reset.cpp`, `test_live_pool.cpp`, and `test_live_idle.cpp`

**Result:** No additional issue met the bar for a reportable finding in this pass. In particular, the inspected shell's event ordering and bounded queue behavior, reset/seek contract, live-pool wake/fast-forward path, and VoxCore's allocation-free field update path have corresponding focused test coverage. The reset tests explicitly cover reset followed by seek and latency silence; the idle tests compare fast-forward against processing silence. This is a source-review assessment, not a claim that those tests were executed in this review.

**Remaining verification:** No builds, tests, sanitizers, or device runs were performed. NAT-001 through NAT-009 remain the actionable findings currently handed off. Continue with the remaining core engine/host integration and platform paths; do not treat this pass as completion of the audit.


## Review correction — NAT-010 withdrawn

A follow-up check of `FxHost`'s member-buffer declarations shows that `Lb_` and `Rb_` are allocated as `kFxBlock + 2` floats. The anti-denormal loop's final paired access for an odd `n` writes index `n` within this padded internal scratch allocation; it does not write past the allocated array. The same padding also accommodates the intentional `n + 1` clear in the rest path. Therefore the previously added NAT-010 claim of an out-of-bounds access was incorrect and is withdrawn. No source change is warranted on that evidence. Odd-length behavior may still merit a regression test for signal semantics, but it is not retained as a memory-safety finding.


## Review pass update — Android render-ahead and MIDI input

**Additional files inspected on `native`:**
- `native/android/app/src/main/cpp/live_engine.cpp` and `.h` (render-ahead callback, renderer, control queue, poller, lifecycle)
- `native/android/app/src/main/cpp/ahead_ring.h` and `short_read_fade.h` (SPSC ring and short-read concealment)
- `native/android/app/src/main/cpp/midi_in.cpp` and `.h`, plus the AMidi reader in `midi_jni.cpp`
- `native/desktop/shared/midi_rx.h` and `midi_manager.cpp` (desktop MIDI input ring and reader)

**Result:** No additional reportable finding in this pass. The render-ahead ring's single-writer/single-reader ownership and quiet-only reset/discard contract are explicit; the inspected callback path copies available frames, zero-fills short reads, and does not wait. The MIDI parser's handling of running status, interleaved real-time bytes, system-common messages, and SysEx is bounded and consistent with its stated page-facing contract. Existing restart-boundary concerns remain covered by NAT-008 and NAT-009; this pass did not independently reproduce them.

**Correction:** NAT-010 was withdrawn after confirming the FX host's internal scratch buffers include two padding samples. It is not counted among actionable findings.

**Verification limit:** Source inspection only. No builds, tests, sanitizers, Android device runs, or physical MIDI/audio-device tests were performed.


## Review pass update — DSP modules and platform audio lifecycle

**Additional files inspected on `native`:**
- `native/core/src/fx/fxhost.cpp` and `.h` (effect-plan commit, block splitting, slot execution, nap/sleep path, odd-sized final blocks)
- `native/core/src/fx/fxbank.cpp` (track/master FX host wiring, event and parameter queues, pump latency reporting)
- `native/core/src/modfx/mod_convolve.cpp`, `mod_spectral.cpp`, `mod_reverbs.cpp`, `mod_delays.cpp`, and `mod_voice.cpp` (selected DSP module families, state allocation, block processing, parameter/index handling)
- `native/core/src/modfx/modfx.h` and `util.h` (module block-size gate, fixed-buffer and typed-array contracts)
- `native/desktop/shared/audio_miniaudio.cpp`, `audio_devices.cpp`, and their public interfaces (enumeration, device open/start/close, capture callback, latency calculation, reroute/lost notifications)
- `native/android/app/src/main/cpp/live_jni.cpp` and `jni.cpp` (live startup, stream reopen, teardown, legacy test-core startup/stop)

**Result:** No additional issue met the bar for a reportable finding in this pass. The FX host normalizes absent/invalid beat-clock inputs before its sleep logic, limits MODFX calls to the documented 128-frame block contract, and splits larger FX-host calls into bounded chunks. The inspected spectral and convolution paths allocate their working storage up front and guard parameter-derived table/index selection. Desktop device enumeration and open/close state are serialized around the shared miniaudio context; output reroute notification is intentionally atomic-only, while the existing stale latency/device-identity consequence remains NAT-007. Android stream reopen parks the renderer and discards the old ring before rebuilding, with failed reopen routed through teardown. Existing Android startup exception-safety risk remains NAT-002; this pass did not establish a separate defect beyond that finding.

**Verification limit:** Source inspection only. No builds, tests, sanitizers, Android device runs, or physical audio-device reroute tests were performed. NAT-001 through NAT-009 and NAT-011 remain the actionable findings; NAT-010 remains withdrawn. Continue with remaining DSP families and host/platform edge cases before treating the audit as complete.


### NAT-011 — Tempo-locked MODFX consumers read beyond the published beat-clock length

**Locations:** `native/core/src/modfx/mod_clk.cpp:20-28, 42-46, 57-62, 73-78`; `native/core/src/fx/clkcores.cpp:62-70, 313-325`; `native/core/src/modfx/modfx.h:23, 35-37, 72-82`

`BeatClock` captures the first `ctx.block` as `n_`, allocates a zero-initialized `kBlock` array, updates only indices below `n_`, and publishes `bpn = n_` on every subsequent call. The code comment explicitly preserves the JS behavior where a first short block leaves a shorter clock array even if later audio blocks are longer. However, consumers use the later audio length `n` instead of the published clock length: `StepGateCore::process` reads `bp[i]` for all `i < n` whenever `live` is true, and `clk_spb` reads `bp[n - 1]` after checking only `bpn >= 2`. Because the native backing array is padded with zeros, this is not a native allocation-boundary overread, but it is a logical out-of-range read relative to the clock's published length. In Step Gate, the padded tail is interpreted as beat position zero and can repeatedly apply the first step's gate state instead of the JS behavior for an out-of-range/undefined clock sample. Flex and Retrigger can also derive an invalid tempo slope from the zero-padded endpoint.

This requires a module's first processed block to be shorter than a later block (per the MODFX contract, blocks may be any length up to `kBlock`). The common fixed-quantum path may not exercise it, but the wrapper and consumer contracts explicitly allow it.

**Suggested verification/fix:** Add tests that process each tempo-locked module first with a short block and then with a full 128-frame block. Preserve the published clock-length semantics: consumers should not treat samples at indices `>= bpn` as zero-valued beat positions. For Step Gate, handle the tail as the JS undefined/out-of-range case; for `clk_spb`, bound endpoint sampling to the published length or otherwise preserve the JS result when the requested endpoint is absent. Do not simply extend the clock with extrapolated beats unless that is the intended/spec-tested behavior.

**Confidence:** Confirmed source-level contract mismatch; runtime audible impact not reproduced in this review.


## Review pass update — remaining MODFX DSP families

**Additional files inspected on `native`:**
- `native/core/src/modfx/mod_cv.cpp` (CV utilities, pitch follow/track, divider, Euclidean and block-fill behavior)
- `native/core/src/modfx/mod_gen.cpp`, `bbexpr.cpp`, and `bbexpr.h` (Chaos integration, Bytebeat timing, formula parser/compiler and bytecode execution)
- `native/core/src/modfx/mod_basic.cpp`, `mod_filters.cpp`, `mod_stereo.cpp`, and `mod_misc.cpp` (basic studio effects, filters, stereo utilities, harmonizer, Blip drum, Life, Resonator and Degrade)
- `native/core/src/modfx/mod_mods.cpp` (optional Marbles/Tides wrappers and fixed-size input/output copies)
- `native/core/src/modfx/modfx.cpp`, `modfx.h`, `util.h`, and `bfutil.h` (registry, module run gate, shared buffers and numeric helpers)

**Result:** No additional issue met the bar for a reportable finding in this pass. The MODFX entry point refuses negative or over-128-frame blocks before dispatch; fixed-size full-buffer fills and copies are consistent with the documented 128-sample buffer contract. The inspected CV ring/window indices are bounded by their allocated lengths, Bytebeat's per-sample phase increment is capped, Chaos' interpolation/substep loops are bounded, and the optional Marbles/Tides wrappers constrain copies and DSP calls to their fixed input/output capacities. This is a source-review assessment only; it does not establish runtime equivalence or audible behavior.

**Verification limit:** No builds, tests, sanitizers, Android device runs, or audio-device runs were performed. NAT-011 remains a confirmed source-level clock-length contract mismatch, with runtime impact not reproduced. NAT-010 remains withdrawn. Continue with remaining host integration, concurrency and lifecycle edge cases before treating the audit as complete.


## Review pass update — C4 live chain pump service and patch lifecycle

**Native branch reviewed:** `c9a6ded5f1b5a931e180365de9068e73266e6612` (merge of PR #642).

**Additional files inspected on `native`:**
- `native/core/src/chains/cengine.cpp` (pump/remake servicing, current-patch publication, patch swaps and retired patch lifetime)
- `native/core/src/chains/clive.cpp` (live event queue, patch mailbox, audio-thread swap and control-thread service)
- `native/core/src/chains/chost.cpp` and `.h` (settle protocol, settled-node ownership, `serviceSpares()`)
- `native/core/src/chains/cmods2.cpp` (pump module creation, spare hand-off, parameter snapshot, bad-instance return and destruction)
- `native/core/src/live/live_host.cpp` (`collect()` ordering)
- `native/core/src/fx/fxpump.cpp` and `pumpfx.h` (process-wide pump gate and staged instance API)
- `native/tests/test_live_chains_pump.cpp`, `test_chains_threads.cpp`, and `test_chains_alloc.cpp` (focused lifecycle, concurrent service and audio-allocation coverage)

**Result:** No additional issue met the bar for a reportable finding in this pass. The C4 service path runs after `LiveHost::collect()` has popped and settled returned chain plans; `ChainsHost::serviceSpares()` then services only its settled control-side nodes and each engine's atomically published current patch. A patch swapped out concurrently remains owned by its unsettled/returned plan until the control thread frees it, so the service traversal does not intentionally walk a freed patch. Pump instance creation/destruction is routed through the process-wide `CtlGate`; the audio path uses the non-waiting `PumpGate` and hands failed handles back for control-thread cleanup. The inspected focused tests cover repeated pump failure/spare replacement, structural patch publication during servicing, two-thread live operation, and audio-path allocator calls. These are coverage observations from source; they are not tests run by this review.

**Verification limit:** Source inspection only. No builds, tests, sanitizers, or device runs were performed. NAT-001 through NAT-009 and NAT-011 remain the actionable findings; NAT-010 remains withdrawn. Continue with the remaining live host integration, render/voice paths, and lifecycle edge cases before treating the audit as complete.


## Review pass update — live voice pool and offline render lifecycle

**Additional files inspected on `native`:**
- `native/core/src/engine/live_pool.cpp` (pad/node construction, note and modulation scheduling, queue pressure, stop/kill behavior, idle skip/wake, fast-forward and render mixing)
- `native/core/src/render/players.cpp` (sampler / SoundFont / live-engine routing, mono/poly takeover and cross-pool polyphony cap)
- `native/core/src/render/render.cpp` (song dispatch, chains/effects setup, stem routing, quantum scheduling and end-of-song release)
- `native/core/src/render/render_api.cpp` (render-handle construction, pad/variation/SoundFont/live-pad setup, length estimation, read/drain and destruction)

**Result:** No additional issue met the bar for a reportable finding in this pass. The live pool builds replacement pad nodes before publishing them, keeps node ownership in pad slots, and bounds note scheduling with explicit queue/drop and forced-off policies. The idle-skip path advances the shell and core clocks on wake and has focused bit-for-bit parity coverage in the existing test suite. Player routing and cross-pool polyphony accounting are explicit across sampler, SoundFont and live voices. The render API rejects post-start pad mutation, applies input validation and size limits before replacing pad/variation data, and contains exceptions at the C ABI boundaries. These are source-review observations; this review did not execute the tests.

**Verification limit:** Source inspection only. No builds, tests, sanitizers, or device runs were performed. NAT-001 through NAT-009 and NAT-011 remain the actionable findings; NAT-010 remains withdrawn. Continue with the remaining native voice-core, SoundFont, MIDI scheduling, and public API edge cases before treating the audit as complete.


## Review pass update — SoundFont decode/render, MIDI scheduling, and sampler voice pools

**Additional files inspected on `native`:**
- `native/core/src/sf/sf_parse.cpp` (SF2/SF3 table parsing, zone merging, generator/modulator bounds, parse-work and allocation budgets)
- `native/core/src/sf/sf_decode.cpp` (Ogg/Vorbis scanning and decode, frame/work/byte budgets, alias-stream cache, resampling, fallback PCM and decoder lifetime)
- `native/core/src/sf/sf_voice.cpp`, `sf_render.cpp`, and `sf_live.cpp` (zone selection, modulators, preset rendering, live voice allocation, sample bounds, loops, envelopes, filters and pool lifecycle)
- `native/core/src/midi/midisched.cpp` and `.h` (time-ordered outbox, SPSC output, note ownership, ring pressure, STOP/CLEAR reconciliation, clock, held notes, ARP returns, echo, glide, LFO and live-key paths)
- `native/core/src/midi/midi_api.cpp` (C API validation, command/retire rings, song lifetime, control/audio thread boundary and stats publication)
- `native/core/src/voice/voice.cpp` (sampler voice allocation, event scheduling, reader bounds, automation and stop/release behavior)
- Existing focused coverage in `native/tests/test_sf.cpp`, `test_midi_sched.cpp`, `test_midi_api.cpp`, `test_voice.cpp`, and the SF/MIDI golden fixtures.

**Result:** No additional issue met the bar for a reportable finding in this pass. The SoundFont path uses bounded table/work accounting, validates decoded PCM before it reaches voice state, limits zone selection and sample indexing, and guards Vorbis decoder lifetime across allocation failures. Live SoundFont and sampler pools use fixed-capacity voice storage and bounded automation/event structures. MIDI scheduling uses fixed-capacity queues, preserves message ordering by frame and creation order, accounts for note ownership across tracks, and has explicit recovery/diagnostic handling for ring saturation and STOP/CLEAR. The C API separates control-thread ownership from audio-thread use through command and retire rings and rejects malformed public inputs. Existing tests and golden fixtures exercise decoder budgets/aliasing/resampling, voice behavior, MIDI ledger parity, queue pressure and API lifecycle. This is source inspection and test-coverage review only; the tests were not executed.

**Verification limit:** No builds, tests, fuzzers, sanitizers, or device runs were performed. NAT-001 through NAT-009 and NAT-011 remain the actionable findings; NAT-010 remains withdrawn. Remaining work is a final cross-component pass over native host integration, public API contracts and the previously recorded findings against the current branch before calling the review complete.


## NAT-012 — Host pad/variation/chop bridges allocate and copy caller-sized buffers before core limits and budget checks

**Locations:**
- Android: `native/android/app/src/main/cpp/live_jni.cpp:919-943` (`nativePadTake`, `nativeVarSet`)
- Android chop path: `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt:194-200` (materializes the full JSON `slices` array as a `DoubleArray`, while clamping `n` to 2..64); `LiveBridge.kt:110` forwards it; `native/android/app/src/main/cpp/live_jni.cpp:1057-1067` copies the full array into a native vector before passing at most `nSlices` points to the core
- Desktop: `native/desktop/shared/live_host.cpp:235-256` (`LiveHost::padTake`, `LiveHost::varSet`)
- Core checks occur later: `native/core/src/live/live_host.cpp:278-284, 300-326`

**Issue:** The platform bridge allocates a temporary native buffer and copies the entire caller-provided payload before the core validates the maximum frame count, per-pad byte ceiling, and remaining host pad-memory budget. Android `nativePadTake` checks only that the Java byte arrays contain `frames * 4` bytes, then calls `thunder_live_alloc(frames * channels)` and copies the data. Android `nativeVarSet` constructs a `vector<float>(frames)` and copies before calling the core. The desktop wrappers follow the same ordering: `padTake` allocates and copies before `LiveHost::padTake`; `varSet` allocates and copies before `LiveHost::varSet`.

The core eventually rejects an over-limit pad (`THUNDER_LIVE_MAX_PAD_FRAMES`, per-pad bytes, or aggregate `max_pad_bytes`) and rejects an over-limit variation / aggregate budget. That prevents the oversized buffer from being adopted, but it does not prevent the bridge's temporary allocation and copy. At the documented maximum frame count, a mono pad staging buffer can be around 1 GiB and stereo around 2 GiB before the configured host budget is consulted; variation staging can likewise allocate a very large vector before the core's frame and budget checks. The Android chop path has the same ordering defect in a more wasteful form: Kotlin first materializes every page-supplied slice point, JNI copies the entire array into another vector, and only then truncates the values passed to the core to the clamped `nSlices` value (at most 64). Thus a large `slices` array can consume memory proportional to its full length twice even though all but at most 64 points are discarded. A sufficiently large but structurally valid Java array / desktop payload can therefore cause severe transient memory pressure or process OOM even though the core will subsequently refuse it or use only a small prefix.

**Suggested verification/fix:** Add bridge-level preflight before allocation/copy: validate `frames <= THUNDER_LIVE_MAX_PAD_FRAMES`, check the one-pad byte ceiling including channel count, and reject sizes that cannot fit the host's remaining pad budget. For variations, validate frame and per-pad limits before constructing the temporary vector, and account for the existing pad and staged variations. If the bridge cannot reliably query remaining budget, add a core preflight/size-reservation API or stage through a bounded ownership path rather than duplicating untrusted input first. Add Android and desktop tests using oversized frame counts and payloads that exceed the configured aggregate budget; assert rejection occurs without a large allocation or copy.

**Confidence:** Confirmed source-level ordering and resource-amplification issue. Runtime OOM was not reproduced; no builds or tests were run in this review.


## NAT-013 — Pad upload leaks the raw sample block if shared-holder allocation fails

**Locations:**
- Android: `native/android/app/src/main/cpp/live_jni.cpp:920-923`
- Desktop: `native/desktop/shared/live_host.cpp:244-247`
- Holder: `native/android/app/src/main/cpp/pad_block.h:8-16`

**Issue:** Both platform upload paths first obtain a raw `float*` from `thunder_live_alloc()`, then call `std::make_shared<tpa::PadBlock>(b)`. The raw block is only released by `PadBlock::~PadBlock()`, but that destructor can own it only after `make_shared` successfully allocates and constructs the holder. If the shared control-block/object allocation throws (most notably `std::bad_alloc` under memory pressure), no RAII owner exists yet and the already-allocated sample block is leaked. In the Android JNI entry point the exception also has no local boundary; in the desktop call it can escape the host method. This is distinct from NAT-012: NAT-012 concerns allocating/copying too much input before core validation, while this is an ownership leak on failure to establish the intended owner.

The stress test exercises the holder after it has been successfully constructed, but does not inject failure between `thunder_live_alloc` and `make_shared`.

**Suggested verification/fix:** Establish ownership before the fallible raw-buffer allocation (for example, construct a `PadBlock` with a null pointer, then allocate and assign its pointer), or keep the raw block in a local RAII owner with a deleter until the shared holder has been constructed successfully. Add an allocation-failure test at the holder-construction boundary and assert that the sample block is freed exactly once. Keep the JNI boundary's exception behavior explicit rather than allowing allocation exceptions to cross it.

**Confidence:** Confirmed source-level ownership gap. The allocation-failure path was not fault-injected; no builds or tests were run in this review.


## NAT-014 — Desktop MIDI startup can leave a partially attached engine and reader after thread creation fails

**Locations:**
- native/desktop/shared/midi_manager.cpp:27-39 (MidiManager::engineAttach, engineStarted)
- native/desktop/shared/live_host.cpp:52-76 (LiveHost::start)
- native/desktop/shared/live_host.cpp:85-106 (teardownLocked early return and MIDI detach)
- native/desktop/shared/midi_manager.cpp:47-61 (engineStopping, engineDetached)

**Issue:** engineAttach() starts the external MIDI host and stores a shared pointer to the new LiveEngine in MidiManager::eng_. engineStarted() then sets the control runner, sets readerRun_ = true, starts the MIDI reader thread, and subsequently constructs the scan thread. If construction of the scan thread throws (for example, std::system_error when the process cannot create another thread), the reader is already running and MidiManager still owns the engine. The exception propagates out of LiveHost::start(), which has no local rollback boundary around this sequence. At that point LiveHost::eng_ and out_ have not yet been assigned; its normal teardownLocked() therefore takes the early return for no published engine and no output, and does not call engineStopping() / engineDetached(). The MIDI reader and external MIDI host can consequently remain attached to an engine whose desktop host start was reported as failed. If reader-thread construction itself throws, readerRun_ has already been set true and the external MIDI attachment is still active, though no reader was created.

This is a low-frequency resource-exhaustion path, not a normal startup failure. It is separate from NAT-002, which concerns Android miniaudio device cleanup, and NAT-006, which concerns exceptions escaping Android worker-thread entry points.

**Suggested verification/fix:** Make engineStarted() transactional: create all required threads with rollback on any failure, reset readerRun_, join any thread already started, clear the control runner / engine reference as appropriate, and stop the external MIDI host. Also give LiveHost::start() a single rollback path covering MIDI attach/start, engine threads, and output ownership. Fault-inject failure on scan-thread creation after the reader has started and assert that no MIDI worker, sender, or engine reference remains.

**Confidence:** Confirmed source-level partial-startup ownership gap. The thread-creation failure was not fault-injected; no builds or tests were run in this review.


## Review pass update — desktop host startup, bridge dispatch, and MIDI lifecycle

**Additional files inspected on the current native head (337a8c01c80c37ad3e910acfc9ae281be9093027):**
- native/desktop/shared/live_host.cpp/.h (audio callback publication, start/teardown order, shared engine lifetime, pad/variation staging)
- native/desktop/shared/audio_miniaudio.cpp (output/input open, start, close, notification and reroute behavior)
- native/desktop/shared/bridge_session.cpp and bridge_translator.cpp (message queue, worker dispatch, exception handling, input validation and translation)
- native/desktop/shared/midi_manager.cpp and midi_rx.h (engine attach/start/stop/detach, scan and reader threads, callback ring ownership)
- native/android/app/src/main/cpp/live_engine.cpp/.h (control task timeout semantics, poller/renderer thread boundaries and shutdown)

**Result:** NAT-014 is the additional reportable issue from this pass. Other inspected callback and teardown paths retain their documented ordering: the output is closed before the engine threads are joined, and the output object remains alive while the poller can read it. The audio callback acquires the published engine pointer and performs no host locking; the host closes the stream before clearing the pointer. The bridge worker catches exceptions around individual message dispatch, but that does not provide rollback for the partially completed MIDI startup sequence described by NAT-014.

**Verification limit:** Source inspection only. No thread-creation fault injection, builds, tests, sanitizers, or device runs were performed. The audit remains incomplete; all retained findings require independent verification and prioritisation.


## NAT-015 — Desktop MIDI scan and reader workers can terminate the process on uncaught exceptions

**Locations:**
- `native/desktop/shared/midi_manager.cpp:27-39` (direct `std::thread` entry points)
- `native/desktop/shared/midi_manager.cpp:129-174` (`rescan`, port/container and backend operations)
- `native/desktop/shared/midi_manager.cpp:176-185` (`scanMain`)
- `native/desktop/shared/midi_manager.cpp:188-216` (`readerMain`)

**Issue:** `engineStarted()` launches `readerMain()` directly as a `std::thread` entry point, and the manager launches `scanMain()` directly when the scan worker is first needed. Neither loop has an exception boundary. Both execute operations that can throw: the scan path builds and grows vectors/maps, creates `shared_ptr<InPort>` and ring storage, invokes backend enumeration/open/close methods, constructs JSON for publication, and calls host/device-list operations. The reader copies the current port vector and constructs MIDI event JSON before pushing events. A `std::bad_alloc` or an exception from a backend/host callback escaping either thread entry function invokes `std::terminate`, taking down the desktop process rather than reporting a recoverable MIDI-service failure. This is distinct from NAT-005 (the capture drain worker), NAT-006 (Android LiveEngine workers), and NAT-014 (partial startup rollback when thread creation itself fails): NAT-015 concerns exceptions during the lifetime of already-running desktop MIDI workers.

**Suggested verification/fix:** Add catch-all boundaries at each worker entry and define worker-specific failure handling. The scan worker should preserve a usable last-known port state, record/report a scan failure, and continue or retry according to policy; the reader should stop forwarding after a terminal failure and notify the host without allowing an exception to escape. Avoid silently swallowing failures that leave the MIDI service appearing healthy. Add injectable backend/allocation failures in both workers and assert the process remains alive and shutdown can join the workers cleanly.

**Confidence:** Confirmed source-level exception-boundary gap. No allocation/backend exception was injected; no builds or tests were run in this review.


## Review pass update — Android engine-slot synchronization and desktop MIDI worker boundaries

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/engine_slot.h` and `live_jni.cpp` (JNI engine acquisition, lifecycle replacement, ownership across calls)
- `native/core/src/live/live_api.cpp` and `native/core/include/thunder/live.h` (public C ABI handle checks, exception translation, process/control contracts)
- `native/desktop/shared/midi_manager.cpp/.h` and `midi_rx.h` (scan/reader workers, ring/parser ownership, backend calls and shutdown)
- `native/core/src/live/live_host.cpp` (pad/variation validation and budget checks)

**Result:** NAT-015 is the additional reportable issue from this pass. The suspected JNI shared-engine race was not retained: Android routes engine access through `tpa::Slot`, whose `get()` returns a shared ownership copy under the same mutex used by `set()` and `take()`. The public live C API's control wrappers contain exceptions when exceptions are enabled, and its documented destroy contract explicitly excludes concurrent in-flight calls. Existing Android and desktop MIDI restart-boundary issues remain NAT-008 and NAT-009; this pass did not establish a separate defect beyond those findings.

**Verification limit:** Source inspection only. No fault injection, builds, tests, sanitizers, or device runs were performed. The report now has 14 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-015); NAT-010 remains withdrawn. The audit is still an interim handoff, not a completed audit.


## NAT-016 — Android MIDI input reader can terminate the process on uncaught exceptions

**Locations:**
- `native/android/app/src/main/cpp/midi_jni.cpp:74-89` (`inLoop`, direct reader-thread entry function)
- `native/android/app/src/main/cpp/midi_jni.cpp:63-64, 78-86` (parser feed and sink callback)
- `native/android/app/src/main/cpp/live_jni.cpp:90-96` (`midiInSink` event construction and forwarding)

**Issue:** `midiInStart()` launches `inLoop` directly as a `std::thread` entry point. The loop polls each AMidi output port, feeds received data to `MidiInParser`, and invokes `inEmit`. The sink then obtains the current engine and constructs MIDI event JSON via `midiInJson` before forwarding it through `LiveEngine::pushEvent`. This path can perform allocating operations (including string construction); neither `inLoop` nor the callback path establishes an exception boundary. If an allocation failure or another C++ exception escapes the reader thread, the C++ thread-entry contract calls `std::terminate`, terminating the Android process. This is separate from NAT-006, which covers the LiveEngine control, poller, and renderer workers, and NAT-015, which covers the desktop MIDI scan and reader workers.

**Suggested verification/fix:** Add a catch-all boundary at the Android MIDI reader thread entry and define a visible failure policy: stop accepting input for that generation, report the reader failure to the host, and ensure stop/restart can join or retire the failed worker safely. Avoid silently continuing with a partially advanced parser or claiming MIDI input is healthy. Add injectable failures in event construction / sink forwarding and assert the process remains alive and a subsequent reader generation can start cleanly.

**Confidence:** Confirmed source-level exception-boundary gap. No allocation/backend exception was injected; no Android build, test, sanitizer, emulator, or device run was performed.


## Review pass update — Android MIDI input worker exception boundary

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/midi_jni.cpp` (AMidi input-port ownership, reader generation, polling loop, parser and sink callback)
- `native/android/app/src/main/cpp/live_jni.cpp` (MIDI sink event construction and engine forwarding)
- `native/desktop/shared/bridge_session.cpp` and `native/desktop/shared/midi_manager.cpp` (desktop dispatch and MIDI worker comparison)

**Result:** NAT-016 is the additional reportable issue from this pass. The Android AMidi input reader invokes the parser and engine sink from its direct thread entry point; the event construction path can allocate, and there is no exception boundary before returning through the thread function. The desktop bridge's per-message `std::exception` catch does not protect this independent Android worker.

**Verification limit:** Source inspection only. No builds, tests, fault injection, sanitizers, emulator, or device runs were performed. The report now has 15 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-016); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit.


## NAT-017 — Android MIDI attach can leak opened AMidi ports if ownership allocation fails

**Locations:**
- `native/android/app/src/main/cpp/midi_jni.cpp:151-155` (`nativeAttach`: `AMidiInputPort_open` followed by `std::make_shared<AmidiPort>`)
- `native/android/app/src/main/cpp/midi_jni.cpp:174-177` (`nativeAttachIn`: `AMidiOutputPort_open` followed by `new InPort`)

**Issue:** Both JNI attach paths acquire a raw AMidi port handle before establishing the RAII object that closes it. In `nativeAttach`, a successful `AMidiInputPort_open` is followed by `std::make_shared<AmidiPort>(d, p, ...)`; if the shared allocation fails, the `AmidiPort` constructor/destructor never takes responsibility for `p`, so the raw port remains open. In `nativeAttachIn`, a successful `AMidiOutputPort_open` is followed by `new InPort`; if that allocation fails, no `InPort` owns the raw handle and it is likewise leaked. These failures can occur under memory pressure. The JNI methods also have no local C++ exception boundary, so the allocation exception can escape the native entry point rather than returning a controlled attach failure. This is distinct from NAT-013, which concerns the raw sample block allocated before its shared pad holder, and NAT-016, which concerns exceptions escaping the long-lived MIDI input reader thread.

**Suggested verification/fix:** Immediately wrap each successful AMidi port handle in a local RAII guard with the appropriate close function, then transfer it into `AmidiPort` / `InPort` only after owner construction succeeds. Add allocation-failure injection between open and owner construction and assert each opened port is closed exactly once. Add JNI-boundary exception translation so allocation failures produce a defined Java-visible error and do not leave partially attached tokens/ports behind.

**Confidence:** Confirmed source-level ownership gap. The allocation-failure paths were not fault-injected; no Android build, test, sanitizer, emulator, or device run was performed.


## Review pass update — Android AMidi attach ownership

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/midi_jni.cpp` (AMidi input/output port open, wrapper construction, token-table insertion, detach)
- `native/android/app/src/main/cpp/midi_out.cpp` and `.h` (PortTable ownership transfer, shared PortIo lifetime, detach and sender references)

**Result:** NAT-017 is the additional reportable issue from this pass. Both attach directions open a raw AMidi port before allocating the RAII wrapper responsible for closing it. The normal PortTable/shared-pointer path correctly keeps a port alive while the sender is using it and destroys replaced entries outside the table lock; the gap is specifically the earlier raw-handle-to-owner transition if allocation fails.

**Verification limit:** Source inspection only. No allocation fault injection, Android build, tests, sanitizers, emulator, or physical MIDI-device run was performed. The report now has 16 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-017); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit.

## Review pass update — master processing, latency compensation, and metering

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/core/src/master/master.cpp` and `.h` (suppressor FFT/window state, compressor detector and envelope, limiter look-ahead/deque, true-peak interpolation, loudness windows, silence shortcut, meter queue)
- `native/core/src/master/chain.cpp` and `.h`, plus `master/eq.cpp` (song-setting normalization, EQ coefficient construction, mastering/safety-limiter selection, low-latency mode and latency reporting)
- `native/core/src/mix/pdc.cpp` and `.h` (bus-arrival recursion, per-track and feed delays, clock delays, mode transitions)
- `native/core/src/mix/mix.cpp` (bus plan, strip/feed routing, delay/clock lanes and master-hook placement)
- `native/core/src/meter/meter.cpp` and `.h` (fixed-window peak/RMS accumulation, event queue and publication pacing)
- Focused coverage in `native/tests/test_master.cpp`, `test_pdc.cpp`, and `test_meter.cpp`

**Result:** No additional issue met the bar for a reportable finding in this pass. The mastering processor's working buffers and limiter look-ahead storage are constructed up front; configuration changes update fixed storage without allocating, and processing is split into bounded 128-frame quanta. The limiter's monotonic minimum queue and delay/box windows remain bounded by the configured look-ahead capacity. Mastering and safety-limiter activation are mutually exclusive where the mastering limiter replaces the safety limiter; the EQ contributes no look-ahead latency. The live master hook runs after the master-volume lane and before the output fader, while the host's latency reporting includes the active mastering/safety stages. PDC's per-track pump latency plan remains separate from master-chain latency, and the inspected mixer applies its direct/feed/clock delays at the documented routing points. Meter accumulation uses fixed rings and a bounded event queue; the queue is consumed on the same audio thread as documented. Existing focused tests compare the master processor against worklet-generated cases and cover PDC reference plans and meter windows/queue behavior. These are source and test-coverage observations only.

**Verification limit:** No builds, tests, sanitizers, fuzzers, or device runs were performed. NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-017 remain the retained findings; NAT-010 remains withdrawn. The audit remains in progress pending further cross-component review and independent verification of the findings.

## Review pass update — MIDI scheduler, transport, and live-host integration

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/core/src/midi/midisched.cpp/.h` (pending-message ordering, frame conversion, note ownership, held-note/ARP return bookkeeping, bend/CC/LFO/echo generation, tempo anchors, MIDI clock, start/stop/release, cable and port transitions, live key/raw input)
- `native/core/src/midi/midi_api.cpp` and `native/core/include/thunder/midi.h` (C API argument validation, command/retire rings, song snapshot lifetime, control/audio ownership)
- Focused tests in `native/tests/test_midi_sched.cpp`, `native/tests/test_live_midi.cpp`, and `native/tests/test_live_transport.cpp`

**Result:** No additional issue met the bar for a reportable finding in this pass. The inspected scheduler keeps its audio-thread storage preallocated and bounds its pending, held-note, echo, glide, LFO-trigger, and tempo-anchor collections. MIDI command entry points validate public arguments before commands reach the scheduler; note and transport paths have focused tests for shared-channel ownership, retriggers, STOP/CLEAR behavior, clock stalls and phase, cadence independence, start/stop ordering, and live-host transport state transitions. The scheduler's bounded queue overflow paths expose counters/flags rather than allocating. This is a static source and test-coverage assessment only.

**Verification limit:** No builds, tests, sanitizers, fuzzers, MIDI loopback, or device runs were performed. NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-017 remain the retained findings; NAT-010 remains withdrawn. The audit remains in progress.

## Review pass update — sampler voices, sample layers, and live-pool integration

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/core/src/voice/voice.cpp/.h` (voice admission, track/poly/choke ownership, stop/release semantics, sample reader, reverse/shaping reader, render fast path, per-voice buffer epoch tracking)
- `native/core/src/engine/layer_sample.cpp`, `layer_vint.cpp`, `layer_pwm.cpp`, `layer_grains.cpp`, `layer_u23.cpp`, and `layers.h` (sample interpolation, reverse and loop modes, vintage resampling, PWM/grain readers, sample-bank attachment)
- `native/core/src/engine/live_pool.cpp/.h` and `native/core/src/render/players.cpp/.h` (live-node ownership, note takeover/polyVox, bounded timelines, render-ahead, idle skip/wake, routing and shared track voice-list behavior)
- `native/core/src/engine/engine.cpp` (engine layer validation, render bounds, FX tail sizing and output capacity checks)
- Focused coverage in `native/tests/test_voice.cpp`, `test_engine_u23.cpp`, `test_live_pool.cpp`, `test_live_pads_epoch.cpp`, `test_live_pads.cpp`, and `test_live_chains_threads.cpp`

**Result:** No additional issue met the bar for a reportable finding in this pass. The sampler pool preallocates voice slots and shaping rings; its render path does not allocate, and the pad-buffer epoch mechanism retains both sounding and booked voices' source buffers until the control-side collector can safely release them. Sample-backed engine layers use caller-owned sample storage, while the vintage layer's resampled copy is made during engine-voice construction; the layer dispatcher explicitly silences sample/grain layers without usable sample data. The engine render entry checks supported layer types and computes a capacity bound before writing output, including the inspected pitch-effect tails. Live-pool node construction/replacement is a control-side operation; the Players/live-host integration documents pool adoption between quanta only after the prior pool has no active voices. The focused tests cover sample-layer golden parity, sampler timing and ownership, pad replacement with active/booked voices, and threaded live-host plan publication. These are source and test-coverage observations only.

**Verification limit:** No builds, tests, sanitizers, fuzzers, or device runs were performed. NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-017 remain the retained findings; NAT-010 remains withdrawn. The audit remains in progress; this pass does not constitute independent runtime verification of the findings or a complete audit of all engine/platform paths.

## Review pass update — remaining engine DSP and host integration

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- Engine voice JSON loading and render contracts: `native/core/src/engine/engine_json.cpp/.h`, `engine.cpp/.h`, and `layers.h` (fixed layer/effect cardinalities, type admission, render bound, caller buffer capacity, offline effect allocation/error handling)
- Remaining synthesis implementations: `bass_core.cpp`, `padfx.cpp`, `pumpsynth.cpp`, `layer_pe.cpp/.h`, `layer_fm.cpp`, `layer_formant.cpp`, `layer_karplus.cpp`, `layer_wavetable.cpp`, `layer_chip.cpp`, `layer_pd.cpp`, and XENG breath/wind/strings/live paths
- XENG shared resource helpers: `xeng_util.h` (bounded delay-line sizes, render lengths, per-thread scratch arena and FFT twiddle cache)
- Host integration: `native/core/src/live/live_host.h/.cpp`, `native/desktop/shared/live_host.h/.cpp`, `native/android/app/src/main/cpp/live_engine.cpp` and `engine_slot.h`, plus chains live-host code
- Existing stress/fuzz/golden coverage inspected: `test_engine_xeng_fuzz.cpp`, `test_engine_xeng2_fuzz.cpp`, `test_engine_xeng3_fuzz.cpp`, `test_engine_u25_fuzz.cpp`, `test_engine_u26_fuzz.cpp`, `test_padfx_oom.cpp`, `test_live_engines.cpp`, and related engine golden fixtures

**Result:** No additional issue met the bar for a reportable finding in this pass. The engine JSON loader refuses layer/effect arrays beyond the fixed voice capacities; the render API checks the computed output bound against caller capacity before writing, and the offline pad-effect path converts allocation failure into an explicit status. The inspected XENG helpers impose representable render and delay-line bounds and use per-thread scratch storage; the associated fuzz harnesses exercise extreme, non-finite, and combined parameter cases with guard samples around output buffers. The Plaits/Elements workspace is thread-local and has an explicit prepare/readiness contract; the live host's audio-thread preparation requirement is documented, and the inspected live host / desktop / Android lifecycle code maintains separate control, callback, poller and renderer roles with explicit shutdown ordering and shared engine-slot ownership. The chains live runner uses bounded event/patch storage and reserves queue capacity for state-changing events. Existing tests include allocator-failure sweeps for pad FX, live-engine parity and swap behavior, and threaded live-host plan publication. These are source and test-design observations only; they do not establish that the tests pass on this checkout.

**Verification limit:** No builds, tests, sanitizers, fuzzers, emulators, or device runs were performed. NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-017 remain the 16 retained findings; NAT-010 remains withdrawn. This remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-018 — Desktop bridge event-pump and device-watcher threads lack exception boundaries

**Locations:**
- `native/desktop/shared/bridge_session.cpp:269, 279` (direct thread launches for `devWatch` and `pump`)
- `native/desktop/shared/bridge_session.cpp:282-300` (`pump`: event draining and output-string construction)
- `native/desktop/shared/bridge_session.cpp:464-514` (`devWatch`: device enumeration, JSON construction, and rebuild-queue publication)

**Issue:** The desktop bridge starts its event-pump and device-watcher as independent `std::thread` entry functions. Neither `pump()` nor `devWatch()` has a top-level exception boundary. Both perform operations that can throw: the pump drains and transforms event strings and invokes the host emit callback; the watcher enumerates devices, builds device-list JSON, and posts rebuild/fallback messages. An allocation failure or exception from an injected device/host callback can therefore escape either thread entry function. Under the C++ thread contract, an exception escaping a `std::thread` entry function invokes `std::terminate`, terminating the desktop process. The message worker's `run()` has a `std::exception` catch, but that does not protect these two separate threads.

This is distinct from NAT-015, which concerns the desktop MIDI scan and reader workers, and NAT-005/006/016, which concern capture and Android workers. It also does not imply that ordinary device enumeration or event pumping currently fails; the gap is the absence of a failure boundary if one of those operations throws.

**Suggested verification/fix:** Add catch-all boundaries at both thread entry points and define visible failure behavior. A pump failure should be surfaced as a terminal bridge/event-delivery failure rather than silently leaving the page apparently connected; a device-watcher failure should report the failed watch and either retry safely or disable watching while preserving the live audio stream. Add injectable allocation/host-enumerator/emit failures and assert the process remains alive and shutdown can join both workers.

**Confidence:** Confirmed source-level exception-boundary gap. No exception was injected; no build, test, sanitizer, or physical-device run was performed.


## Review pass update — desktop bridge and audio-service lifecycle

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/audio_miniaudio.cpp` (device enumeration/cache, WASAPI and CoreAudio latency, output and input open/start/close, notification callbacks)
- `native/desktop/shared/audio_devices.cpp` (endpoint pairing, device selection/fallback, open-request validation, persisted audio settings)
- `native/desktop/shared/bridge_session.cpp/.h` (message queue and dispatch, event pump, device watcher, output rebuild, input/take operations, shutdown/timeout contract)
- `native/desktop/shared/midi_manager.cpp` (engine attach/start/stop, port rescan, MIDI input reader and backend lifecycle)
- `native/desktop/shared/live_host.cpp` (audio callback, output startup, engine publication, teardown ordering, song/kit publication)

**Result:** NAT-018 is the additional reportable issue from this pass. The inspected output/input callbacks remain deliberately small and use atomics for notification state; device enumeration and settings operations stay off the audio callback. The bridge message worker has a `std::exception` boundary around message execution, and the shutdown timeout contract explicitly requires the caller to leave the process without destroying the session/host if the worker has not finished. That protection does not extend to the independently launched event-pump and device-watcher threads, which can allocate and invoke host callbacks without their own exception boundaries. The reviewed MIDI reader/scan exception gap remains NAT-015; this pass did not identify a duplicate MIDI finding.

**Verification limit:** Source inspection only. No builds, tests, fault injection, sanitizers, audio hardware, or MIDI-device runs were performed. The report now has 17 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-018); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-019 — PutStore converts untrusted JSON numbers to integers before range validation

**Locations:**
- `native/desktop/shared/put_store.cpp:18-21` (`PutStore::header`, numeric header-field conversions)
- `native/core/src/rt/json.cpp:82-91` (`toDouble` / `parseNumber`, including out-of-range exponent handling)
- `native/desktop/tests/test_put_store.cpp` (ordinary malformed/range cases; no oversized numeric-header regression case)

**Issue:** `PutStore::header()` reads page-supplied JSON numeric fields and immediately casts them to `int` / `int64_t` (`pid`, `id`, `c`, `o`, `n`, `ch`, and `frames`) before checking whether those values are representable. The shared JSON parser accepts syntactically valid exponent-form numbers and its `toDouble()` comment explicitly states that out-of-range values are retained as the corresponding infinity/zero result. For a finite value such as `1e30`, conversion to one of these integer types is outside the representable range; under the C++ floating-to-integer conversion rules, that conversion has undefined behavior. The later checks in `chunk()` cannot make the earlier conversion safe because it has already occurred in `header()`. This is reachable through the desktop bridge's page-controlled `put.header` message.

**Suggested verification/fix:** Validate each field as a finite number and check its exact target-type range before conversion; require integral values for integer fields; reject the header without replacing a valid in-flight header when any field is malformed. Add tests using large positive/negative exponents and boundary values for every integer field, and run them under UBSan.

**Confidence:** Confirmed source-level input-validation/undefined-conversion gap, conditional on an out-of-range numeric header field. No malformed-exponent test, UBSan run, or runtime reproduction was performed.


## Review pass update — desktop binary transfer, recovery, and bridge translation

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/put_store.cpp/.h` (put header parsing, transfer allocation/budget, chunk ranges, completion, replacement and expiry)
- `native/desktop/tests/test_put_store.cpp` (mono/stereo transfer, incomplete and malformed chunks, budget, expiry, replacement, overlapping and out-of-order ranges)
- `native/core/src/rt/json.cpp` (JSON number grammar and conversion, document allocation, node/slot/character bounds)
- `native/desktop/shared/recovery_store.cpp/.h` (temporary-file writes, sidecar-last publication, error handling and recovery reads)
- `native/desktop/shared/bridge_translator.cpp` (message type extraction, numeric conversion helpers, argument validation and bridge operation translation)
- `native/desktop/shared/input_capture.cpp` (capture callback, ring drain, take state, timing and take publication; previously reported capture issues remain NAT-001 and NAT-004/005)

**Result:** NAT-019 is the additional reportable issue from this pass. The bridge translator's own `toInt` / `toI64` helpers explicitly clamp out-of-range values before casting, but `PutStore::header()` does not use equivalent guarded conversions for its numeric fields. The transfer store otherwise bounds channel count, frame count, sample rate, total held bytes and chunk extents after the header values have been converted; its range-map tests cover incomplete, overlapping and out-of-order chunks. The recovery store wraps filesystem operations in catch-all boundaries and publishes its metadata sidecar last, so this pass did not identify a separate recovery-store issue.

**Verification limit:** Source inspection only. No builds, tests, malformed-input execution, fuzzing, sanitizers, or device runs were performed. The report now has 18 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-019); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-020 — Android kit.load ignores renderPads() failure and can publish an empty kit

**Locations:**
- `native/android/app/src/main/cpp/live_jni.cpp:843-862` (`nativeKitLoad`: parses the kit JSON, ignores the `renderPads()` return value, then computes the slots to retain/remove)
- `native/android/app/src/main/cpp/live_jni.cpp:863-882` (publishes the resulting pad set, clears live-pad slots not present in the set, and stores the supplied kit as the current kit)
- `native/android/app/src/main/cpp/pad_filler.h` (`renderPads` contract: false means the kit is unreadable)
- `native/android/app/src/main/cpp/pad_filler.cpp` (`renderPads`: returns false when JSON parsing fails, the root is not an object, or `voices` is not an array)

**Issue:** `nativeKitLoad()` first checks only that `kitText` is syntactically valid JSON. It then calls `tpa::renderPads(...)` but discards its boolean result. The renderer explicitly returns false when the parsed root is not an object or its `voices` member is not an array. For a syntactically valid but structurally invalid kit (for example, an object with no `voices` member), the untouched `PadSet` remains empty. The loader consequently computes every previously loaded slot as gone, queues `thunder_live_pad_set(..., frames=0, ...)` for those slots, publishes the empty pad set, and calls `applyLivePads()` with an empty live-pad list (which clears all live-pad slots). It also stores the invalid kit text/document and returns success if the host operations succeed. This makes a malformed or incompatible `kit.load` destructive rather than a refusal, unlike `nativeLoadProject()`, which checks the same renderer's return value and rejects an unreadable kit.

**Suggested verification/fix:** Check `renderPads()` and return an error before calculating `goneP`, publishing pads, clearing live engines, or replacing `g.kitText/g.kitDoc`. Add Android/JVM-independent tests for syntactically valid JSON with a missing `voices` member, a non-array `voices`, and a non-object root; verify that a failed load leaves the previously published pads and live-pad state unchanged.

**Confidence:** Confirmed source-level destructive failure path. The exact host API effects follow from the inspected calls; no Android runtime reproduction or regression test was run.


## Review pass update — Android live kit publication and pad ownership

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/live_jni.cpp` (engine start/stop/reopen, project/song/kit load, pad take/remove/publish, live FX and JNI argument transfer)
- `native/android/app/src/main/cpp/live_engine.cpp/.h` (control, poller and render-ahead threads; command timeout and shutdown behavior)
- `native/android/app/src/main/cpp/pad_filler.cpp/.h` and `pad_block.h` (kit structure validation, pad render failure, live-pad mapping and allocation ownership)
- `native/android/app/src/main/cpp/midi_in.cpp/.h`, `midi_out.cpp/.h`, and `midi_jni.cpp` (MIDI parser, host lifecycle, Android MIDI port attachment and reader/sender ownership)
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt`, `OrderedWorker.kt`, and `LiveEngine.kt` (message validation, ordered native lifecycle calls, Kotlin-side engine state)

**Result:** NAT-020 is the additional reportable issue from this pass. The project-load path checks `renderPads()` and refuses an unreadable kit, but the standalone kit-load path does not; it can interpret a structurally invalid kit as an empty successful replacement and clear existing pads/live engines. The inspected `PadBlock` ownership helper explicitly keeps a taken block alive until ownership transfers to the core, and the control-thread task captures its shared owners across an abandoned timeout. The Android live engine's stop path joins control, poller and renderer threads before destroying the host; no additional lifecycle finding was retained from this pass. MIDI parser and host code were inspected for protocol and ownership context; no duplicate of the existing MIDI findings was added.

**Verification limit:** Source inspection only. No builds, tests, emulators, physical Android devices, fault injection, fuzzing, or sanitizers were run. The report now has 19 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-020); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-021 — Android song-load timeout can leave SongFit's cached song stale after native publication succeeds

**Locations:**
- `native/android/app/src/main/cpp/live_engine.cpp:410-424` (`LiveEngine::call`: returns `-1001` when the caller times out after the control task has started)
- `native/android/app/src/main/cpp/live_engine.cpp:437-462` (`controlLoop`: continues executing a started task and records its eventual result; it does not cancel a task merely because the waiting caller abandoned it)
- `native/android/app/src/main/cpp/live_jni.cpp:818-839` (`nativeSongLoad`: updates `g.songText`, `g.bpm`, and `g.lpb` only when the synchronous `call()` returns `0`)

**Issue:** The documented `LiveEngine::call()` contract says `-1001` means the caller timed out while the task was already running and the operation may still be applied. The control loop does not cancel that running task; it continues calling `thunder_live_song_publish()` and eventually stores the task's result. However, `nativeSongLoad()` updates the shell's cached song text and timing values only when the immediate return code is `0`. If the wait expires and the still-running publish subsequently succeeds, the live core contains the new song while `g.songText`, `g.bpm`, and `g.lpb` still describe the previous song. The subsequent `nativeFit()` reads `g.songText` (and kit-load rendering reads the cached BPM/LPB), so the fit verdict and pad rendering can be based on stale project state even though the song is already active in the core. The page receives a timeout/unknown result for an operation that may later have succeeded.

**Suggested verification/fix:** Add a deterministic test with a control task held beyond the 20-second wait, then released to return success. Verify that the core's published revision and the shell's cached SongFit text/timing converge. Track completion of an in-flight publish separately from the waiting JNI caller (for example, commit the cached state from a completion path tied to the task's generation/revision); do not treat `-1001` as proof that publication failed. Ensure a newer load or engine generation cannot be overwritten by a late completion from an older task.

**Confidence:** Confirmed timeout/control-loop contract mismatch and cache-update condition. The long-running task and subsequent success were not reproduced on an Android runtime.


## Review pass update — Android asynchronous song publication and JNI load state

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/live_engine.cpp/.h` (`call()` timeout semantics, task abandonment, control-loop completion, poller/renderer lifecycle)
- `native/android/app/src/main/cpp/live_jni.cpp` (`nativeSongLoad`, `nativeKitLoad`, `nativeLoadProject`, pad take/remove/publish and JNI array handling)
- `native/android/app/src/main/cpp/pad_filler.cpp/.h` (render failure contract, live-pad publication and rendered-pad ownership)
- `native/android/app/src/main/cpp/pad_block.h` (ownership transfer across control-task retries and timeout)
- `native/android/app/src/main/cpp/midi_jni.cpp` (AMidi input/output port lifetime and reader-thread attach/detach paths)

**Result:** NAT-021 is the additional reportable issue from this pass. The control-call API deliberately distinguishes a dropped-before-start task (`-1000`) from an already-running task whose result is unknown to the caller (`-1001`); the worker continues the latter. The song-load JNI wrapper nevertheless commits its SongFit cache only on immediate success. This permits the native host and the shell's cached song/timing state to diverge after a slow successful publication. The remaining inspected JNI pad-transfer paths validate array lengths before copying and use `PadBlock` to preserve allocation ownership through queued-task retries; no additional pad-buffer finding was retained.

**Verification limit:** Source inspection only. No builds, tests, emulators, physical Android devices, fault injection, fuzzing, or sanitizers were run. The report now has 20 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-021); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-022 — Android kit.load caches a kit even when its control task was dropped before execution

**Locations:**
- `native/android/app/src/main/cpp/live_engine.cpp:410-424` (`LiveEngine::call`: `-1000` means the task did not start and nothing was applied)
- `native/android/app/src/main/cpp/live_engine.cpp:437-462` (`controlLoop`: an abandoned task that has not started is skipped and completed with `-1000`)
- `native/android/app/src/main/cpp/live_jni.cpp:843-886` (`nativeKitLoad`: updates `g.kitText` and `g.kitDoc` unconditionally for the same engine, regardless of `rc`)
- `native/android/app/src/main/cpp/live_jni.cpp:890-909` (`nativeFit`: consumes the cached song and kit text rather than querying the actual published pad-kit state)

**Issue:** When `LiveEngine::call()` returns `-1000` because its timeout elapsed before the queued task started, its documented contract guarantees that the task was dropped and made no changes. The control loop checks the task's `abandoned` flag before invoking its function and completes it without executing the kit publication. Despite this, `nativeKitLoad()` stores the incoming `kitText` and parsed `kitDoc` under `g_life` for every return code, including `-1000`. The JNI method then returns a failed load, but the shell's SongFit cache now describes a kit that the live host never received. A later successful `song.load` calls `nativeFit()`, which uses this cached kit and can report compatibility against the wrong kit. This is the inverse timeout-state error to NAT-021: NAT-021 misses a late successful song publication, while this path records a kit whose task was definitively never run.

**Suggested verification/fix:** Only replace `g.kitText/g.kitDoc` after confirmed publication, or maintain a separately versioned pending kit and promote it from a task-completion path when the matching generation actually succeeds. Add a deterministic test that blocks the control thread, queues `nativeKitLoad`, lets its wait expire before task start, then confirms the task is skipped and `nativeFit()` continues to use the previously published kit. Also verify a late completion cannot overwrite a newer kit or engine generation.

**Confidence:** Confirmed source-level state/cache inconsistency for the documented `-1000` path. No timeout was induced on an Android runtime.


## Review pass update — Android kit-load timeout and SongFit cache consistency

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/live_engine.cpp/.h` (queued task start/abandonment semantics and control-loop skip/completion behavior)
- `native/android/app/src/main/cpp/live_jni.cpp` (`nativeSongLoad`, `nativeKitLoad`, `nativeFit`, and `nativeLoadProject` cache publication)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt` (song/kit load handling and when SongFit is requested)

**Result:** NAT-022 is the additional reportable issue from this pass. The kit wrapper replaces its SongFit cache even when the control call reports `-1000`, a state the worker contract defines as a task that never ran. Subsequent fit checks can therefore use a kit that was not published. This is related to, but distinct from, NAT-021's late-success case: NAT-021 leaves the old cache after the core may have accepted a song; NAT-022 installs the new cache when the core definitely did not receive the kit.

**Verification limit:** Source inspection only. No builds, tests, emulators, physical Android devices, timeout injection, or sanitizers were run. The report now has 21 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-022); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-023 — Malformed put.header leaves the previous chunk header armed in both shells

**Locations:**
- `native/desktop/shared/put_store.cpp:18-20` (`PutStore::header`: parse failure returns before clearing/replacing `cur_`)
- `native/desktop/shared/put_store.cpp:31-34` (`chunk()` consumes whichever header remains in `cur_`)
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt:308-314` (Kotlin `PutStore.header`: `JSONException` returns before assigning or clearing `cur`)
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt:318-322` (Kotlin `chunk()` consumes the still-armed `cur`)
- `native/desktop/shared/bridge_session.cpp:75-80` and `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:63` (the shells report the malformed header but continue processing subsequent binary chunks)
- `native/desktop/tests/test_put_store.cpp:38-45` (malformed-header test is performed with no header pending; no malformed replacement case is covered)

**Issue:** Both implementations return an error for a malformed header without clearing the previously pending header. The bridge then continues processing the next binary message normally. If a valid header A is pending, a malformed header B arrives, and B's corresponding bytes follow, those bytes are consumed using header A's `pid/id/channel/offset/last` values. Depending on the old transfer state, this can write B's sample bytes into A's buffer and potentially complete A with data from the wrong message. This defeats the intended rule documented in both implementations that a new header replaces and drops an older header before the next chunk; malformed replacements are the exception because the early parse return leaves the old header active.

**Suggested verification/fix:** Clear the pending header before attempting to parse each new header (or on every parse/type failure), so a malformed replacement cannot authorize the following bytes under an earlier header. Add matching desktop and Android tests: submit a valid pending header, submit malformed JSON, then submit bytes and assert they are rejected as an ArrayBuffer without a valid header and cannot complete or mutate the original transfer.

**Confidence:** Confirmed source-level protocol-state bug in both shells. No runtime reproduction was performed.


## Review pass update — cross-platform binary put protocol state

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/put_store.cpp/.h` and `native/desktop/tests/test_put_store.cpp` (pending header state, malformed-header behavior, chunk assembly and existing protocol tests)
- `native/desktop/shared/bridge_session.cpp` (serialized text/base64 message dispatch and header/chunk routing)
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt` (`PutStore` implementation and parse-failure handling)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt` (Android header and byte-message routing)

**Result:** NAT-023 is the additional reportable issue from this pass. The desktop and Android implementations share the same stale-header behavior: malformed JSON returns before the pending header is cleared, while the next binary message still enters `chunk()`. The current desktop malformed-header test starts with no pending header, so it does not exercise the sequence that triggers the issue. The normal second-valid-header replacement behavior remains implemented and tested; the gap is specifically the parse-failure path.

**Verification limit:** Source inspection only. No builds, tests, emulator/device runs, malformed-message execution, or sanitizers were performed. The report now has 22 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-023); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-024 — Android PutStore offset arithmetic can wrap and falsely accept an out-of-range chunk

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt:347-352` (offset bounds check, destination-index conversion, and BitSet range conversion)
- `native/android/app/src/test/java/app/thunderplus/nativetest/BridgeTranslatorTest.kt:266-280` and `282-320` (ordinary bounds/refusal tests; no Long-overflow offset case)
- Contrast: `native/desktop/shared/put_store.cpp:55-59` uses a 64-bit interval map for received ranges, so an overflowed byte offset is not mistaken for a completed [0, frames) range.

**Issue:** Android's `PutStore.chunk()` accepts an offset as a signed `Long`, checks `o < 0 || o * 4 + bytes.size > p.data[c].size`, then converts the byte destination and received-float interval to 32-bit `Int` values. Kotlin/JVM integer multiplication wraps on overflow, and `Long.toInt()` keeps the low 32 bits. A positive in-range `Long` such as `2^62` therefore makes `o * 4` wrap to zero; `o.toInt()` and `(o + 1).toInt()` also become 0 and 1. With a one-frame transfer and a four-byte final chunk, the bounds check passes, the bytes are copied at offset zero, the BitSet marks frame zero as received, and the store can publish the buffer as a successful completion even though the header claimed an offset far beyond the buffer. This is an input-validation bypass and cross-platform behavioral divergence, not an out-of-bounds write in this particular path.

**Suggested verification/fix:** Reject offsets above the largest representable float offset for the buffer before doing arithmetic (and use checked multiplication/addition or division-based bounds checks). Keep the range representation in a type that cannot silently truncate to `Int`, and convert to `Int` only after the buffer bound proves it safe. Add a regression test with `o=4611686018427387904`, `n=1`, `frames=1`, `last=true`, `sr=48000`, and one float; it must be rejected and must not create a completed buffer. Add corresponding boundary tests around the largest valid offset.

**Confidence:** Confirmed source-level integer-wrap path under Kotlin/JVM arithmetic. No Android/JVM runtime reproduction was performed.


## Review pass update — Android PutStore offset bounds and range accounting

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt` (`PutStore.chunk` offset arithmetic, ByteArray destination conversion and BitSet coverage)
- `native/android/app/src/test/java/app/thunderplus/nativetest/BridgeTranslatorTest.kt` (PutStore happy path, channel/range errors, stale header replacement, expiry and budget tests)
- `native/desktop/shared/put_store.cpp` (desktop counterpart's range-map completion check)

**Result:** NAT-024 is the additional reportable issue from this pass. The Android implementation performs a potentially overflowing `Long * 4` before its bounds comparison and then narrows the offset and end position to `Int` for both the copy and BitSet. A large positive offset can wrap through all three operations and falsely satisfy the one-frame completion test. The desktop counterpart's interval map does not mark the wrapped destination as the claimed low range, so it does not exhibit this same false-completion behavior.

**Verification limit:** Source inspection only. No builds, tests, emulator/device runs, overflow-input execution, or sanitizers were performed. The report now has 23 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-024); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-025 — Android pad-chop and tuner JNI readers bypass the device-state lock

**Locations:**
- `native/android/app/src/main/cpp/live_jni.cpp:75-82` (declares `g_dev` as the mutex protecting `ma_device` fields and explicitly states that readers must try-lock it while the stream is rebuilt)
- `native/android/app/src/main/cpp/live_jni.cpp:604-633` (`nativeReopenStream` holds `g_life` and `g_dev` while uninitializing/reinitializing `g.device`)
- `native/android/app/src/main/cpp/live_jni.cpp:1057-1066` (`nativePadChop` reads `g.device.sampleRate` without `g_life` or `g_dev`)
- `native/android/app/src/main/cpp/live_jni.cpp:1071-1078` (`nativeTune` reads `g.device.sampleRate` and `g.aaSetBuf` without `g_dev`)

**Issue:** The file documents `g_dev` as the synchronization protecting miniaudio device fields and the AAudio function pointers while start, teardown, and stream reopen change them. `nativePadChop()` obtains a shared engine reference but then reads `g.device.sampleRate` without either of the locks held by the reconfiguration paths. `nativeReopenStream()` keeps the engine published while it uninitializes and reinitializes `g.device`, so a concurrent chop call can read the device structure while miniaudio is rewriting it. `nativeTune()` has the same problem for `g.device.sampleRate` and additionally reads `g.aaSetBuf`, which start/teardown assign or clear under `g_dev`. The atomic `deviceInit` flag does not make these separate non-atomic fields safe to read concurrently. These are C++ data races during a stream rebuild; a chop can also divide its slice positions by an inconsistent or zero sample rate.

**Suggested verification/fix:** Snapshot the required device fields under the documented lock. For `nativePadChop`, take `g_life` briefly to copy the engine and its sample rate together (as `nativePadTake` and `nativePadRemove` already do), or use a consistently applied `g_dev` try-lock and refuse/retry while rebuilding. For `nativeTune`, take `g_dev` while copying `sampleRate` and the AAudio capability flags/pointers, then format the line from local copies after unlocking. Add a concurrent test/fault harness that calls chop and tune while repeatedly reopening and shutting down the stream; run under ThreadSanitizer where the Android native build supports it.

**Confidence:** Confirmed unsynchronized source-level reads against explicitly documented writer locks. No Android runtime or ThreadSanitizer reproduction was performed.


## Review pass update — Android JNI device-field synchronization

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/live_jni.cpp` (device lock contract, nativeStart/teardown/reopen writers, nativePadChop and nativeTune readers)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (stream reopen/watchdog and status/tuner call paths)

**Result:** NAT-025 is the additional reportable issue from this pass. Most status and stream-state readers use `g_dev` with a try-lock and skip their round while the stream is rebuilt; the pad-chop JNI path and tuner status path do not. The engine remains published during a stream-only reopen, so the shared engine reference does not itself protect the separate `ma_device` fields. The fix should snapshot the fields under the existing lock rather than widening lock scope around rendering or control calls.

**Verification limit:** Source inspection only. No builds, tests, emulator/device runs, concurrent reopen stress, or ThreadSanitizer runs were performed. The report now has 24 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-025); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-026 — Android engine shutdown clears PutStore concurrently with the bridge worker

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:20-24` (the `PutStore` instance and its single-thread executor)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:51-52` (page headers and binary chunks access `PutStore` on the executor)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:245` (`reset()` directly calls `puts.clear()` on its caller's thread)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt:188` (`shutdown()` calls `LiveBridge.reset()` synchronously and is documented as safe to call from the main thread)
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderService.kt:86,94` (service lifecycle invokes `LiveEngine.shutdown()` outside the bridge executor)
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt:302-310,314-323,378-385` (the `PutStore` mutable header, `HashMap` transfer/completed-buffer maps, and unsynchronized `clear()`)

**Issue:** Normal bridge operations are serialized on `LiveBridge.exec`: both `handle()` and `onBytes()` enqueue their work there, and `runMessage()` / `onChunk()` mutate the singleton `puts` store. However, `LiveBridge.reset()` calls `puts.clear()` directly on whichever thread invoked reset. `LiveEngine.shutdown()` calls this method synchronously; its own contract says shutdown returns at once and is safe on the main thread, and `ThunderService.onDestroy()` / task-removal paths invoke it from the Android service lifecycle. Thus a service shutdown can clear `cur`, `parts`, `done`, and `held` concurrently with a queued/running header or chunk operation. These fields and the backing `HashMap` instances are not synchronized. This is a JVM data race and can cause inconsistent transfer accounting, lost or resurrected pending/completed buffers, or concurrent map mutation while a chunk is completing. It also defeats the intended reset guarantee that all transfers are discarded at engine shutdown.

The explicit `engineReset()` path runs on the bridge executor and is serialized; the issue is the other callers of `LiveEngine.shutdown()` (notably service lifecycle shutdown), which call the same reset method from outside that executor.

**Suggested verification/fix:** Serialize every `PutStore` access, including reset, on `LiveBridge.exec` (or put a single lock around all store operations and keep its scope short). Preserve ordering so a reset cannot be overtaken by an old queued chunk or a new session's header. Add a stress test that concurrently submits headers/chunks and invokes reset repeatedly, asserting no exceptions, no negative/inconsistent `held`, and zero in-flight/completed buffers after the reset barrier.

**Confidence:** Confirmed source-level cross-thread access to an unsynchronized mutable store. No Android runtime stress or JVM concurrency test was run.


## Review pass update — Android bridge reset and transfer-store ownership

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt` (single-thread executor, page message/chunk enqueue, reset and engine-reset paths)
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt` (PutStore mutable state, transfer/completed maps and clear behavior)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (shutdown threading contract and synchronous bridge reset)
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderService.kt` (service lifecycle shutdown callers)

**Result:** NAT-026 is the additional reportable issue from this pass. The bridge's ordinary protocol handling is correctly serialized, but shutdown bypasses that executor and clears the same store directly. The explicit engine-reset message is safe because it runs on the bridge worker; service-driven shutdown is not guaranteed to run there. The fix should serialize reset with header/chunk operations and establish a reset barrier before accepting a new session.

**Verification limit:** Source inspection only. No builds, tests, emulator/device runs, concurrent reset stress, or JVM race testing were performed. The report now has 25 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-026); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-027 — Android live bridge queues page messages and binary chunks without bounds or ingress limits

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:16-17` (declares the song-size limit but constructs a single-thread executor with its default unbounded work queue)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:51-52` (`handle()` and `onBytes()` enqueue closures retaining the complete message string or byte array)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:93-96` (the 16 MiB song limit is checked only after the queued task begins, immediately before the synchronous native song load)
- `native/android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt:98-111` (WebMessagePort messages and ArrayBuffers are forwarded to the live bridge without a queue/backlog check)
- Contrast: `native/desktop/shared/bridge_session.h:24-30` and `bridge_session.cpp:48-64` (desktop message-size limits plus explicit 8,192-message / 256 MiB queue bounds and immediate refusal when full)

**Issue:** Android's live bridge uses `Executors.newSingleThreadExecutor`, whose default work queue is unbounded. Every page JSON message and every ArrayBuffer chunk is accepted by `handle()` / `onBytes()` and enqueued as a separate task; those tasks retain their entire `String` or `ByteArray` until the single worker reaches them. The worker performs synchronous native operations, including song/kit loads that can wait up to roughly 20 seconds, and other control calls that can wait several seconds. While one such task is blocked, a page can continue sending messages and binary chunks, growing the queue and retained payload memory without a count or byte cap. The advertised 16 MiB song limit does not protect the queue because it is checked only inside `execute()`, after the oversized message has already been retained by the executor. The binary path has no equivalent ingress size check at all. A burst or buggy page can therefore exhaust the Android process heap or cause prolonged latency for all later bridge messages. The desktop counterpart explicitly bounds both per-message sizes and aggregate queued messages/bytes.

**Suggested verification/fix:** Replace the default executor with a bounded single-thread `ThreadPoolExecutor` (or an explicit bounded queue/byte-accounting dispatcher). Enforce message and ArrayBuffer size limits before enqueueing; reserve enough capacity for control/stop/reset messages, and on refusal immediately emit an error/reply rather than silently dropping an ask. Add JVM tests that block the worker, submit more than the configured message/byte budget, and verify memory accounting stays bounded, the page receives refusal, and lifecycle/control messages remain serviceable.

**Confidence:** Confirmed source-level unbounded queue and post-enqueue validation. No Android heap-pressure or queue-saturation runtime test was performed.


## Review pass update — Android bridge ingress and queue back-pressure

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt` (single-thread executor, queued task payload retention, message dispatch and song-size validation)
- `native/android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt` (WebMessagePort JSON/ArrayBuffer forwarding to the live bridge)
- `native/desktop/shared/bridge_session.h/.cpp` (desktop per-message and aggregate queue limits, refusal behavior)

**Result:** NAT-027 is the additional reportable issue from this pass. The desktop shell already implements the intended back-pressure policy (per-message size checks and aggregate queue limits); Android's live bridge has neither before it queues page data. Its worker can be held inside a native load while additional messages and binary payloads accumulate in the executor's unbounded queue. The existing song-size guard is too late to prevent queue retention.

**Verification limit:** Source inspection only. No builds, tests, Android heap-pressure runs, queue-saturation tests, or device runs were performed. The report now has 26 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-027); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## Review pass update — Android AMidi port registry and MIDI reader/sender lifecycle

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/midi_jni.cpp` (AMidi device/port wrapping, JNI attach/detach, input reader generation and sender-thread JVM attachment)
- `native/android/app/src/main/cpp/midi_in.cpp/.h` (MIDI byte-stream parser, running status, real-time bytes, SysEx skipping and sink publication)
- `native/android/app/src/main/cpp/midi_out.cpp/.h` (port-table shared ownership, sender queue, device replacement, partial writes and shutdown)
- `native/android/app/src/main/java/app/thunderplus/nativetest/MidiPorts.kt` and `LiveMidi.kt` (Android device scan/open callbacks, token registry, hot-plug, retry and native attach ordering)

**Result:** No additional finding met the bar for this pass. The Kotlin registry serializes its mutable maps/sets under one lock; it removes tokens from the core's visible device list before closing removed ports, and closes devices only after both input/output token registries no longer reference them. The native output port table copies shared ownership under its mutex and releases replaced ports outside the lock; the sender thread is explicitly attached to the JVM for AMidi device destruction. The MIDI input reader uses a generation check, a bounded non-blocking receive pass and a bounded stop wait; port detach removes ownership under the table lock and closes handles after unlocking. The known reader-thread exception boundary and raw-port-to-RAII allocation gap remain NAT-016 and NAT-017 respectively; this pass did not establish a distinct additional MIDI lifecycle defect.

**Verification limit:** Source inspection only. No Android build, tests, AMidi loopback, hot-plug stress, allocation injection, sanitizer, emulator, or physical-device run was performed. NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-027 remain the retained findings; NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-028 — Android fallback file-transfer callback parses numeric fields outside its exception boundary

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt:47-50` (WebMessageListener invokes `onFileMessage()` directly, without a surrounding catch)
- `native/android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt:140-149` (`onFileMessage()` parses `pid`, `id`, `off`, and `total` with throwing conversions before entering its `try` block)
- `native/android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt:185-186` (the catch intended to translate transfer failures into a `file.done` response)

**Issue:** The legacy/base64 file-transfer WebMessageListener calls `onFileMessage()` directly. That function splits the incoming message and immediately converts four page-supplied fields using `String.toInt()` / `String.toLong()`. These conversions occur before the `try` block that handles malformed transfer input. A malformed or out-of-range numeric field (for example, a non-decimal PID or an ID larger than `Int.MAX_VALUE`) therefore throws `NumberFormatException` out of the listener callback instead of returning the intended `file.done {ok:false}` response. The catch around Base64 decoding and file I/O does not cover these earlier parse operations. This can crash the callback thread/process and leaves the page without a transfer completion response.

**Suggested verification/fix:** Move message splitting, field-count validation and all numeric conversions inside the existing `try`, or parse with `toIntOrNull()` / `toLongOrNull()` and route failures through a safe error reply that does not depend on a successfully parsed PID. Add tests for non-numeric fields, empty fields, and values outside Int/Long range, asserting the callback reports failure and the process remains alive.

**Confidence:** Confirmed source-level uncaught conversion-exception path. No Android WebView runtime reproduction was performed.


## Review pass update — Android fallback upload message parsing

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt` (WebMessageListener registration, base64 upload framing, numeric field parsing, temporary-file lifecycle and native put forwarding)
- `native/android/app/src/main/cpp/jni.cpp` (legacy `nativePutBytes` range checks and core put handoff)
- `native/core/src/live/live_api.cpp` (public put API validation and transfer budget path)

**Result:** NAT-028 is the additional reportable issue from this pass. The base64 fallback's error-handling block begins only after the page-controlled numeric fields have already been converted with throwing methods. The direct listener callback does not catch those conversion exceptions. The binary ArrayBuffer live path is separate and remains covered by the live PutStore findings NAT-023/NAT-024.

**Verification limit:** Source inspection only. No builds, tests, malformed WebMessage execution, WebView crash reproduction, or device runs were performed. The report now has 27 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-028); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## Review pass update — Android render-ahead ring, callback concealment, and renderer pacing

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/ahead_ring.h` (SPSC writer/reader publication, capacity/wrap arithmetic, discard and quiet-state contract)
- `native/android/app/src/main/cpp/short_read_fade.h` (callback-side gap concealment, fade-out/fade-in and tail handling)
- `native/android/app/src/main/cpp/live_engine.cpp/.h` (callback ring reads, renderer wake protocol, adaptive depth, floor/catch-up pacing, park/unpark and teardown)
- `native/tests/test_android_render_ahead.cpp` (wrap/full/empty/discard, concurrent ramp integrity, direct-vs-ahead bit parity, parked renderer, short-read fade and pacing cases)

**Result:** No additional issue met the bar for this pass. The ring uses the intended single-writer/single-reader release/acquire publication pattern, and its destructive operations are explicitly restricted to a quiet state. The audio callback only copies available frames, zero-fills short reads, applies preallocated fade state and wakes the renderer; the renderer owns all core process calls in render-ahead mode. The callback-size target is bounded by ring capacity, and the park/discard/reopen path stops the callback and parks the renderer before mutating ring positions. The platform-independent test source includes wrap, no-room, empty, concurrent producer/consumer ordering, bit-identical direct-vs-ahead rendering, parked-ring behavior, short-read concealment and catch-up-floor scenarios. These tests were inspected but not executed in this review.

**Verification limit:** Source and test-design inspection only. No builds, tests, sanitizers, audio hardware, emulator, or physical-device runs were performed. NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-028 remain the retained findings; NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-029 — Android song/kit load JNI methods allow C++ allocation exceptions to escape into the VM

**Locations:**
- `native/android/app/src/main/cpp/live_jni.cpp:800-809` (`bytesOf()` allocates a shared vector and resizes it without an exception boundary)
- `native/android/app/src/main/cpp/live_jni.cpp:818-839` (`nativeSongLoad()` copies the page payload into shared strings/arrays and parses the published song state without a JNI-level catch)
- `native/android/app/src/main/cpp/live_jni.cpp:843-886` (`nativeKitLoad()` allocates the kit text/document/pad set, grows slot vectors and builds the response without a JNI-level catch)

**Issue:** These JNI entry points process page-controlled song and kit payloads, but the C++ allocations performed by the wrapper are outside the exception-translation boundary used by the core C API. `bytesOf()` can throw while constructing its shared vector or resizing it; the song path then creates multiple shared strings and a shared error buffer, while the kit path creates shared strings/documents/pad sets and grows vectors while collecting slots and removed slots. The parser/renderer and response construction can also allocate. None of these JNI methods catches `std::bad_alloc` or other C++ exceptions around the wrapper work. The core's `thunder_live_*()` calls translating exceptions to status codes does not protect allocations that happen before or after those calls in the JNI wrapper. If one of these operations throws (most plausibly under memory pressure while loading a large project/kit), the exception escapes the JNI native method instead of becoming a controlled Java-visible load failure; C++ exceptions must not unwind through the JNI boundary and can terminate the process.

This is separate from NAT-002's partially initialized audio-device cleanup during `nativeStart()`, NAT-006's exceptions escaping long-lived worker threads, and NAT-013/NAT-017's specific raw-resource ownership gaps. It concerns ordinary page-triggered song/kit load JNI calls after the engine is already running.

**Suggested verification/fix:** Add a JNI-boundary exception guard around each load entry point (or a shared wrapper that catches `std::bad_alloc` and all other C++ exceptions), returning a stable failure JSON while ensuring partially built resources are RAII-owned. Keep the catch outside the entire wrapper operation, not just the core C API call. Add allocation-failure injection at `bytesOf()`, shared-string/document/pad-set construction, slot-vector growth and response construction; assert the Java caller receives a failure result, the process remains alive, and the currently published song/kit state is unchanged.

**Confidence:** Confirmed source-level missing exception boundary around throwing wrapper allocations. No allocation fault injection, Android build, JNI runtime reproduction, emulator, or device run was performed.


## Review pass update — Android live-load JNI exception boundaries

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/live_jni.cpp` (`bytesOf`, `nativeSongLoad`, `nativeKitLoad`, `nativeLoadProject`, JNI allocation and response construction)
- `native/core/src/live/live_api.cpp` (core C API exception translation and its scope)

**Result:** NAT-029 is the additional reportable issue from this pass. The public live C API catches exceptions around its own control calls, but the Android JNI wrappers allocate and parse outside that boundary. In particular, song/kit load helpers allocate payload copies, shared ownership holders, parsed documents, pad sets and response strings without a catch at the JNI entry point. The existing exception findings cover engine startup, worker threads and specific raw-resource handoffs; they do not cover these ordinary load-call wrapper allocations.

**Verification limit:** Source inspection only. No Android build, tests, allocation fault injection, JNI runtime reproduction, emulator, or physical-device run was performed. The report now has 28 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-029); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.



## Review pass update — Android chop-point staging and bridge size amplification

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt` (page JSON `slices` array conversion and 2..64 slice-count clamp)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt` (dispatch to `nativePadChop`)
- `native/android/app/src/main/cpp/live_jni.cpp` (`nativePadChop` full-array native copy and later truncation before the core call)

**Result:** This pass extends NAT-012 rather than adding a separate finding. The chop command converts the entire JSON slice array to a Kotlin `DoubleArray`, then JNI copies the entire array into a second native vector, while the core call consumes no more than 64 points. There is no preflight limit on the supplied array length. This is the same caller-sized staging/allocation-before-validation pattern already tracked for pad and variation uploads, with avoidable duplicate storage and discarded tail elements.

**Verification limit:** Source inspection only. No Android build, tests, allocation fault injection, oversized WebView message, emulator, or physical-device run was performed. The report remains at 28 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-029); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-030 — Desktop capture open can leave a started input without its drain worker

**Location:** `native/desktop/shared/input_capture.cpp:43-48` (`InputCapture::open` starts the device, transfers it into `in_`, sets `run_`, and then constructs the drain `std::thread`).

**Issue:** The capture device is already started at line 43 and ownership is committed to the object at line 44 before the drain thread is created at line 47. `std::thread` construction can throw (for example, when the process cannot create another thread), but this operation has no exception handler or rollback. In that failure case `open()` does not return its normal `false`/error result: `in_` remains non-null and the OS capture stream remains active, `run_` remains true, but there is no drain worker to consume the SPSC rings. The bridge caller can therefore observe an exception instead of a failed-open reply while the capture device remains held in a half-open state; queued samples eventually fill the ring and are dropped. A later explicit `close()` or another `open()` will clean it up, but the failed operation itself does not restore the pre-open state.

**Suggested verification/fix:** Treat worker creation as part of the open transaction. Catch `std::system_error` (and any other relevant exception) around thread construction; on failure set `run_ = false`, close and clear `in_`, free the ring and reset the published info/state, then return `false` with an error. Add an injectable thread-launch seam or equivalent failure test and assert that the input is closed, `isOpen()` is false, and a subsequent open succeeds.

**Confidence:** Confirmed source-level exception-safety gap. No thread-creation fault injection, desktop build, tests, or hardware run was performed.


## Review pass update — desktop audio device and capture lifecycle

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/audio_miniaudio.cpp` (output/capture device open, start, close, notifications, device enumeration and latency snapshots)
- `native/desktop/shared/audio_devices.cpp` and `bridge_translator.cpp` (device selection and `dev.open` validation)
- `native/desktop/shared/live_host.cpp` (audio callback publication, start/teardown ordering, output lifetime while the poller stops)
- `native/desktop/shared/input_capture.cpp`, `input_ring.h`, and `tests/test_input_capture.cpp` (capture producer/consumer, ring handoff, take lifecycle and cap behavior)
- `native/desktop/shared/bridge_session.cpp` and audio-device tests (input replacement, output rebuild and hot-plug behavior)

**Result:** NAT-030 is the additional reportable issue from this pass. The desktop output teardown ordering keeps the output object alive until the engine poller has stopped, and the SPSC capture ring's producer/consumer publication uses release/acquire ordering. The previously recorded NAT-001 gap-fill cap issue remains the relevant capture-buffer growth concern; no separate ring synchronization or output teardown finding met the reporting bar in this pass. NAT-007 already covers stale output identity/latency after rerouting.

**Verification limit:** Source inspection only. Existing tests were read but not executed. No desktop build, sanitizer, thread-creation fault injection, or physical audio-device run was performed. The report now has 29 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-030); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-031 — Desktop MIDI input callback contexts can be freed while OS callbacks remain registered

**Locations:**
- macOS CoreMIDI: `native/desktop/shared/midi_coremidi.cpp`, `CoreMidi::openInput` and `CoreMidi::closeInput`
- Windows WinMM: `native/desktop/shared/midi_winmm.cpp`, `WinMm::openInput` and `WinMm::closeInput`

**Issue:** Both backends pass a raw pointer to a heap-owned callback context into the operating system: CoreMIDI receives `ctx.get()` as the source refCon, and WinMM receives `c.get()` as the `dwInstance` passed to `midiInOpen`. The code deliberately retains disconnected contexts in `parked_` because a callback may already be in flight when disconnect/close begins. However, the ownership transitions are not exception-safe. On open, each backend activates the OS callback before inserting the owning `shared_ptr` into `conn_`; if that map insertion allocates and throws, stack unwinding destroys the local owner while the OS callback remains registered with the raw pointer. On close, each backend erases the connection and then appends the context to `parked_` before disconnecting/stopping the OS input. If that vector growth throws, the local owner is destroyed during unwinding and the OS may still call through the now-dangling context. The callback dereferences the context to reach its MIDI ring, so this is a conditional use-after-free, not merely a missed cleanup. The manager's existing scan-worker exception-boundary finding (NAT-015) is related but does not establish safe callback-context lifetime if an exception is caught by a caller or occurs during teardown.

**Suggested verification/fix:** Make the callback context's lifetime independent of fallible bookkeeping after callback activation. Establish a durable owner before connecting/starting the OS input, and on any failed registration roll back by disconnecting/stopping the device before releasing that owner. For close, transfer ownership to a no-throw lifetime holder before removing the active map entry, or otherwise guarantee the context remains alive until the OS confirms callbacks have quiesced. Add allocation-failure injection at connection-map insertion and parked-context retention for both backends; assert no callback can access a destroyed context and each OS input is stopped/disconnected exactly once.

**Confidence:** Confirmed source-level exception-safety and callback-lifetime gap. Allocation failures and OS callback races were not injected; no macOS/Windows build, tests, sanitizer, or hardware run was performed.

## NAT-032 — WinMM output handle leaks if wrapper allocation fails after midiOutOpen

**Location:** `native/desktop/shared/midi_winmm.cpp`, `WinMm::openOutput`

**Issue:** `WinMm::openOutput` successfully acquires an `HMIDIOUT` with `midiOutOpen`, then passes the raw handle to `std::make_shared<WinOut>(h)`. The handle is closed only by `WinOut::~WinOut`. If allocation of the shared object/control block throws before the `WinOut` owner is constructed, no destructor owns the raw handle and `midiOutClose` is never called. The caller therefore receives an exception rather than the backend's normal null/open-failed result, and the MIDI device can remain open and unavailable to later attempts. This is the Windows output counterpart of the raw-resource-to-owner failure pattern already recorded for Android AMidi ports (NAT-017) and desktop pad storage (NAT-013), but it is a separate OS resource and code path.

**Suggested verification/fix:** Keep the successful `HMIDIOUT` in a local RAII guard immediately after `midiOutOpen`; transfer it into `WinOut` only after wrapper construction succeeds. Alternatively, construct a no-handle owner first and assign the handle after allocation. Add a failure-injection test between `midiOutOpen` and wrapper ownership and assert `midiOutClose` is called exactly once.

**Confidence:** Confirmed source-level ownership gap. The allocation-failure path was not fault-injected; no Windows build, tests, or physical MIDI-device run was performed.

## Review pass update — desktop CoreMIDI and WinMM backend ownership

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/midi_coremidi.cpp` (CoreMIDI source connection, raw callback refCon lifetime, disconnect and parked-context ownership)
- `native/desktop/shared/midi_winmm.cpp` (WinMM input callback instance lifetime, input/output open and close, long-message handling, device-index remapping)
- `native/desktop/shared/midi_manager.cpp/.h` and `midi_backend.h` (manager/backend ownership contract and scan/reader interactions)
- `native/desktop/tests/test_midi_manager.cpp` and `test_midi_slots.cpp` (fake-backend lifecycle, retries, hot-plug and stable-key coverage)

**Result:** NAT-031 and NAT-032 are additional reportable source-level ownership findings. The platform-neutral fake-backend tests cover ordinary open/retry/hot-plug behavior, but they do not exercise allocation failure after OS callback activation or between WinMM handle acquisition and wrapper construction. The MIDI registry and WinMM duplicate-name slot logic otherwise preserve stable identity across the inspected reorder/count-change cases.

**Verification limit:** Source inspection only. No allocation fault injection, macOS/Windows build, tests, sanitizers, MIDI loopback, or physical-device run was performed. The report now has 31 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-032); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-033 — MIDI sender thread can terminate the process on backend SysEx allocation failure

**Locations:**
- Shared MIDI sender: `native/android/app/src/main/cpp/midi_out.cpp:424-451` (`MidiHost::senderMain`, including the pump and deferred-send calls)
- macOS backend: `native/desktop/shared/midi_coremidi.cpp`, `CoreOut::send` (allocates a larger packet buffer for messages over 448 bytes)
- Windows backend: `native/desktop/shared/midi_winmm.cpp`, `WinOut::sendLong` (allocates a `Long` object and grows its payload vector)

**Issue:** The shared `MidiHost::senderMain` is a direct `std::thread` entry function with no exception boundary. Its calls to `thunder_midiout_pump` and `flushDeferred` can reach the platform `PortIo::send` methods. Both desktop backends perform fallible allocations for long SysEx messages: CoreMIDI resizes a `std::vector<Byte>`, while WinMM allocates `Long` and then assigns its `std::vector<char>` payload. If one of these allocations throws, the exception escapes the sender thread and invokes `std::terminate`, terminating the desktop process. In the WinMM path, if `Long` allocation succeeds but the subsequent vector assignment throws, the raw `Long*` is also leaked during unwinding. This is distinct from NAT-015 (desktop MIDI scan/reader workers) and NAT-018 (desktop bridge event-pump/device-watcher workers): this is the shared MIDI output sender, which is active while notes or SysEx are being delivered.

**Suggested verification/fix:** Add a sender-thread exception boundary with an explicit terminal-send failure policy: record/report the backend failure, stop or retire the affected output safely, and ensure shutdown can still join the sender and release held references. Make the WinMM long-message staging object RAII-owned before payload allocation. Add injected allocation failures in CoreMIDI/WinMM long-message staging and assert the process remains alive, the sender enters a defined failed state, and teardown completes without leaking the staging object.

**Confidence:** Confirmed source-level exception-boundary gap with concrete allocating backend call paths. Allocation failures were not injected; no macOS/Windows build, tests, sanitizer, or physical MIDI-device run was performed.

## Review pass update — MIDI output sender and SysEx staging

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/midi_out.cpp` (`MidiHost::senderMain`, `sendTo`, deferred flush and sender lifecycle)
- `native/desktop/shared/midi_coremidi.cpp` (`CoreOut::send` packet staging)
- `native/desktop/shared/midi_winmm.cpp` (`WinOut::sendLong` staging, prepare/send/wait/unprepare)
- `native/desktop/tests/test_midi_winmm.cpp` and `docs/port/WINMM-NOTES.md` (WinMM smoke-test scope and documented SysEx behavior)

**Result:** NAT-033 is an additional reportable issue. The Windows smoke test exercises ordinary output open/close and optionally sends a short device inquiry, but it does not inject allocation failure in the sender or SysEx staging path. The existing timing, busy-port retry and bounded long-message wait behavior were inspected; no separate timing or message-ordering finding met the reporting bar in this pass.

**Verification limit:** Source inspection only. No allocation fault injection, macOS/Windows build, tests, sanitizers, MIDI loopback, or physical-device run was performed. The report now has 32 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-033); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-034 — Detached update-check worker can outlive the macOS platform object used by its hooks

**Locations:**
- `native/desktop/shared/update_check.cpp`, `UpdateChecker::check` and `UpdateChecker::~UpdateChecker`
- `native/desktop/shared/desktop_api.cpp`, updater hook lambdas created in `DesktopApi::DesktopApi` and `DesktopApi::~DesktopApi`
- `native/desktop/mac/main_mac.mm`, `TPDApp` ownership of `_plat` and `_core`

**Issue:** `UpdateChecker::check` launches a detached thread that captures a shared `Ctx`; `UpdateChecker::~UpdateChecker` only sets `Ctx::alive = false` under its mutex and does not join or otherwise wait for the worker. The context's hooks are not self-contained: `DesktopApi` constructs `httpGet`, `openUrl`, and `notify` lambdas that capture the raw `IPlatform*`. The worker can therefore still be executing `plat->httpGet` after the checker and its owning `DesktopApi` have been destroyed. There is also a smaller post-check race: after the worker tests `alive` and releases the context mutex, a concurrent checker destruction can complete before the worker calls the by-hand `notify` hook outside the lock. On macOS, `TPDApp` owns `MacPlatform` and `ShellCore` in separate `unique_ptr` members; the platform outlives the core during ordinary member destruction, but the detached updater thread is not joined before either owner can be destroyed. The Windows platform is static-duration, so the concrete platform-lifetime exposure is the macOS shell. The existing updater test destroys `DesktopApi` while the fake HTTP call is delayed but keeps the fake `Plat` alive until after the worker finishes; it does not exercise destruction of the platform object while the detached worker is still using its hooks.

**Suggested verification/fix:** Give the updater worker an explicit lifetime tied to the checker/platform: use a joinable worker with bounded cancellation/shutdown, or make the hooks capture independently owned platform state rather than a raw `IPlatform*`. Ensure destruction waits until any in-flight `httpGet` and post-check `notify` callback have finished before `MacPlatform` is destroyed. Extend `test_update_check` with a platform whose lifetime ends immediately after `DesktopApi` teardown while a check is blocked, and run under AddressSanitizer/ThreadSanitizer where available.

**Confidence:** Confirmed detached-thread and raw-platform-hook lifetime mismatch; the macOS destruction race is source-level and not reproduced on a running Mac. No sanitizer or platform shutdown race test was performed.

## Review pass update — desktop API and updater lifecycle

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/desktop_api.cpp/.h` (file allow-list, save/transfer lifecycle, async IO worker, update-check hook construction and teardown)
- `native/desktop/shared/shell_core.cpp/.h` (shell shutdown ordering and ownership of platform-facing services)
- `native/desktop/shared/update_check.cpp/.h` and `native/desktop/tests/test_update_check.cpp` (detached update worker, hook lifetime, close-during-check coverage)
- `native/desktop/mac/main_mac.mm` and `native/desktop/win/main_win.cpp` (platform object ownership and native updater callbacks)

**Result:** NAT-034 is an additional reportable lifecycle issue. The normal file IO worker is explicitly stopped and joined by `DesktopApi::stopIo`, and the bridge/session shutdown ordering keeps the live host alive until its worker exits. The updater is the exception: it detaches its check thread and its test covers checker destruction but not destruction of the raw platform object captured by the hooks. The inspected path, save-transfer cleanup and ordinary close handling did not yield another finding in this pass.

**Verification limit:** Source inspection only. No macOS/Windows build, shutdown race reproduction, sanitizer, or network test was performed. The report now has 33 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-034); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## Review pass update — desktop app scheme, launch handoff and window state

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/app_scheme.cpp/.h` (URL parsing, percent-decoding, canonical-root containment, symlink rejection, MIME and CSP headers)
- `native/desktop/shared/launch_args.cpp/.h` and `file_assoc.cpp/.h` (startup project selection, dropped/opened path validation, WM_COPYDATA handoff format and file-association entries)
- `native/desktop/shared/window_state.cpp/.h` (title normalization, UTF-8 truncation and saved window-bounds validation)
- `native/desktop/tests/test_app_scheme.cpp`, `test_launch_args.cpp`, and `test_window_state.cpp` (traversal, malformed escapes, symlink escape, launch-path and bounds cases)
- Relevant native shell integration in `native/desktop/win/main_win.cpp` and `native/desktop/mac/main_mac.mm`

**Result:** No additional issue met the reporting bar in this pass. The app-scheme resolver percent-decodes before segment checks, rejects dot-dot/backslash/colon/NUL paths, canonicalizes both root and target, and checks component-wise containment to reject symlink escapes. The launch handoff validates existing project extensions and bounds the message before accepting a path; Windows unregister removes the app's ProgID and only removes the .thunder association when it still points to this app. Window-title truncation backs off UTF-8 continuation bytes, and the bounds parser rejects out-of-range dimensions/coordinates and malformed trailing data. The corresponding platform-neutral tests cover the principal traversal, malformed-input, handoff and bounds cases.

**Verification limit:** Source and test inspection only. Tests were not executed; no Windows/macOS build, symlink-race test, filesystem fault injection, or native shell runtime test was performed. The report remains at 33 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-034); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.


## NAT-035 — Desktop device watcher races bridge-worker audio selection state

**Locations:**
- `native/desktop/shared/bridge_session.cpp`, `BridgeSession::devOpen` (writes `wantedOut_` and `inCfg_`)
- `native/desktop/shared/bridge_session.cpp`, `BridgeSession::hello` (initializes the same selection/configuration state before starting the watcher)
- `native/desktop/shared/bridge_session.cpp`, `BridgeSession::devWatch` (reads `inCfg_.inId` and `wantedOut_` on the watcher thread)

**Issue:** The bridge worker handles `dev.open` and writes the ordinary, non-atomic `wantedOut_` string and `inCfg_` object. The separately created device-watcher thread reads `wantedOut_` to detect when a previously selected output returns and reads `inCfg_.inId` while checking whether the active input disappeared. These accesses are not protected by a common mutex, and the watcher runs concurrently with the worker after `hello` starts it. A page-driven device change can therefore overlap a watcher read, which is a C++ data race and undefined behavior; for `std::string`, concurrent assignment/read can also observe invalidated internal storage. The normal serialized bridge queue does not serialize the independent watcher thread. This is distinct from the device loss/fallback behavior itself: the finding concerns unsynchronized cross-thread access to the state used to decide when to report a returned output or close a missing input.

**Suggested verification/fix:** Put watcher-visible selection/configuration state behind a dedicated mutex and take consistent snapshots before the watcher evaluates device presence, or publish immutable snapshots with an appropriate synchronization mechanism. Keep device enumeration and callbacks outside the state lock where possible. Add a deterministic test that repeatedly changes the selected input/output while the watcher scans, and run it under ThreadSanitizer.

**Confidence:** Confirmed source-level unsynchronized read/write paths. No ThreadSanitizer run, concurrent device-switch reproduction, desktop build, or physical-device test was performed.

## Review pass update — desktop bridge device-watcher concurrency

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/desktop/shared/bridge_session.cpp/.h` (`hello`, `devOpen`, `devWatch`, `devFallback`, watcher startup and shutdown)
- `native/desktop/shared/audio_devices.cpp/.h` (device identity and selection model)
- `native/desktop/shared/input_capture.cpp/.h` (capture callback, drain worker, control operations)
- `native/desktop/tests/test_audio_devices.cpp` (device selection, cache and exclusive-mode coverage)

**Result:** NAT-035 is an additional reportable concurrency issue. The watcher is a separate thread started after a live `hello`; the bridge worker continues to process page-originated `dev.open` messages and updates the same ordinary C++ state that the watcher reads. Existing audio-device tests cover selection and cache behavior but do not exercise concurrent watcher reads against selection changes. The inspected input-capture callback/drain ownership and device merge/selection logic did not yield another independently reportable issue in this pass.

**Verification limit:** Source and test inspection only. No builds, tests, ThreadSanitizer, device-switch stress test, or physical audio-device run was performed. The report now has 34 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-035); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.


## NAT-036 — Android live A5 reset races the active audio callback

**Severity:** P2  
**Status:** Confirmed source-level data race

**Affected paths:**
- `native/android/app/src/main/cpp/live_jni.cpp` (`dataCallback`, `nativeRtReset`, live-engine startup)
- `native/core/include/thunder/rtlog.h` (`rtlog_reset`, `rtlog_begin`, `rtlog_end`, `rtlog_read`)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (`startGate`)

**Issue:** The live audio callback calls `rtlog_begin(&g_lrt, ...)` and `rtlog_end(&g_lrt, ...)` without taking `g_dev`. The JNI entry point `nativeRtReset()` takes `g_dev` and then calls `rtlog_reset(&g_lrt, ...)`, but the callback does not participate in that lock, so this does not serialize the reset against callback access. Although the logger's counters are atomic, `rtlog.begin_ns`, `rtlog.sample_rate`, and `rtlog.settle_frames` are ordinary non-atomic fields. `rtlog_reset()` writes those fields while `rtlog_begin()` / `rtlog_end()` read or write them, producing C++ data races and undefined behavior. The live A5 gate calls `nativeRtReset()` from `LiveEngine.startGate()` while the output stream is already running, so this is not limited to initialization. `nativeRtSnapshot()` can also read the ordinary `sample_rate` field while a reset writes it.

The separate N0 JNI host demonstrates a safer pattern: it sets an atomic reset request and lets the audio callback perform `rtlog_reset()` at its own callback boundary. The live JNI host currently performs the reset directly from the caller thread instead.

**Suggested verification/fix:** Make the live host use a callback-consumed atomic reset request, with the callback applying `rtlog_reset()` before beginning the next measured block. Ensure the snapshot path does not race a reset of the non-atomic configuration fields (for example, publish the sample rate/configuration safely or take a coherent snapshot). Add a concurrent reset/callback test and run ThreadSanitizer on the Android host path.

**Confidence:** Confirmed from source-level call paths and the logger's field declarations. No runtime race reproduction or sanitizer run was performed.

## Review pass update — Android live diagnostics reset synchronization

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/live_jni.cpp` (`dataCallback`, `nativeRtReset`, `nativeRtSnapshot`, live-engine startup)
- `native/core/include/thunder/rtlog.h` (logger field declarations and reset/begin/end/read operations)
- `native/android/app/src/main/cpp/a5_xrun.h` (atomic xrun-run accounting)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (`startGate`)

**Result:** NAT-036 is an additional reportable concurrency issue. The live host resets the shared drift logger from a JNI caller thread while the audio callback is using it; the device mutex does not protect the callback. The logger's atomic counters do not make its three ordinary configuration/timing fields safe for concurrent reset. The N0 host's callback-consumed reset-request pattern is an existing in-repository example of the safer ownership model. No additional independent issue was retained from this focused diagnostics pass.

**Verification limit:** Source inspection only. No Android build, tests, concurrent gate/reset reproduction, ThreadSanitizer, emulator, or physical-device run was performed. The report now has 35 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-036); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.


## NAT-037 — Android explicit Stop does not invalidate a queued audio-focus resume

**Severity:** P2  
**Status:** Confirmed source-level state-machine race

**Affected paths:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveSession.kt` (`afterUserStop`, `onFocusChange`, session executor)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (`stop`)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LivePolicy.kt` (transient-loss / gain transitions)

**Issue:** A transient audio-focus loss while playing sets `armed = true` and queues `STOP_AND_REMEMBER` work on the single-thread session executor. A later focus `GAIN` callback decides `RESUME`, clears `armed`, and queues a `nativePlay(rememberedRow)` action on that executor. The user's explicit Stop path (`LiveEngine.stop()` -> `LiveSession.afterUserStop()`) clears `armed` and abandons focus, but it does not synchronize that state change with `focusLock` (unlike `disarm()`), nor does it invalidate a `RESUME` action that has already been decided and queued. Thus an interleaving in which the focus callback decides/queues RESUME immediately before the user's Stop, but the executor runs the queued RESUME after the stop's native transport-stop call, can restart playback after an explicit user Stop. The `armed` field being volatile provides visibility, but does not cancel already queued work or make the decision-and-enqueue sequence atomic with the explicit Stop.

This is distinct from the pure `FocusPolicy` quick-callback tests: those verify ordering among focus callbacks, but do not model a user Stop racing a previously queued focus-resume action.

**Suggested verification/fix:** Add a focus/resume generation token protected by `focusLock`. Capture it when deciding a focus action, increment/invalidate it on explicit Stop, new page-session disarm, and detach, and have queued RESUME work re-check the token immediately before calling `nativePlay`. Consider serializing explicit Stop and focus actions through the same executor so their observable order is deterministic. Add a deterministic latch-based test that pauses a queued RESUME, issues explicit Stop, then releases the worker and asserts that playback is not restarted.

**Confidence:** Confirmed source-level race between independently callable Stop and focus-callback paths. No Android runtime reproduction or test execution was performed.

## Review pass update — Android service and audio-focus lifecycle

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderService.kt` (foreground-service start/stop, task removal, destruction)
- `native/android/app/src/main/java/app/thunderplus/nativetest/MainActivity.kt` (activity lifecycle and foreground/background transitions)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveSession.kt` (focus, media-session callbacks, ticker, detach)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (start/stop/shutdown ordering)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LivePolicy.kt` and `native/android/app/src/test/java/app/thunderplus/nativetest/LivePolicyTest.kt` (focus policy and existing callback-order tests)
- `native/android/app/src/main/java/app/thunderplus/nativetest/EngineCoordinator.kt` and `native/android/app/src/test/java/app/thunderplus/nativetest/EngineCoordinatorTest.kt` (generation-bound poller shutdown)
- `native/android/app/src/main/java/app/thunderplus/nativetest/OrderedWorker.kt` (serialized native lifecycle work)
- `native/android/app/src/main/cpp/live_jni.cpp` (JNI engine ownership and transport calls)

**Result:** NAT-037 is an additional reportable Android lifecycle/state-machine race. The service task-removal path deliberately performs recovery and engine shutdown before stopping the service, and the engine coordinator's abandoned-poller handling is generation-bound and covered by focused JVM tests; neither yielded a separate finding in this pass. The audio-focus policy tests cover back-to-back focus callbacks, but not explicit user Stop racing a queued automatic RESUME.

**Verification limit:** Source and test-design inspection only. No Android build, JVM tests, emulator/device run, audio-focus event injection, or concurrent Stop/GAIN reproduction was performed. The report now has 36 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-037); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-038 — Android test-core poller startup can strand an opened native engine when thread creation fails

**Severity:** P2  
**Status:** Confirmed source-level startup rollback gap

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/EngineCoordinator.kt`, `EngineCoordinator.begin()`
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderHost.kt`, `startLocked()` and `ensureRunning()`
- `native/android/app/src/test/java/app/thunderplus/nativetest/EngineCoordinatorTest.kt`, existing begin-failure coverage

**Issue:** `EngineCoordinator.begin()` first calls `startNative()`, which opens the native test core and audio output. After that succeeds, it increments/publishes the generation and sets `running = true`, constructs a Java `Thread`, stores it in `poller`, and calls `Thread.start()`. There is no rollback if thread construction or startup throws (for example, native thread creation fails under resource pressure). In that case the native core has already started, while the coordinator remains marked running with a poller that never entered its loop. A later `shutdown()` sets `running = false` and joins the unstarted thread, but `exitedGen` can never reach this generation; it therefore marks the generation abandoned. Since no poller exists to run `onExit()`, `abandonedGen` is never cleared, `awaitSettled()` cannot succeed, and every subsequent `begin()` returns `BUSY`. The native core is also never passed to `stopNative()` on this path. In `ThunderHost.ensureRunning()`, the bounded retries then leave the N0 test engine unavailable for the remainder of the process.

The existing `failedNativeStartLeavesNothingRunning` test covers only `startNative() == false`; it does not cover failure after native startup succeeds but before the poller actually starts.

**Suggested verification/fix:** Make poller creation/start part of a rollback-safe startup transaction. If construction or `Thread.start()` fails, restore coordinator state for the unpublished generation and call `stopNative()` exactly once before returning a failure (while preserving the `ops` serialization). Add an injectable thread factory/start hook so a deterministic test can fail after `startNative()` succeeds, then assert the native stop occurs once, `isRunning` and `hasAbandoned()` are false, and a subsequent generation can start normally.

**Confidence:** Confirmed source-level state/ownership gap conditional on thread construction or startup failure. No Android runtime thread-creation failure, build, JVM test, or device run was performed.

## Review pass update — Android test-core poller startup failure

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/EngineCoordinator.kt` (`begin`, generation publication, poller start, shutdown and abandoned-generation handling)
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderHost.kt` (`startLocked`, `ensureRunning`, native test-core ownership)
- `native/android/app/src/test/java/app/thunderplus/nativetest/EngineCoordinatorTest.kt` (existing native-start failure, normal shutdown and abandoned-poller tests)

**Result:** NAT-038 is an additional reportable startup rollback issue. The coordinator's abandoned-generation mechanism is correct for a poller that actually entered its loop and later exits, but it assumes that a poller exists to discharge an abandoned generation. The startup sequence publishes `running` and opens the native core before `Thread.start()`, without handling a failure between those operations. Existing tests exercise native-start failure and slow/abandoned pollers, but not thread creation/start failure after native startup.

**Verification limit:** Source and test-design inspection only. No builds, JVM tests, fault injection, sanitizers, emulators, or physical Android runs were performed. The report now has 37 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-038); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.

## NAT-039 — Switching from the live engine to the N0 test core leaves the live session attached and its audio focus held

**Severity:** P2  
**Status:** Confirmed source-level lifecycle gap

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt`, `shutdown()` and `shutdownAndWait()`
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderHost.kt`, `ensureRunning()` and `startLocked()`
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderService.kt`, `onStartCommand()`, `onDestroy()`
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveSession.kt`, `attach()`, `detach()`, `abandonFocus()`, and `tick()`

**Issue:** The N0 test-core takeover path shuts down the live native engine but does not detach the Android live session. `ThunderHost.ensureRunning()` calls `LiveEngine.shutdownAndWait()` before starting the test core. That invokes `LiveEngine.shutdown()`, which clears the live-engine state and releases the wake lock, but does not call `LiveSession.afterUserStop()`, `LiveSession.abandonFocus()`, or `LiveSession.detach()`. The test-core start then starts the same `ThunderService` with the TEST mode extra. If that service was already running for live playback, Android delivers another `onStartCommand()` to the existing service instance; the TEST branch posts the test notification but does not detach the live session. `LiveSession.detach()` is otherwise only called from the service's `onDestroy()`, and the service remains alive while the test core is running.

Consequently, a live session that had acquired audio focus can keep that focus request and its active `MediaSession` registered throughout the N0 test-core run. Its 500 ms ticker also remains scheduled; it returns early when `LiveEngine.active` is false, so it does not reach the later idle-focus-release logic in `tick()`. The live media session's last published playback state/metadata can also remain stale because the test-mode service path does not refresh or deactivate it. This is a distinct lifecycle boundary from NAT-037: NAT-037 is an explicit Stop racing an already queued focus resume, while this issue is the N0 engine handover leaving the old Android session attached after the live engine is shut down.

**Suggested verification/fix:** Make the live-to-test takeover explicitly end the Android live session before the TEST service mode is installed: abandon audio focus, invalidate pending focus-resume work, deactivate/release the media session and unregister device/noisy callbacks, and stop its ticker. If the service is intentionally shared, add an idempotent mode-transition method rather than relying on `onDestroy()`. Add an Android/JVM-testable lifecycle test that attaches a live session, acquires focus, performs N0 takeover without destroying the service, and verifies focus is abandoned, the media session is inactive, callbacks/ticker are detached, and the test-core service remains operational.

**Confidence:** Confirmed source-level handover omission from the inspected call paths. The retained focus and stale media-session behavior were not reproduced on an Android device; no Android build or runtime test was performed.

## Review pass update — Android live-to-test engine handover

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveEngine.kt` (shutdown and N0 takeover ordering)
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderHost.kt` (test-core ensure/start and foreground-service mode request)
- `native/android/app/src/main/java/app/thunderplus/nativetest/ThunderService.kt` (LIVE/TEST command dispatch and service destruction)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveSession.kt` (audio focus, media session, callback registration, ticker and detach behavior)

**Result:** NAT-039 is an additional reportable Android lifecycle issue. The native live engine is shut down before the N0 core starts, but the Android session's cleanup is tied to service destruction rather than the live-to-test mode transition. The existing service instance can remain alive and switch its foreground notification to TEST without invoking `LiveSession.detach()`; the inactive-live ticker then returns before it can release idle focus. This pass did not add a duplicate of NAT-037.

**Verification limit:** Source and test-design inspection only. No Android build, JVM tests, emulator/device run, audio-focus instrumentation, or service-mode transition reproduction was performed. The report now has 38 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-039); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.


## NAT-040 — Android MIDI host startup can publish a half-started host if sender-thread creation fails

**Severity:** P2  
**Status:** Confirmed source-level startup rollback gap

**Locations:**
- `native/android/app/src/main/cpp/midi_out.cpp`, `MidiHost::engineStart()`, `engineStartExternal()`, and `startLocked()` (approximately lines 140–174)
- `native/android/app/src/main/cpp/jni.cpp`, `NativeEngine.nativeStart()` (owned MIDI host startup)
- `native/android/app/src/main/cpp/live_jni.cpp`, live-engine startup (external MIDI host startup)

**Issue:** `MidiHost::startLocked()` creates `thunder_midiout`, publishes `h_` / `o_` and the external-ownership flag, configures the output, and clears the stop flag before constructing the sender with `sender_ = std::thread(&MidiHost::senderMain, this)`. If `std::thread` construction throws (for example, resource exhaustion), there is no rollback or local exception boundary. The host is left with non-null `h_` and `o_`, but no sender and `running_ == false`. A later `engineStart()` or `engineStartExternal()` returns true immediately because it tests only `h_`, falsely reporting a usable MIDI host. In the owned path, the exception also bypasses the caller's ordinary false-return cleanup of the newly created `thunder_midi`; in the external path, the live engine's startup caller has no MIDI host and the host retains stale partial state until a later explicit stop. The JNI startup entry points do not establish a C++ catch boundary around these calls, so the thread-creation exception can also escape the native entry point rather than becoming the documented non-fatal MIDI-start failure.

This is distinct from NAT-033, which concerns exceptions thrown during the lifetime of an already-running MIDI sender thread, and NAT-014, which concerns desktop MIDI manager reader/scan worker startup.

**Suggested verification/fix:** Treat sender creation as the final step of a rollback-safe transaction. Catch thread-construction failure inside `startLocked()`, restore `stop_`, free `o_`, clear the published pointers/ownership and reset startup state; ensure the owned caller frees its core exactly once. Do not let the public start methods report success solely because `h_` is non-null—require a fully started sender (or a separate explicit startup state). Add an injectable sender-thread factory and test both owned and external startup failures, checking `running() == false`, no retained output object, correct core ownership, and successful subsequent startup. Also contain unexpected C++ exceptions at JNI boundaries.

**Confidence:** Confirmed from source-level initialization order and callers; the triggering thread-creation failure is conditional. No Android build, JNI fault injection, JVM test, emulator, or physical-device run was performed.

## Review pass update — Android MIDI output startup rollback

**Additional files inspected on the current `native` head (`337a8c01c80c37ad3e910acfc9ae281be9093027`):**
- `native/android/app/src/main/cpp/midi_out.cpp/.h` (`engineStart`, `engineStartExternal`, `startLocked`, sender lifecycle and ownership)
- `native/android/app/src/main/cpp/jni.cpp` (N0/test-core MIDI host startup and stop)
- `native/android/app/src/main/cpp/live_jni.cpp` (live-core external MIDI host startup and stop)
- `native/tests/test_android_midi_sink.cpp` (host start/stop and sender behavior tests)

**Result:** NAT-040 is an additional reportable Android MIDI lifecycle issue. The sender-thread construction occurs after the host publishes its core/output pointers, but there is no exception rollback; the early `if (h_) return true` then mistakes that partial state for a successful start. Existing MIDI sink tests exercise normal start/stop, sender delivery and shutdown, but do not inject sender-thread construction failure. The already-recorded NAT-033 sender-thread runtime exception issue is separate and was not duplicated.

**Verification limit:** Source and test inspection only. No builds, tests, JNI fault injection, sanitizers, emulator, or physical Android runs were performed. The report now has 39 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-040); NAT-010 remains withdrawn. The audit remains an interim static-review handoff, not a completed audit or runtime verification.


## Review pass update — pump-synth live twins and Android MIDI integration

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d` (the native branch advanced four commits beyond the previous pass's pinned head).

**Additional files inspected:**
- `native/core/src/engine/live_pool.cpp/.h` — pump-synth live-node creation, four-lane event merge, instance binding/release, parameter updates, modulation and output path
- `native/core/src/engine/pumpsynth.cpp/.h` — `PsynLiveInst`, source warming, bounded warm loop, live priming and instance lifecycle
- `native/core/src/live/live_host.cpp` — `padLive` update/rebuild decision, `psyn_warm_for` before publishing live parameter changes, audio-side application
- `pump/synth/pump-synth-engine.js` — page-side live/fixed parameter contract
- `native/android/app/src/main/cpp/live_jni.cpp`, `midi_jni.cpp`, `midi_in.cpp/.h`, `jni.cpp` — Android startup, MIDI reader lifecycle and JNI integration
- `native/tests/test_live_psyn.cpp`, `test_android_live_engine.cpp`, `test_android_midi_in_fuzz.cpp`, `test_android_midi_live.cpp` — current targeted coverage

**Result:** No additional distinct finding retained in this pass. In particular, the apparent risk that PRISM / ZIP / BREAK parameter changes could trigger lazy source warming on the audio thread is guarded in `LiveHost::padLive`: `psyn_warm_for` finishes the requested sources on the control thread before the parameter message is published. The Android MIDI input reader's thread-construction failure also occurs inside the already-recorded JNI startup exception/cleanup exposure (NAT-002); I have not duplicated that broad startup finding. The four commits since the previous pinned head add the pump-synth live twins and associated tests; those paths have now received a focused source-level review.

**Verification limit:** Read-only source and test inspection. No builds, CTest, Android Gradle/NDK build, sanitizers, JNI fault injection, emulator, or physical-device run was performed. The report remains at 39 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-040); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit or runtime verification.


## NAT-041 — Native shell CI does not run when packaged root web assets change

**Severity:** P2  
**Status:** Confirmed CI trigger/path-filter gap

**Locations:**
- `.github/workflows/native-android.yml`, `push.paths` and `pull_request.paths`
- `.github/workflows/native-desktop.yml`, `push.paths` and `pull_request.paths`
- `native/android/app/build.gradle.kts`, `copyWebAssets`
- `native/desktop/cmake/copy_web.cmake` and `native/desktop/CMakeLists.txt`, `tpd_bundle_web`

**Issue:** The Android workflow builds an APK from repository-root assets (`index.html`, `manifest.webmanifest`, root `*.js`, and the `chains/`, `waves/`, `core/`, `fonts/`, `icons/`, `sounds/`, `wavetables/`, `pump/`, and `lxr/` trees). The native desktop shell also bundles root assets: `index.html`, `manifest.webmanifest`, `master-worklet.js`, `thunder-core-client.js`, `core/`, `icons/`, `fonts/`, `waves/`, `chains/`, `pump/`, `sounds/`, `wavetables/`, optional `lxr/`, and `THIRD_PARTY_NOTICES.md`. But `.github/workflows/native-android.yml` triggers only for `native/**` or its own workflow file, and `.github/workflows/native-desktop.yml` likewise filters to native source/build paths and its own workflow file; neither filter includes the repository-root web assets it packages. A root-only change (for example `index.html`, `pump/synth/pump-synth-engine.js`, `master-worklet.js`, or `icons/plus-icon-512.png`) therefore does not schedule the corresponding native shell build, even though it changes the shipped app bundle and may break the WebView integration. The general `tests.yml` workflow runs on pull requests, but its push trigger is limited to `beta` and `main`; it does not replace native shell packaging/build checks on direct pushes to `native`. This is a CI blind spot rather than a source-code defect.

**Suggested verification/fix:** Expand both native shell workflow path filters to include every root asset path consumed by their packaging steps (including `index.html`, `manifest.webmanifest`, root JS, icons, and the listed asset trees), or use a broader trigger for the native branch. Add a workflow-path test or documented change matrix so future asset additions cannot silently fall outside the filters. Verify that root-only asset changes on `native` schedule both the Android APK and desktop shell jobs, while unrelated files still do not.

**Confidence:** Confirmed by comparing both shell workflows' path filters with the Gradle asset-copy and CMake web-bundle inputs. No workflow was dispatched and no APK or desktop shell was built in this review.

## Review pass update — native shell packaged-asset CI triggers

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `.github/workflows/native-android.yml` — push / pull-request path filters and Android APK build job
- `.github/workflows/native.yml` — native core workflow triggers
- `.github/workflows/native-desktop.yml` — push / pull-request path filters and desktop shell build jobs
- `.github/workflows/tests.yml` — push and pull-request triggers
- `native/android/app/build.gradle.kts` — exact Android web-asset copy inputs
- `native/desktop/cmake/copy_web.cmake` and `native/desktop/CMakeLists.txt` — exact desktop web-bundle inputs and packaging task

**Result:** NAT-041 is an additional reportable CI coverage gap affecting both native shell packages. Android and desktop bundle root-level web assets, but their workflows' path filters observe only native source/build paths and their own workflow files. The existing Node/browser test workflow does not run on direct pushes to `native`, and on pull requests it does not build either native shell package. The report now has 40 retained findings (NAT-001 through NAT-009, NAT-011, and NAT-012 through NAT-041); NAT-010 remains withdrawn.

**Verification limit:** Workflow and build-script inspection only. No GitHub Actions workflow was dispatched, no APK was assembled, and no source, test, or workflow file was changed.


## Review pass update — Android .thunder project-load JNI wrapper

**Additional path inspected on the current `native` head (`2d00379922db522f556bc7f02bbbef12cd34889d`):**
- `native/android/app/src/main/cpp/live_jni.cpp`, `LiveNative.nativeLoadProject()` (lines 653–715)

**Result:** This pass found another entry point covered by the same exception-boundary defect as NAT-029, so it is recorded as an expansion of NAT-029 rather than a duplicate finding. `nativeLoadProject()` copies the complete page-supplied project into a shared string, extracts and parses song/kit members, constructs a `PadSet`, renders kit pads, builds slot/removal vectors and shared response state, then constructs the JSON response. These allocations and rendering operations occur outside any JNI-level `try/catch`; the core API's own exception translation cannot catch wrapper allocations before or after its control call. A `std::bad_alloc` or another C++ exception can therefore unwind out of this JNI method. This is the project-import counterpart to the already documented song/kit load paths in NAT-029.

**Coverage gap:** No allocation-failure injection or JNI-level test was found in this pass for failure during project-byte copying, `PadSet` construction/rendering, slot-vector growth, or response construction. The report's existing NAT-029 verification recommendations apply.

**Verification limit:** Read-only source inspection. No Android build, JNI runtime fault injection, emulator, or device run was performed. No source, test, build, or configuration files were changed; the retained finding count remains 40 (NAT-001–009, NAT-011–041; NAT-010 withdrawn).


## NAT-042 — Android live JNI array adapters allow allocation exceptions to escape into the VM

**Severity:** P2  
**Status:** Confirmed source-level JNI exception-boundary gap

**Locations:**
- `native/android/app/src/main/cpp/live_jni.cpp`, `bytesOf()` (lines 800–805), used by `nativeFxPlan()`, `nativeMasterConfig()`, and `nativeChainEdit()`
- `native/android/app/src/main/cpp/live_jni.cpp`, `nativeVarSet()` (lines 948–953)
- `native/android/app/src/main/cpp/live_jni.cpp`, `nativeFxParam()` (lines 983–986)
- `native/android/app/src/main/cpp/live_jni.cpp`, `nativeFxValues()` (lines 996–1001)
- `native/android/app/src/main/cpp/live_jni.cpp`, `nativePadChop()` (lines 1057–1068)

**Issue:** These page-facing JNI adapters allocate C++ storage before posting work to the live engine's control thread, but do not establish a JNI-level exception boundary around those allocations. The shared `bytesOf()` helper allocates a shared vector and resizes it; `nativeVarSet()` allocates a caller-sized float vector; `nativeFxParam()` allocates a shared fixed array; `nativeFxValues()` allocates a shared double vector; and `nativePadChop()` allocates and resizes a vector from the supplied Java array. The FX-plan, master-config and chain-edit entry points inherit the same `bytesOf()` failure path. A `std::bad_alloc` (or another C++ exception from the wrapper work) can therefore unwind through the JNI native method instead of returning a stable error code. The core API's exception translation cannot protect these wrapper allocations because they happen before the `eng->call()` / C API boundary.

This is separate from NAT-012's caller-sized allocation and core-limit ordering, and from NAT-029's song/kit/project loading wrappers: this finding covers the ordinary live-control array adapters.

**Suggested verification/fix:** Put a shared exception-translation guard around each JNI entry point (or route all live JNI calls through one guarded adapter), translating allocation failures to a documented status code while preserving any pending Java exception from JNI array access. Keep the guard around both the copy/allocation and the control call. Add allocation-failure injection for the shared byte helper, float/double vector construction and resize, and response/control preparation; verify Java receives a controlled failure and the process remains alive.

**Confidence:** Confirmed source-level missing JNI exception boundary around the listed throwing allocations. No JNI fault injection, Android build, emulator, or device run was performed.


## NAT-043 — PutStore chunk-offset arithmetic can overflow and escape the bridge worker

**Severity:** P2  
**Status:** Confirmed source-level integer-overflow / malformed-input failure

**Locations:**
- `native/android/app/src/main/java/app/thunderplus/nativetest/BridgeTranslator.kt:347-349` (`o * 4 + bytes.size` range check, followed by narrowing conversions for array and BitSet offsets)
- `native/android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:52-58` (chunk worker catches and logs exceptions but sends no `put.done` failure response)
- `native/android/app/src/test/java/app/thunderplus/nativetest/BridgeTranslatorTest.kt` (PutStore tests cover ordinary out-of-range offsets but not Long overflow boundaries)

**Issue:** The put header's `o` is read as a signed 64-bit value, but the byte-range check computes `o * 4 + bytes.size` without first bounding `o` or using overflow-safe arithmetic. For a valid in-flight transfer with a 16-byte destination, a header containing `o = 9223372036854775807` and a four-byte chunk makes the multiplication/addition wrap to zero. The range check therefore passes; the subsequent `(o * 4).toInt()` narrows to `-4`, and `System.arraycopy` throws `IndexOutOfBoundsException`. The exception reaches `LiveBridge.onBytes()`, whose catch only logs it; no `put.done {ok:false}` response is emitted, and the pending transfer remains held until a later sweep. Other overflow/narrowing combinations can also invalidate the BitSet range calculation. This is page-controlled transfer metadata, so malformed input can break the transfer protocol and strand its accounting until cleanup.

**Suggested verification/fix:** Validate the offset in float units before multiplication/narrowing (for example, require `o >= 0` and `o <= p.frames - bytes.size / 4` after confirming whole-float chunk size), then compute the byte offset only after the bound is proven. Avoid unchecked `Long` to `Int` conversions for both the copy and BitSet endpoints. Ensure every rejected chunk drops its PID's pending allocation where appropriate and emits the documented failure completion. Add tests for `Long.MAX_VALUE`, values around `Long.MAX_VALUE / 4`, negative offsets, and a final chunk at the exact end; assert no exception, no retained pending bytes after rejection, and a failure completion response.

**Confidence:** Confirmed by direct arithmetic and source inspection. The existing JVM test suite has no extreme-offset case. No test execution or Android runtime reproduction was performed.


**Cross-platform scope update (desktop counterpart):**
- `native/desktop/shared/put_store.cpp:47-48` performs the analogous check as `(uint64_t)h.o * 4 + nb > data.size()`, then uses `(size_t)h.o * 4` for pointer arithmetic and `h.o + nb/4` for range tracking. The unsigned multiplication/addition can wrap for a large positive offset just as the Kotlin `Long` expression does. Unlike the Android path's checked array copy, the desktop path can form an invalid pointer and pass it to `memcpy`, which is undefined behaviour and may corrupt memory or crash.
- `native/desktop/tests/test_put_store.cpp` covers ordinary out-of-range offsets but does not exercise the signed/unsigned overflow boundary.
- `BridgeSession::run()` catches `std::exception`, but this does not make an out-of-bounds `memcpy` safe; undefined behaviour is not required to throw.

The same fix and regression cases must be applied to both platform implementations (and their duplicated tests) to keep the documented Android/desktop PutStore parity.


## NAT-044 — Desktop input startup can leave a live capture device without its drain worker

**Severity:** P2  
**Status:** Confirmed source-level startup rollback gap

**Locations:**
- `native/desktop/shared/input_capture.cpp`, `InputCapture::open()` (after `AudioIn::start()`, around lines 43–48)
- `native/desktop/shared/input_capture.cpp`, `InputCapture::close()` (cleanup path)
- `native/desktop/tests/test_input_capture.cpp` (normal open/start/close coverage; no drain-thread creation failure injection)

**Issue:** `InputCapture::open()` starts the OS capture device first, moves it into `in_`, sets `run_ = true`, and only then constructs the drain worker with `th_ = std::thread([this] { drain(); })`. If thread construction throws (for example, `std::system_error` when the process cannot create another thread), there is no rollback in `open()`. The exception propagates to the caller, but the object still owns an already-started input device, `isOpen()` reports true, and `run_` remains true while no drain thread exists. The capture callback continues pushing into the ring until it fills and begins dropping input. This violates the method's documented failure contract that a failed open leaves the previous input closed and returns false with an error; it can also leave the caller believing input setup failed while the device remains active.

The bridge worker catches `std::exception` around message execution, so a thread-construction exception can become a generic shell error rather than terminating that worker. That catch does not restore `InputCapture` to a closed state. This is distinct from NAT-014's desktop MIDI worker startup gap and NAT-005's exception escaping an already-running capture drain worker: this finding is the failure to create the drain worker after the capture device has successfully started.

**Suggested verification/fix:** Make input startup transactional. Prefer creating the drain worker before starting the device (with a safe startup gate), or catch thread-construction failure and synchronously stop/close the device, clear `in_`, reset `run_`, free the ring, and restore the closed state before returning false. Add an injectable thread-launch seam or deterministic failure hook; assert `open()` returns false, `isOpen()` is false, the fake device has been closed, no callbacks continue, and a subsequent open succeeds.

**Confidence:** Confirmed from source initialization order and cleanup paths; thread-creation failure is conditional. No fault injection, build, test execution, or physical audio-device run was performed.

## Review pass update — desktop input-capture startup and worker lifecycle

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/desktop/shared/input_capture.cpp/.h` — input device open/start/close, capture callback, ring drain worker and take lifecycle
- `native/desktop/shared/audio_in.h` and `audio_miniaudio.cpp` — capture-device callback contract and miniaudio device lifetime
- `native/desktop/shared/bridge_session.cpp` — bridge worker exception handling and recording command dispatch
- `native/desktop/tests/test_input_capture.cpp` and `test_audio_session.cpp` — capture and session lifecycle coverage

**Result:** NAT-044 is an additional desktop input lifecycle issue. The capture device is started and published into `in_` before the drain thread is constructed. A thread-construction exception is caught at the bridge-message boundary, but that boundary does not roll back the already-running capture stream or the `InputCapture` state. Existing tests cover ordinary device-open failure, successful capture, device loss and normal close/reopen; they do not inject drain-thread construction failure. NAT-005 remains a separate failure mode after the drain thread has started.

**Verification limit:** Read-only source and test inspection. No builds, CTest, thread-creation fault injection, sanitizers, or physical audio-device runs were performed. No application source or tests were changed. The report now has 43 retained findings (NAT-001–009, NAT-011–044); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit or runtime verification.


## NAT-045 — Desktop live-engine thread startup can strand the MIDI-attached engine

**Severity:** P2  
**Status:** Confirmed source-level partial-startup cleanup gap

**Locations:**
- `native/android/app/src/main/cpp/live_engine.cpp`, `LiveEngine::startThreads()` (control, poller and optional renderer thread construction)
- `native/desktop/shared/live_host.cpp`, `LiveHost::start()` (MIDI attach before `startThreads()`; no exception rollback around the call)
- `native/desktop/shared/midi_manager.cpp`, `MidiManager::engineAttach()`, `engineStopping()` and `engineDetached()`
- `native/desktop/tests/test_live_host.cpp` (normal start/shutdown/restart coverage; no worker-thread creation failure injection)

**Issue:** `LiveEngine::startThreads()` sets `run_` true before constructing its worker threads, then creates `control_`, `poller_`, and (when configured) `renderer_` sequentially. If a later `std::thread` construction throws, earlier workers remain running and `run_` remains true; the method has no local rollback. In the desktop startup sequence, `LiveHost::start()` first calls `midi_->engineAttach(eng, sr)`, and only then calls `eng->startThreads()`. A successful `MidiManager::engineAttach()` starts the external MIDI host, sets `on_ = true`, and stores a shared pointer to the engine in `MidiManager::eng_`. The subsequent `startThreads()` call is not caught by `LiveHost::start()`, and the host has not yet published the engine into its own `eng_` slot or installed `out_`; consequently the normal `teardownLocked()` rollback is bypassed.

The local engine pointer going out of scope does not necessarily destroy the engine: the MIDI manager's retained shared pointer keeps it alive. If thread creation failed after one worker started, that worker can continue against an engine the host reports as not started; if the first thread creation failed, the retained engine can remain marked running without a control worker. The external MIDI host also remains attached/on because neither `engineStopping()` nor `engineDetached()` is called on this exceptional path. A later start can therefore encounter stale MIDI-host state, in addition to the leaked/partially running engine. This is distinct from NAT-014's desktop MIDI reader/scan startup path, NAT-040's Android MIDI sender startup, and NAT-044's capture-drain worker startup.

**Suggested verification/fix:** Make `LiveEngine::startThreads()` transactional: on any thread-construction exception, clear `run_`, wake waiters, join every thread already created, and leave all thread members non-joinable before rethrowing or returning an error. Also guard the desktop host's startup sequence so a failure after `engineAttach()` calls the matching MIDI stop/detach operations and closes the opened output before returning a documented startup error. Add an injectable thread-launch seam and test failures at the control, poller and renderer construction points with MIDI enabled; assert no worker remains running, the MIDI service is detached/off, the output is closed, `host.active()` is false, and a subsequent start succeeds.

**Confidence:** Confirmed from startup ordering, shared ownership and missing rollback paths; actual thread-resource exhaustion is conditional. No fault injection, build, test execution, sanitizer, or audio/MIDI runtime test was performed.


## Review pass update — desktop live-engine worker startup rollback

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/android/app/src/main/cpp/live_engine.cpp/.h` — sequential worker creation in `startThreads()`, run flag and stop/join behavior
- `native/desktop/shared/live_host.cpp/.h` — desktop startup ordering and teardown ownership
- `native/desktop/shared/midi_manager.cpp` — external MIDI host attachment, retained engine ownership and detach sequence
- `native/desktop/tests/test_live_host.cpp` — normal lifecycle coverage and absence of worker-launch failure injection

**Result:** NAT-045 is an additional desktop startup failure mode. The engine worker threads are created sequentially after the MIDI manager has retained the engine, but a thread-construction exception bypasses the host's normal teardown and leaves the MIDI attachment in place. The existing live-host test exercises successful startup, shutdown and restart only. This finding is separate from NAT-044's input-capture drain-thread startup failure and the existing MIDI-specific startup findings.

**Verification limit:** Read-only source and test inspection. No builds, CTest, thread-creation fault injection, sanitizers, or physical audio/MIDI runs were performed. No application source or tests were changed. The report now has 44 retained findings (NAT-001–009, NAT-011–045); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit or runtime verification.


## Review pass update — render-ahead ring and audio-device callback lifetime

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/android/app/src/main/cpp/ahead_ring.h` — SPSC ownership, acquire/release publication, wraparound, quiet-only reset/discard contract
- `native/android/app/src/main/cpp/live_engine.cpp/.h` — renderer/callback handoff, park/unpark, stop/join ordering, render-ahead status readers and hook lifecycle
- `native/tests/test_android_render_ahead.cpp` and `test_android_live_engine.cpp` — ring wrap, concurrent producer/consumer ordering, direct-vs-ahead sample parity, short reads, parked renderer, stop/destroy and callback behavior
- `native/desktop/shared/audio_miniaudio.cpp` — miniaudio output/input callbacks, notification callbacks, device uninitialization and latency snapshots
- `native/desktop/shared/audio_null.cpp` — null-output callback thread start/close/join
- `native/desktop/tests/test_live_host.cpp` and `test_audio_session.cpp` — desktop output lifecycle and hand-driven callback coverage

**Result:** No additional independently actionable defect was established in this pass. The render-ahead ring's single-writer/single-reader contract is explicit, and its tests exercise concurrent ordered transfer, wraparound, short reads, and quiet-only discard. Engine teardown stops the device callback before stopping/joining the renderer and freeing the core. Miniaudio's `close()` uninitializes the device, matching the `AudioOut::close()` contract that no callback runs after return. These observations do not validate behavior on physical devices or prove all backend-specific teardown semantics.

**Verification limit:** Read-only source and test inspection; test files were inspected but not executed. No builds, CTest, sanitizers, Android device/emulator, physical audio device, or MIDI hardware tests were run. No application source or tests were changed. The report retains 44 findings (NAT-001–009, NAT-011–045); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit or runtime verification.


## Review pass update — desktop MIDI port ownership and stop/restart paths

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/desktop/shared/midi_manager.cpp/.h` — engine attach/start/stop/detach, input reader ownership, hot-plug scans, output attachment and device-list publication
- `native/desktop/shared/midi_backend.h` and `midi_rx.h` — backend callback contract and SPSC packet-ring handoff
- `native/desktop/shared/midi_coremidi.cpp` — CoreMIDI source connection contexts, callback packet delivery, disconnect and parked-context lifetime
- `native/desktop/shared/midi_winmm.cpp` — WinMM input callback, input stop/close and parked-context lifetime, output send path
- `native/android/app/src/main/cpp/midi_in.cpp/.h` and `midi_out.cpp/.h` — parser state, sender lifecycle, port table ownership and shutdown ordering
- `native/desktop/tests/test_midi_manager.cpp` and `native/tests/test_android_midi_in_fuzz.cpp` — manager hot-plug/teardown/restart coverage and parser reference-model fuzz coverage

**Result:** No additional independently actionable finding was established in this pass. The desktop manager's input reader takes shared ownership snapshots of ports before draining; removed inputs are closed outside the registry lock, and both platform backends retain callback contexts until their callback source has been disconnected/stopped. The MIDI sender's SysEx allocation/exception path is already captured by NAT-033, so it was not duplicated. Existing manager tests cover normal hot-plug, input/output delivery, shutdown and restart; parser fuzz tests compare randomized split streams against a reference model.

**Verification limit:** Read-only source and test inspection; test files were inspected but not executed. No builds, CTest, sanitizers, CoreMIDI/WinMM hardware, Android device/emulator, or MIDI loopback tests were run. No application source or tests were changed. The report retains 44 findings (NAT-001–009, NAT-011–045); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit or runtime verification.

## NAT-046 — Null audio output can publish a running host without a callback worker

**Severity:** P2  
**Status:** Confirmed source-level startup rollback gap

**Locations:**
- `native/desktop/shared/audio_null.cpp`, `NullOut::start()`
- `native/desktop/shared/live_host.cpp`, `LiveHost::start()` (publishes engine/output state before calling `out_->start()`)
- `native/desktop/tests/test_audio_devices.cpp` (normal null-output start/close coverage; no worker-launch failure injection)

**Issue:** `NullOut::start()` sets `run_ = true` using `exchange(true)` before constructing its worker thread. If `std::thread` construction throws (for example, thread-resource exhaustion), the method exits exceptionally with `run_` still true, `open_` still true, and no joinable worker. A subsequent `start()` sees the already-true flag and returns success without creating a thread. The output therefore appears started but never calls the engine's audio callback.

This also bypasses the desktop host's normal startup rollback. `LiveHost::start()` publishes `eng_`, `out_`, `audioEng_` and related callback state before invoking `out_->start()`; unlike the explicit false-return path, an exception from the null backend is not caught and does not call `teardownLocked()`. The bridge's outer exception handling may report a command failure while the host remains active with a non-producing output until a later explicit teardown. The null backend is not just an unused stub: it is the documented no-device/headless output used by CI and the `--null-audio` path.

**Suggested verification/fix:** Make `NullOut::start()` transactional: construct the worker under a guarded startup path and restore `run_ = false` if construction fails; only report started after a joinable worker exists. Also make `LiveHost::start()` exception-safe around output startup so any thrown backend error follows the same teardown path as a false return. Add an injectable thread-launch failure test asserting startup returns a controlled error, `host.active()` is false, no callback worker remains, and a subsequent start after clearing the fault succeeds.

**Confidence:** Confirmed from state-transition ordering and the caller's missing exception rollback; actual thread-resource exhaustion is conditional. No fault injection, build, test execution, sanitizer, or audio runtime test was performed.


## Review pass update — desktop miniaudio and null-output lifecycle

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/desktop/shared/audio_miniaudio.cpp` — output/capture device initialization, start/close, data and notification callbacks, latency refresh
- `native/desktop/shared/audio_null.cpp` — null-output worker start, callback loop and join
- `native/desktop/shared/audio_in.h` and `audio_out.h` — callback and close contracts
- `native/desktop/shared/input_capture.cpp` — capture stream lifetime and drain-worker interaction
- `native/desktop/shared/audio_devices.cpp` and `native/desktop/tests/test_audio_devices.cpp` — device model, settings and null-output lifecycle tests
- `native/desktop/shared/live_host.cpp` — output startup publication and rollback path
- `native/desktop/CMakeLists.txt` — null backend usage in the headless/shared target and miniaudio shell target composition

**Result:** NAT-046 is an additional null-backend startup failure mode. The miniaudio close paths uninitialize the device before callback state is released, consistent with the interface's no-callback-after-close contract. The null backend's ordinary lifecycle is covered, but its worker-construction failure is not; its run flag is set before thread construction, and the host does not catch an exception from output startup after publishing engine state. NAT-044 remains the separate input-capture drain-thread failure.

**Verification limit:** Read-only source and test inspection; tests were inspected but not executed. No builds, CTest, thread-creation fault injection, sanitizers, Windows/macOS audio hardware, or physical audio-device runs were performed. No application source or tests were changed. The report now has 45 retained findings (NAT-001–009, NAT-011–046); NAT-010 remains withdrawn. The audit remains an interim handoff, not a completed audit or runtime verification.

## Review pass update — native macOS/Windows shell callbacks and application shutdown

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/desktop/mac/main_mac.mm` — WKWebView scheme/navigation/script-message callbacks, WebContent-process termination/reload, file-drop handling, app/window close hand-off, wake/unlock notifications, updater platform hooks, and application termination
- `native/desktop/win/main_win.cpp` — WebView2 resource/message/navigation/process-failure callbacks, dropped-file object handling, window message dispatch, close/shutdown, single-instance hand-off, COM/WebView2 release order, and updater platform hooks
- `native/desktop/shared/shell_core.cpp/.h` — ownership and shutdown ordering for API, bridge session, input, live host, and A5 logger
- `native/desktop/shared/bridge_session.cpp/.h` — bridge worker, event pump, device watcher startup/stop, exception boundary, and session teardown
- `native/desktop/shared/desktop_api.cpp/.h` and `update_check.cpp/.h` — async file IO and updater lifetime
- `native/desktop/tests/test_update_check.cpp` — close-during-update-check coverage

**Result:** No new independently actionable finding was established in this pass. The detached updater/platform lifetime race is already documented as NAT-034, and the bridge device-watcher selection-state race is already documented as NAT-035. The native shells' message callbacks validate the app origin before dispatch; the Windows WebView2 callbacks have local exception containment, and the macOS script-message handler restricts dispatch to the main `app://thunder` frame. Both shells route ordinary close requests through the page's close handshake and call `ShellCore::shutdown()` before destroying the live host. Windows closes/releases WebView2 objects before COM uninitialization. The inspected app-scheme, file-drop, navigation and process-reload paths did not reveal another issue meeting the reporting threshold.

**Verification limit:** Read-only source and test inspection. Tests were not executed; no Windows/macOS build, native shell runtime, shutdown-race reproduction, sanitizer, or physical-device test was performed. No application source, tests, or configuration were changed. The report retains 45 findings (NAT-001–009, NAT-011–046); NAT-010 remains withdrawn. The audit remains a static-review handoff, not a claim of runtime verification.


## Review pass update — desktop page bridge, binary transfer and recovery storage

**Inspected current `native` head:** `2d00379922db522f556bc7f02bbbef12cd34889d`.

**Additional files inspected:**
- `native/desktop/js/desktop_bridge.js` — desktop IPC compatibility surface, pending ask/reply handling, put/take transport, chunked render writes, dropped-file path matching, and WebView message dispatch
- `native/desktop/js/wk_shims.js` — feature-gated WKWebView canvas colour read-back shim
- `native/desktop/shared/put_store.cpp/.h` — put header/chunk pairing, range coverage, held-byte accounting, stale-part cleanup and ownership transfer
- `native/desktop/shared/recovery_store.cpp/.h` — recovery write/read/announce/drop and sidecar metadata
- `native/desktop/shared/bridge_translator.cpp/.h` — desktop message validation and operation translation
- Existing desktop tests for put storage, recovery/session handling, API transfers and bridge translation

**Result:** No new independently actionable finding was established in this pass. The desktop put-store numeric/range validation issues are already covered by NAT-019 and NAT-043; the chunked render transfer lifecycle and page-reload cleanup were covered in the earlier binary-transfer review. The page bridge's asynchronous ask/invoke paths clean up their timers and pending entries on the normal reply, timeout, and synchronous-post-failure paths; the WK shim is feature-checked and failure-contained. Recovery storage serializes access with its mutex and treats incomplete/malformed metadata as unavailable. No additional defect met the reporting threshold.

**Verification limit:** Read-only source and test inspection. Tests were not executed; no desktop build, browser/WebView runtime, large-transfer stress test, filesystem fault injection, or sanitizer run was performed. No application source, tests, or configuration were changed. The report retains 45 findings (NAT-001–009, NAT-011–046); NAT-010 remains withdrawn. The audit remains a static-review handoff, not a claim of runtime verification.


## Review checkpoint — first-pass static review ready for independent agent triage

**Review state:** The current first-pass review queue is ready for independent validation and prioritization. This is not a claim that every possible defect in the repository has been ruled out, nor a substitute for platform builds, tests, sanitizers or device testing.

- Repository: `matthettich/thunder-plus`
- Reviewed source branch/head: `native` / `2d00379922db522f556bc7f02bbbef12cd34889d`
- Handoff branch: `review/native-2026-12-06`
- Handoff document: `docs/port/audits/thunder-plus-native-review-2026-12-06.md`
- Retained findings: 45 (`NAT-001`–`NAT-009`, `NAT-011`–`NAT-046)); `NAT-010` is withdrawn and should not be reinstated without new evidence.
- The most recent continuation passes reviewed desktop macOS/Windows shell callbacks and shutdown, the desktop page bridge, binary transfer, put/recovery storage, and cross-checked findings against the existing NAT register.
- No application source, tests, build configuration, or workflows were modified. Only this handoff document is updated on the review branch.
- All conclusions are static source/test inspection. Tests and builds were not executed as part of this review; no sanitizer, emulator, physical audio/MIDI device, or platform runtime validation was performed.

### Prompt for the independent review agent

You are the independent reviewer for the Thunder Plus native code audit. Review the findings in `docs/port/audits/thunder-plus-native-review-2026-12-06.md` on branch `review/native-2026-12-06`. Treat each NAT entry as a hypothesis to verify, not as an established bug merely because it is documented.

Use source branch `native` at commit `2d00379922db522f556bc7f02bbbef12cd34889d` as the reviewed baseline. For every finding:
1. Re-read the exact source locations and surrounding call/lifecycle paths.
2. Independently reconstruct the failure condition and determine whether it is reachable in supported production configurations.
3. Check whether the claimed impact follows from the code, and distinguish guaranteed behavior from resource-exhaustion, timing, platform, or adversarial-input conditions.
4. Check for existing guards, rollback paths, ownership guarantees, platform contracts, or tests that invalidate or narrow the finding.
5. Attempt a minimal deterministic reproduction or fault-injection test where practical. If a build or platform runtime is unavailable, say so explicitly rather than inferring a pass.
6. Classify each item as confirmed, confirmed with narrower scope, duplicate, not reproducible, or false positive. Give source-line evidence and a concise rationale.
7. Recommend a minimal fix and focused regression test only for findings that survive verification. Do not broaden the fix beyond the demonstrated defect.

Prioritize memory safety, data races, partial-startup/shutdown failures, audio/MIDI thread lifetime, corrupted or stale state, and bridge/file-input validation. Pay particular attention to whether related findings overlap; consolidate duplicates without losing distinct failure paths. Review the withdrawn NAT-010 only to understand why it was withdrawn; do not reinstate it without fresh evidence.

Do not modify application source, tests, build files, workflows, or other project files. If asked to update the audit, edit only this handoff document and preserve its history and finding IDs. Do not claim that tests, builds, sanitizers, or device checks passed unless you actually ran them. Finish with a prioritized action list and a table of finding dispositions.


## Verification (7 Dec 2026)

**Verifier:** independent agent (Claude), working only on this document.
**Baseline:** `native` at `2d00379` (#649). All `file:line` references below are at that commit unless marked otherwise.
**Current `native` (`aad7fbf`, adds #655 per-pad live update and #658 beta sync):** `git diff 2d00379 aad7fbf -- native .github` was read. None of the cited lines changed. #655 adds `pad.set` (`nativePadSet` in `live_jni.cpp`, `LiveHost::padSet` in `live_host.cpp`). It checks `renderOnePad()`'s return, so NAT-020 does not extend to it, but it stores the patched kit whatever `rc` is, so NAT-022 does (both shells). The workflow change only adds a test target, so NAT-041 is unchanged.

**What was run (and nothing else):** two standalone sanitizer reproductions of the desktop `PutStore` on Linux x86-64 with g++ 13.3, compiling `native/desktop/shared/put_store.cpp` and `native/core/src/rt/json.cpp` directly (not the project's CMake build):
- NAT-043: a header `{"pid":1,"id":1,"c":0,"o":9223372036854774784,"n":4,"ch":1,"sr":48000}` (o = 2^63 − 1024, exact as a double) followed by a 4,100-byte chunk. With `-fsanitize=address,undefined`, AddressSanitizer reported a **heap-buffer-overflow WRITE of size 4100 in `memcpy` at `put_store.cpp:53`**. The bounds check at :52 wraps to 4 ≤ 16, and the destination is `data − 4096`.
- NAT-019: a header with `"pid":1e30`. With `-fsanitize=undefined,float-cast-overflow`, UBSan reported "1e+30 is outside the range of representable values of type 'int'" at `put_store.cpp:22`. Plain `-fsanitize=undefined` in GCC did **not** report it, because GCC does not include float-cast-overflow in `undefined`.

No CMake build, CTest, TSan, Android build, emulator, device, or audio/MIDI hardware run was done. Every other disposition rests on source reading only.

### Cross-cutting observations that change several findings

1. **C++ exceptions do not cross JNI.** `live_jni.cpp`, `midi_jni.cpp` and `jni.cpp` contain no `try`/`catch` (grep: no matches outside comments). A C++ exception leaving a JNI method finds no handler and ends in `std::terminate`, so the process aborts. On Android, the leak and stale-state consequences claimed for exception paths (NAT-002 "later start returns a stale rate", NAT-013 Android leak, NAT-017 port leak) therefore cannot be observed. The real consequence is an abort under allocation or thread-creation failure. These findings are grouped as **JNI-boundary group G1**: NAT-002, 013 (Android half), 017, 029, 042.
2. **A thread-entry function with no catch also aborts the process.** These are grouped as **worker-boundary group G2**: NAT-005, 006, 015, 016, 018, 033. Every member is conditional on an exception (in practice `bad_alloc` or a throwing host callback). The exception is NAT-005: NAT-001's unbounded gap fill is a realistic `bad_alloc` source there.
3. **Startup with no rollback when `std::thread` construction fails** is grouped as **startup group G3**: NAT-014, 030/044, 038, 040, 045, 046. Each needs thread-creation failure (resource exhaustion). NAT-040 is the most consequential because `MidiHost` is shared with the desktop (`midi_manager.cpp:36`). There the exception reaches the bridge's `std::exception` catch (`bridge_session.cpp:117`) instead of aborting, so the half-started host persists and later `engineStart*()` calls return true (`midi_out.cpp:138, 148`).
4. **The page is the app's own content.** The bridges accept only the app origin (Android listener rules `Bridge.kt:42`; desktop shells check origin). Bridge-input findings are robustness and memory-safety defects against a buggy or compromised page, not against arbitrary web content. NAT-043 stays P1 because it is memory corruption reachable from page-supplied numbers.
5. **Several Android "shell cache" findings also apply to the desktop.** `LiveHost::songLoad` (`live_host.cpp:158-164`) and `LiveHost::kitLoad` (`:184`, `:203-207`) have the same NAT-020/021/022 patterns as `live_jni.cpp`.

### Disposition table

Severity is the verifier's: P1 = memory safety or corruption reachable from bridge input; P2 = a data race or wrong behaviour on a routine path; P3 = conditional (timing, resource exhaustion, malformed input) or diagnostic-only; P4 = hygiene or a test/diagnostic path only.

| ID | Disposition | Sev | Evidence (2d00379) | Reasoning / consolidation |
|---|---|---|---|---|
| NAT-001 | Confirmed | P2 | `input_capture.cpp:125-128` gap insert before the cap check at `:138-139`; ring drops advance `frame_` regardless (`:26-27`) | The gap is as long as the drain stall, with no limit. The overshoot beyond `maxTakeBytes_` equals the gap. It is also the realistic trigger for NAT-005's `bad_alloc`. |
| NAT-002 | Confirmed (narrower scope) | P3 | `live_jni.cpp:507-509` sets `deviceInit`; throwing steps at `:510-541` (`startThreads` `:532`, `midiInStart` `:540`); no `try` in file | The exception escapes JNI and aborts the process (G1). The claimed "stale sample rate on a later start" is unreachable. |
| NAT-003 | Confirmed (narrower scope) | P4 | `fxpump.cpp:16-17` ("Not enforced here"); the only `thunder_live_create` caller is `live_engine.cpp:66`; one engine per shell | A documented API contract, not reachable in the shipped shells. A debug-only guard is enough. |
| NAT-004 | Confirmed (narrower scope) | P3 | `stop()` `:92` clears `recording_`; the drain consumes the ring asynchronously (`:136`), polling every 4 ms (`:151`) | The tail loss is whatever is still queued at stop: normally a few ms, up to the 1 s ring (`:40`) if the drain stalls. It is not counted in `lost`. The pre-start half is not a defect: frames carry their own index and `hostNs0` is derived from `curFrame0_` (`:93-96`, `:137`), so pre-roll is at most a few correctly timed ms. |
| NAT-005 | Confirmed (narrower scope) | P3 | `th_` `:47`; `drain()` `:109-153` has no catch | G2. Raised in practice by NAT-001. |
| NAT-006 | Confirmed (narrower scope) | P3 | `controlLoop` `live_engine.cpp:437-461` calls `t->fn` with no catch; threads `:93-95` | G2. |
| NAT-007 | Confirmed (narrower scope) | P4 | `audio_miniaudio.cpp:280` only counts reroutes; `refreshLatency()` only at `:234, :240`; tick hook `live_host.cpp:79-88` | Mitigated: when following the default output, `devWatch` posts `dev.rebuild` on a default-device change (`bridge_session.cpp:478-481`), which reopens and refreshes latency and name. The stale window is about one watch period plus the rebuild. It persists only where no watcher runs (headless, `devWatchMs` 0). |
| NAT-008 | Confirmed (narrower scope) | P3 | `midi_jni.cpp:125-145`; ports and parsers persist by design (comment `:123-124`) | Backlog is bounded by AMidi's queue. A partial message can complete across the boundary. |
| NAT-009 | Confirmed (narrower scope) | P3 | `midi_manager.cpp:58-63` joins the reader only; the reader `:189-213` reuses rings and parsers | Backlog is bounded by `MidiRxRing` capacity. Same session-boundary defect as NAT-008, on the desktop. |
| NAT-011 | Confirmed | P3 | `mod_clk.cpp:23-27` (`*len = n_`); `clkcores.cpp:315-319` reads `bp[i]` for `i < n`; `:62-63` reads `bp[n-1]` | Wider than stated: in `clk_spb` a zero endpoint with `a > 8` takes the `b < a - 8` branch (`:66`) and adds 16 to `o.cu`. That corrupts the wrap counter persistently, not just one slope. Reachable when a module's first block is shorter than later ones (variable direct-render callbacks). |
| NAT-012 | Confirmed (narrower scope) | P4 | `live_jni.cpp:920-924, 951-952`; `live_host.cpp:244-247` | The payload is already bounded by `PutStore`'s 256 MiB held cap (`put_store.h:20`, `BridgeTranslator.kt:297, 342`). The bridge copy is a transient 2× of accepted bytes, not the claimed 1–2 GiB. The chop `slices` array is bounded only by message size (see NAT-027). |
| NAT-013 | Confirmed (narrower scope) | P4 | Desktop `live_host.cpp:244-245`; Android `live_jni.cpp:920-921` | Desktop: the block leaks if `make_shared` throws (the bridge catch continues). Android: abort instead (G1). |
| NAT-014 | Confirmed (narrower scope) | P3 | `midi_manager.cpp:52-54`; `live_host.cpp:72-89` has no catch | G3. Consolidated with NAT-045/046 under one `LiveHost::start` rollback fix. |
| NAT-015 | Confirmed (narrower scope) | P3 | `midi_manager.cpp:53-54`, `scanMain` `:177-186`, `readerMain` `:189-213` | G2. |
| NAT-016 | Confirmed (narrower scope) | P3 | `inLoop` `midi_jni.cpp:96-115`; sink builds JSON (`live_jni.cpp:90-96`) | G2. |
| NAT-017 | Confirmed (narrower scope) | P4 | `midi_jni.cpp:181-182, 204-205` | The leak window exists, but the exception aborts the process anyway (G1). |
| NAT-018 | Confirmed (narrower scope) | P3 | `bridge_session.cpp:269, 279`, `pump` `:282-300`, `devWatch` `:464-511` | G2. |
| NAT-019 | Confirmed | P3 | `put_store.cpp:22-24` | UBSan float-cast-overflow reproduced (above). On x86 the result is `INT_MIN`, which later checks reject, but it is UB. |
| NAT-020 | Confirmed | P3 | `live_jni.cpp:859` ignores `renderPads`; `pad_filler.cpp:139-141`; desktop `live_host.cpp:184` the same | Both shells. Impact: a malformed kit is treated like an empty kit (all pads cleared). #655 `pad.set` checks its render result. |
| NAT-021 | Confirmed | P3 | `live_engine.cpp:433` (`-1001`); `live_jni.cpp:828-834`; desktop `live_host.cpp:158-164` | Both shells. |
| NAT-022 | Confirmed | P3 | `live_jni.cpp:876-883`; desktop `live_host.cpp:203-207`; current-native `pad.set` in both shells | Both shells, and extended by #655. |
| NAT-023 | Confirmed (narrower scope) | P4 | `put_store.cpp:17` returns before `cur_` changes; `BridgeTranslator.kt:315` | Needs a malformed header from the app's own page between a header and its bytes. |
| NAT-024 | Duplicate (of NAT-043) | P3 | `BridgeTranslator.kt:347-349` | The same unchecked `o * 4` expression. Its distinct path (wrap aliases a legal offset, so a bogus offset completes a transfer; JVM-safe) is kept in the NAT-043 fix and test below. |
| NAT-025 | Confirmed | P2 | `nativePadChop` `live_jni.cpp:1058-1062`, `nativeTune` `:1072, :1080` read `g.device` / `g.aaSetBuf` with no lock; `nativeReopenStream` re-inits under `g_dev` (`:612-628`) | Concrete effect: `ma_device_init` starts with `MA_ZERO_OBJECT(pDevice)` (`io/vendor/miniaudio/miniaudio.h:43807`), so a chop that races a reopen can read `sampleRate == 0` and send `inf` chop points to the core. |
| NAT-026 | Confirmed (narrower scope) | P3 | `LiveBridge.kt:245` `puts.clear()` off-executor; `:51-52` executor use; `LiveEngine.kt:188` | JVM-safe (no memory corruption). It can throw `ConcurrentModificationException` in the worker (caught at `:52`) or leave `held` accounting wrong. |
| NAT-027 | Confirmed (narrower scope) | P3 | `LiveBridge.kt:17` default unbounded queue; desktop bounds `bridge_session.h:30` | Same-origin page only; memory growth while the worker blocks. |
| NAT-028 | Confirmed | P3 | `Bridge.kt:143` `toInt()`/`toLong()` before the `try` at `:149`; listener on the main thread (`:48-49`) | An uncaught `NumberFormatException` on the UI thread crashes the app. Legacy file path, same-origin page. |
| NAT-029 | Confirmed (narrower scope) | P3 | `bytesOf` `live_jni.cpp:799-808`; `nativeSongLoad` `:816-838`; `nativeKitLoad` `:842-886` | G1. |
| NAT-030 | Confirmed (narrower scope) | P4 | `input_capture.cpp:43-47` | G3. Self-heals: the next `open()` calls `close()` first (`:31`), and `close()` (`:51-58`) handles `in_` set with a non-joinable `th_`. |
| NAT-031 | Confirmed (narrower scope) | P3 | WinMM: `midi_winmm.cpp:169-172` (`midiInStart` before `conn_[key]`), `:177` (erase, then `push_back`); CoreMIDI `midi_coremidi.cpp:112-114`, `:119` the same | A real use-after-free path, but only if a small map/vector insertion throws `bad_alloc`. |
| NAT-032 | Confirmed (narrower scope) | P4 | `midi_winmm.cpp:158-159` | `bad_alloc` only. |
| NAT-033 | Confirmed (narrower scope) | P3 | `midi_out.cpp:424` (no `try` in file); `midi_winmm.cpp:88-90` (`Long*` leaks if `assign` throws) | G2. |
| NAT-034 | Confirmed (narrower scope) | P3 | `update_check.cpp:76` (no join), `:85`, `:101` detach; hooks capture raw `IPlatform*` (`desktop_api.cpp:157-159`) | macOS: not reproducible as stated. `_plat` is an ivar of the app delegate (`main_mac.mm:183`), assigned once (`:208`) and never released before exit. Windows: `g_plat` is a static (`main_win.cpp:175`), destroyed during exit while a detached worker may be in `httpGet`. That is a crash-at-exit window. |
| NAT-035 | Confirmed | P2 | Worker writes `wantedOut_` / `inCfg_` at `bridge_session.cpp:245-246, 252, 388, 393, 397`; watcher reads at `:503, 506-507` | A `std::string` data race (UB) on routine `dev.open` and second-`hello` paths while the watcher polls. |
| NAT-036 | Confirmed (narrower scope) | P3 | `live_jni.cpp:788` vs callback `:426, :431`; non-atomic `rtlog.h:29-31`, written by `rtlog_reset` `:42-44` | A real race, but it only skews A5 diagnostic numbers. |
| NAT-037 | Confirmed | P3 | `LiveSession.kt:195` (no `focusLock`, no invalidation) vs RESUME `:217-220`; `LiveEngine.kt:117` | A user Stop can be followed by a queued focus RESUME that plays again. |
| NAT-038 | Confirmed (narrower scope) | P4 | `EngineCoordinator.kt:54-60` | N0 test core only. `Thread.start` failure is an `OutOfMemoryError`. |
| NAT-039 | Confirmed (narrower scope) | P4 | `ThunderHost.kt:66`; `LiveEngine.kt:177-198` releases the wake lock only | N0 diagnostic handover only. |
| NAT-040 | Confirmed | P3 | `midi_out.cpp:156-169` publishes `h_`/`o_` before `sender_` (`:167`); `:138, :148` check `h_` only | Wider than stated: on the desktop the half-started host survives (cross-cutting note 3). G3. |
| NAT-041 | Confirmed | P3 | `native-android.yml` and `native-desktop.yml` `on.*.paths` (no root assets) | Beta-sync merges that touch only root assets do not run native CI. |
| NAT-042 | Confirmed (narrower scope) | P3 | `live_jni.cpp:799-808, 951-952, 983-986, 996-1001, 1059-1060` | G1. |
| NAT-043 | Confirmed | **P1** | Desktop `put_store.cpp:52-54`; Android `BridgeTranslator.kt:347-349`, `LiveBridge.kt:52` | Desktop: ASan heap-buffer-overflow reproduced (above). Android: `IndexOutOfBoundsException` caught and only logged, with no `put.done` reply. Absorbs NAT-024. |
| NAT-044 | Duplicate (of NAT-030) | P4 | `input_capture.cpp:43-47` | The same failure path and fix. |
| NAT-045 | Confirmed (narrower scope) | P3 | `live_engine.cpp:91-95`; `live_host.cpp:72, 85` | G3. Without MIDI, `~LiveEngine` → `destroy()` → `stopThreads()` joins started workers (`live_engine.h:111`, `live_engine.cpp:119-120`), so the strand needs MIDI on (`midi_manager.cpp:39` retains the engine). |
| NAT-046 | Confirmed (narrower scope) | P3 | `audio_null.cpp:19-20`; `live_host.cpp:86-90` publishes before `out_->start` | G3. Headless and CI output path. |

**Counts (45 findings; NAT-010 stays withdrawn, with no new evidence):** Confirmed 13 (001, 011, 019, 020, 021, 022, 025, 028, 035, 037, 040, 041, 043) · Confirmed (narrower scope) 30 · Duplicate 2 (024 → 043, 044 → 030) · Not reproducible 0 · False positive 0. Some sub-claims are rejected inside narrowed items: NAT-002's stale restart, NAT-004's pre-start half, NAT-012's 1–2 GiB figure, and NAT-034's macOS path.

### Minimal fixes and regression tests (described, not implemented)

| Finding(s) | Minimal fix | Regression test |
|---|---|---|
| 043 (+024) | Both `PutStore`s: after the channel check, reject `o < 0 \|\| o > p.frames \|\| nb/4 > p.frames - o` (no multiplication before the bound), then index with `o * 4`. Android: also reply `put.done {ok:false}` from the `onBytes` catch. | Desktop: the header above (o = 2^63 − 1024, n = 4, 4,100-byte chunk) is refused, under ASan. Also o = 2^62 (aliasing) and o = n. Kotlin: o = 2^62 with a one-frame last chunk must not complete; o = `Long.MAX_VALUE` must produce `put.done ok:false`. |
| 035 | Guard `wantedOut_`, `wantedIn_` and `inCfg_` with a small mutex (or publish an immutable snapshot through `std::atomic<std::shared_ptr>`) that the watcher copies once per round. | Fake enumerator with a short `devWatchMs`; loop `dev.open` with alternating ids while the watcher runs; run under TSan (desktop CI target). |
| 025 | `nativePadChop`: divide by `eng->config().sampleRate` (immutable for the engine's life). `nativeTune`: take `g_dev` with `try_lock` (skip on contention) like the other any-thread readers. | Host-side unit seam: concurrent chop and reopen loop. Assert all chop points are finite (TSan where an Android sanitizer build exists). |
| 001, 004, 005 | Compute the projected take size including `gap` before inserting; if over the cap, set `takeFull_` and add the gap to `lost` without allocating. Wrap `drain()`'s body in `try/catch` that marks the take full/failed and stops growing. On `stop()`, drain up to the current `frame_` watermark before publishing. | Fake `AudioIn`: inject a known frame gap larger than the remaining budget and assert `full`, `lost == gap+got`, and size ≤ cap. Separately, queue N frames, then stop, and assert the take contains them. |
| 019 | One helper, `intField(j, key, def, lo, hi, &ok)`: requires finite, integral and in range before the cast. A failure rejects the header without arming it. | Headers with 1e30, −1e30 and 1.5 for each integer field. Build the test with `-fsanitize=float-cast-overflow` (GCC's `undefined` does not include it). |
| 020, 021, 022 (+ #655 `pad.set`) | Check `renderPads()` and return before any publish. Update `songText`/`kitText` only when `rc == 0`. On `-1001`, mark the cache "unknown" (the next `nativeFit` reports "re-send") or commit from a generation-tagged completion. Never store on `-1000`. Apply in `live_jni.cpp` and `live_host.cpp`. | Shell-level tests with a fake engine whose `call()` returns −1000 / −1001 / 0, and kits `{}`, `{"voices":{}}` and `[]`. Assert published pads and the cached kit/song are unchanged on failure. Run on both shells. |
| G3: 040, 014, 045, 046, 030/044, 038 | Make each startup transactional. `MidiHost::startLocked`: catch thread creation and reset `h_`/`o_`/`external_` (and free `o_`). `LiveEngine::startThreads`: on throw, clear `run_`, wake and join what started, then rethrow. `LiveHost::start`: `try`, and on failure `teardownLocked()` plus `midi_->engineStopping()/engineDetached()`. `NullOut::start`: restore `run_ = false` on throw. `InputCapture::open`: create the drain before `start()` or close on throw. `EngineCoordinator.begin`: catch `Throwable` around `start()` and stop native. | An injectable thread-launch seam that fails the k-th launch. Assert `host.active() == false`, no worker joinable, MIDI host `h_ == null`, and that a following start succeeds. |
| G1: 002, 013, 017, 029, 042 | A `JNI_GUARD` wrapper (`try { ... } catch (...) { reset partial state; return error; }`) on every `extern "C"` entry in `live_jni.cpp`, `midi_jni.cpp` and `jni.cpp`. Take RAII ownership of raw handles right after acquisition (`unique_ptr` with `AMidi*_close` / `thunder_live_free` deleters) before any fallible step. | Fault-injection build (an `operator new` that throws on the k-th call) over a host-side harness of the JNI bodies. Assert an error return, no leak (ASan LeakSanitizer), and that a following start succeeds. |
| G2: 005, 006, 015, 016, 018, 033 | One `guardedThread(name, fn, onFail)` helper that catches, logs and sets a failed flag the host reports. The control loop completes the throwing task with an error and notifies its waiter. WinMM `sendLong`: hold `Long` in a `unique_ptr` until it is queued. | Inject a throwing callback/allocation into each worker. Assert the process lives, the failure is reported, and shutdown joins. |
| 031 | Insert into `conn_` before `midiInStart` / `MIDIPortConnectSource` (rolling back on failure). In `closeInput`, `parked_.push_back` before `conn_.erase` (or `reserve` first) so no throw can happen while the OS still holds the raw pointer. | Fake backend that throws on container insertion. Assert under ASan that no callback context is freed while it is registered. |
| 037 | A `stopGen` counter bumped in `afterUserStop()` under `focusLock`. RESUME captures it at decision time and skips if it changed. | JVM test: decide RESUME, then call `afterUserStop()`, then run the executor. Assert no `nativePlay`. |
| 026, 027, 028 | Post `puts.clear()` onto `exec`. Use a bounded `ThreadPoolExecutor` (count and bytes, refusing with an `err` like the desktop). Move the field parsing in `onFileMessage` inside the `try`. | JVM tests: reset concurrent with chunks (no CME, `held == 0`); a flood beyond the bound is refused; `"x|1|0|4|1|AAAA"` produces `file.done ok:false`. |
| 008, 009 | At `midiInStart` / `engineStarted`: reset every parser and discard queued input (drain rings / AMidi receive without forwarding) before the new reader forwards. | Fake port: a partial note-on, then stop, then queued messages, then start. Assert nothing from before the restart reaches the new engine. |
| 011 | Consumers use `min(n, bpn)`. For `i >= bpn`, Step Gate takes the JS undefined branch (`tg = 1`) and `clk_spb` returns `o.spb` unchanged when `n > bpn`. | Each tempo module: a 64-frame block, then a 128-frame block; compare with the JS reference output and assert `o.cu` is unchanged. |
| 034 | The worker holds a `shared_ptr` to a hooks object that `DesktopApi::~DesktopApi` disarms under the context mutex before returning; check `alive` under that mutex immediately before each hook call. Windows: do not let `g_plat` be a destroyed static (heap-allocate it and intentionally leak it). | Existing close-during-update test, extended: block `httpGet`, destroy `DesktopApi`, release. Assert no hook runs after destruction (ASan). |
| 036 | Use the N0 pattern: an atomic reset request consumed by the callback at its boundary. | Host-side: a callback thread loop with concurrent reset requests, under TSan. |
| 041 | Add the root asset paths each build copies (`index.html`, `manifest.webmanifest`, `*.js`, `chains/**`, `waves/**`, `core/**`, `fonts/**`, `icons/**`, `sounds/**`, `wavetables/**`, `pump/**`, `lxr/**`, `THIRD_PARTY_NOTICES.md`) to both workflows' `paths`. | A PR touching only `index.html` triggers both workflows. |
| 003, 007, 012, 013 (desktop), 023, 032, 039 | P4: a debug assert of one pump audio thread (003). Refresh latency/name from the tick hook when `reroutes()` changes (007). Preflight frames against the core limit and clamp `slices` to 64 in Kotlin (012). RAII the block (013). Clear `cur_` at the top of `header()` (023). RAII the `HMIDIOUT` (032). Detach the live session on N0 takeover (039). | One focused unit test each, as named in the original finding. |

### Prioritised action list

1. **NAT-043 (absorbs 024), P1:** bound `o` against `frames` before any arithmetic in both `PutStore`s; Android replies `put.done ok:false` on failure.
2. **NAT-035, P2:** protect the bridge's device-selection state shared with the device watcher.
3. **NAT-025, P2:** `nativePadChop`/`nativeTune` use the engine's own rate and try-lock `g_dev`.
4. **NAT-001 (+005, +004), P2:** cap-check the gap before allocating, guard the drain thread, and drain to the stop watermark.
5. **NAT-019, P3:** range-check numeric header fields before casting; add float-cast-overflow to the sanitizer flags.
6. **NAT-020/021/022 (+ #655 `pad.set`), P3, both shells:** check `renderPads`; commit cached song/kit only on confirmed success.
7. **NAT-040 then G3 (014, 045, 046, 030, 038), P3:** transactional thread startup; `MidiHost` first, because the desktop keeps the half-started host.
8. **NAT-031, P3:** reorder container insertion so no throw can happen while an OS callback holds a raw context.
9. **G1 (002, 013, 017, 029, 042), P3:** `JNI_GUARD` on every JNI entry plus RAII for raw handles.
10. **G2 (005, 006, 015, 016, 018, 033), P3:** a common guarded thread entry with visible failure.
11. **NAT-037, 026, 027, 028, P3:** Android session and bridge fixes (stop generation, executor-confined reset, bounded queue, parse inside `try`).
12. **NAT-008/009, 011, 034, 036, 041, P3:** MIDI session boundary, clock-length parity, updater lifetime (Windows static), rtlog reset, CI paths.
13. **P4 hygiene:** 003, 007, 012, 013 (desktop), 023, 032, 038, 039.
