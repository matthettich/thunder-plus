# SCREENOFF-NOTES: Fold screen-off stutter, sound after Stop, the "ready" box (26 Nov)

Sources: owner's checklist results (1.1, 1.7, 4.1, 3.x), his playback report `/home/claude/reports/android-playback-26nov.txt`, the code on `origin/native` (4b646448) and `origin/beta` (684). Diagnosis only; no audio-thread code changed. Kotlin edit (MainActivity panel) NOT compiled here (CI only).

## 0. Main finding: the beta APK did not run the native engine at all

- The report header says **build 616**, `ctx running ... core=1 seq=core` = the page's own WebAudio AudioContext and the core.wasm *worklet* ("worklets master, bass, ... core"), `latency 21 + 56 ms`, `stats ... underrun`. A native-engine run would show the shell's fields (`host android`, live engine line, `core n2-live`).
- Why: the APK bundles the repo's `index.html` of the branch it is built from (`native/android/app/build.gradle.kts:93-97` copyWebAssets from repoRoot). `origin/native:index.html` is `const BUILD = 616` (line 25086) and has **no native client**: `grep thunderCore` = 0, `grep NCON` = 0. `origin/beta:index.html` is build 684 and has it (`NCON` / `loadClient`, line 8763 and 39301: "fetched only when the shell gives window.thunderCore or the owner picked aset.core==='native'"). merge-base of native and beta is 14 Nov (eb98bef0); `native` has not taken beta's page since (PC1.. page-client PRs are on beta only). `.github/workflows/native.yml` (android-release-build, matrix beta/stable) assembles from the checkout of `native`, no page merge step.
- So every owner test so far of "the Android beta APK" exercised the **old web page in a WebView**, with the shell only as a wrapper. The native engine, the foreground service, the A5 gate and every "native live engine" claim in N2-NOTES were not on the path. Even the 616 page would need `aset.core==='native'` (the segment "Native core (test)" in Settings > Audio shows only when `window.thunderCore` exists, which the shim injects) and a page that has the client.
- **The foreground service is never started by the web page.** `startForegroundService` appears only in `LiveEngine.kt:72` (live engine start, which needs the page's `hello {live:true}`) and `ThunderHost.kt:86` (N0 test core). `AndroidManifest.xml` has no WAKE_LOCK. With the 616 page: no service, no notification, no process priority from the shell, nothing but the WebView renderer's audio. The report agrees: "background play paused by the system" at 50.23 s (the page's hidden `<audio>` keep-alive hack), no notification in the checklist items.
- CONFIDENCE high (report header + two greps + manifest/service greps).
- FIX (no audio code): get a page with the native client into the APK. Options: merge `origin/beta` into `native` (lead's call; the page-client PRs PC1.. are what N2-PAGE-CLIENT.md planned), or have the APK build copy beta's page. Then the owner must either use a page that sends `hello {live:true}` automatically in the shell or pick Settings > Audio > "Native core (test)". Also: make the shell show in the panel which page build it bundles (`BUILD`) and whether the page said hello (the panel's "native live engine:" line says `off` until it does).

## 1. Stutter with the screen off (1.1 / 4.1): the web path's own known weakness, not the native engine

What the report shows (WebAudio path, three plays with core / page sequencer):
- At every screen-off the clock misbehaves: `held the song: audio clock leapt +0.09 s` (6.09, 13.47, 56.01 +0.08, 57.61 +0.07), `held 3x (0.21 s)` at the 60.51 wake line, `least lead 0.06 s` at the first screen-off (5.85; lookahead down to 60 ms means JS timers are being throttled), page `longest gap 0.15..0.18 s`. `clock +1.11 s in 1.00 s` (56.05) and `+1.25 s in 1.20 s` (135.66): the AudioContext clock leaps and the page's `rsHold` (index.html on native, `rsHold`, ~line 23389, called from the clock-leap detector) deliberately **holds the song** (shifts every song time by d), which is an audible gap/stutter. This is the Fold's WebView audio clock running irregularly with the screen off (the 6 Nov owner's report quoted in the code: 0.8x, 1.4-1.6x, "RUNAWAY KICK" 14x).
- `stats ... underrun 0.06 ×3` is constant from t=12 s to the end: no new underruns are counted. The output is not starving by that counter; the glitches are scheduling/clock (page-sequencer and clock-hold), consistent with the owner hearing stutter that is "bunched", not dropouts.
- At screen-off with the core (worklet) sequencer the page runs `seqHandover()` (native-branch index.html ~23704; same code at beta 25657): it stops the core and restarts the song on the **page sequencer** (JS `setTimeout` pump, throttled when hidden) "after row 5 step 13", logs a second `PLAY song` (113.35, 190.58, 223.00). Page ticks while hidden: 1 then 205 (113.36 -> 118.54): the page sequencer is what plays the song during screen-off. A hidden WebView's JS is the thing the sound depends on = hypothesis (a) is TRUE for the web path.

Hypotheses for the **native engine** (not what ran, but the lead asked): 
- (a) NO. The song is sequenced and rendered inside the audio callback (`live_engine.cpp:68-92` render -> `thunder_live_process`); the page only sends messages (`LiveBridge.kt:34-37`, one JVM worker thread); the event pump is a JVM `ScheduledExecutor` (`LiveBridge.kt:166-176`, not WebView timers); the page receives via `main.post{port.postMessage}` (`Bridge.kt:68-70`), which a hidden WebView may delay but nothing audio waits on. The core's control thread (`live_engine.cpp:128-151`) and poller are plain C++ threads.
- (b) PARTLY. FGS type mediaPlayback is declared (`AndroidManifest.xml:30-33`) and started by `LiveEngine.start` BEFORE the first play only via `startForegroundService` at `LiveEngine.kt:72` right after `nativeStart` (stream is opened first, service after: a few ms; fine). No WAKE_LOCK: deliberate (manifest comment; WORKPLAN A3). A mediaPlayback FGS is enough to keep the process alive but does NOT stop the CPU governor from parking the little/big cores; if cores are parked a 5 ms-class callback can miss. Cheap hardening: a PARTIAL_WAKE_LOCK (needs the WAKE_LOCK permission; held from play to stop, Kotlin only) and `AudioAttributes` usage already media. UNVERIFIED that it matters.
- (c) Stream settings: `live_jni.cpp:140-147,247-254` and `jni.cpp:184-191`: miniaudio AAudio, `performanceProfile = low_latency`, `usage media`, period size 0 (device default), shared mode (miniaudio default: `ma_share_mode_shared`, `miniaudio.h:39531`), no exclusive. There is NO adaptation to underruns: nothing calls `AAudioStream_setBufferSizeInFrames` to grow the buffer on an xrun (`aaBuf` only READS it, `live_jni.cpp:374`). Low-latency AAudio default is ~2 bursts: on a loaded or throttled device with the screen off, a late callback = an audible glitch. This is the most plausible native-side cause IF the owner still stutters once the native engine is really in use. Fix (audio-stream setup, touches miniaudio config / audio path: lead approval): use `performanceProfile = conservative` while the page is hidden or always for playback of songs (latency matters less than not glitching; MIDI out clock map would need the latency), or grow the AAudio buffer by one burst each time `getXRunCount` increases (done from the poller thread, not the callback). No thread affinity / `ADPF` hints are set; none needed first.
- (d) NO for the shell: `MainActivity.onPause` removes only the panel refresh (`MainActivity.kt` onPause), `onDestroy` explicitly does not touch the engine, configChanges lists orientation/screenSize/... so a fold never re-creates the activity (`AndroidManifest.xml:25`). A fold can cause a device/route change that miniaudio handles by itself (`onDeviceNotification` -> `newStream()`), and `LiveSession.tick` rebuilds a stream that stopped calling back (1 s `StreamWatch`). That rebuild stops the song (`device reason:stream stopped:true`), so a fold that rebuilt would be heard as a STOP, not stutter. UNVERIFIED on the device.
- (e) Audio-thread work: callback has no lock/alloc/JNI/log (`live_jni.cpp:77-91`); one `monoNs()` pair + `rtlog` + AAudio timestamp every 20 ms only when MIDI out is on. `dataCallback` does not block. Not an issue by reading; if xruns show up in a real native run, `maxWorkMs` in the A5 snapshot says whether the callback itself is slow.

## 2. Sound continuing after Stop (1.7)

What the report shows: after each STOP, `1 s after STOP: level -39.3 dB` (first), then -77, -67, -87 dB and `3 s after: -46 / -78 / -77 / -97 dB`, `voices 0`: the sound after Stop is essentially silent in the report, except a tail of -39/-46 dB after the first STOP (an effect tail or something audible but quiet; the first play was the page sequencer with `core=0`). So the report does not reproduce "stuttered fragments of the song keep playing" at an audible level. The owner's 1.7 observation was a step *after folding* with nothing playing; the report's lines with `screen off` after STOP (66.91, 127.00, 209.74) show no level logged after the 3 s mark: NOT covered.
- `stray rows from the core` is the page's own counter of `rows` batches from the core worklet that arrive when `tp.on` is off or the generation differs (`coreMsg`, native index.html ~23785; beta 25723). After the hidden hand-over (the page stops the core with `{op:'stop', at:T0, rel:true}`, 23725) the core's already-booked rows keep arriving: gen 1 vs now 2 logged right at the hand-over (113.36, 190.58, 223.00), and `PB.stray` is **cumulative across plays** (0 -> 6 -> 11 -> 16 are the totals of rows batches since page load, never reset: `PB.stray` only `+=`). So the climbing count is a counter, not a growing backlog: each hand-over adds 5-6 late batches (about one second of rows). The core is told to stop at T0 (first page step), so these are rows from before the stop point. They are IGNORED for sound (`d.gen !== core.gen` -> return, 23800); the stray path only re-sends `stop` when the core is not playing. Voices are 0 at the 1 s mark, so no two-sequencer overlap is evidenced by the levels (levels -77..-97 dB).
- Two sequencers at once is therefore **not supported by the evidence** for the stutter: after hand-over the core is stopped at T0, and the page sequencer plays alone. What is real is the hand-over itself: two `PLAY song` log lines, "its first step 57 ms after the core's last" (a designed 57 ms seam at every screen-off) and, in the hidden state, a JS-timer-driven sequencer.
- "Stopped" path being starved: STOP from the page is a page call (`tStop`, immediate in JS) and `core.node.port.postMessage({op:'stop'})` to a worklet: a hidden/frozen renderer delivers it late. The page code already knows ("DEAF CORE, owner 6 Nov: the core kept stepping 18 s+ after STOP") and drops the core after 1.5 s and >=3 stray batches. Fragments after Stop (owner's 1.7) match that old DEAF-CORE class: the worklet sequencer still stepping because its message queue is not read while the device is in the fold/screen state; it was not reproduced in the report's timing windows (not captured: the exact fold-unfold with nothing playing).
- Native path for Stop: page -> `LiveBridge.handle` (worker thread) -> `nativeTransportStop` (`LiveBridge.kt:94`), then `LiveSession.afterUserStop`; not a throttled path (JVM executor). The native core stops via the control thread queue; stale buffers cannot replay: `render` zero-fills on null/empty engine (`live_engine.cpp:73`, `live_jni.cpp:79`) and has no ring of old audio. CONFIDENCE for "not a native bug": medium-high (reading only).
- CONFIDENCE for the web-path explanation of 1.7 (a worklet sequencer / page sequencer kept alive by throttled messaging): medium. To confirm, take a report right after a 1.7 repeat (see section 5).

## 3. The "ready" box (blocks the page, kills keyboard tests 3.x)

- It is NOT the page. It is the **native shell's debug overlay**: `MainActivity.kt` `buildOverlay()` creates `verdict = TextView(... text = "ready", 26sp bold white)` (and the refresh sets `"ready"` when the N0 core is not running: `MainActivity.kt` refresh, `verdict.text = if (running) "PLAYING (free run)" else "ready"`). It is the top line of a black (alpha 235) `LinearLayout` pinned to the BOTTOM of the window (`root.addView(buildOverlay(), ... Gravity.BOTTOM)`), wrap-content high: about 10 rows of buttons and readouts. It is opaque, clickable, and `adjustResize` + the IME inset padding put it ABOVE the keyboard, i.e. right over the page's field. The old "Hide" button hid only readout/runLines/midiLine, not the verdict, the six button rows or the background, so the panel could not be removed.
- FIX done (Kotlin, MainActivity.kt only, not compiled): the panel starts collapsed to one small semi-transparent handle ("Debug panel", bottom right, transparent background); the handle opens it, "Hide" / the handle closes it (`setCollapsed`). Page and keyboard are no longer covered except by the 1-row handle. If the owner wants even that gone: `if (ApplicationInfo.FLAG_DEBUGGABLE == 0) handle.visibility = GONE` for stable builds (not done: the beta needs COPY RESULTS).
- Re-test 3.1-3.5 after this build. CONFIDENCE high.

## 4. Proposed fixes, in order, and which touch the audio thread

| # | Fix | Audio thread? |
|---|---|---|
| F1 | Make the APK's page the one with the native client (merge beta into native, or copy beta's page into the APK build), and show page BUILD + hello state in the panel | no |
| F2 | Panel collapsed by default (done) | no |
| F3 | PARTIAL_WAKE_LOCK held while the live transport plays (WAKE_LOCK permission, ThunderService, Kotlin) | no |
| F4 | Grow AAudio buffer on xrun (poller thread calls `AAudioStream_setBufferSizeInFrames` through the rerouteLock-guarded pointer), or conservative profile while hidden | stream setup, not the callback: lead approval |
| F5 | Web path only (if it is to be kept for the phone): on screen-off do not hand over to the page sequencer when a foreground service holds the process; reset `PB.stray` at PLAY so it reads per play | page code on beta, by PR |
| F6 | Have `ThunderService` start with the page (any page, `hello` or not) so the web path also has a mediaPlayback FGS | no (Kotlin) |

## 5. How the owner captures the data

- Web page path (what he ran): the playback report he already sent (Settings > Playback report > Copy). For 1.7, press it right after the fold/unfold with nothing playing.
- Native path (once F1 is in): the dark panel's "native live engine:" lines show `under` (xruns), the callback state; **COPY RESULTS** includes the A5 line (`rtlog`: `underruns`, `late callbacks`, `longest gap`, `longest callback`, `outLat`). Procedure: Play, press "A5 gate 10 min (native)", do 1.1/4.1 (screen off, fold/unfold), wake, COPY RESULTS. `FAIL` with `under > 0` or a large `longest callback` separates "callback too slow" from "stream starved". adb logcat tag `ThunderLive` / `ThunderLiveSession` carries stream rebuilds ("the stream stopped calling back: rebuilding it").

## 6. Test plan

1. After F1 + F2: install, open the panel, confirm `native live engine:` shows playing and the notification exists (the FGS), and the page's report header shows a native host.
2. 1.1 with the native engine; if it stutters: A5 gate with fold; read `under`, `longest callback`.
3. 1.7 repeat with the report copied immediately.
4. 3.1-3.5 keyboard with the collapsed panel.
5. 4.1 two minutes, then 4.3 ten minutes.

## F1 parity

CI "Core (wasm, wasi-sdk)" failed in `parity.sh u02`, last step (the whole suite in the tree copy with the CMake-built wasm). Not the wasm: with the CMake wasm built locally (sizes equal to CI's) the whole suite is 1960 pass, 0 fail. The two failures were `native-client-inert (b)` and `patch-knobs-waves "core/seq-core.js is current"`, both beta tests that run `tools/make-core.mjs --check`, which needs acorn; the workflow installed acorn only after the u02 step (core.test.js skips without acorn, the new beta tests do not). Fix: the acorn install step now runs before parity u02 (native.yml). parity-u02.sh now prints the failing test names of a failed run. The built wasm bytes still differ from the committed ones (INFO, as before); no dsp/ source differs between native and beta.

## Hello fixes (26 Nov)

Cause list: `/home/claude/reports/HELLO-ROOTCAUSE.md` (the page's native client never got `on`; panel "native live engine: off"). Shell changes, Kotlin lifecycle only (no C++, no Oboe/AAudio callback, no `native/core`):

- **Port earlier.** The shim (`thunder_bridge.js`) posts `thunderPortAsk.postMessage('port')` once at document start, after its `message` listener is registered; `Bridge.install` registers that listener (main frame only) and it calls `attach("ask")`. `onPageFinished` stays as the fallback (`attach("pageFinished")`). `PortGate` (LiveDiag.kt, JVM-tested) allows one attach per page load (`onPageStarted` opens a generation), so a port the page uses is never closed and replaced.
- **Say why.** `LiveEngine.lastStartError` is set in `startOnWorker` (nativeStart rc, "a shutdown came first", exception text). `LiveBridge.hello` replies `{t:'reply', id, v:1, err:'live engine did not start: <reason>', ok:false}`; an exception anywhere in `hello` also yields an err reply with its text.
- **Stale state.** `startOnWorker`: `up` true and `active` false now runs `nativeShutdown`, sets `up = false` and starts again in the same call. The `shutdowns` generation checks (A1/A2) are unchanged and run after that cleanup.
- **Show it.** `LiveEngine.statusText` (also when off) adds: hello count, time since last hello, its result, `lastStartError`, and whether/how the port was handed over this load (ask / pageFinished). COPY RESULTS includes it.
- Tests: `HelloDiagTest` (PortGate once-per-load, HelloLog lines).
- Unverified on a device; CI compiles it.

## 28 Nov: F4 built and measured on the Fold (PRs #365, #366, #367; owner's results)

The first real native-engine run (ELECTRO, page build 688) was very stuttery: **12 234 xruns**.

| build | callback | buffer | load | xruns |
|---|---|---|---|---|
| F4 (#365): the buffer grows on xruns, low-latency profile | 96 fr (2 ms) | grew 768 → 1440 of cap 1536 | **117 % peak** | 8 442 in 24 s |
| F4b (#366): power-saving profile (TEST) | 4800 fr (100 ms) | 4800 | 24 % avg, 32 % peak | **0** ("much better") |
| F4c (#367): low-latency, fixed 16 ms callbacks, 3 periods | 768 fr | 1536 start, cap 2304 | expected ~35 % | owner to test |

**Finding:** load ≈ (c + k·frames) / period with **c ≈ 1.9 ms fixed per callback** and k ≈ 4.6 µs per frame (~22 % of real time).
The engine is not too slow for ELECTRO: something costs ~1.9 ms on EVERY callback whatever its size.

**F4d (top model, real-time code): find and remove that per-callback cost**, then bring kCallbackMs back down (8 ms, then
the burst). Suspects: a pass over all 40 pads / every track per block, per-block buffer clears sized to the max block,
…chains or pump FX re-preparing per block, event-queue scans, rtlog, the MIDI clock map (`audioBlockLive`, only with MIDI
on). Measure first: time each stage of `thunder_live_process` for one block on the Fold (or a desktop with 96-frame blocks).

Also seen: the shell's status says "no song loaded" when the PAGE loaded the song (the shell's own loader did not): the
line should say the page's song is playing.

## 28 Nov: F4c results and F4d step 1 (ADPF hint)

F4c on the Fold (#367): 768 fr callbacks, low-latency: **70 % avg, 76 % peak, 1 980 xruns** (buffer 2208 of cap 2304).
That is ~14.6 µs per frame against the power-saving path's ~5 µs (4800 fr, 24 % of 100 ms): bigger callbacks did NOT
bring the load down to the ~35 % the "1.9 ms fixed cost" model predicted. The per-frame cost itself is ~3x higher on
the low-latency thread, which looks like scheduling (small-core placement / a low clock), not engine work.

**F4d step 1 (this PR):** an `APerformanceHint` session on the audio callback thread (API 33+, dlsym from libandroid).
The callback publishes its tid and reports each callback's work duration (target = the callback period); the poller
(nativeStatus) creates the session off the audio thread; a re-route's new thread gets a new session, the old one is
closed only after the stream is gone. The tune line now ends with `hint on (sessions, reports, fails)  cpu N`
(the core the callback last ran on: on the Fold 6, low numbers are the small cores).

Owner test: same song (ELECTRO), same 24 s, COPY RESULTS. Compare load avg / peak and xruns with the F4c row; note `cpu`.
- If load drops well under 50 % and xruns go to ~0: step 2 (burst-sized callbacks, tuner kept) next.
- If `hint` is not "on": the line says why. If load is unchanged: step 2 anyway, then (3) a render-ahead thread.

**F4d step 2 (stacked PR):** `kForceCallback = false`: the low-latency stream goes back to AAudio's burst-sized
callbacks (F4c's 16 ms callbacks are one switch away), the hint from step 1 stays, the tuner still grows the buffer
on xruns (start: 2 bursts / 12 ms). Tune line says "burst callbacks" or "forced 16 ms callbacks".
Owner test: same as step 1. If it still glitches with the hint on: step 3, a render-ahead thread.

## 29 Nov: F4d step 2 result on the Fold (owner, "it sounded clicky still")

Device: SM-F956U1, Android 17 (API 37), WebView 158. Status copied while **stopped, voices 0, peak 0.00**:

`live 48000 Hz · buffer 1440 fr (30.0 ms; start 768, cap 1536, burst 96) grew 120 · xruns 4794 · load peak 89 % avg 84 % · callback 1536 fr (burst callbacks) · hint on (sessions 1, reports 1812, fails 0) · cpu 1`

Read (Opus triage, not measured further):
- **The ADPF hint is on and reporting, but the callback is still on core 1 (a small core)** and the load did not drop: step 1 did not fix the per-frame cost.
- **Load 84 % avg with the transport stopped and no voices.** The engine spends most of each period on work that has nothing to play: the per-block cost is not voices. This points at work done every block whatever the state (FX / …chains / pump processing silence, per-block clears, scans); measure each stage of `thunder_live_process` with the transport stopped first.
- **"burst callbacks" but `callback 1536 fr` with burst 96:** the callback size is not the burst. It equals the buffer cap and exceeds the 1440-frame buffer, so every callback can underrun. Check what miniaudio's AAudio path asks for when `kForceCallback` is false (framesPerDataCallback / period size), and that the tuner's "two callbacks" rule uses the real callback size, not the burst.
- The clock tests (N0) were not run on this load and the header says `sr 0`.

Next (top model, real-time code): stage timing of an idle block on the Fold, the callback-size mismatch, then step 3 (render-ahead thread) only if the idle cost can't be removed.

Same load, **playing** (owner, 3 min later): `playing row 54 · voices 12 · peak 0.00 · underruns 23736 · buffer 1440 fr (cap 1536, burst 96) grew 343 · xruns 23795 · load peak 141 % avg 83 % · callback 1536 fr (burst callbacks) · hint on (reports 6122, fails 0) · cpu 6`
- **Avg load is the same playing (83 %) as stopped (84 %)**: the 12 voices add almost nothing on average. The fixed per-block cost is the problem.
- **cpu 6 (a big core) this time, load unchanged**: the per-frame cost is NOT only small-core placement. Look at the engine's own per-block work.
- **`peak 0.00` while playing 12 voices with audible output**: the shell's peak readout isn't fed on this path (or it reads a different bus). Check it with the stage timing.
- Owner also reports **the header's time-left countdown is not aligned with the song** on this build (details asked: total wrong, drift or jumps). Likely the page's clock vs the native engine's position; check whether the countdown reads the engine's row.
- **Screen off for a bit** (1 min later): `playing · voices 10 · underruns 48568 (+~25 000 since the screen-on reading) · load peak 180 % avg 84 % · cpu 1`. Avg load is still the same; the peaks get worse with the screen off (back on a small core). Also: `grew` keeps counting (343 → 499) while the buffer stays at 1440 under the 1536 cap, so `aaSetBuf` returns success without growing it: the tuner is stuck below the callback size.

## 29 Nov: F4d step 3, the render-ahead thread: DESIGN (Fable; branch n2/f4d-render-ahead, stacked on #388)

(This section sits ABOVE the two earlier 29 Nov sections on purpose: n2/f4d-idle-cost adds its sections at the end of this file, and two branches adding at the same place do not merge by themselves. Move it to the end once both are in `native`.)

**Why.** The Fold runs AAudio's low-latency callback thread slowly (about 2 ms for one 128-frame quantum that takes 0.3 ms elsewhere; ADPF on and reporting, clock not raised), while an ordinary thread rendered the same song at 24 % of real time (F4b). So the engine leaves the callback thread.

**Shape.** `LiveEngine` (live_engine.h / .cpp, no Android in it, host-tested) gets a third thread, the RENDERER, and a lock-free single-writer single-reader ring of interleaved stereo frames (`ahead_ring.h`).
- RENDERER (an ordinary thread, the only caller of `thunder_live_process` in this mode): renders whole 128-frame quanta into the ring while `fill + 128 <= target`, then sleeps until the callback wakes it.
- CALLBACK (`LiveEngine::render`, same entry point as before): copies out of the ring, applies the shell's duck ramp, publishes its frame / time pair, wakes the renderer. No engine call, no lock, no allocation, never waits.
- **The direct path is one switch away:** `Config::renderAhead` (default false, so every existing host test runs the old path untouched); the shell's `g_renderAhead` (default true) picks it at engine start, and the debug panel has a button (applies at the next engine start). The mode never changes on a running engine: the hand-over of "who calls process" would need a handshake on the callback thread for no gain.

**1. Ring depth and latency.** `target` = the fill the renderer keeps, in frames: `max(depth x 128, roundUp128(largest callback seen) + 256)`, never more than the ring (16384 frames) less one quantum. `depth` is `Config::aheadQuanta`, **start 4 (512 fr, 10.7 ms)**, changeable while running (`setAhead`, 2 .. 64; debug panel - / +), no restart.
- Idle fill sits in (target - 128, target]. After a 96-frame callback at depth 4 there are at least 289 frames left: **the renderer may be 6 ms late before a read comes up short** (3.3 ms at depth 3, which is also the floor with 96-frame callbacks: 128 + 256).
- **Added latency for a live pad** = the fill when its quantum is read = about target - 64 - half a callback: **~8.5 ms at depth 4, ~6 ms at depth 3**, on top of the device buffer (576 fr / 12 ms at start; with the callback only copying, the tuner should no longer be driven to 1440). The device buffer's start size is NOT changed in this step: measure first, then trade the two against each other.
- A device with big callbacks (the power-saving stream's 4800) raises the target by itself after its first callback; that first one can be short (see "As built").

**2. The ring is short.** The callback copies what is there, **zero-fills the rest, counts** (`shortReads`, `shortFrames`) and returns. It never waits and never calls the engine. No rebuffering rule: the renderer refills to `target` by itself (it renders back-to-back while below it), so the cushion and the latency return to where they were; nothing is skipped or dropped, the audio continues from the exact sample it stopped at.

**3. Time: frame0, wallNs, hostFrameNow, the MIDI clock map.** One host timeline, as before, now COUNTED BY THE RENDERER: `frame0` of a quantum = frames rendered so far (always a multiple of 128, never a re-anchor, the engine offset stays 0).
- The callback's place on that timeline is the ring's READ position: `hostFrameNow()` = the host frame of the next sample the callback will hand to the device; `cbFrame_ / cbNs_` (hence `hostFrameAt(ns)`, the MIDI-in `f`) are published from it at each callback. Zeros of a short read do not advance it (live.h TIME: a context that does not advance its frame leaves no hole).
- `wall_ns` given to process (it is only copied into the CLOCK record) = the ESTIMATED time the callback reaches this quantum: `cbNs + (frame0 - cbFrame) / sr`, read as a consistent pair (a small seqlock; the callback is its only writer and never waits). 0 before the first callback. So a CLOCK record's (f, wallNs) keeps its meaning (host frame f passes the callback at wallNs) and the page's maps do not change.
- Commands: `THUNDER_LIVE_NOW` and an `at` in the past are applied at the top of the next RENDERED quantum, i.e. heard one ring fill later (the latency above). A future `at` is judged against the same host timeline as before.
- MIDI clock map: `audioBlockLive(frames, hostFrameNow(), engineOffsetRT(), t0)` stays in the callback, after the copy. `publishMap` already takes `written - hostFrame` afresh at every publish, so zeros put in by a short read (written advances, the host frame does not) are absorbed at the next map (20 ms at most). MIDI records are booked a ring fill EARLIER than before against the same map: more lead for the sender, same due times.
- `thunder_live_host_stats`: output latency = the device buffer as before (the ring is already inside the clock pair); underruns = AAudio's xruns + short reads (both are heard).

**4. Stop / reopen / re-route / destroy.** `parkRenderer()` (returns when the renderer has finished its quantum and sits parked: no process call can run until `unparkRenderer()`), `discardRing()` (parked AND no callback running: read position := write position, the host timeline skips those frames, nothing in the engine moves).
- `nativeReopenStream`: stop the transport, wait for two process calls (as today, on `engineCalls()`), **park**, `ma_device_uninit`, **discard**, init the new stream, **unpark** (the ring fills while the stream is not started yet), start. A failed init / start goes to teardown as today (teardown copes with a parked renderer).
- miniaudio's own re-route (its notification thread, atomics only): nothing to do. The old stream's callback is joined before the new one starts (audit A1), the ring is a reader-side hand-over between two threads that never overlap, and the renderer never touches the stream. At most `target` frames rendered for the old route are heard on the new one.
- teardown: stop, wait for two process calls, uninit the stream, `stopThreads()` (control, poller, THEN the renderer: joined before `thunder_live_destroy`), MIDI host stop, destroy. `stopThreads` wakes a parked or sleeping renderer.
- A stream that makes no callbacks: the ring fills to target and the renderer sleeps (wakes every 20 ms to look); a waiting E_BUSY retry behaves as it did with a dead stream (deadline).

**5. The control thread's "wait for the next callback".** It waits for the next PROCESS call, which is what empties the command / song rings: a new counter `engineCalls()` (bumped by whoever calls process: the callback in direct mode, the renderer in ring mode). `audioCalls()` stays the count of DEVICE callbacks (the watchdog's "is the stream alive").

**6. The renderer's thread.** Wake: the callback bumps a wake word and makes one `FUTEX_WAKE` only when the renderer says it is asleep (a non-blocking syscall; the renderer re-checks the fill after raising its flag and waits on the word's value, so a wake cannot be lost; a 20 ms timeout is the backstop). No sleep-polling: background timer slack on Android can be tens of ms.
- Priority and ADPF are the shell's, through three plain function pointers called ON the renderer thread (`RendererHooks`: start, work(workNs, periodNs) per quantum, stop): `setpriority` to -19 (URGENT_AUDIO; -16 if refused; the nice it got is shown), CFS, no SCHED_FIFO. Its own `APerformanceHint` session (created by the renderer itself at start: it is not a real-time thread, a binder call there is fine), target `kRendHintPct` = 50 % of the quantum period, one report a quantum.
- In ring mode the CALLBACK thread gets no hint session (its work is a copy of microseconds; a session reporting that would only ask for less clock). Its cpu is still shown.

**7. The status line (nativeTune).** After the existing figures: `ahead depth 4 q (target 512 fr, 10.7 ms)  ring fill 448 (min 320)  short reads 0 (0 fr)  renderer load peak 31 % avg 24 % of real time, worst 0.9 ms, cpu 6, nice -19, hint on (reports n, fails m)`, or `ahead OFF (direct render)`. `min` is the lowest fill a callback met since the last status read. The existing `load` figures stay (they are now the callback's copy time: expect ~1 %); `nativeLoad` (the page's CPU meter) reports the renderer's load in ring mode.

**Tests (host, Linux; `android_render_ahead`).** The ring alone (wrap, short read, discard, two threads against a ramp). The engine in ring mode against a second engine in direct mode, same song and commands: **bit-for-bit the same samples**, with callbacks of mixed sizes. A parked renderer: zeros, counts, the host frame stands still, and after unpark the stream continues at the exact sample. Depth changed while running. `engineCalls` / E_BUSY retry, stop and destroy parked and unparked. The existing live tests keep running the direct path.

### As built (29 Nov, same branch)
- `ahead_ring.h` (new), `live_engine.h / .cpp` (the renderer thread, `renderFromRing`, park / unpark / discard, `setAhead`, `aheadStats`, `engineCalls`), `live_jni.cpp` (the switch `g_renderAhead`, the depth `g_aheadQ`, the renderer's hooks: nice and its own ADPF session; reopen parks / discards / unparks; the tune line; `nativeLoad`; four JNI calls), Kotlin (`AheadPrefs.kt`, three debug-panel buttons: **Ahead -**, **Ahead +**, **Render: ahead / direct**; Sonnet wrote the Kotlin, Fable read it).
- Host test `android_render_ahead` (Linux): **288 000 frames of ELECTRO from the ring are bit-identical to the direct path** (callbacks of 96 / 37 / 480 / 128 / 1 / 200 frames); a parked renderer gives zeros and counts, the host frame stands still, the audio continues at the exact sample; depth changes while running; the futex wake reaches the renderer in ~0.5 ms on the test machine; stop / destroy parked. Also run under ThreadSanitizer. `android_live_engine`, `android_live_stress`, `android_midi_live`, `android_buf_tune` pass unchanged (they run the direct path).
- One thing the test showed and the design above now says: the fill rests in (target - 128, target], so the FIRST callback of a size the renderer has not seen can be short when it is bigger than that (a 480-frame callback at depth 4). The target rises with that callback and it does not happen again on the stream. With the Fold's 96-frame bursts it does not happen at all.
- The callback now makes one `FUTEX_WAKE` per callback when the renderer is asleep (it nearly always is): a few microseconds, never blocking.
- NOT changed: the device buffer's start size and the tuner; the callback thread's scheduling; anything in the core. UNVERIFIED on a device: everything in `live_jni.cpp` (CI compiles it), above all whether the Fold lets an ordinary thread at nice -19 run a quantum in well under 2.67 ms with the screen off. That is the test below.

**Owner test (Fold, ELECTRO; COPY RESULTS each time).** The panel's second line now starts with `ahead depth 4 q`.
1. Play 30 s, screen on. Pass: no clicks; `short reads` stays where it was after the first second; `xruns` flat; `renderer load avg` well under 100 % (hoped: 25 to 50 %); `nice -19` (or -16); `hint on`.
2. Screen off for a minute while playing, screen on, COPY RESULTS. Pass: the same. If `short reads` climbed: note `renderer load`, `worst`, `cpu`, `ring fill (min N)`.
3. Tap a pad a few times by ear: does the delay feel playable? Then **Ahead -** once (depth 3, the floor with 96-frame bursts) and **Ahead +** a few times (each step is 2.7 ms): the smallest depth with no short reads is the one to keep.
4. Only if 1 or 2 fails: **Render: direct**, restart the engine (the line then says `ahead OFF`), same 30 s, COPY RESULTS: the comparison against the #388 behaviour on the same build.

### 29 Nov 12:56: the Fold with the render-ahead thread (build of 90cc1ce, ELECTRO, depth 4; owner: "Some small dropouts screen off, much better", "Latency is ok, not bad but not perfect")
- **Screen on:** `xruns 0 · load peak 5 % avg 2 % of the callback period · buffer 768 fr, grew 0 · ring fill 448 (min 416) · short reads 2 (160 fr) · renderer load peak 54 % avg 48 %, worst 1.9 ms · cpu 2, nice -19, hint on (reports 17121, fails 0)`. The two short reads are the start. Against #388 on the same phone: ~190 xruns a second, avg 75 %.
- **Screen off, ~2 min:** `xruns 0 · ring fill 416 (min 320) · short reads 351 (22336 fr, ~64 fr each) · renderer load peak 77 % avg 38 %, worst 2.9 ms · cpu 3`. About 3 short reads a second against ~245 xruns a second before. The quantum itself is rarely over its 2.67 ms; with a minimum fill of 320 seen at the reads of the status line, the misses are the THREAD kept waiting (not measured yet: the "worst wake" figure below).
- Read: an ordinary nice -19 thread with its own ADPF session does run the engine at about half of real time on the Fold, screen on or off; the callback as a copy never underruns the device (0 xruns at 768 fr with 2 % load).

### Step 3b (29 Nov, same PR): what the reading asked for
- **Background floor.** `LiveEngine::setAheadFloor(q)`: the ring runs at least q quanta deep while the shell says the app is not visible (`MainActivity.onStop` / `onStart` -> `nativeSetBackground`; onStop, not onPause: in split screen the app is paused but still played). `kBgQuanta` = 24 (64 ms; GUESS). Nobody plays pads with the screen off, so that latency is free. The owner's depth is not touched: when the floor is lifted the renderer waits while the callback drains the ring back to it (host test). The line says `BACKGROUND FLOOR` while it is in force.
- **Device buffer start with render-ahead: 6 ms** (`kTuneStartAheadS`; was 12 ms and the stream gave 768 fr = 16 ms). With 96-frame bursts that is 288 fr. The Fold OPENS its stream at 768, above the old 576 floor, so nothing had ever set it: a new stream is now brought down to the start size once (render-ahead only); after that the tuner grows it on xruns and never shrinks it again on that stream. Expected: ~10 ms less pad latency. If xruns appear with the screen on, this is the first number to raise.
- **`worst wake`** in the line: the longest time from a callback's wake to the renderer's next quantum since the line was last read. If short reads continue with the screen off, this says whether the thread was kept waiting (ms) or the quanta were slow (`worst`).
- **Owner test:** as before, plus: pads should feel tighter (buffer line: `buffer 288 fr` or near, `xruns` flat); screen off a minute, screen on, COPY RESULTS at once (the line may still say BACKGROUND FLOOR for a moment): `short reads` should not have moved; note `worst wake`.

### 29 Nov 17:42 and 17:43: the Fold with step 3b (owner: "Pads feel good"; then "Screen off for a bit, stutter when it turned on")
- **Screen on, ~2 min:** `buffer 288 fr (6.0 ms; start 288) grew 0 · xruns 0 · underruns 0 · ring fill 448 (min 320) · short reads 0 · renderer load peak 52 % avg 48 %, worst 2.5 ms, worst wake 0.5 ms · cpu 3, nice -19`. The 6 ms device buffer holds with the callback as a copy; pad latency is accepted.
- **After a spell with the screen off (read after it came back on):** `xruns 0 · short reads 218 (16160 fr, ~74 fr each: mostly whole 96-frame callbacks, i.e. a few long gaps, about a third of a second in all) · worst wake 0.4 ms` (that figure only covers the time since the panel last refreshed, and the panel does not refresh with the screen off: useless for this, hence the never-reset figures below). The owner heard the stutter at the moment the screen came ON, not while it was off.
- Read: the 24-quantum floor did its work while the screen was off, and was lifted the instant the app was visible again, which is exactly when the system is busiest (display on, WebView resuming, the process moved between scheduling groups): the ring was back at 10 ms when the renderer was kept waiting.

### Step 3c (29 Nov, branch n2/f4d-screen-floor): the return to the front
- The deep ring is kept for `kFrontGraceMs` = 4 s after `onStart` (MainActivity posts the lift; `onStop` cancels it). GUESS.
- `kBgQuanta` 24 -> 48 (128 ms): room for a longer wait at the switch.
- The line gains totals that are never reset: `worst wait (ever N)`, `lowest fill ever`, `floor set N times (short reads under it M)`.
- **`worst wake` measured the wrong thing** (CodeRabbit on #398): it took the time since the LAST callback, and callbacks keep coming while the renderer is held up, so a 200 ms hold read as 0.4 ms (the 17:43 reading's figure says nothing). It is now `worst wait`: from the FIRST callback that left the ring a quantum short of its target to the start of the renderer's next quantum. That covers both causes of a short read, the thread kept waiting and a slow quantum (`worst` still shows the quantum alone).
- NOT the render-ahead change (checked in the code, Sonnet's read): the page does not follow the song on the native engine because nothing on the page consumes the engine's `rows` / `pos` events for the playhead yet (PC5 in N2-PAGE-CLIENT.md is still "next"); tracker effect commands are in the song data and rendered by the core, no timed page commands are involved.
- **Owner test:** play, screen off 30 s, screen on, wait 5 s, COPY RESULTS. Pass: no stutter at the switch; `short reads under it 0`. If it stutters, the two "ever" figures say whether a deeper ring can help.

## 29 Nov: F4d, the callback size and the stuck buffer (Fable; PR "F4d: real device callbacks")

**Cause of `callback 1536 fr` (read in miniaudio 0.11.26, not a guess).** With no period asked for, `ma_device_init` builds an intermediary buffer of `internalPeriodSizeInFrames` frames between the backend and our `dataCallback` (`noFixedSizedCallback == MA_FALSE`, miniaudio.h ~44055). The AAudio backend sets that period to `getFramesPerDataCallback()`, and when that answers 0 (nothing was set: we do not use `allowSetBufferCapacity`) to the stream's whole **capacity** (~39871-39880). So AAudio called every burst (96 fr, 2 ms), 15 of 16 calls were copies out of miniaudio's buffer, and the 16th asked the engine for 1536 frames (32 ms of audio) in one go, while a 1440-frame buffer drained. Every run since F4 had this (F4's "callback 96 fr" printed the burst, not a measured size; F4b's 4800 was the power-saving stream's capacity; F4c's 768 was the only real callback size, forced through AAudio). Real burst-sized callbacks have **never run** on the Fold.
- Fix: `cfg.noFixedSizedCallback = MA_TRUE` (both stream opens). `dataCallback` gets AAudio's own sizes; `LiveEngine::render` takes any size.

**Cause of "buffer 1440 under a 1536 cap, `grew` still counting".** `AAudioStream_setBufferSizeInFrames` never goes past capacity minus one burst (1536 - 96 = 1440) and answers with the size it kept, which is > 0 when nothing changed; the tuner counted that as a grow and asked again every round. Now: ceiling = cap - burst, a grow counts only when the answer is bigger, a refused size is remembered for the stream (`buf_tune.h`, host test `android_buf_tune`).
- "Two callbacks" is now judged with the **largest callback seen on the stream** (`g_cbMax`), every round. If the stream cannot hold two (it could not with 1536-frame callbacks), the line says `BUFFER UNDER 2 CALLBACKS`.

**The 84 % load, stopped or playing, small core or big.** Measured on a desktop (prof_live_callback, ELECTRO, x86, Release): the engine has **no per-callback cost**. It works in 128-frame quanta, so its time is per frame: 96 fr 17 % (first seconds of the song), 1536 fr 11 %, 4800 fr 10 % of real time playing; **stopped (`PROF_IDLE=1`): 6 %** at every size. So (a) the Fold's figure was not engine work that is fixed per block: it is the clock being lowered until the work fills the time it is given (the ADPF session was told "target = 32 ms" and saw 27 ms: satisfied; without the hint the governor does the same near 70-80 %); (b) there IS an idle cost worth removing: a stopped engine costs 60 % of a playing one (effects, chains and the master chain processing silence). That is step 2.
- Fix for (a) in this PR: the hint's target is `kHintTargetPct` (50 %) of the callback period, so the session asks for headroom; `updateTargetWorkDuration` (a binder call) only on a 2x change of size.
- The load figures in the line are now against the real callback period. With 96-frame callbacks and 128-frame quanta three callbacks in four run one quantum and one runs none, so the PEAK reads up to 4/3 of the average by construction; judge by avg and by xruns.

**Owner test (ELECTRO, 24 s playing, then stopped, then screen off 1 min; COPY RESULTS each time).** Expect `callback 96 fr, largest 96 (device callbacks)`, `buffer 576` growing to at most `max 1440`, `hint on (target 50 %...)`. Pass: no clicks, xruns flat after the first seconds (judge by those two, not by the load). The load is now work over the REAL callback period (2 ms), so it is not comparable with the 84 % above (that was against a 32 ms period); and the hint steers the clock so that work is about its 50 % target, so `avg ~50 %` means "at the target", not "half the phone". If xruns still climb while avg load stays at or under the target: step 3 (render-ahead) is next; if avg load sits well over it (the phone cannot reach the target): step 2 (idle cost) first.

## 29 Nov: F4d step 2, where the stopped engine's time goes (Fable; measured on a desktop, branch n2/f4d-idle-cost, nothing changed yet)

`prof_live_callback` built with `-DCMAKE_CXX_FLAGS=-DTHUNDER_LIVE_PROF` (stage timers in `LiveHost::quantum`, compiled out otherwise), ELECTRO, 128-frame callbacks:
- per quantum: stopped 163 us, playing 299 us (x86 VM); **all of it is `Mixer::render`** (commands, steps, players, meter bank, records: under 6 us together).
- 60 stack samples of the STOPPED engine: master processor ~38 % (Suppressor FFT / analyse 18, MasterEq 4, Limiter 1), track effects that never go to sleep ~35 % (Cabs 8, modfx 7, FxHost 6), `DelayRing::push` in `Mixer::render` 12 %, `Mixer::track` 5 %, meters 3 %.
- Plan: (1) why Cabs / the modular slots keep their hosts awake on silence (the 1 s sleep rule in `FxHost::process` needs output under 1e-6: a slot with a noise floor or a clocked slot never gets there); (2) a sleep for the master chain after its own tail (the web master runs always, so this is a deliberate native-only saving: it must be inaudible and covered by a test that wakes it mid-song); (3) skip the PDC ring pushes of tracks whose rings hold only zeros.

### Step 2a (29 Nov): the rings. Done on n2/f4d-idle-cost, bit-exact
`DelayRing::push` skips a block of all-zero bits into a ring that holds only zeros (the count still moves; a -0.0f is stored), and copies with memcpy instead of a wrap test per sample. New test `delay_zero` (every read bit-identical to a ring that writes every sample); `pdc`, `pdcmix`, `mix` pass. Stopped ELECTRO on the desktop: 163 -> 128 us a quantum.

### Step 2b / 2c: findings (Sonnet investigation, /home/claude/reports/F4D-IDLE.md in the session; the lead has not re-measured these)
- Effects: every host sleeps after 1 s of silence EXCEPT track 7's: its Cabs slot puts out 1.4e-5 peak on zero input (over the rule's 1e-6), which also keeps the slots after it awake: ~57 us a quantum. The web app has the same rule and the same Cabs, so it behaves the same. A fix (Cabs counted as silent when its input is, or a looser threshold for it) changes the output by that -97 dB floor: do it in BOTH apps or not at all. Owner's call.
- Master chain: its silence shortcut needs the Suppressor OFF (same on the web); ELECTRO has it on. Latency 2704 frames; state settles in seconds (compressor release up to ~14 s). A sleep with the Suppressor on is a native-only saving and needs a play / stop / wait / restart test against a build with the sleep off.

### Step 2b (29 Nov, owner: "fix cabs, the rest can be documented for later"): the Cabinet naps. Done on n2/f4d-idle-cost, NATIVE ONLY
`FxHost::slotNap`: a Cabinet slot (32) with silent input naps after 1 s once its output is under 1e-4 (the general rule: under 1e-9 for 30 s, which its limit cycle never meets). Then the slots after it see silence and the host sleeps by its own 1 s rule. Test `fx_cabnap` (nap after 1.01 s, host asleep after 2.01 s, wakes on signal). `fx`, `fxclk`, `fxidm`, `fxu17`, `modfx`, `fxsong`, `fxzero`, `mix`, `pdc`, `pdcmix`, `live_fx`, `live_equals_render`, `live_idle` pass (the JS goldens do not hold a Cabinet on a second of silence).
**Stopped ELECTRO on the desktop: 163 us -> 128 (rings) -> 68 us a quantum (6 % -> 3 % of real time).**
- **Sound difference from the web app:** on native the Cabinet's -97 dB floor is cut a second after its input goes silent. Nothing else.
- **LATER, web app (`beta`, by PR, owner listens first):** the same two numbers in the page's `slotNap` (index.html, `TFX_SRC`, the `op < 1e-9` / `sampleRate * 30` line: for the Cabinet `1e-4` and 1 s), then regenerate the fx references. Until then a song with a Cabinet keeps its track's effects running while stopped on the web (the owner's ROG report of effects on a quiet track costing CPU may be this).
- **LATER, master chain:** it only takes its silence shortcut with the Suppressor OFF (`master.cpp` ~358; the web's master worklet the same). With it on, a stopped song still runs the Suppressor's FFT: most of the 68 us left. Owner's own way round it today: switch the Suppressor off in the song's mastering. A sleep with it on (native only) must settle and keep: the hop indices, the overlap rings, the compressor / limiter envelopes (release up to ~14 s), the EQ states, 2704 frames of latency; needs a play / stop / wait / restart test bit-for-bit against a build without the sleep. Fable's work, half a day to a day; decide after the Fold's step 1 result.

## 29 Nov 11:22: the Fold with real device callbacks (#388 build, ELECTRO, owner: "there are some clicks")
`playing row 16 · voices 6 · peak 0.12 · underruns 7680 · buffer 1440 fr (start 768, max 1440 of cap 1536, burst 96) grew 3 · xruns 7730 · load peak 151 % avg 75 % of the callback period · callback 96 fr, largest 96 (device callbacks) · hint on (target 50 %, sessions 1, reports 19890, fails 0) · cpu 4`
(Which mastering state this reading is from: asked. ~19 900 callbacks = ~40 s.)
- **Step 1 works as built:** real 96-frame callbacks, the buffer went to its true ceiling in 3 grows and stopped asking.
- **It is not enough:** ~190 xruns a second. Avg 75 % with 3 callbacks in 4 running a quantum = **about 2 ms for one 128-frame quantum**, with peaks of 3 ms. The same quantum is ~0.3 ms on the desktop VM, and the power-saving stream's thread rendered the same song at 24 % of real time (F4b). So the low-latency callback thread is being run slowly (cpu 4, a middle core; the hint reports work at twice its target and the clock is not raised), not the engine being that heavy.
- **Decision: step 3, the render-ahead thread.** The engine renders on its own thread (ordinary scheduling, its own ADPF session, whole quanta ahead into a lock-free ring); the AAudio callback only copies. Design points to settle first: ring depth (latency: start ~3-4 quanta + the device buffer), what the callback does when the ring is short (zeros + count, never wait), the frame0 / wallNs the engine is given (the MIDI clock map and `hostFrameNow` assume the callback renders), stop / reopen / re-route (the renderer must be parked before the stream goes), the control thread's "wait for the next callback" (E_BUSY retry counts `calls_`), pad-play latency for the owner's live pads.
- **11:23, stopped a moment later (mastering was switched off mid-play, so the 75 % above mixes both states):** `stopped · voices 0 · xruns 10650 · load peak 63 % avg 40 % · cpu 2`.
- **11:24, after ~1 min screen off ("very stuttering"), read stopped:** `xruns 38875 (+28 000 in ~115 s of callbacks = ~245 a second) · load peak 126 % avg 62 % · cpu 4 · buffer 1440, grew 3 · reports 97026, fails 0`. The STOPPED engine reads 62 % avg / 126 % peak after the screen-off stretch: the thread's clock was lowered again; the load figure follows the clock, not the work.
- Why a 30 ms buffer does not absorb it: after an underrun the callback can only rebuild the cushion by running faster than real time; at ~2 ms of work for a 2 ms burst there is nothing to gain, so the stream stays empty and every burst counts.
