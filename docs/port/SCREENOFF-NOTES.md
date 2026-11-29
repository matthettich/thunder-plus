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

## 28 Nov: F4d, the per-callback cost (Opus)

**Measured, not on the Fold:** `native/tests/prof_live_callback` (a tool, not a ctest) loads ELECTRO as the shell's `nativeLoadProject` does (38 pads, the song's effects and chains planned by the play) and times `LiveEngine::render` per callback. With `THUNDER_LIVE_PROF` defined in `live_host.cpp` it also times each stage of the quantum (the hooks stay in the file, compiled out).

| callback | back to back | real-time sleeps between calls | + 16 MiB cache eviction between calls |
|---|---|---|---|
| 96 fr | 16-19% mean | 19% | 22% |
| 768 fr | 15-21% | 18% | 18% |
| 4800 fr | 18-23% | 23% | 20% |

(x86 cloud VM, 2 cores.) **There is no fixed per-callback cost in the engine:** 96-frame callbacks cost what 4800-frame ones do per frame (~3.5 µs/frame here). Per stage, all of it is `mix` (track effects, chains, master): about 0.40 ms of a 0.43 ms quantum; the sequencer, commands, players, meters and afterBlock are under 0.01 ms each. The occasional 2-3 ms quantum was the VM's (it landed at the same WALL moment on unrelated effects, at different song positions run to run), not a song-position spike.

**So the Fold's "1.9 ms fixed" is the phone, not our code.** A burst of 0.4 ms every 2 ms looks idle to the governor: it runs on a little core at a low clock; one 22 ms burst every 100 ms gets the clock raised. Also, the F4 figure compared a PEAK (96 fr) with an AVERAGE (4800 fr): at 96-frame callbacks one call in four carries a whole 128-frame quantum, so the peak is at least 1.33x the mean even on the desktop (peak 119-151% here at a 17% mean).

**Built (F4d PR):**
- `adpf.h`: an APerformanceHint (ADPF, API 33+) session for the live callback's thread, as Oboe's AdpfWrapper does: the callback reports its work time each call; the poller creates the session (never the audio thread) with target = the callback period and updates it when the size changes; a re-route's new thread gets a new session, the old ones close only after the stream stopped (teardown / reopen); at most 4 a stream. Older phones: off, nothing else changes. Test `android_adpf` (fakes, also run under TSan by hand: clean).
- `kCallbackMs` 16 → **8** with 4 periods (32 ms of capacity). Even if the 1.9 ms stayed, 384-frame callbacks are about 46% load.
- The tuner line ends with `adpf on target 8.00 ms reports N fails N` (or `adpf off ...`).

**Owner test (Fold):** ELECTRO with the screen on, then off, 2 minutes each: COPY RESULTS. Pass: `xruns` stops growing after the first seconds, `adpf on`, `load avg` well under 50%. If xruns keep coming with `adpf on`: go back to 16 ms (one constant) and tell the lead the `load avg` figure.

**Not changed, noted:** the shell's status "no song loaded" when the page loaded the song (above) is still open.
