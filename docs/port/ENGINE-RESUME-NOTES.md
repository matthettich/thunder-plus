# Engine resume (n2/engine-resume, 29 Nov)

Owner's report: app in the background, screen off, 106 min; back: PLAY used the page's old engine, no toast. Panel: "native live engine: off", "hellos from the page: 1, last 106 min ago: ok", "last engine start error: none". Force-stop fixed it.

Cause (read in the code): every route to "engine off" ends in `LiveEngine.shutdown()` and nothing recorded why; nothing but a page `hello` or `engine.reset` ever started the engine again, and the page, still holding its one good hello, plays on its old engine.

## 1. Record why
- `LiveEngine.shutdown(reason, own = false)`; the reason and wall-clock time go to `EngineResume.state.lastShutdown`. Recorded only if the engine was active at that call, so the service's `onDestroy` after "Quit native" does not overwrite the real reason.
- Reasons: "stream rebuild failed (no stream could be opened)" (own), "service destroyed" (own), "app removed from recents", "Quit native (button)", "N0 test core took over", "engine.reset from the page".
- Status text, engine off: the old lines unchanged, then `last engine shutdown: <reason>, <N> min ago`, `auto restarts: N (last: ok/failed, M min ago)` (`auto restarts: 0` before any), then the existing `last device / focus event: ...` line when there is one. Engine on: the auto-restart line is added only after the first attempt.

## 2. Come back up
- `EngineResume` (pure, `EngineResume.kt`, JVM test `EngineResumeTest`): `want` is set only by an own shutdown (failed rebuild, service destroyed while running) and cleared by any later deliberate shutdown or any successful start; `hello` is set when a live page hello succeeded in this page load and cleared by `Bridge.pageStarted`.
- `LiveBridge.tryResume(ctx, why)`: if the engine is down, the session is live and `eligible()` (want && hello), start through `bringUp` (the same start + `flag` + event pump that `helloBody` and `engineReset` now share; `LiveEngine.start` also restarts the foreground service). On success it sends `{t:"engine",up:true,sr}` (what engine.reset sends). On failure `LiveEngine.lastStartError` holds the error (the panel's "last engine start error") and the page gets nothing. The wish stays, so the next visibility event tries again.
- Triggers, one attempt each: `MainActivity.onStart` (the file's existing visibility hook) and one try 2 s after `LiveSession`'s stream-rebuild failure (main `Handler.postDelayed`; no loop: that path runs only when the watchdog rebuilds, which needs a running engine).

## Threads
- `tryResume` is called from the main thread (onStart, the 2 s handler) and returns at once; the attempt runs on `LiveBridge`'s ONE bridge worker ("thunder-live-bridge"), the same thread as hello and engine.reset, as in SCREENOFF/N2 rules: LiveEngine.start is never on the main thread, and it never interleaves with a hello or reset. Two queued attempts: the second sees the engine up and returns.
- `LiveEngine.start` itself waits on its own life worker, as hello already does. `shutdown` records under `lifeLock`. `EngineResume` is synchronized (callers: main, bridge, session, life workers). Nothing here runs on the audio, control, poller or renderer threads, and no C++ or page code changed.

## Verified / not
- NOT compiled here (no Kotlin compiler or Android SDK in this sandbox): CI compiles it and runs `EngineResumeTest`.
- Not tried on a device.
- Owner test: (1) play nothing, load a song, press Back to leave; (2) provoke a shutdown (Settings > force the output to vanish, or wait for the service to be killed) and open the app: status should read `last engine shutdown: ...` and `auto restarts: 1 (last: ok ...)`; (3) press PLAY: native engine plays.
