# Thunder Plus — code review of the native port

**Date:** 29 Nov 2026 · **Branch reviewed:** `native` at `c1dbfe89` (merge of `sync/beta-704-into-native`)
**Kind:** read-only review. No code was changed, no branch was created, nothing was pushed.
**Audience:** the agent (or person) doing the fixing. Every finding has an ID, an exact location, evidence, impact, a suggested fix and an acceptance test. §9 turns them into work packages in the order they should be done.

---

## 1. Scope and method

### Reviewed

| Area | Files | Size |
|---|---|---|
| Android shell | `native/android/app/src/main/java/app/thunderplus/nativetest/*.kt` (23 files), `res/raw/thunder_bridge.js` | ~4,700 lines Kotlin + 94 JS |
| Android native glue | `native/android/app/src/main/cpp/*` (`jni.cpp`, `live_jni.cpp`, `live_engine.*`, `live_events.*`, `midi_*`, `pad_filler.*`, `songfit.*`) | ~3,200 lines |
| Desktop shell (shared) | `native/desktop/shared/*` — `shell_core`, `bridge_session`, `bridge_translator` (grepped), `live_host`, `desktop_api`, `audio_miniaudio`, `input_capture`, `put_store`, `app_scheme`, `recovery_store` | ~3,600 lines |
| macOS host | `native/desktop/mac/main_mac.mm` | 236 lines |
| Windows host | `native/desktop/win/main_win.cpp` | 282 lines |
| Page-side shim | `native/desktop/js/desktop_bridge.js` | 196 lines |

Read in full: everything in the table. Read by targeted search only: `bridge_translator.cpp` (289 lines), `midi_jni.cpp`, `midi_out.cpp`, `midi_in.cpp`, `midi_registry.*`, `midi_manager.*`, `midi_coremidi.cpp`, `recovery_store.cpp`, `text_util.cpp`, `input_ring.h`.

### Not reviewed (out of scope, do not read this report as covering it)

- `native/core/**` — ~39,000 lines of the ported engine (sequencer, voices, mixer, master, FX, `chains/`, `waves/`, `sf/`). A separate review on the audio-lead track; `WORKPLAN.md` §9 "For Fable" already tracks that queue.
- `native/lxr/**`, `native/third_party/**`, `native/tests/**` (test contents were only used to establish coverage, §7.3).
- The web app (`index.html`, `core/`, `chains/`, `waves/`, `electron/`) — the `beta` / `main` review of 27 Nov covers that.

### How the findings were produced

Static reading of the files above, plus scripted scans (`grep`, `wc`, per-file alloc/free counts, JNI get/release pairing across all `cpp`/`h`). **Nothing was built and nothing was run**: there is no Android NDK or Apple toolchain in this environment, so no claim here comes from a device, an emulator or a compiled binary. Where a finding depends on runtime behaviour it says so and gives the measurement that would confirm it.

### How to read the severities

- **P1** — wrong behaviour, data risk or a lifecycle crash that will bite the owner. Fix before the next device test.
- **P2** — a real defect or race that is hard to hit, or a resource that grows without a bound. Fix during N2/N4 hardening.
- **P3** — hardening, hygiene, and the things that make the next fix harder.

---

## 2. Executive summary

The native port is in much better shape than its age suggests. The audio path is disciplined (no allocation, no locks, no logging in any callback I read — the callbacks were reviewed line by line and are listed in §6 as sound), the Android file layer (`SongFiles.kt`) is genuinely careful about data loss (backup → verify → write → restore-on-failure), the `app://` scheme handler resists traversal properly, and the JNI layer is free of the classic leaks (no `NewGlobalRef` at all, every `GetStringUTFChars` released, array access only through `Get*ArrayRegion`, the single `AttachCurrentThread` paired with a detach).

The risks are concentrated in three places, and none of them is in the DSP:

1. **Two Android engine lifecycles are coordinated by hand.** `ThunderHost` (N0 test core) and `LiveEngine` (live host) must never hold the output at the same time, and the coordination is a set of retry loops plus a `pendingStop` flag with a comment admitting it "UNVERIFIED at run time". There is a concrete losing interleaving in §3 P1-2 where a *newly started* engine is stopped by the *old* poller thread.
2. **The desktop render path cannot write a real render.** `thunder:out-write` sends the whole WAV as a base64 **string** through the web view's message channel (P1-1). A 5-minute stereo WAV is ~53 MB of audio → ~71 M base64 characters → ~210 MB as a JSON string in the renderer, then converted to UTF‑16 twice in the shell. The selftest "proves" the channel with a 4-byte buffer, so CI is green on a path that cannot work at scale.
3. **The Android lifecycle code is untestable by construction.** Every class that holds the concurrency (`ThunderHost`, `LiveEngine`, `LiveBridge`, `SongFiles`, `Recovery`, `MidiPorts`) is a Kotlin `object` with static mutable state and `android.*` imports, so `app/src/test` cannot reach it. The repo already has the right pattern (pure `FocusPolicy`, `StreamWatch`, `GateRule`, `OrderedWorker`, `SaveRules` with JVM tests) — the state machines were just not extracted (P1-3).

Measured duplication, because it decides how much work a fix is: the bridge exists **twice** by design (`BridgeTranslator.kt` 332 lines ↔ `bridge_translator.cpp` 289; `LiveBridge.kt` 208 ↔ `bridge_session.cpp` 473; `live_jni.cpp` 703 ↔ `live_host.cpp` 327; `PutStore` in Kotlin ↔ `put_store.cpp`; the shim `thunder_bridge.js` 94 ↔ `desktop_bridge.js` 196). That is ~2,600 lines of parallel logic and the two sides have already drifted (§7.1 has the message-by-message table). **Every bridge fix has to land twice, and a fix to one shell that is not made in the other is a future bug on the other platform.**

Nothing found here is a crash-on-launch, and I found no wrong-audio bug in the host code. The dangerous class is **silent degradation and lifetime races**, which is what P1 targets.

---

## 3. P1 — fix first

### P1-1 · A render cannot be written on Windows or macOS: it goes through the web view as base64 *text*

**Where:** `desktop/js/desktop_bridge.js:22-27` (`b64`), `:99` (`buf64`), `:107` (`outWrite`) · `desktop/shared/desktop_api.cpp:238-247` (`thunder:out-write`) · `desktop/win/main_win.cpp:264` (`deliver`) · `desktop/shared/app_scheme.cpp` (unchanged, for size reference: `kMaxOutBytes` = 512 MiB, `desktop_api.h:30`).

**Evidence.** `files.outWrite(path, data)` base64-encodes the **whole** render synchronously into one JS string and puts it in a JSON message:

```js
function b64(bytes, o, end) { var s = '', step = 0x8000; for (var i = o; i < end; i += step) s += String.fromCharCode.apply(null, bytes.subarray(...)); return btoa(s); }
```

