# H9 notes: the WKWebView pass and the Mac sweep driver (N4)

Branch `n4/h9-wkwebview`, PR into `native`. Builder: Opus worker, 29 Nov 2026. The gate named in WORKPLAN H9: "every screen on a Mac, pointer / keyboard / fonts / canvas differences listed and fixed behind feature checks;
`tests/sweep/layout.mjs` and `keys.mjs` equivalents pass in WKWebView". Nothing under the app's own files changed; every fix is in `native/` (one injected shim and the Mac shell).
**Everything here was measured on the GitHub `macos-latest` runner** (macOS 26.7.2 build 25G332, WebKit 21625.2.8, a 1024x768 screen at 1x, no trackpad, a US keyboard layout), not on the owner's MacBook. What only a MacBook can show is in "Owner's punch list".

## 1. The driver (why it is built this way)

WKWebView has no DevTools Protocol (the Windows menus sweep rides on CDP), so the Mac shell got a **test-only command channel** and the repo's own sweeps run on top of it unedited:

| Piece | Where | What it does |
|---|---|---|
| `--sweep-dir <dir>` (needs `--null-audio`, else exit 2) | `native/desktop/mac/main_mac.mm`, block "SWEEP" | the shell polls `<dir>` for `cmd-<n>.json` every 25 ms, does it on the main thread, answers `res-<n>.json`. Ops: `eval` (a function body in the page, awaited: `callAsyncJavaScript`), `inject` (a user script), `nav` / `reload`, `size` (window content size), `snapshot` (PNG), `key` / `mouse` / `wheel` (real NSEvents), `info`, `quit {code}` |
| the node side | `native/desktop/tests/sweep/wk/` | `link.mjs` (the folder protocol), `page.mjs` (a Playwright-shaped `page`: `evaluate`, `locator(...).first().click / isVisible`, `click`, `mouse.click`, `keyboard.press / type`, `screenshot`, `goto`, `reload`, `setViewportSize`, `on('pageerror' / 'console')`), `keymap.mjs` (key names to DOM fields and to macOS key codes + the characters an NSEvent carries, Option included), `ui-lib-wk.mjs` (the `ui-lib.mjs` shim) |
| the hook | `native/desktop/tests/sweep/hooks.mjs` | with `TPD_SWEEP_SHIM=wk` an import of `tests/sweep/ui-lib.mjs` gets `wk/ui-lib-wk.mjs` (without it the Windows CDP shim, as before) |
| the runner | `wk/run-one.sh <name> <sweep>` | one fresh shell per sweep, waits for it (`ready.mjs`), runs the sweep, `gate.mjs` judges the log, quits the shell. One retry with a fresh shell if the sweep never reached its summary line (a shell that died or hung before the first check) |
| the gate | `wk/gate.mjs` + `wk/known-fails.txt` | exit 1 unless the sweep reached its `-- N checks, M FAIL` line and every FAIL row is in `known-fails.txt` (each with its reason) |
| the probe | `wk/probe.mjs` | what WKWebView does differently (section 3), and the real-NSEvent checks (keys, mouse, wheel) |
| a test double | `wk/mock-shell.mjs` | answers the same folder protocol with headless Chrome, so the driver can be tested on Linux: `keys.mjs` through it gives the same 5 FAILs as `keys.mjs` in plain Chrome (136 checks), `menus.mjs --only=file,tabs,ctx` the same kind. Not used in CI |

