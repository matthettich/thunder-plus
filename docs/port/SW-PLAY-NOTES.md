# Build 723: no service worker in the native shells; PLAY main-thread time on native (1 Dec 2026)

## 1. Service worker

Every Android log had `service worker (offline use and updates) did not register: Failed to register a ServiceWorker for scope ('https://appassets.androidplatform.net/')`.
The page now skips `navigator.serviceWorker.register('sw.js')`, the `getRegistration().update()` in `checkUpdate`, the `controllerchange` banner and `hadSW` when it runs in a native shell.

**The test:** `window.thunderCore || window.thunderDesktop || location.protocol === 'app:' || location.hostname === 'appassets.androidplatform.net'`
(`NATIVE_SHELL` in the main script; the last inline script, which is outside that scope, repeats it without the `app:` arm because `location.protocol === 'https:'` is already part of its condition).

Why it is reliable on all three shells (read from `origin/native`):
- **Android** (`Bridge.kt`, `MainActivity.kt`): the page is served from `https://appassets.androidplatform.net/` by `WebViewAssetLoader`; `thunder_bridge.js` (sets `window.thunderCore`) is added with `addDocumentStartJavaScript` when `DOCUMENT_START_SCRIPT` is supported, so it exists before any page script. If a WebView lacks that feature the shim would be missing (and the page would have no native engine at all), so the host name is the second arm: the shells' own origin never serves the website.
- **Mac** (`main_mac.mm`): the page loads from `app://thunder/index.html`; `desktop_bridge.js` (`window.thunderCore`, `window.thunderDesktop`) is a `WKUserScript` at `AtDocumentStart`. `location.protocol` is `app:` (so the old `https:` condition was already false there; the `app:` arm and `thunderCore` are belt and braces).
- **Windows** (`main_win.cpp`): `app://thunder/index.html`; the bridge goes in with `AddScriptToExecuteOnDocumentCreated` and `navigate()` runs only after it is registered.
- The page already depends on `window.thunderCore` being set before its scripts run (`__ncBoot`, `srGuess`, `latOf`), and the register line sits in the same inline script as `__ncBoot`.
- The website (https, any other host, no `thunderCore` / `thunderDesktop`) is unchanged: `tests/native-shell-sw-play.test.js` runs the real register block and counts calls.
- Not covered by the test: the Electron app (`app://`, `thunderDesktop` only) was already skipped by `DESKTOP_APP` / the `https:` condition; it is in the test list anyway.

## 2. PLAY on the native path: where the main-thread time goes

LoAF line: `BUTTON#kPlay.onpointerdown 168 / 244 / 268` = synchronous work inside the pointerdown handler (microtasks and the `play` message are not in it).
Path: `press('play')` -> `playKey` -> `playCtx` -> `tStart` -> (`flushS` if a save is pending, `prerender` if the pad Worker is up) -> `NC().can` -> `NC().start` -> `host.begin` (tStop, stageStart, pbLog, `songBtn()`, **`draw()`**, frameWake, wakeLock) -> `NC.kit` -> `NC.chopAll` -> `host.prep` -> `verdictNow()` -> (async) `sendPlay`.

### Node, the bundled songs (desktop CPU, 50 runs, `JSON.stringify`)
| file | song | kit (with samples) |
|---|---|---|
| sounds/ELECTRO.thunder | 474 KB, 1.5 ms | 383 KB, 1.0 ms |
| sounds/BETA-TESTING-ELECTRO.thunder | 1.10 MB, 6.2 ms | 434 KB, 1.3 ms |

The song is serialised by the bridge (`tc.ask` -> `JSON.stringify`) only when the verdict is stale. The client already publishes it ahead of time (100 ms after an edit, `publishT`) and `verdictNow()` returns the cached verdict when `current()`; in the harness below `song.load` (1.24 MB for bETA tESTING eLECTRO) is asked once, never at PLAY. So the song serialisation is **not** the PLAY cost unless PLAY comes within 100 ms of an edit. Even then it is a microtask after the handler, not in it.

### Headless Chrome, the real page, a stub `window.thunderCore` (host `android`, hello/song.load/put answered at once), bETA tESTING eLECTRO, tracker Song screen
Harness: Playwright + Chrome, `Profiler` at 100 us, `pointerdown` dispatched on `#kPlay`; two shared cores (other builds compiling), so the absolute numbers are noisy (50 to 130 ms before, repeated runs).
Self/inclusive time inside one handler (about 52 ms in the profiled run):
- `host.begin` 45 ms of 52: **`draw()` 44.5 ms -> `drawArr` / `arrRows` 39 ms -> `arrRowH` -> `getBoundingClientRect` 38.6 ms.** `songBtn()` has just toggled the `tpon` class on `<html>`, so the first layout read inside `draw()` forces a whole-document style recalc + layout in the handler.
- `NC.kit` 5.5 ms (stringifies `kitV` + `kitJSON(true)` to compare with the last kit: `voiceToJSON` / `layerToJSON`); GC 3.7 ms; everything else (`thdFit`, `drawArr0`, `songRow`, ...) about 1 ms each.
- The song serialisation, `NC.chopAll` (slice points are memoised), `host.prep`, `verdictNow`: not visible (under 1 ms).
Scale: the same page with `Emulation.setCPUThrottlingRate(4)` gave 90 to 210 ms per PLAY, the order of the Fold's 170 to 270 ms. The first PLAY of a session is heavier (240 to 290 ms at 1x, 1.2 s at 4x: JIT, first draw, first kit) and is not changed by this build.

### The change
`host.begin` no longer calls `draw()`; it runs `setTimeout(() => draw(), 0)`. `songBtn()` (the class, the button) stays inline, so the PLAY button lights in the same frame. `sendPlay` runs from the promise chain right after the handler, so the `play` message now goes out before the redraw instead of after it.
Measured (same harness; handler duration / ms from pointerdown to the `play` message):
- before, 1x: 153/261, 129/130, 129/130, 103/104, 80/81, 57/58 (first, then 5 more)
- after, 1x: 172/392 (the first PLAY), then 9.6/9.7, 9.6/9.8, 8.6/8.9, 9.8/9.9, 10.8/10.9
- after, 4x: 524/528 (first), 39/41, 8.4/8.5, 66/67, 13/14, 11/11 (one outlier, noise from the other builds)
The redraw still happens (in its own task, a few tens of ms), so a `long frame` line can remain for that task, but not attributed to `onpointerdown`, and the sound no longer waits for it. The web path (`tStart` below the native branch) is not touched: it still redraws inside the handler.
Not changed: what the native engine receives (no message, field or order changes; `play` is sent from the same place).

### Not done / not verified
- Nothing was measured on the Fold. The first PLAY after start is untouched.
- `NC.kit` (5 ms desktop, perhaps 20 ms on the Fold) stringifies the kit at every PLAY; a cheaper kit version counter would need a change in `index.html` that every kit edit passes through. Left as a possible next step.
- If a `long frame ... BUTTON#kPlay.onpointerdown` line still shows 100 ms+ on the Fold after this build, the next suspect is `flushS` (a save pending) or `prerender()`, neither of which showed in the desktop profile.