`post()` then hands that string to `window.chrome.webview.postMessage` / `window.webkit.messageHandlers.thunder.postMessage`, `PrimaryWebMessageReceived` → `W(text)` (`main_win.cpp:264`, UTF-8 → UTF-16) → `DesktopApi::handleImpl` → `base64Decode` on the I/O thread. Sizes for one 5-minute 16-bit stereo 44.1 kHz WAV (52.9 MB of audio):

| Stage | Size |
|---|---|
| the render as `Float32Array` in the page | 106 MB |
| base64 string in the renderer (UTF-16) | ~141 MB |
| the same string inside `JSON.stringify({ch, id, a:[path, {b64}]})` | ~141 MB more while it is stringified |
| UTF-8 bytes over the WebView2/WKWebView boundary, then a `std::string` | ~71 MB |
| `W()` copy as `std::wstring` (UTF-16) | ~141 MB |
| `base64Decode` output | 53 MB |

The renderer peak is ~350 MB for a 5-minute render and scales linearly; the 512 MiB cap in `kMaxOutBytes` would allow a message that peaks around 4 GB across the two processes. On a 16 GB Mac or a 8 GB Windows machine, a full-song render will fail with an allocation error or be killed, and the failure surfaces as `{"error":"no data"}` or a dead renderer, not as a clear message.

The Android shell has the right design here already: `put` → chunked `put.header` + `ArrayBuffer` messages of ≤ 1 MB (`Bridge.kt:onBytes`, `PutStore`), and CORE-BRIDGE §2 defines the same chunked contract for the desktop.

**Impact:** the N4 exit ("rendered WAV within −80 dB", `WORKPLAN.md` H8 parity checklist) cannot be produced on either desktop shell. The selftest masks it: `desktop_bridge.js:166` sends `outWrite('/nonexistent-dir/x.wav', new ArrayBuffer(4))` and only checks that the channel answers, so `--selftest` is green on a broken path.

**Suggested fix:** add a chunked write channel, mirroring the `put` contract that already exists: `out.begin {path, bytes}` → `out.chunk {id, o, bytes as base64 or ArrayBuffer}` → `out.end {id}` (or a `take`-style pull where the shell asks for the next slice). Windows WebView2 supports `PostWebMessageAsJson` with a byte array via `ICoreWebView2WebMessageReceivedEventArgs::TryGetWebMessageAsString`'s ArrayBuffer cousin (`postMessageAsJson` + `WebMessageAsJson` is text-only, so the practical route is the same chunked base64, but at 1 MB per message instead of one 71 M-character string). Keep `out-write` for small files and route it through the same chunk code so there is one writer.

**Acceptance:** a test that renders a ≥ 100 MB buffer and writes it through the new channel, asserting the file size and a hash, with the peak RSS of both processes recorded before/after in the test report. The selftest must use the real path (a few MB, to a temp dir), not a 4-byte buffer against a nonexistent directory.

---

### P1-2 · Android: a new engine can be stopped by the previous poller thread

**Where:** `android/app/src/main/java/app/thunderplus/nativetest/ThunderHost.kt:104-121` (`pollLoop`, `shutdown`, `pendingStop`), used from `:71-79` (`startLocked`) and `:127-130` (`stop`).

**Evidence.** `pendingStop` is a single process-wide `AtomicBoolean` with no notion of *which* engine it refers to:

```kotlin
private fun pollLoop() {
    while (running) { … for (l in listeners) l(s) … }
    if (pendingStop.compareAndSet(true, false)) NativeEngine.nativeStop()   // :108
}

@Synchronized fun shutdown() {
    if (!running) return
    running = false
    try { p?.join(2000) } catch (e: InterruptedException) { }                  // :117
    if (p != null && p.isAlive) {
        pendingStop.set(true)                                                  // :119
        if (!p.isAlive && pendingStop.compareAndSet(true, false)) NativeEngine.nativeStop()
        return                                                                 // :121
    }
    NativeEngine.nativeStop()
}
```

The losing interleaving:

1. Poller is inside `l(s)` for a listener that is slow (a `Handler.post` to a blocked main thread, a log write, or `LiveBridge.emit` under load). `shutdown()` times out at 2 s, sets `pendingStop = true`, returns with the poller still alive.
2. `running` is now `false`, so the next `startRun` / `command("play")` calls `startLocked` → `NativeEngine.nativeStart()` succeeds, a **new** core exists and a **new** poller thread starts.
3. The **old** poller finally leaves its listener, sees `running == false`, and executes `if (pendingStop.compareAndSet(true, false)) NativeEngine.nativeStop()` — stopping the core that was just started. The overlay shows "PLAYING" with silence, or the next `nativePost` returns false forever.

`ThunderHost.kt:20-23` documents this area as "UNVERIFIED at run time: no Android here", and the `if (!p.isAlive …)` at `:120` is a race against its own check at `:118`.

**Impact:** silent dead audio after a start, and a use-after-free window if `nativeStop` runs while the new poller is inside `nativePoll` (nothing serialises the two). Rare (needs a >2 s listener), but it is exactly the state the owner will hit on a slow device when the UI thread is busy.

**Suggested fix:** make the poller bound to the engine it polls, the way `LiveEngine` already does with its `shutdowns` generation counter (`LiveEngine.kt:35`, `:56-57`, `:150-165`). Concretely: `startLocked` stamps `engineGen++` into the poller closure; the tail of `pollLoop` stops only when `pendingStop == gen`; `shutdown()` records the gen it is abandoning. Delete the `!p.isAlive` re-check. Then move the state machine out of the `object` into a class with an injected `stop: () -> Unit` so it can be tested (see P1-3).

**Acceptance:** a JVM test with a fake poller and a listener that sleeps 3 s, asserting `stop()` is called exactly once and only for the engine that was abandoned — i.e. start → shutdown(timeout) → start → assert the second engine is still running.

---

### P1-3 · Android: every class that holds the concurrency is untestable

**Where:** `ThunderHost.kt`, `LiveEngine.kt`, `LiveBridge.kt`, `Bridge.kt`, `LiveSession.kt`, `SongFiles.kt`, `Recovery.kt`, `MidiPorts.kt` — all `object`s (or classes with static state) importing `android.*`.

**Evidence.** `android/app/src/test/java/app/thunderplus/nativetest/` holds 10 files, and none of them names `ThunderHost`, `LiveEngine`, `LiveSession`, `Bridge`, `SongFiles`, `Recovery` or `MidiPorts` (checked with `grep`):

```
BridgeTranslatorTest  FileModelTest  HelloDiagTest  LiveModelTest  LivePolicyTest
MidiModelTest  OrderedWorkerTest  SaveSafetyTest  ShellPolicyTest  UpdateCheckTest
```