**Why a folder and not a socket / a WKUserScript runner:** it needs no network code in the shell (the shell has none), no change to the page, and the same `layout.mjs` / `keys.mjs` / `menus.mjs` run as they are: the in-page checks are shared by construction, nothing is copied. The verdict lives in node (the sweeps print their own tables), so the shell does not decide pass / fail: `quit {code}` ends it, and the CI step's exit code is the gate's. **Only test-only code runs when the flag is absent**: `--sweep-dir` is parsed in `init`; nothing else in the shell changes its default path except the shim in section 4 (a feature-checked page script, on purpose) and a window subclass whose `constrainFrameRect:` is stock unless `--sweep-dir` was given.
In a sweep run the shell never blocks on a native dialog (Open / Save answer "cancelled", `alert` / `confirm` / `prompt` are dismissed, as the Chrome sweeps' `page.on('dialog')` does), uses a non-persistent data store (empty localStorage each run), loads `app://thunder/index.html?seqtest=1`, and on a fatal signal, an uncaught exception, `exit()` or a terminate request it says so on stderr (printed in the CI log).

**Adaptations in the driver (all in `page.mjs` / `ui-lib-wk.mjs`, none in the sweeps):**
- `getComputedStyle(...).color / backgroundColor` are answered as `rgb()` (a Proxy installed by the driver): WebKit writes a `color-mix()` result as `color(srgb r g b)`, which the layout sweep's contrast check reads as 0..255 (every colour-mix skin came out "1.3: FAIL"). The app itself copes (`fxSkinRgb`).
- `keys.mjs` counts picker calls on `showSaveFilePicker` / `showOpenFilePicker`; the shell's page asks `thunderDesktop.files.*` instead, so those four methods also count.
- The page's own log line `[thunder] native core client: ...` (a `console.warn`) is not an error.
- A layout row measured at a window size the Mac could not give is a NOTE, not a PASS (the runner's screen is 1024x768; a sweep window may be larger than the screen only because `TPDWindow` does not clamp it).
- Real input: `TPD_KEYS=native` sends every key as a real `NSEvent` (the Option characters and dead keys a Mac keyboard makes), `TPD_MOUSE=native` every click.

**The page's harness is opt-in (N4, 4 Dec).** Audit A-8 (beta build 742) stopped the page installing `window.__seqTest` whenever `window.thunderDesktop` exists, which left both shells' sweeps waiting ("the shell did not become ready in 120 s": `ready.mjs` waits for `__seqTest`). The page now installs it for `?seqtest` when there is no `thunderDesktop` OR `thunderDesktop.sweep === true` (beta PR "Sweep harness: opt-in for native test shells"). The shells set that flag only in a sweep run: `ShellCore::Options::sweep` (Mac: `--sweep-dir`; Windows: `--cdp-port`) -> `DesktopApi::Config::sweep` -> `initJson()` carries `"sweep":true` -> `js/desktop_bridge.js` does `Object.defineProperty(window.thunderDesktop, 'sweep', {value:true, enumerable:true})` (read-only, not configurable) before the page's script runs. A normal launch has no `sweep` property at all. Checks: `test_desktop_api` (default `initJson()` has no sweep; the sweep config has it) and `test_shell_core` (the bootstrap script has it only with `Options::sweep`). Electron never sets it.

## 2. What is covered, what is not (CI, the macOS arm64 job; every step is a gate unless marked)

| Step | Checks | Result (last green read) |
|---|---|---|
| probe (`wk/probe.mjs`) | features, fonts, real NSEvent keys / mouse, rgbOf | see section 5 |
| `tests/sweep/keys.mjs`, synthetic key events | 136: every documented shortcut on the screen it belongs to | 5 FAIL, all five also FAIL in Chrome (known-fails.txt) |
| `tests/sweep/keys.mjs`, real NSEvent keys (`TPD_KEYS=native`) | the same 136 | 6 FAIL, the same five + `? opens Help from ...waves` (the check's own note: the frame keeps the key, K9) |
| `tests/sweep/layout.mjs` | 378: 9 screens x 8 sizes (desktop, Fold open / cover), the 5 top-bar menus at each size, every skin x 3 screens with contrast, skin persistence | 0 FAIL |
| `tests/sweep/menus.mjs` | every top-bar menu item and right-click menu on every screen (the sweep the Windows job runs over CDP) | see section 5 |

**Covered:** every screen (Song, Phrase, Inst, Mixer, FX, Project, Synth, ...waves, ...chains) at 8 sizes; every menu; every documented shortcut with script-made key events AND real NSEvents; real mouse clicks (left, double, right, ctrl-click) as pointer events; the first-load path (bundled fonts, scheme handler, bootstrap, bridge, selftest).
**Not covered (and why):**
- **Touch.** The Fold sizes run with the window at that size and the page's own Mobile setup (localStorage), but a Mac has no touch: no `touchstart`, no `(pointer: coarse)`. Same for Windows. Mobile layout is Android's.
- **Real wheel / trackpad.** A scroll-wheel `CGEvent` made by the shell reached no `wheel` listener (4 tries, pixel and line, direct to the web view or through the window): the wheel rows in the probe are `[]`. What WebKit reports for a trackpad or a mouse wheel on a Mac is therefore NOT measured here (punch list). The app's wheel code already handles `deltaMode` 0 / 1 / 2.
- **Native dialogs** (Open / Save panels, Show in Finder, the update message box): the sweep answers them "cancelled" (a modal panel would hang the runner); H8 covers their logic in `test_desktop_api`. No human has used them on a Mac.
- **Sound.** `--null-audio`: the miniaudio / Core Audio path compiles and links but nothing here listens. (H7's A5 logger and a device test are the owner's.)
- **System shortcuts** that macOS takes before the app (Ctrl+arrows = Mission Control / Spaces, Ctrl+Space = input source, F-keys = brightness / media unless Fn): a runner cannot show them (punch list).
- `buttons` / `pressure` on a synthetic NSEvent pointer event read 0 (WebKit takes `buttons` from the hardware state, not the event): an artefact of the injection, not a finding.
- A pinch / `GestureEvent`, drag and drop of files, Spaces / full screen, a second display, the Retina backing scale (the runner is 1x).

## 3. WKWebView against Chrome: what was measured

(`wk/probe.mjs`, `FACT` lines in the CI log. "Chrome" = the sweeps' headless Chrome / the Windows shell's WebView2.)

| Area | WKWebView (macOS 26 / WebKit 21625) | Effect on the app | Status |
|---|---|---|---|
| **Pointer events** | `PointerEvent` yes (coalesced and predicted too), `setPointerCapture` yes, `GestureEvent` yes (Safari-only), `TouchEvent` no, `(pointer: fine)` and `(hover: hover)` true. A real left click gives `pointerdown` / `mousedown` / `pointerup` / `mouseup` / `click` with `pointerType 'mouse'`; right click gives `contextmenu` (button 2) after `mousedown`; **ctrl+click gives `contextmenu` AND the page still sees `click` with `ctrlKey` true** (macOS turns ctrl+click into a right click) | the File menu opens from a real click (PASS). A Ctrl-modifier gesture on a Mac opens the context menu: the app already uses Cmd as the big modifier on a Mac (`MACK`) | no change needed; punch list |
| **Wheel** | `deltaMode`: not measured (see section 2). `onwheel`, `GestureEvent` present | `wheelBig`, `wheelSign` etc. handle modes 0 / 1 / 2 | unmeasured |
| **Keyboard** | every `code` right; `key` is the Option character (`Alt+L` gives `¬`, `Alt+1` `¡`, `Alt+.` `≥`, `Shift+Alt+L` `Ò`); `Alt+E / N / U / I / `` give `key 'Dead'` (code intact). `keyCode` is the legacy one (Alt+0 = 48). `navigator.keyboard` / `getLayoutMap` absent. Meta+A / Z / S reach the page's keydown before the Edit menu's key equivalent | the app reads `e.code` for its Alt shortcuts: all of `keys.mjs` passes with real NSEvents (Alt+1..9, 0, `, R, M, L, G, T, A, B, S, `.`, `,`) | none; the dead keys are a hazard for any future `e.key` shortcut on Alt |
| **Fonts** | the bundled `fonts/*.woff` (Jost) and the JetBrains Mono / Share Tech Mono faces load from `app://thunder/`; `--mono` stays monospaced on canvas and DOM (12 px: 7.2 px per character, same as the DOM measure); the system fallbacks (`ui-monospace`, `Menlo`) are wider than `monospace` by a few px, so a skin that falls through to them is not the same width | tracker columns line up (`mono font stays monospaced`: PASS) | none |
| **Canvas** | `OffscreenCanvas` + 2d yes, `roundRect`, `letterSpacing`, `createConicGradient`, `createImageBitmap`, `captureStream`, `willReadFrequently` yes; **`ctx.filter` and `ctx.fontKerning` absent**; **a `color-mix()` colour read back from `fillStyle` is `color(srgb 0.5 0 0.5)`** (Chrome: `rgb(128, 0, 128)`) | the app never sets `ctx.filter` / `fontKerning`. The `fillStyle` read-back breaks `rgbOf()` (the Synth page's spectrogram / scope colours would come out black for a colour-mix skin colour) | **FIXED** (section 4) |
| **Audio** | the page is a secure context (`isSecureContext` true on `app://thunder`); `AudioContext`, `OfflineAudioContext`, `AudioWorkletNode` (a blob module loads), `getUserMedia`, `navigator.clipboard`, `crypto.subtle` present. A new `AudioContext` starts `suspended` (48000 Hz, `baseLatency` 2.7 ms). `webkitAudioContext`, `setSinkId`, **`requestMIDIAccess`**, `SharedArrayBuffer` absent | the page's MIDI panel says "This browser has no MIDI support" in the shell unless `thunderCore` reports MIDI (H7's CoreMIDI path); `setSinkId` is feature-checked by the page | none here (H7) |
| **File pickers** | `showSaveFilePicker` / `showOpenFilePicker` absent | the page uses `thunderDesktop.files` (by path) in the shell | none |
| **CSS** | `:has()`, `color-mix`, `oklch`, `dvh`, `container-type`, `text-wrap`, `scrollbar-width` / `-color` / `-gutter`, `accent-color`, `backdrop-filter`, `field-sizing`, `content-visibility`, `mix-blend-mode` all supported; **unprefixed `user-select` is not** (`-webkit-user-select` is) | `body` sets both; 12 unprefixed uses elsewhere: text could be selectable by drag where only the unprefixed rule says `none` (not seen in the layout shots' checks) | follow-up (section 6) |
| **Scrollbars** | the runner (no trackpad) draws classic 17 px scrollbars; a trackpad Mac draws 0 px overlay ones | the whole layout sweep passes with the wide ones (the worst case) | punch list |
| **Storage / misc** | localStorage works on `app://thunder`, `indexedDB`, `caches`, `serviceWorker`, `wakeLock`, `ResizeObserver`, `visualViewport`, `WebAssembly`, `CompressionStream` present | | none |
| **Window** | a titled `NSWindow` is shrunk to its screen; in a sweep the shell lifts that. In the product the window keeps AppKit's rule | | none |
| **Sync work** | the first CI sweep step after a probe sometimes lost its shell; see "Unsure" | | open |

## 4. Fixes (all in `native/`, feature-checked)

1. **`native/desktop/js/wk_shims.js`** (embedded as `kWkShimsJs`, injected at document start in the main frame by `main_mac.mm`, next to `desktop_bridge.js`; no change to the Windows shell or the page): if the engine reads a `color-mix()` colour back from a 2D context as `color(srgb ...)`, `fillStyle`, `strokeStyle` and `shadowColor` answer `rgb()` / `rgba()` instead. Where the engine already answers `rgb()` (Chrome, WebView2) it does nothing. Probe row: "the page's rgbOf() reads a color-mix() colour as 0..255" (`[128,0,128]` with the shim; the unshimmed read-back was `color(srgb 0.5 0 0.5)`).
1b. **`wk_shims.js` shim 2 (30 Dec, the owner's first-open freeze):** until an `AudioContext`'s first worklet module has settled, the context is kept suspended (a running one is suspended first; a `resume()` asked meanwhile is held and done afterwards, its promise settling then; a `suspend()` meanwhile cancels it). It avoids the WebKit deadlock of 27 Dec (HANDOVER "Mac app: a rare freeze inside WebKit's audio": `registerProcessor` -> `restartRendering` -> `AudioDestinationResampler::stop` waits forever), which the page's own order (new context, `addModule` master, `resume()` at once, all on the first touch) can trigger. Later modules pass straight through; offline contexts are untouched. Test: `native/desktop/tests/test_wk_shims.mjs` (ctest `desktop_wk_shims`, node). Not yet proven on a Mac: it is inferred from the hang samples. The shell's web view also takes the first click now (`acceptsFirstMouse`), so a click on a window that is not key reaches the page.
2. The shell side of the sweep (section 1). Nothing else in the shell changed for the default launch.

## 5. Results

(CI run of head `f197e64`..`2f70cf2`; the final numbers are in the PR comment.)
Run of head `363a5ed` ("Native desktop", job "Desktop shell (macOS arm64, WKWebView)", macOS 26.7.2, 1024x768 screen): all steps green. Per step (checks, FAIL, of which known = listed in `known-fails.txt`):

| step | checks | FAIL | known |
|---|---|---|---|
| probe (features, real NSEvents) | 79 | 0 | 0 |
| keys.mjs, synthetic key events | 136 | 5 | 5 |
| keys.mjs, real NSEvent keys | 136 | 6 | 6 |
| layout.mjs | 378 | 0 | 0 |
| menus.mjs | 438 | 3 | 3 |

The probe's 10 "real key" reaction checks (Alt+3, Alt+0, F5, F8, Space x2, Alt+R, Alt+L, Ctrl+`,`, Meta+`,`) pass (they had failed with "the shell did not answer in 60000 ms" in the first CI runs of this PR). Cause and fix: see "Unsure" below (section 9, item 1).

## 6. Follow-ups that need the web app (NOT done; for the lead)

1. **`rgbOf()` (index.html ~14890)** should handle `color(srgb r g b)` itself (multiply by 255 when the string starts with `color(`), as `fxSkinRgb` already does. The shim hides this on the Mac; Safari on iOS and any other WebKit without the shim still has it.
2. **Unprefixed `user-select`** (12 uses, 7 of them `none`) next to rules that have no `-webkit-user-select`: add the prefixed twin wherever the unprefixed one is the only one (`grep -o "[^-]user-select:" index.html`).
3. **The MIDI panel text** "This browser has no MIDI support." is shown in WKWebView even when the shell offers MIDI through `thunderCore`: the check is `navigator.requestMIDIAccess` only.
4. **`Alt` shortcuts by `e.key`** (none found; a note for the future): on a Mac `Alt+<letter>` has `key` = the Option character and five Alt keys are dead (`Dead`); `e.code` is right everywhere.

## 7. Owner's punch list (the MacBook; none of this can be seen on a runner)

- [ ] **Every screen** (Song, Phrase, Inst, Mixer, FX, Project, Synth, ...waves, ...chains) at a normal window and at the smallest; fonts (Jost headings, the mono grid), colours of a colour-mix skin on the Synth page's spectrogram (the shim), nothing cut off or overlapping.
- [ ] **Trackpad:** two-finger scroll on the tracker, the Mixer, a list; scroll over a knob (the wheel-rest rule), pinch (should do nothing / not zoom the page); ctrl+click and two-finger click on a cell and a knob (context menu vs. the "Ctrl x4" gesture).
- [ ] **Overlay scrollbars:** the layout with scrollbars hidden (System Settings > Appearance > Show scroll bars: Automatically) and with them always shown.
- [ ] **Option keys:** Alt (Option) + 1..9, 0, `, R, M, L, G, T, A, B, S, `.` and `,` do what the Help lists; Alt+E / N / U / I (dead keys) do nothing odd and leave no accent in a text field.
- [ ] **System shortcuts that may eat the app's keys:** Ctrl+Left / Right / Up / Down (Mission Control and Spaces; the app uses them to bump values), Ctrl+Space (input source), F5..F9 (play / stop / REC: on a MacBook they are media keys unless Fn is held or "Use F1, F2 etc. keys as standard function keys" is on), Cmd+Space. Write down which ones the app never sees and whether they are worth an alternative.
- [ ] **Cmd shortcuts:** Cmd+Z / Shift+Cmd+Z, Cmd+C / V / X / A on the tracker and in a text field, Cmd+S / O / `,`; the Edit menu's items still work with a text field focused.
- [ ] **Text fields:** type in the project name, a value box; Option+letter must not insert a stray character; caret and selection look right.
- [ ] **Right click** on a cell, a knob, a pad, empty space (WebKit's own menu must not appear where the app has none: Reload / Inspect).
- [ ] **Retina:** the tracker grid and the scopes are sharp (canvas at devicePixelRatio 2), a skin switch redraws them.
- [ ] **Dark mode / light mode** of the system: the window frame and the page agree.

## 8. Review

(CodeRabbit round: filled in below once it has run.)

## 9. Unsure

1. **The probe hang was a CI bug, not the shell (found, 29 Nov).** The "Shell selftest" step started a watchdog `( sleep 150; pkill -f "Thunder Plus.app/Contents/MacOS" ) &` and never ended it. It outlived its step and fired 150 s after that step began, which fell about 90 s into the probe (the first CI run) or about 30 s into the next sweep (later runs), and sent SIGTERM to whatever sweep shell was running. Proof from the logs: the shell's own output (`shell-<name>.txt`) holds `SWEEP: the shell got signal 15` and its 5 s heartbeat lines (a temporary diagnostic, removed again) stop at the moment of the hang; `ps` found no Thunder Plus process; the hang time matched `selftest step start + 150 s` in three runs. Later evals then waited out their 60 s timeouts one by one. The probe's key table up to Meta+S had passed, which is why it looked like a key problem. Fix: the selftest step now keeps the watchdog's pid and kills it after `wait` (`.github/workflows/native-desktop.yml`, selftest step). Driver side: after one missed answer `link.mjs` now fails the following commands after 5 s instead of 60 s, and prints the tail of the shell's own output on a hang. No product code was changed in the end. Nothing is marked "known" for the probe.
2. **"The shell did not answer in 60000 ms" with an idle shell (5 Dec): a command that is read but never answered leaves the shell busy for good. Fixed in the shell and the driver (not yet seen to recur after the fix; see the PR).** Evidence from the CI logs (run 47508168544, probe and layout; job 145662220587, keys and layout): the `sample` of the shell's main thread is a plain idle run loop (`_DPSNextEvent` -> `mach_msg`), so it is not stuck; the first miss is always an `eval` (the label of the `HANG in 'eval'` line), ~10-13 s after `ready.mjs` finished (right after `boot()`'s inject / size / nav / first polls) or in the middle of a run of `size` + `eval` (layout); and after the first miss EVERY later command fails, even `quit` ("HANG in 'quit'"). That is the signature of `_sweepBusy` left set: `sweepPoll` returns at once while it is set, and only `sweepAnswer` clears it. The shell answered each op only from a WebKit completion handler (`callAsyncJavaScript`), and nothing answered when the handler never ran (a call that meets a navigation or a size change, a page promise that never settles). The probe's "first info" was therefore not the first command: an earlier eval had never been answered. Other candidates read and ruled out: the poll timer's mode (the sample shows the default-mode loop idle, a tracking loop would show in it), partial JSON (both sides write `.tmp` + rename), numbering (each node process restarted at 1, so a leftover `res-1.json` from a timed-out call could be taken as the answer of a later command and `moveItemAtPath` fails when the target exists: real, but gives a wrong answer, not a stall).
   Fix: (a) the shell gives every command it reads a time limit (`tmo` from the driver, a little under the driver's own wait; defaults 50 s eval, 85 s nav / reload, 25 s others) and answers it with `shell timed out: ...` and a one-line state dump on stderr (loading, URL, window key / visible / occlusion); an answer for a command that is no longer the current one is dropped (`_sweepCur`), so no command is answered twice or frees the shell for the wrong one; the answer file is written with `rename()` (replaces a leftover); (b) the poll timer runs in `NSRunLoopCommonModes` and the shell holds an `NSActivity` (no App Nap) in a sweep; the web content process terminating answers the current command; (c) the driver keeps its command number in `seq.txt` in the sweep folder, so numbers never repeat across node processes, and deletes a leftover answer under a new number; (d) the driver's polling evals (`waitForFunction`, `waitForTimeout`, the native key's flush) give up after 10 s, so one lost call costs 10 s and is polled again instead of 60 s; (e) `run-one.sh` treats `shell timed out` like `did not answer` (one retry with a fresh shell). Still open if it recurs: why WebKit does not call back; the new stderr line says in which state.
3. Not seen on a runner, still open for the lead: whether Meta+S (Save) in the real shell leaves the page answering for longer than 12 s (a diagnostic run pressed it last and the page answered every 2 s for 12 s; the final run has the original order).