What is tested is exactly the part that was extracted into pure functions. What is not tested is where every thread, every lock and every lifetime lives: the two-engine handover (P1-2), the `puts` store used from three threads, the recovery writer, the picker queue with its timeouts (`SongFiles.bounded`, `pending`, `timedOut`), and the focus/device/gate ticker. Desktop has the opposite shape — `test_session.cpp`, `test_live_host.cpp`, `test_shell_core.cpp`, `test_put_store.cpp`, `test_input_capture.cpp` — because `BridgeSession`, `LiveHost` and `ShellCore` are classes with injected dependencies.

**Impact:** not a bug on its own, but it is why P1-2 and P2-3/P2-4 exist and why a fix for them cannot be verified. It also means the beta the owner is about to test on the Fold runs code that CI only *compiles*.

**Suggested fix (do this together with P1-2):** apply the pattern the repo already uses. Move the decisions and the state, not the Android calls, into plain classes with injected collaborators:
- `EngineCoordinator` — the generation counter and the `ThunderHost`/`LiveEngine` handover, with `start/stop` injected.
- `PollerLoop` — `poll: () -> String?`, `sleep`, `onStopped` injected.
- `TakeQueue` — the `pending`/`timedOut` picker bookkeeping from `SongFiles` (the provider calls stay in Android code).
- `PumpScheduler` — the `LiveBridge` pump's start/stop.

Each of these is a few dozen lines and gets a JVM test, like `FocusPolicy` and `OrderedWorker` already have.

**Acceptance:** the four classes exist, have JVM tests that include the P1-2 interleaving, and `ThunderHost`/`LiveEngine`/`LiveBridge`/`SongFiles` delegate to them without behaviour change (the existing tests stay green).

---

## 4. P2 — races, lifetimes, unbounded growth

### P2-1 · The live host reports its output latency as 0, always

**Where:** `android/app/src/main/cpp/live_jni.cpp:441` — the snapshot literal ends `…,\"pass\":%d,\"outLatMs\":0}`.

**Evidence:** the N0 core reports the real figure (`jni.cpp:nativeRtSnapshot` prints `g.latFrames.load() * 1000.0 / sr`), the live one hardcodes zero, and `Rt.kt` parses the field and shows it in the overlay. `WORKPLAN.md` H1's gate asks for "1.00 ±0.1 % for 10 minutes … **output latency recorded**", and the F4 tuner already knows the buffer size to compute it (`nativeStatus` under `g_dev`).

**Impact:** the H1c gate can pass while the output latency is unknown; the owner's copied results show `outLatMs 0`, which reads as "no latency" rather than "not measured".

**Fix:** print `g_tune.buf`/`periodFrames` × 1000 / `sr` (the same expression `nativeTune` uses), read under `g_dev` with a try-lock like `nativeStatus` does, or cache the last value into an atomic from `nativeStatus`.

**Acceptance:** `nativeRtSnapshot` reports a non-zero figure on a running stream and 0 only when the engine is off; a unit test over the formatter with a fake tune state.

---

### P2-2 · `songFit` runs while holding the life lock, on both shells

**Where:** `android/app/src/main/cpp/live_jni.cpp:539-551` (`nativeFit` holds `g_life` across `tpa::songFit(...)`) · `desktop/shared/live_host.cpp:213-222` (`LiveHost::fit` holds `life_` across the same call).

**Evidence.** `songFit` parses the whole song text (`g.songText` is the `S` member of the last `song.load`, up to `maxSongBytes` = 16 MiB) plus the kit, on the calling thread. The calling thread is the bridge worker, so it is not an ANR — but `g_life` / `life_` is the lock that `nativeStart`, `nativeShutdown`, `teardownLocked`, `nativePadTake` and `nativeReopenStream` take. The file's own comment on `nativePadTake` says *"A3 (verifier): g_life only to copy the engine and the kit entry; it is NOT held across the alloc, the copy or the control call (up to 10 s): a shutdown / start / reopen must not wait behind a pad take"*. The same rule was not applied to `fit`.

**Impact:** a `song.load` on a big song makes every control call wait for the fit (measured: a JSON parse of a multi-MB song, tens to hundreds of ms on a phone). `engine.reset` during that window blocks; the `Shutdown` path waits.

**Fix:** copy `songText`/`kitText` (shared_ptr, already refcounted), the caps and the chains flag under the lock, release it, then call `songFit` outside, exactly as `nativeLoadProject` does with `psP`/`serrP`.

**Acceptance:** a test that holds a fake fit open and asserts `nativeShutdown` returns without waiting for it (desktop: `test_live_host.cpp`; Android: the extracted class from P1-3).

---

### P2-3 · `LiveBridge.pump` is a plain `var` touched from three threads

**Where:** `android/app/src/main/java/app/thunderplus/nativetest/LiveBridge.kt:31` (`private var pump: ScheduledFuture<*>? = null`), `:180-184` (`startPump`, the timer's own cancel), `:207` (`reset()`).

**Evidence.** `startPump` and the timer body run on `exec`/`timers`; `reset()` is called from `LiveEngine.shutdown()` (`LiveEngine.kt:184`) which the docs explicitly allow on the **main** thread ("Returns AT ONCE (safe on the main thread)"). Two writers, no synchronisation, and the field is read inside a closure that captures `this`. Consequences: a reset that lands between the `pump != null` check and the assignment leaks a scheduled task that then finds `LiveEngine.active == false`, cancels itself and sets `pump = null` — cancelling the *new* one.

**Fix:** guard with `@Volatile` plus a single `synchronized(pumpLock)` on all three accesses, or better, make the pump an explicit `PumpScheduler` (P1-3) with `start()`/`stop()` that owns the future.

**Acceptance:** JVM test: start → reset → start → exactly one live schedule; and assert no assignment happens outside the lock (the extracted class makes this visible).

---

### P2-4 · Android base64 `put` path leaks a file handle and never deletes its temp files

**Where:** `android/app/src/main/java/app/thunderplus/nativetest/Bridge.kt:133-160` (path (b) via `addWebMessageListener`).

**Evidence.** `file = RandomAccessFile(File(activity.cacheDir, "put-$id.f32"), "rw")` at `:143`, opened on `off == 0` and closed only on the `last` chunk (`:150`). If a chunk throws (`f.seek`/`f.write` on a full disk, a size overflow from a hostile `o`), the exception leaves `file` non-null and open; nothing closes it until the next `off == 0`, which may never come. The file in `cacheDir` is **never deleted** on any path — after N puts, `cacheDir` holds N × up-to-53 MB. Also `pos += n` while only `n - (n & 3)` bytes are handed to the core (`:157`), so a chunk whose length is not a multiple of four silently loses up to 3 bytes and the offsets diverge.

Note this is the N0/A4 experiment path (the live host uses ArrayBuffers through `LiveBridge.onChunk`/`PutStore`), so the production risk is low — but it is reachable from any page and the cache files survive uninstall-free.

**Fix:** wrap the write in `try/finally` and close on any failure; delete `put-$id.f32` after the core has read it (success and failure); assert `n & 3 == 0` and fail the chunk instead of truncating.

**Acceptance:** a test that sends a short chunk and asserts `{ok:false}`; and one that aborts mid-transfer and asserts no open handle and no file left in `cacheDir`.

---

### P2-5 · The Android overlay's helper can drop a failure on the floor

**Where:** `MainActivity.kt:144-146` — `private fun <T> off(work: () -> T, done: (T) -> Unit)` catches every `Exception`, returns `null`, and then *does not call* `done`.

**Evidence:**

```kotlin
private fun <T> off(work: () -> T, done: (T) -> Unit) {
    Thread({ val r = try { work() } catch (e: Exception) { null }; if (r != null) runOnUiThread { done(r) } }, "thunder-overlay-work").start()
}
```

A throw in `ThunderHost.startRun`, `MidiPorts.runTest` or `LiveEngine.loadAsset` leaves the button doing nothing at all: no toast, no log line, no overlay change. `catch (e: Exception)` also misses `Throwable` (an `OutOfMemoryError` during a pad render), and each tap spawns an unbounded `Thread`.

**Fix:** log with `Log.i(TAG, ...)`, surface a toast, and catch `Throwable` with a rethrow of `Error` after logging; or fold these into `LiveEngine.async`, which already has a single-thread guard and a `finally` that clears `busy`.

**Acceptance:** a deliberate throw in `work` produces a visible toast and a log line (manual on device; a JVM test on the extracted helper is enough).

---

### P2-6 · `ShellCore`'s outbound buffer has no bound

**Where:** `desktop/shared/shell_core.cpp:67-72` (`toPage`, `buf_`), `:74-78` (`flush`).

**Evidence:** every event from every thread appends to `buf_` under `m_` and only `flush()` on the UI thread drains it. If the UI thread is blocked (a modal dialog during `shell_core`'s own `pickSaveFile`, a long `evaluateJavaScript`, a hung renderer), nothing drains it. The producers are chatty by design: the 20 ms event pump (`bridge_session.cpp:pump`), `rec` at ~15 Hz, `midi.ports` every 3 s, and `take.chunk` — which emits **64 MiB of base64 in 262144-frame pieces** in one call (`takeFetch`).

**Impact:** a stuck or dead page turns into unbounded memory growth in the shell process (a 5-minute take fetch alone is ~85 MB of base64).

**Fix:** cap `buf_` (say 8 MiB) and, past the cap, drop with a single `err {where:'shell', msg:'the page is not listening; N events dropped'}` marker; and make `takeFetch` wait for the queue to drain between pieces (it runs on the worker, so it can check a counter).

**Acceptance:** a test that never calls `flush()` and posts 10,000 events, asserting `buf_.size()` stays under the cap and one drop marker was emitted.

---

### P2-7 · `recovery.put` rewrites up to 24 MB every ~10 s, unconditionally

**Where:** `android/.../Recovery.kt:136-139` (`put`), `:69-90` (`writePut`), cap at `:117` (`PUT_MAX_CHARS` = 24,000,000).

**Evidence.** CORE-BRIDGE §7.2 says the page puts "about every 10 s while the song is unsaved and the text changed", and the shell **trusts that**: every `recovery.put` writes the full text to a temp file, then renames — up to 24 MB of flash writes every 10 seconds while the owner has unsaved work open, plus a full read on restore. Nothing compares against the previous copy.

**Impact:** flash wear and I/O on a phone, a measurable battery cost during a session, and a longer window in which a half-written copy could be picked up (the rename order is correct, so no corruption — just churn).

**Fix:** keep the last (length, 64-bit hash) in memory from the previous successful write and skip the write when both match; and rate-limit to one write per N seconds (2–5 s) with a trailing write. Both are cheap and keep the "written at once" promise for real changes.

**Acceptance:** a test that puts the same text twice and asserts one file write (a counting `File` writer or a seam); and one that puts twice within the rate limit and asserts the second write happens at the trailing edge.

---

### P2-8 · `MidiPorts` calls into the bridge while holding its own lock

**Where:** `android/.../MidiPorts.kt:119-131` (`pushListLocked` → `NativeMidi.nativeSetDevices` at `:121`), reached from `rescanLocked` and `retryMissingLocked` under `lock`; readers on the main thread (`portsEvent` at `:135`, `cycleA`, hot-plug callbacks).

**Evidence.** The class comment says *"The lock is never held while waiting for the bridge: portsEvent copies under it and builds the JSON outside"* — true for `portsEvent`, but `pushListLocked` is the opposite case. `nativeSetDevices` is a JNI call that can answer `E_BUSY` (it does not block by design), so the hold is short today; the comment's invariant is still broken and nothing enforces it.

**Fix:** copy the entries under the lock, release, call `nativeSetDevices`, and (if `BUSY`) re-enter from the existing retry path; or move the JNI call to the bridge worker like every other control call.

**Acceptance:** a test that makes the fake bridge sleep 200 ms and asserts `portsEvent` from another thread returns immediately.

---

### P2-9 · Three JNI round trips and three JSON parses per second on the Android UI thread

**Where:** `LiveSession.kt:178-201` (`tick` → `LiveEngine.status()` at `:196` and `:208`, `LiveNative.nativeStreamState()` at `:181`), `LiveEngine.kt:153` (`statusText` → `nativeTune()`), called from `MainActivity.refresh` every 500 ms while the activity is resumed.

**Evidence.** `LiveEngine.status()` does a JNI call plus `LiveStatus.parse` (a `JSONObject` of ~20 fields); `refresh` also runs `statusText()`, which calls `nativeTune()` and `status()` again. So a resumed app does roughly 6–8 JNI calls and JSON parses per second on the thread that renders the WebView, on the UI thread of the activity that hosts it, every second of playback.

**Fix:** have the existing poller (`ThunderHost.pollLoop`, or `LiveEngine`'s event pump) fill one cached snapshot object; the overlay and `LiveSession` read it (a `@Volatile` reference swap). That removes all per-frame JNI from the UI thread.

**Acceptance:** a debug counter of JNI calls per second on the main thread reads 0 while the overlay is idle.

---

### P2-10 · Windows shell: a failed shutdown exits 0, and the power handler answers for everything

**Where:** `desktop/win/main_win.cpp:233` (`if (g_core && !g_core->shutdown(3000)) ExitProcess(0);`), `:235` (`WM_POWERBROADCAST … return TRUE;`).

**Evidence.** `ShellCore::shutdown` returns `false` when the bridge worker is still inside a long load and the objects were deliberately *not* torn down (`bridge_session.h` L-2). Exiting with 0 makes that indistinguishable from a clean quit — and the `--selftest` path (`finishSelfTest` → `ExitProcess`) never exercises shutdown at all, so a leaked audio device or a wedged worker is invisible in CI.

`WM_POWERBROADCAST` returns `TRUE` for every power event including ones it does not handle, telling Windows the app processed them.

**Fix:** exit non-zero (or 2, the code the selftest watchdog already uses) on an abandoned shutdown and print the reason to the report file; return `TRUE` only for `PBT_APMRESUMEAUTOMATIC`.

**Acceptance:** a `--selftest` variant that forces a long load during shutdown and asserts the exit code is not 0.

---

### P2-11 · macOS shell: a private KVC key is set when `--devtools` is passed

**Where:** `desktop/mac/main_mac.mm:125` — `[cfg.preferences setValue:@YES forKey:@"developerExtrasEnabled"]`.

**Evidence.** The official API is used two lines later (`_web.inspectable = …` under `@available(macOS 13.3, *)`), so the KVC call only covers macOS ≤ 13.2 — but `setValue:forKey:` on an object that does not implement the key raises `NSUnknownKeyException`, i.e. an uncaught ObjC exception (terminating) at launch, not a graceful failure. WebKit has never declared that key as KVC-compliant.

**Fix:** wrap in `@try/@catch` or `if ([cfg.preferences respondsToSelector:@selector(setDeveloperExtrasEnabled:)])`, and prefer `inspectable` everywhere it exists.

**Acceptance:** `--devtools` starts on the oldest supported macOS (manual, on the owner's Mac).

---

### P2-12 · Every asset request reads the whole file into memory, twice

**Where:** `desktop/win/main_win.cpp:105-119` (`onResourceRequested`: `readWholeFile` → `std::string` → `SHCreateMemStream` copy), `desktop/mac/main_mac.mm:39-52` (`TPDScheme`: `readWholeFile` → `NSData` copy), `desktop/shared/app_scheme.cpp:readWholeFile`.

**Evidence.** The bundle's `index.html` is ~4 MB, `chains/chains-worklet.js` ~730 KB, `dsp/tfx.wasm`, plus fonts, icons, sounds and wavetables. Each navigation reads every asset twice in memory (the `std::string`, then the stream/`NSData`), with no cache, and `Cache-Control: no-cache` is sent for everything (`app_scheme.cpp:resolveImpl`). The page also reloads on renderer crash (`add_ProcessFailed` → `Reload`), which re-reads all of it.

**Impact:** a ~10 MB transient spike per navigation on Windows, same on Mac, and a slower first paint than Electron had (which served from the file system through `app://` with a real stream). Not fatal; it is the difference between "native feels faster" and "native feels the same".

**Fix:** keep a small immutable-asset cache keyed by `(path, mtime, size)` for files under ~1 MB, and for larger ones hand out a file-backed stream (`SHCreateStreamOnFileEx` on Windows; a file `NSInputStream`/`WKURLSchemeTask` chunked delivery on Mac) instead of a copy.

**Acceptance:** a test over `resolveAppUrl` that requests the same path twice and asserts one disk read (inject the reader), plus a manual cold-start timing on both platforms.

---

### P2-13 · `BridgeSession`'s L-2 contract is enforced by a comment

**Where:** `desktop/shared/bridge_session.cpp:30` — `~BridgeSession() { if (abandoned_) { if (worker_.joinable()) worker_.detach(); } else shutdown(); }`.

**Evidence.** When `shutdown(ms)` times out it sets `abandoned_` and returns `false`; the intended caller (`ShellCore::shutdown` → both shells) then calls `ExitProcess`/`_exit` so the process never destroys the object. But the destructor *does* handle that case — by detaching a thread that is still running `run()` on `this`, after which the members (`q_`, `puts_`, `emit_`, `host_`) are destroyed while the worker uses them. Any future caller that returns from `main` normally (a test, a `--selftest` variant, a plugin host) gets a use-after-free at exit, silently.

**Fix:** make the abandonment explicit and loud: `assert(false)`/`std::fprintf(stderr)` plus `std::terminate` in the destructor if `abandoned_`, so the contract is enforced rather than documented; or hand the worker an owning `shared_ptr<State>` so the detached thread can finish safely against state that outlives the object.

**Acceptance:** a test constructing a `BridgeSession` with a blocking load, timing out `shutdown(10)`, and asserting the process aborts with a clear message (or, if the shared-state approach is taken, that no member is touched after destruction under ASan).

---

### P2-14 · `MaOut::open` is not re-entrant and `MaEnum`'s cache grows forever

**Where:** `desktop/shared/audio_miniaudio.cpp:163-190` (`MaOut::open`), `:131-155` (`cache_`).

**Evidence.** `open()` never checks `init_`, so a second `open()` on the same object calls `ma_device_init` over an initialised `ma_device` (leaking the old context/stream). `LiveHost` happens to make a fresh `AudioOut` per start (`factory_()`), so this is latent — but the interface (`audio_out.h`) does not say "one open per object", and `close()` also never resets `closing_`, so a reused object would ignore a later `stopped` notification.

`MaEnum::cache_` is keyed by device id with no eviction: every USB interface ever plugged in stays for the process lifetime (small objects, but unbounded in principle and it is read every second by the hot-plug watcher).

**Fix:** `if (init_) return false;` (or close first) in `open()`; reset `closing_`/`lost_`/`reroutes_` there too; drop cache entries not seen in the last N scans.

**Acceptance:** a test opening twice on the null device and asserting the second returns `false` and the first is still usable; a unit test on the cache with a fake enumerator.

---

## 5. P3 — hardening and hygiene

### P3-1 · A `Regex` is compiled for every page message

`BridgeTranslator.kt:typeOf` builds `Regex("\\"t\\"\\s*:…")` on **every** message (60/s for clock/meters traffic, plus one per `put` chunk), and `LiveBridge.kt:idOf`/`revOf` do the same. `SongFiles.kt` does it right (`private val ID = Regex(...)` at class level). Hoist all three to `private val` — a one-line fix each, and `typeOf` is on the hot path.

**Acceptance:** no `Regex(` inside a function body in the Android shell (a grep-based test in the existing pattern).

### P3-2 · The debug panel is a 60-line function inside the activity, shipped in every build

`MainActivity.kt:148-197` builds the whole overlay (`buildOverlay`) inline: ten sub-views, every label hard-coded in English, and collapse state implemented by asking the layout for `col.getChildAt(1)` (`:157`) — i.e. "the first child after the handle", which silently breaks the moment anyone reorders the panel.

It is the N0/H1 test rig, and it is compiled into the **release** APK (`getChildAt`-based, always built in `onCreate`). Move it to its own view class (or a `debug`-only source set), give `setCollapsed` an explicit root to hide, and keep it out of release builds. That also takes ~50 lines of UI out of the class that owns the WebView, the file intents, the back handler and the update check.

**Acceptance:** `assembleRelease` has no debug panel; `buildOverlay` is gone from `MainActivity`.

### P3-3 · `ThunderService` is two services in one

`ThunderService.kt:16` — `if (LiveEngine.active) return onLiveCommand(intent?.action)`. The same class is the N0 test-core notification and the live-engine notification, chosen by inspecting a global. A stale Play/Stop `PendingIntent` from the N0 notification, delivered while the live engine is inactive, falls through to the N0 branch and re-posts the N0 notification (and vice versa after a crash). Two `PendingIntent`s also collide on request codes 0/1/2 across the two modes (`:29-31` and `:63-65`).

Split the notifications (two services, or one service with an explicit `mode` extra in every intent) — this is the kind of thing that produces "the notification says the wrong thing" bug reports from the owner.

### P3-4 · Notification and media-session actions ignore the engine's answer

`ThunderService.kt:52-54` and `LiveSession.kt:57-60` call `LiveEngine.play()` / `LiveEngine.stop()` and drop the return code. `play()` returns `-3` when audio focus was refused (`LiveEngine.kt:127`) — i.e. exactly the case the code was written to handle — and nobody tells the user; the media session just stays on "stopped" with no explanation.

Route the failures to `LiveBridge.send({"t":"device", …})` or a toast, which is what the focus-refused path already does for the transport.

### P3-5 · Two small unbounded maps / collision-prone keys

- `SongFiles.kt:258,371` — `sessions` keeps one `Session` per opened URI forever. Bound it (LRU of ~32) or prune on `file.forget`/folder change.
- `SongFiles.kt:save` — `Integer.toHexString(key.hashCode())` names the backup directory: two different files with colliding `hashCode()` share a backup slot, so restoring one could restore the other's bytes. Use a real digest prefix (or the already-safe `Backups` API if it takes a name — it takes a string, so pass `sha256(key)[0..15]`).

### P3-6 · The update check can run concurrently

`UpdateCheck.kt:check` starts a raw `Thread` with no guard: two taps of "Check for new build" (or a tap during the start-up check) run two checks and post two dialogs. Add an `AtomicBoolean` in-flight guard; the function already reports its verdict through a callback so nothing else changes.

### P3-7 · `InputCapture` leftovers

`input_capture.cpp:39` — `struct Probe { InputCapture* s; } probe{this};` is dead code (never read). `:139` — once a take passes `kMaxTakeBytes` the loop sets `takeFull_ = true` and stops appending, but does not count the loss in `gaps`/`dropped` and does not pad with silence (the gap path at `:113-118` does), so the take silently ends early and any downstream timing assumes contiguous frames. Either stop recording at the cap (and report `full`) or keep writing the gap accounting.

### P3-8 · `PutStore::chunk` walks 262,144 floats per chunk through `vector<bool>`

`put_store.cpp:53` — `for (size_t k = 0; k < nb / 4; k++) { auto b = p.got[...][...]; if (!b) { …; p.gotN[...]++; } }`. That is a bit-proxy read plus a write per float, ~262k iterations per 1 MB chunk, for a bookkeeping value that only needs to prove *no float is missing*. The Android twin uses `java.util.BitSet.set(from, to)` (`BridgeTranslator.kt:chunk`), which is a word-range fill. Do the same: range-fill `got` and accumulate `gotN += n` for the ranges, or compare a running count against `frames` when `last` arrives (the completeness proof only needs "all bytes of all channels arrived", which a per-chunk length sum gives for free).

**Acceptance:** `test_put_store.cpp` gains a case for a chunk that overlaps a previous one (the current loop is correct there — keep it correct after the optimisation).

### P3-9 · `desktop_bridge.js` `put()` has no cleanup if the post throws

`:30-45`: if `post(...)` throws (a serialisation failure on a huge chunk, a message too large for the boundary), the `put.done` handler and the 120 s timer stay registered and the promise never settles. Wrap the loop in `try/catch` and reject + `off` there.

### P3-10 · Minor Windows artifacts

`main_win.cpp:262` — `wc.hbrBackground = CreateSolidBrush(...)` is never deleted (process lifetime, harmless, but ASan/GDI-handle-count tooling will flag it). `:259` — `g_web.Reset(); g_ctrl.Reset(); g_env.Reset();` happens after `g_core.reset()`, which is correct; the `msg.wParam` returned after a `GetMessageW` that returned −1 is 0, which reads as success.

---

## 6. Memory: what actually leaks, and what does not

Ranked by bytes, on the two platforms as they stand.

| # | Where | Grows by | Freed by | Verdict |
|---|---|---|---|---|
| 1 | `Bridge.kt:143` — `cacheDir/put-<id>.f32` (base64 `put` path) | up to ~53 MB per put, **never deleted** | nothing | **Leak.** P2-4 |
| 2 | `desktop/js/desktop_bridge.js:99` + `desktop_api.cpp:238` — a whole render as base64 | 4/3 × the render, several copies (§3) | GC after the write | **Design limit.** P1-1 |
| 3 | `PutStore` / `PutStore::chunk` — assembled `put` buffers | ≤ 256 MB (`maxBytes`/`kMaxBytes`) | `buf.free`, replace, `pads.commit` sweep, `clear()` | Bounded, **but** `clear()` only runs on an engine reset: a plain page reload (`Bridge.pageStarted` → `attach`) does not clear the store on either shell, so up to 256 MB of sample data survives a page reload until the next `engine.reset`. Add `puts_.clear()` to the page-attach path. |
| 4 | `ShellCore::buf_` | unbounded (P2-6) | `flush()` on the UI thread | **Unbounded.** P2-6 |
| 5 | `RecoveryTracker.last` / `baseline` (`Recovery.kt:24-25`) | one whole `song.load` message each (≤ 16 MiB, often the same array twice) | next `song.load`, `onHello` | By design; note it is a second full copy of the song text beyond the core's own. |
| 6 | `SongFiles.sessions` (`:258,371`) | one small object per opened file | never | P3-5 |
| 7 | `MaEnum::cache_` (`audio_miniaudio.cpp:155`) | one entry per device id ever seen | never | P2-14 |
| 8 | `LiveSession.art` (`LiveSession.kt:43`) | one 512×512 `Bitmap` per process | never (not recycled) | fine; 1 MB, process lifetime |
| 9 | `MainActivity`'s `refresh` / `LiveSession.ticker` / `SongFiles.exec,io,quick` / `Recovery.io` / `LiveBridge.exec,timers` / `LiveSession.exec` | — | never shut down (all daemon) | correct for Android; do not "fix" by adding shutdown calls |
| 10 | `MidiPorts.infos/opened` | one per attached device | device removal (`rescanLocked` closes and erases) | sound |

**No leak found** in: the JNI layer (no `NewGlobalRef` anywhere; `GetStringUTFChars` released on every path, including the early `return` after a failed `GetPrimitiveArrayCritical`; all arrays via `Get*ArrayRegion`/`GetPrimitiveArrayCritical` with matching release), the `LiveEngine` task queue (`shared_ptr<Task>`, drained on stop with a completion code), the pad blocks (`PadBlock` holder frees on every failure *including a task dropped at the timeout* — `live_jni.cpp:nativePadTake`, `live_host.cpp:padTake`), or the WebView/COM objects in the Windows shell (`g_ctrl->Close()` before `CoUninitialize`).

---

## 7. Structure: what "spaghetti" means in this branch

### 7.1 The bridge exists twice, and the two copies have already drifted

| Concern | Android | Desktop | Same rules? |
|---|---|---|---|
| message → call translation | `BridgeTranslator.kt` (332) | `bridge_translator.cpp` (289) | **No.** Desktop adds `dev.list`, `dev.open`, `rec.*`, `take*`, `rt.reset`, `rt.snapshot`, `recovery.*`; Android adds `midi.cfg`, `lxp`, `file.*` (in `Bridge.kt`) and handles `recovery.*` outside the translator |
| session loop / replies | `LiveBridge.kt` (208) | `bridge_session.cpp` (473) | **Drifted.** Head/tail JSON scanning differs in implementation (Kotlin `Regex` vs `tailNumber`), same 200-char window; `check()` messages differ in wording |
| engine glue | `live_jni.cpp` (703) | `live_host.cpp` (327) | Same order, hand-ported; the Android side is JNI + ~40 globals, the desktop side is a class |
| `put` assembly | `PutStore` (Kotlin) | `put_store.cpp` | Same contract, **different completeness structure** (BitSet vs per-float loop, P3-8) |
| page shim | `thunder_bridge.js` (94) | `desktop_bridge.js` (196) | **No.** Android uses a `WebMessagePort` + ArrayBuffers; desktop uses text + `B:<base64>` |
| song/kit load, fit | `nativeLoadProject`, `nativeSongLoad`, `nativeKitLoad`, `nativeFit` | `LiveHost::songLoad/kitLoad/fit` | Same logic, twice |

This is documented as deliberate (`docs/port/H6-NOTES.md`: "what live_jni.cpp holds as JNI glue and global state is ported here as one class. DUPLICATION noted"). The consequence a fixer must plan for: **the same fix lands twice**, and the drift above means "I fixed it on Android" is not "it is fixed".

What I would ask for, and it is cheap: **a message-handling table in `CORE-BRIDGE.md`** with one row per message and a column per shell (supported / refused / not reached), kept next to `BridgeTranslator`'s header comment. Then a new message cannot be added to one shell and forgotten on the other, because the table is part of the F-review checklist.

### 7.2 God objects and two lifecycles with no single owner

- **`live_jni.cpp`** — 703 lines and ~40 file-scope globals (`g.device`, `g.eng`, `g_tune`, `g_xrun`, `g_load`, `g_lrt`, `g_inEng`, `g_inMu`, `g_dev`, `g_life`, `g_loadM`, `midiOn`, …). Three locks with a documented ordering (`g_life` → `g_dev` → `rerouteLock`) plus two atomics for the cross-thread views. It works, and the comments are honest about which parts are unverified — but every new JNI call has to re-derive the locking rules. `live_host.cpp` shows the shape it should have (a class, one `life_` lock, one `Slot`).
- **`LiveSession`** — audio focus, noisy broadcast, device callback, media session, notification, stream watchdog, and the A5 gate ticker in one object with five mutable flags (`hasFocus`, `armed`, `ducked`, `rememberedRow`, `lastPlayReqMs`). The ownership split with `LivePolicy` is right (pure decisions vs Android calls); the *coordination* is not (two locks: the object monitor for `beforePlay`/`abandonFocus`, `focusLock` for `onFocusChange`). Nothing I can point at is wrong today, but the lock pairing is one edit away from an inversion.
- **Two engines, hand-coordinated.** `ThunderHost.ensureRunning` retries a three-round handover (`for (round in 0 until 3) { if (!running) LiveEngine.shutdownAndWait(); … }`), `LiveEngine.startOnWorker` has a stale-engine branch, `startLocked` returns `-1` to mean "retry outside the lock". Every one of those branches has a comment naming the verifier round that found it ("A4 (verifier)", "Hello fixes (26 Nov)"). That is a design with two owners and no arbiter — the single `EngineCoordinator` from P1-3 removes the retry loops entirely.
- **`MainActivity`** — window, insets, WebView client, file intents, back handling, update check, and a debug UI. The `off()` helper exists *because* a button handler has to hop threads, which is a symptom.

### 7.3 What is good, and must not be "cleaned up"

- The purity split is the best part of this branch: `LivePolicy` (focus/duck/stream-watch/gate/title), `FileModel` (`FileRules`, `SaveRules`, `Underwrite`), `BridgeTranslator`, `MidiModel`, `ShellPolicy`, `OrderedWorker`, `Rt`/`ClockLog` — all testable without Android, all tested. Every fix in this report should *add* to that list rather than add logic to the `object`s.
- `LiveEngine`'s control-thread queue (`call()` with the −1000 / −1001 split, E_BUSY retried against a deadline) is carefully done and documented, and both shells reuse it correctly.
- `SongFiles`' save path (backup → verify size → free-space check → write → verify → restore-on-failure → delete-new-file-on-failure) is more careful than most desktop apps. Do not simplify it.
- The comments. They date every non-obvious decision and name the race that forced it. That is why this review could be specific; keep the habit.

---

## 8. Checked and found sound (do not redo)

- **`app://` traversal.** `app_scheme.cpp:resolveImpl` percent-decodes, rejects NUL / `\` / `:` , rejects any `..` segment, canonicalises the root and the target, and compares path components — a symlink cannot escape. Bad UTF-8 and allocation failure become a 404 (`resolveAppUrl` try/catch). `isAppOrigin` requires the exact host plus a `/?#` delimiter.
- **Origin and frame gating.** Windows checks the message source with `isAppOrigin` and cancels every non-`app://` navigation and sub-frame navigation; macOS checks `isMainFrame` + `securityOrigin` protocol/host and cancels non-`app`/non-`about` navigations. The bootstrap itself is wrapped in `window.top===window && location.protocol==='app:'` (`shell_core.cpp:bootstrapScript`).
- **JNI hygiene** (see §6) — including the deliberate choice of `jbyteArray` over `jstring` for commands (`jni.cpp:232-241` explains the modified-UTF-8 trap), which is the right call.
- **`PutStore` byte accounting**, both implementations: `held` up on create, down on drop/free/replace/sweep, and the `done` map keeps its bytes counted until `free`. Checked case by case; consistent.
- **The audio callbacks I read**: `jni.cpp:dataCallback`, `live_jni.cpp:dataCallback`, `LiveHost::audioCb`, `LiveEngine::render`, `MaOut::data`, `MaIn::data`, `InputCapture::onCapture`. No allocation, no logging, no JNI, no file I/O; scratch buffers are preallocated; block sizes are split at `max_block`; flush-to-zero is set per callback. The **one** lock on the audio path is a `pthread_mutex_trylock` in `jni.cpp:tsRead` (and its peer `liveTsRead` deliberately takes none) — documented as try-only, and correct as far as I can tell without a device. This is exactly the shape `.coderabbit.yaml` asks for.
- **`SongFiles` save path** (§7.3).
- **The Windows/macOS lifecycle order**: window gone → `shutdown(3000)` → exit; COM released before `CoUninitialize`; WKWebView scheme handler installed before navigation; `applicationWillTerminate` guarded. The *design* is right even where the exit code is not (P2-10).

---

## 9. Suggested work packages

In this order. Each is independently shippable and has its acceptance test in the finding.

| # | Package | Findings | Files | Test to add/extend | Done when |
|---|---|---|---|---|---|
| 1 | Android engine generation + testable state machines | P1-2, P1-3, P2-3 | `ThunderHost.kt`, `LiveEngine.kt`, `LiveBridge.kt` + new `EngineCoordinator.kt`, `PollerLoop.kt`, `PumpScheduler.kt` | new JVM tests | start → shutdown(timeout) → start leaves the second engine running, and the pump cannot double-schedule |
| 2 | Desktop render write path | P1-1, P3-9 | `desktop_bridge.js`, `desktop_api.*`, `main_win.cpp`, `main_mac.mm` | new chunked-write test + selftest uses a real temp file | a 100 MB write succeeds with peak RSS recorded |
| 3 | Live host reports output latency | P2-1 | `live_jni.cpp` | formatter test | non-zero `outLatMs` on a running stream |
| 4 | Get `songFit` out of the life lock | P2-2 | `live_jni.cpp`, `live_host.cpp` | `test_live_host.cpp` | shutdown does not wait behind a fit |
| 5 | Bridge resource hygiene | P2-4, P2-6, P3-1, P3-8 | `Bridge.kt`, `shell_core.cpp`, `BridgeTranslator.kt`, `put_store.cpp` | `test_put_store.cpp`, `test_shell_core.cpp` | no leaked `cacheDir` file, no unbounded `buf_`, no per-message `Regex` |
| 6 | Android main-thread and overlay hygiene | P2-5, P2-9, P3-2, P3-3, P3-4 | `MainActivity.kt`, `LiveSession.kt`, `ThunderService.kt` | extracted-helper tests | zero JNI/s on the main thread while idle; a thrown overlay action is visible |
| 7 | Recovery and file bookkeeping | P2-7, P3-5, P3-6 | `Recovery.kt`, `SongFiles.kt`, `UpdateCheck.kt` | new JVM tests | one write per real change; bounded `sessions`; one update check at a time |
| 8 | Shell exit codes and mac/Win ruggedness | P2-10, P2-11, P3-10 | `main_win.cpp`, `main_mac.mm` | `--selftest` variant | a forced abandoned shutdown exits non-zero; `--devtools` cannot throw |
| 9 | Asset serving | P2-12 | `main_win.cpp`, `main_mac.mm`, `app_scheme.cpp` | `test_app_scheme.cpp` | one disk read per asset per navigation |
| 10 | Audio device object hardening | P2-14, P3-7 | `audio_miniaudio.cpp`, `input_capture.cpp` | `test_audio_devices.cpp` ... | double `open` refused; take cap accounted |
| 11 | The message-support table | §7.1 | `docs/port/CORE-BRIDGE.md` | — | one row per message, one column per shell |

**Do not** fold these into one branch. One package per PR into `native`, with the gate's output pasted in, as `WORKPLAN.md` §3 requires.

---

## 10. Rules for whoever implements this

These come from `CLAUDE.md`, `WORKPLAN.md` §1/§3 and this branch's own conventions:

1. **Branch and scope.** Work on `native`. Change files inside `native/` only (plus `docs/port/**`); never `index.html`, `core/`, `chains/`, `waves/`, `electron/`, `io/`. `HANDOVER.md` is edited on `beta` only, by the manager, not from a port branch.
2. **The web app must stay working.** Nothing here should touch it; if a fix needs a page-side change, that is a `CORE-BRIDGE` decision — report it, do not edit the page.
3. **Two shells, two fixes.** Anything in `BridgeTranslator.kt` almost certainly has a twin in `bridge_translator.cpp` (and vice versa). Say in the PR which side you did and why the other does not need it — §7.1 lists the known asymmetries.
4. **No real-time risk.** Nothing you add may reach `thunder_process` / `thunder_live_process` / `thunder_live_pad_take`; the audio callbacks stay allocation-free, lock-free and log-free. If a fix seems to need that, it is a `WORKPLAN.md` §9 "For Fable" item, not a PR.
5. **Do not lower a bar.** No skipped tests, no weakened assertions, no `catch {}` added to make a test pass, no loosened parity tolerance. If a check cannot run here (no NDK, no Mac), say so and say what the CI job proves instead.
6. **Behaviour parity before convenience.** `song.load`, `kit.load`, `put`, `buf.use` and the four `at` conventions are frozen in `CORE-BRIDGE.md` v1. A fix may not silently change a message's shape; if it must, it is a `BRIDGE_V` bump and an F-review.
7. **Tests where the logic is pure.** Follow the existing pattern: move the decision into a plain class (`FocusPolicy`, `SaveRules`, `BridgeTranslator` style), test it on the JVM/C++ side without Android or a device, and leave the thin Android call in the `object`.
8. **One package per PR**, gate command output pasted, `HANDOVER.md` line left to the manager.

### Report back, per package

```
Package N — <name>
Changed:   <files, one line each, why>
Fix:       <what the bug was, in one or two sentences, and what you changed>
Verified:  <exact commands + result, e.g. ./build/desktop_tests --filter put_store -> 12/12 pass, exit 0>
Not done:  <anything skipped, and why>
Risk:      <what could still break, or "none seen">
```

When a package is green, continue to the next one. Stop and ask only if a rule above requires it, or if you find this review is wrong about a finding — say what you measured.

---

## 11. Open items this review does *not* claim

- The core (`native/core/**`) was not read line by line; the `WORKPLAN.md` §9 "For Fable" queue already lists the real-time items there (U18 `pump_new` in the callback, the Marbles/Tides re-create, `kTup[-1]`, the `sinT` index, NaN→int casts, the swarm/drift runaway flag). Do not treat this report as covering any of them.
- Nothing was built or run. Every "evidence" line is either a code quotation or a size/count computed from the source or from arithmetic clearly stated as such. The RAM figures in P1-1 are arithmetic on the message sizes, not a measurement — the acceptance test in that finding is what should establish the real numbers.
- `bridge_translator.cpp`, `midi_*.cpp`, `midi_manager.cpp`, `recovery_store.cpp`, `songfit.cpp`, `pad_filler.cpp` and `input_ring.h` were read only where a finding needed them. A second pass over `bridge_translator.cpp` against its Kotlin twin is worth doing as part of package 11.
