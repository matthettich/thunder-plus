# Thunder Plus — Code Review: bugs, leaks and spaghetti

**Reviewed:** `matthettich/thunder-plus` @ `main`, build 711, working tree clean, 1,564 tracked files, 2,428 commits.
**Date:** 4 December 2026.
**Method:** read-only static audit across six parallel passes. No file was created, modified or deleted; `git status` is empty. No installs, builds, generators, tests or browser runs were executed.
**Purpose:** a work list another agent can pick up without re-deriving anything. Every finding has an ID, a severity, an exact location, the concrete failure mode and the trigger.

> **Line numbers — now `native`'s:** the audit was taken against `main` @ build 711, so as first committed every reference was that tree's. They are re-located here on `native` for the twelve findings under "The twelve that actually matter" and for every CRITICAL and HIGH finding: each was found by searching `native` at `d2d3d98e` and reading the code at the hit. No prose was reworded, no finding added, removed or re-graded; two were re-checked on `native` and both still hold — **`C-1`** (`native`'s `.github/workflows/tests.yml:29` still runs `npm test … | tee node-tests.tap` with no `pipefail`) and **`C-2`** (`stable/index.html` still writes `thunderplus-song-v1`).
>
> **Moved (build 711 → `native`):** `C-1` `tests.yml:35`→`:29`. `H-3` `core.test.js:11`→`:10`, `fx-cores.test.js:12`→`:14`. `H-4` `seq-golden.mjs:55`→`:378`, `:74`→`:397`. `S-2` `main.js:56-70`→`:60-73`. `S-5` `adhoc-sign.js:13`→`:14`. `L-2` `main.js:142`→`:143`. `I-1` `midi.cc:105-152`→`:128-149`. `I-2` `thunder_io.cc:118-121`→`:103-112`; `ReadSide` `:139, 151-152`→`:100`, called at `:233-234`; page sites `:16027`→`:16116`, `:17115`→`:17204`, `:17351/17363`→`:17440/17452`, `:17382`→`:17471`. `W-1` `index.html:6040`→`:6060`. `W-2` `chains:6166-6173`→`:6165, 6189`. `W-3` `chains:6460`→`:6515`, `master-worklet:335`→`:338`, `pump-synth:216`→`:217`, `chains:5964`→`:5936`. `A-1` `index.html:3170-3179`→`:3181-3187`. `A-2` `:24690`→`:24839`. `A-3` `:22460`→`:22574`, `:22609`→`:22723`, `:22650`→`:22764`, `:27329`→`:27505`, `:22476`→`:22590`, `:8984`→`:9097`. `A-4`'s example lines re-picked, same four categories.
>
> **Already correct on `native`:** `C-2` (`stable/index.html` 7844 / 15764 / 15798 — `stable/` is frozen), `H-1` `arrange-focus-key.test.js:164`, `H-2` `io-native.test.js:10,16,20` and `:12`, `L-1` `main.js:131-135` and `:264`, `L-2` `:43-46`, `:128`, `:269`, `S-5` `updater.js:51`, `:58`, `:89-90`, `:144`, `I-1` `:110-113` and `:125`, `W-1` `waves:5797, 5801`, `W-2` `chains:5941`, `W-3` `chains:42`.
>
> **Still build 711:** every MEDIUM, LOW and NIT finding, and every count, size and build number in the document (`A-4`'s 674 of 1,042, `W-11`'s line counts, `R-3`'s byte totals, `R-1`'s build numbers) — none of those was re-measured on `native`, where all of them have changed. Trust `grep` over any number here. Nothing was executed, so no finding is a reproduction: each is a reading of the source plus, where stated, a measurement of the repository.

---

## Severity legend

| Level | Meaning |
|---|---|
| **CRITICAL** | Silent data loss, or the safety net itself does not work, for an ordinary user doing an ordinary thing. |
| **HIGH** | Real user-visible breakage, silent failure, a security control that does not control anything, or a number that is trusted and wrong. |
| **MEDIUM** | Breaks under specific but ordinary conditions; unbounded growth; a guard that exists but never fires. |
| **LOW** | Latent, maintenance, or only reachable in unusual states. |
| **NIT** | Correctness trivia and polish. |

**Tally: 2 CRITICAL · 20 HIGH · 45 MEDIUM · 26 LOW · 10 NIT — 103 findings.**

There is no remotely exploitable hole in the web app, and the lock-free ring buffer at the core of the native addon is genuinely correct. The problems here are almost all **silent**: things that fail without telling anyone, including the test suite that is supposed to catch them.

---

## The twelve that actually matter

1. **`C-1`** CI's `npm test` step **cannot fail**. It pipes into `tee` without `pipefail`, so every red test reports green. The badge means nothing.
2. **`C-2`** The public `/stable/` page (build 338) writes the **same `localStorage` song key** as the current app, in an older format that drops fields it does not know, with none of the newer rescue/backup path. Open it, edit, and the current app's song is silently degraded.
3. **`L-1`** The window's 3-second close escape hatch is *cancelled* by the page's own ack. A page that acks and then wedges can never be closed. Force-quit only.
4. **`L-2`** `powerSaveBlocker` is released only when the page says playback stopped. Nothing releases it on window close or reload, and macOS never quits on window close: the machine stops sleeping.
5. **`A-1`** `tpLog` caps *all-time distinct* messages at 200 and never resets, so after 200 errors the logger — and the "copy playback report" that support depends on — records nothing more.
6. **`S-5`** Updates are unsigned (`publisherName` absent, `hardenedRuntime: false`) and the direct-download path **fails open** when GitHub returns no digest, then `shell.openPath`s the result.
7. **`I-2`** The native input helper reports **2 channels** when it cannot detect the real count — indistinguishable from a real 2, and precisely the Chromium limit the helper exists to fix.
8. **`I-1`** The MIDI sender thread is raised to `THREAD_PRIORITY_TIME_CRITICAL` / `QOS_CLASS_USER_INTERACTIVE` and **spin-waits** the last 0.5 ms before every message — above the capture thread it exists to protect.
9. **`W-1`** Every plucked note allocates ~16 KB plus a full copy **on the audio thread**, and a dragging slider allocates a typed-array view every block. Steady-state drops, on the render thread.
10. **`R-1`/`R-2`** 34 MB (38% of the repo) is three duplicate copies of the app, one of them 373 builds stale, and the published `beta/` was built from a commit **that does not exist in the repository**.
11. **`H-1`** Every browser/UI test is opt-in behind `TP_BROWSER_TESTS`; CI never opts in, so the arrange, mixer, recorder, chop and drag suites run **zero** assertions on every build.
12. **`A-2`** "Reset audio engine" cannot build a new `AudioContext` — the source says so in a comment ("about 300 places hold `ctx`"). The recovery button cannot recover.

---

# Part 1 — The safety net (start here)

Nothing else in this report matters as much, because everything else is supposed to be caught by this.

## `C-1` · CRITICAL · The CI test step is structurally unable to fail
`.github/workflows/tests.yml:29`

```yaml
- name: Node tests (npm test)
  run: npm test -- --test-reporter=tap | tee node-tests.tap
```

The workflow sets no `defaults: run: shell:`, so GitHub uses `bash -e {0}` — no `pipefail`, and a pipeline's exit status is the **last** command's, i.e. `tee`. Demonstrated locally against this repo:

```
$ bash -e -c 'false | tee /dev/null'; echo $?
0
```

Every failing Node test is swallowed. The step only fails if `tee` fails. The Lint step above it has no pipe, which is why lint still gates — and that is exactly the trap: the workflow looks like it runs two gates when it runs one.

The workflow also carries a comment admitting goldens went stale for two days unnoticed. It then greps the TAP output for `# SKIP` and posts a **`::warning`**, not an error, so a suite that skipped itself is also green.

**Fix:** `run: set -o pipefail; npm test -- --test-reporter=tap | tee node-tests.tap`, or `shell: bash` on the step. Then assert `grep -q '^not ok' node-tests.tap && exit 1`.

## `C-2` · CRITICAL · `stable/` overwrites the live song with an older format
`stable/index.html:7844`, `:15764`, `:15798` vs `stable/README.md`

`stable/README.md` states, as a feature:

> It shares the browser's saved song and kit with the main app (same site), so work carries across

It does. Both trees use `TK = 'thunderplus-song-v1'`, and build 338 writes it three times:

```js
7844:  sT = setTimeout(() => storeWrite(TK, JSON.stringify(songOut(S))), 600)
15764: function flushS(){ clearTimeout(sT); storeWrite(TK, JSON.stringify(songOut(S))); }
```

`HANDOVER.md:2120` already records the consequence: *"opening the build-338 `stable/` copy and editing writes its older, narrower song format over the shared key (it drops fields it does not know)"*. Confirmed by measurement — `grep -c rescue stable/index.html` → **0**. Build 338 has none of `thunderplus-song-rescue-v1`, no `START.held`, no `rescueIndex`, no backup rotation. The current app has all of them precisely because this class of loss happened before.

So: a user clicks the "stable, for when the latest build misbehaves" link on a public URL, changes one cell, and their song — written by a build 373 versions newer, containing Fold/Gloss/Tract/Life/Freeze/Wob phrases that 338's `songOut` does not serialise — is rewritten in the narrow format, in place, with no rescue copy, and the next reload of the *main* app sees the truncated song.

**Fix (smallest):** namespace the storage in the channel copy — `sed` `TK`/`KK` to `thunderstable-song-v1` in `tools/make-channel.sh` alongside the cache-prefix rewrite it already does. **Fix (better):** delete `stable/`; a rollback page is a `git tag` plus a rebuild.

## `H-1` · HIGH · Every browser/UI test is opt-in and CI never opts in
124 `skip` occurrences across `tests/*.test.js`, uniformly shaped:

```js
tests/arrange-focus-key.test.js:164
{ skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }
```

`grep -rn TP_BROWSER_TESTS .github/` → **nothing**. The runner already installs Playwright and ships Chrome for the sequencer goldens, so the capability is there and unused for these. On every build, the arrange, fx-bar, mixer, recorder, chop, chord, split, drag and zoom suites run zero assertions, and `C-1` means nobody would know if they failed.

**Fix:** set `TP_BROWSER_TESTS: 1` on the job (the 20-minute timeout already budgets it), or delete the opt-in tests so nobody trusts them.

## `H-2` · HIGH · The native addon has no automated coverage at all
`tests/io-native.test.js:10,16,20`, `tests/link.test.js`, `.github/workflows/desktop.yml`

```js
{ skip: !cxx && 'no C++ compiler' }
{ skip: !fs.existsSync(path.join(R, 'electron/io/thunder_io.node')) && 'addon not built' }
```

`electron/io/thunder_io.node` is gitignored, so on any checkout that did not run `node io/build.js` these tests skip. `desktop.yml` builds both addons with `continue-on-error: true` and runs no tests. Net: ~900 lines of C++ — manual N-API, raw pointers, `std::atomic` with explicit memory ordering, 28-channel device I/O — plus the Link addon have **zero** automated coverage, and the suite reports success having run none of it.

`io/test/ring-test.cc` is a genuinely good test (3M frames, torn-sample detection, 28 synthetic channels) that nothing ever compiles. `tests/io-native.test.js:12` compiles it with `-std=c++17` while the addon ships `c++20`, and without `-fsanitize=thread`, so the "TSan clean" claim in `HANDOVER.md` is unreproducible from the repo.

**Fix:** in the ubuntu job, run `node io/build.js`, compile and run `ring-test.cc` with `-fsanitize=thread`, and fail (not skip) when the addon is expected but absent.

## `H-3` · HIGH · `npm test` silently drops the generator-drift checks
`package.json` has **no dependencies at all**. `tools/make-core.mjs:16` `process.exit(2)` on missing acorn, and these degrade to skips instead of failures: `tests/core.test.js:10`, `tests/fx-cores.test.js:14`, `block-size.test.js`, `startup-song.test.js`, `idle-shortcut.test.js`.

`HANDOVER.md` tells the agent to `npm i --no-save acorn@8 acorn-walk@8 eslint@9 globals@15` by hand. So the normal local `npm test` — the one people run before committing — checks nothing about generated-file drift, in exactly the situation where they just edited `index.html` and should have regenerated `core/seq-core.js` and the `clkSpb`/`FlexCore`/`StepGateCore`/`RetrigCore` copies. CI installs acorn, so CI is covered *for this* — and useless anyway because of `C-1`.

**Fix:** declare `acorn`, `acorn-walk`, `eslint`, `globals` as `devDependencies`; make a missing acorn a **failure** in the drift tests.

## `H-4` · HIGH · A page that throws on boot still passes the sequencer golden
`tools/seq-golden.mjs:378`

```js
page.on('pageerror', e => console.error('page error:', e.message));
```

`failed = true` is set only by a golden diff (`:397`). A build whose `index.html` throws during startup — but whose later sequencer events happen to match — exits 0. Nothing in CI ever asserts "the app boots without a console error", which is the single most basic smoke test a 4 MB single-page app can have.

**Fix:** set `failed = true` on `pageerror`, allow-listing known-benign messages the way `tests/sweep/ui-lib.mjs` already does.

## `M-1` · MEDIUM · 167 of 234 test files never execute the code they test
Measured: files containing no `vm.runIn*`, `new Function`, `H.load(`, `workletScope`, `spawnSync` or `execFileSync` — they `readFileSync('index.html')` and regex it. Worst offenders, with the assertion quoted:

| Test | Assertion |
|---|---|
| `play-keys.test.js:6` | `assert.match(src, /if \(k === ' '\)\{ if \(!e\.repeat\) playKey\(e\.shiftKey\); return true; \}/)` — one exact source line, spaces included |
| `retest-three.test.js:5` | the same trick on a two-statement line |
| `auto-master-name.test.js:5` | `assert.match(src, /toast\('Auto master: EDIT opens it/)` — asserts the copy, not the behaviour |
| `gen-instrument.test.js:9` | `assert.match(fn('arpGen'), /genInsField\(G, field\)/)` — a call exists; nothing about what it does |
| `sidebar-skin.test.js:18` | `assert.deepEqual(side, ['var(--panel)'])` — CSS string equality |
| `wc-wording.test.js:22` | `assert.match(src, /font-size:clamp\(34px, 6vw, 76px\)/)` |

These are change detectors, not tests: they fail on a harmless reformat and pass on a broken behaviour whose text is unchanged. They inflate the count that `C-1` promises to enforce.

The counter-example done right is `tests/hidden-timers.test.js`: it cuts the real `setInterval` statement, captures the callback and asserts *which states* run it. That is the pattern the rest should follow.

## `M-2` · MEDIUM · The silent-catch guard is a count, not a list
`tests/silent-catch.test.js:52` — `const SILENT_CEILING = 186; assert.ok(n <= SILENT_CEILING)`. Add one empty `catch` in a save path and delete another elsewhere: green. It also encodes "186 swallowed errors on save/store/audio lines is fine" as a baseline that will never ratchet down on its own. See `A-4` — the real number in the app script is 674.

## `M-3` · MEDIUM · `UPDATE_GOLDEN=1` re-baselines more than it checks
`tests/engine-golden.test.js:19` renders every 6th voice in a normal run (`STRIDE = 6`), but `UPDATE_GOLDEN=1` rewrites the file from **all** voices. 67 of 679 KB is checked per run; 100% is rewritten on update. Voices in `notDeterministic` are excluded forever. The file's own header is honest — *"a hash says unchanged, never correct"* — and `block-size.test.js` proves bit-identical output at 64/128/256/384 frames, which is stronger than most audio suites. Keep that; just shrink the blast radius of the update path.

## `M-4` · MEDIUM · CI does not run on `main`
`.github/workflows/tests.yml:5-8` — `push: { branches: [beta] }`, plus `pull_request`. `beta-web.yml` pushes straight to `main` (`git push origin HEAD:main`) and `lockfile.yml` pushes too. Every commit landing on `main` outside a PR — including the bot publishes and a manual `beta → main` merge — skips tests, lint and goldens entirely, on the branch GitHub Pages serves.

**Fix:** add `main` to `push.branches`.

## `M-5` · MEDIUM · `thunder-core-client.js` — allocation before validation
`thunder-core-client.js:1077`

```js
chans.forEach(function (c, k) { out.data[k] = new Float32Array(frames); });
```

`frames` is caller-supplied. The doc comment claims "at most 8M frames (32 MiB) a call", but `STEP = 8 * 1024 * 1024` is the *chunk* size; the total is never capped. A 10-minute take at 48 kHz is 28.8M frames → 115 MB per channel; 8 channels ≈ **920 MB** allocated before the shell is asked anything. On an Android phone that is a kill, not an error.

## `L-1c` · LOW · Client lifecycle state is half-reset
`thunder-core-client.js:80` — `detach()` clears timers, listeners and `liveReset()`, but not `verdict`, `sentRef`, `sentVer`, `lxpSent`, `engineUp`, `failed`, `toasted`, `warned`, `lastClock` or `songHeard`. After a re-attach, `stale()` is false for the same song, so `publish()` never runs and the new engine gets no song until the next edit. Currently latent — only tests call `detach()` (`index.html:8816` returns early if the client exists) — which is worse: the tests assert "detach leaves no timers" about a path production never takes.

Also here: `subscribe()` is not idempotent (no guard; a second `onHello` doubles every handler); `on('pos', …)` is registered twice and `on('err')`/`on('engine')` in both `subscribe()` and `wire()`, so correctness depends on registration order; `publish()` never coalesces and never reads `NC.maxSongBytes`, which it stores; `devOpen()` has no in-flight guard, so a stale reply can overwrite the device the settings page shows (`:1055`).

---

# Part 2 — Desktop shell: security

`electron/main.js` (269 lines), `preload.js`, `path-allow.js`, `link-session.js`, `updater.js`. Overall the *hardening instinct* here is better than in most Electron apps — but several controls are decorative.

## `S-1` · MEDIUM · IPC guards are inconsistent, and the one destructive channel is unguarded
`electron/main.js:93` defines `fromApp(e)` — sender frame must be the **main** frame of `app://thunder`. Every file channel uses it: `:169, 170, 172, 179, 181, 196, 208, 214, 230, 245, 261`.

These do **not**:

```
main.js:165-167   thunder:upd-state / upd-check / upd-act
main.js:216-222   thunder:link-avail / -enable / -sync / -tempo / -start / -stop / -now
main.js:247       thunder:io-mic        (no `e` parameter at all)
main.js:257       thunder:natural-scroll
main.js:262       thunder:playing
main.js:263       thunder:page-ready    (no `e` parameter at all)
main.js:264       thunder:close-ack     (no `e` parameter at all)
main.js:265       thunder:close-reply
```

Today this is not directly exploitable: `sandbox: true` + `contextIsolation: true`, and child frames get no preload, so the `chains`/`waves` iframes cannot reach `ipcRenderer`. But it contradicts the file's own claim at `:150-152` ("ONLY THE APP ASKS (review P3-1)") and the threat model it states at `:86-88`: *"the page is untrusted (a script in a shared .thunder file would run in it)"*.

Under that stated threat model the one that matters is **`thunder:close-reply`**: page script can call `thunderDesktop.app.closeReply(true)` and discard unsaved work with no prompt. Every other destructive channel is path-gated; "throw away the song" is not.

**Fix:** add `fromApp(e)` to all of the above; gate `close-reply` on a token issued with `thunder:close-ask`.

## `S-2` · HIGH · The CSP cannot block anything
`electron/main.js:60-73` sets `Content-Security-Policy-Report-Only` with `script-src 'self' 'unsafe-inline' 'wasm-unsafe-eval' blob:`.

Report-Only *never blocks*. `'unsafe-inline'` *permits* injected script. The code comment is honest about the cause (the app is inline `<script>` blocks) and `HANDOVER.md` lists it as open item P3-2 — but the consequence deserves to be written down plainly: **there is no defence against script injection anywhere in this product.** With 39 `innerHTML` sites and ~55 `JSON.parse` calls on project data, the only thing between a hostile `.thunder` and the user's filesystem is the path allowlist (`S-4`).

**Fix (fits the existing plan):** move the three inline scripts to files, drop `'unsafe-inline'`, flip Report-Only to enforced, fix what the console reports.

## `S-3` · MEDIUM · `clipboard-read` granted unconditionally
`electron/main.js:51`

```js
const ALLOW = new Set(['midi','midiSysex','fileSystem','clipboard-sanitized-write','clipboard-read','speaker-selection']);
```

`clipboard-read` lets page script read the system clipboard with no gesture — a password-manager exfiltration path, granted silently at origin level. `fileSystem` (the File System Access API) is similarly broad: the shell already vets specific paths, so the general grant is unnecessary surface.

**Fix:** drop `clipboard-read`; text-field paste does not require it.

## `S-4` · MEDIUM · The path allowlist is a permanent global grant, not a per-file one
`electron/path-allow.js:38-47, 56-61`

`allow(p)` appends to `userData/allowed-paths.txt` (last 64) and `check(p)` accepts *any* entry forever. So one `.thunder` opened once — or dropped on the window (`main.js:179`) — can subsequently read **and overwrite** the 63 other most-recent project paths, in this run and every future run, because the grant is never scoped to the file actually open. The design defeats "read `/etc/passwd`"; it does not defeat "read the user's other songs".

**Fix:** scope writes to a `currentProject` plus explicitly-dialogued paths; add a "forget recent files" action.

## `S-5` · HIGH · Updates: unsigned, and the checksum path fails open
Three problems that compose into silent RCE if the GitHub release is ever compromised:

1. **No code signature.** `electron/package.json` `build.win` has no `publisherName`; `build.mac.hardenedRuntime: false`; `desktop.yml` sets `CSC_IDENTITY_AUTO_DISCOVERY: 'false'`. `electron-updater` therefore verifies the NSIS installer only against the `sha512` in `latest.yml` — which ships from the same release it is authenticating. That is integrity, not authenticity.
2. **The direct-download path accepts a missing digest.** `electron/updater.js:89-90`:
   ```js
   // (No digest on the release = an older release: carry on as before.)
   if (a.sha256 && hash.digest('hex') !== a.sha256) throw new Error('checksum mismatch');
   ```
   `a.sha256` is parsed from GitHub's `digest` field at `:51`; when absent the check is skipped entirely, and `updater.js:58` then runs `shell.openPath(dl.file)` on the downloaded, unsigned `.dmg`.
3. **Auto-download on** (`updater.js:144`, `au.autoDownload = !notifyOnly`) with `autoInstallOnAppQuit`.

**Fix:** treat a missing digest as failure, sign the Windows build and set `publisherName`, enable `hardenedRuntime` once a Developer ID exists. The `codesign --deep --force --sign -` at `electron/scripts/adhoc-sign.js:14` is a stopgap, not a substitute — Apple deprecates `--deep` precisely because it signs nested content indiscriminately, and its `--verify --deep --strict` shares the blind spot.

## `S-6` · LOW · A command-line argument silently pre-authorises a path
`electron/main.js:96` — `allow.allow(argPath(process.argv))`. Anything that can launch the app with `C:\...\secret.thunder` hands the page read/write on it without a dialog. Bounded by the extension check and `existsSync`, but it breaks the invariant the module is named after.

## `S-7` · LOW · Malformed percent-encoding throws inside the `app://` handler
`electron/main.js:148` — `let p = decodeURIComponent(new URL(req.url).pathname);` with no `try`. A request for `app://thunder/%` raises `URIError` inside `protocol.handle`.

**Path traversal itself is correctly blocked**: `path.normalize(path.join(ROOT, p))` then `file.startsWith(ROOT + path.sep)` at `:150` is right, and `..%2f..%2fetc%2fpasswd` 404s. Only the malformed-encoding path is unhandled.

## `S-8` · NIT · `sendSync` in preload blocks the renderer during load
`electron/preload.js:32` — `ipcRenderer.sendSync('thunder:link-avail')`. Cannot deadlock (the handler is synchronous) but serialises the renderer against main-process work at startup.

---

# Part 3 — Desktop shell: lifecycle, leaks, correctness

The shell's state machine has no single owner, and every leak here is in the *process that never exits*.

## `L-1` · HIGH · The close escape hatch is cancelled by the page's own ack
`electron/main.js:131-135` and `:264`

```js
if (closeOk || !pageReady) return;
e.preventDefault();
win.webContents.send('thunder:close-ask');
clearTimeout(ackT); ackT = setTimeout(() => { closeOk = true; if (win) win.close(); }, 3000);
...
ipcMain.on('thunder:close-ack', () => clearTimeout(ackT));
```

The 3-second fallback is the **only** thing guaranteeing the window can close. The page acks immediately on receipt, which **cancels it**, after which the page is expected to call `closeReply`. If the renderer throws inside its own save dialog — an `await` that never settles, a `JSON.stringify` on a cyclic project, a modal that fails to build — `closeReply` never arrives, `closeOk` stays false, and no timer is left. **The window cannot be closed.** Cmd-Q re-enters the same path.

**Fix:** re-arm a longer watchdog on ack (the page is now interactive, not instant), or make the ack carry intent instead of cancelling the timeout.

## `L-2` · HIGH · `powerSaveBlocker` is never released
`electron/main.js:43-46` starts `prevent-app-suspension` when the page sends `thunder:playing: true` and stops it only when the page sends `false`.

Nothing else releases it:
- `:143` — `win.on('closed', () => { win = null; if (link) link.off(); ioStop(); })` — no `setPlaying(false)`.
- `:128` — `did-start-loading` resets `pageReady` and turns Link off on reload, but not `napBlock`. After a reload during playback, the *new* page believes it is stopped and will never send `false`.

On Windows/Linux `window-all-closed` quits. **On macOS it does not** (`:269`), so an app whose page was playing when the window closed keeps the machine awake indefinitely, with no window and no way to see why.

**Fix:** `setPlaying(false)` in `win.on('closed')`, `did-start-loading` and `render-process-gone`.

## `L-3` · MEDIUM · The timeout path forgets to quit
`main.js:134` does `closeOk = true; win.close();`. `main.js:265` does `closeOk = true; win.close(); if (quitting) app.quit();`. So Cmd-Q with a wedged page closes the window and leaves the app running with no window — combined with `L-2`, holding the sleep blocker forever.

## `L-4` · MEDIUM · After a reload the I/O helper keeps polling into a dead port
`electron/io-helper.js:120-127` only replaces its port when a new `{op:'port'}` arrives from main. `main.js:128` handles Link on reload but does nothing about `ioChild`. Between a reload and that page's next `thunder:io-start`, the helper is still running a **5 ms capture poll** and a **2 ms MIDI poll** into a closed `MessagePortMain` — with the input device still open and the microphone light on.

**Fix:** on `did-start-loading`, `ioStop()` or send `{op:'reset'}` that closes input and MIDI and stops both intervals.

## `L-5` · MEDIUM · Repeated `io-start` accumulates live MessagePorts in the renderer
`main.js:238-241`

```js
const { port1, port2 } = new MessageChannelMain();
ioChild.postMessage({ op: 'port' }, [port1]);
win.webContents.postMessage('thunder:io-port', null, [port2]);
```

The helper closes its previous side, and the page closes ports on some paths (`index.html:18710, 18838`), but the `thunder:io-start` path itself does not. Every "Reset audio engine", device change or retry rides a new channel; the old `port2` is reclaimed only when the renderer is destroyed.

**Fix:** preload keeps the current port and closes the previous one before posting the new one.

## `L-6` · MEDIUM · A broken native addon ships silently
`.github/workflows/desktop.yml:64-77` builds both addons with `continue-on-error: true`, and no later step asserts `electron/io/thunder_io.node` or `electron/link/thunder_link.node` exists before `electron-builder` packs `io/**/*` and `link/**/*`. A node-gyp/VS mismatch (the workflow comment at `:46` says this has happened once already), a compiler regression or a missing vendored header produces a **release with no helper** and no failure anywhere. `io/build.js:23-28` compounds it: `fail()` deletes the freshly built binary, so one flaky smoke-test assertion throws away a good build.

## `L-7` · MEDIUM · The update check opens a modal dialog mid-session
`updater.js:105-113` (`announce`) calls `box(...)` → `dialog.showMessageBox`, and `:173` runs `check(false)` every 4 hours plus 8 s after launch. In a music app, a focus-stealing modal during performance or recording is a defect. `HANDOVER.md` lists "update offer" as an open punch-list item — worth knowing the current shape is modal.

**Fix:** in-app banner for automatic checks; dialog only for a user-initiated check.

## `L-8` · LOW · `quitting` is never cleared except on an explicit "stay"
`main.js:99` sets it on `before-quit`; `:265` clears it only when the page answers `false`. Any abandoned quit leaves `quitting === true`, so the next ordinary window close calls `app.quit()` — on macOS, quitting instead of closing.

## `L-9` · LOW · Only one pending path
`main.js:96, 263` — `pendingPath` is a single string. Two `.thunder` files opened from the desktop before the page signals ready: the first is dropped silently.

## `L-10` · LOW · `.saving` temp files are orphaned on a crash
`main.js:108-115` writes `p + '.saving'` then renames and unlinks on failure — the atomic-save pattern done right. But power loss between write and rename leaves `<song>.thunder.saving` beside the song forever; nothing sweeps them at startup.

## `L-11` · LOW · No size cap reading a project in the main process
`main.js:105-110` — `fsp.readFile(p, 'utf8')` with no `stat`, no limit. A 2 GB `.thunder` (or a symlink to `/dev/zero` that passed the extension check) stalls or OOMs the whole app, including audio that is playing.

## `L-12` · NIT · `natural-scroll` spawns a process per call and fails "natural"
`main.js:257-259` — `require('child_process')` inside the handler, `execFile('defaults', …)`, and `res(err ? true : …)`: a broken platform call is reported as "Natural scrolling is on". Defensible default; indistinguishable from a real answer.

## `L-13` · NIT · `newer()` mis-orders prereleases
`updater.js:22-33` — `newer('1.3.0-beta.1', '1.3.0-beta')` returns `false`, though semver says a longer prerelease with the same prefix is greater. Anyone on `1.3.0-beta` is never offered `1.3.0-beta.1` — the one case the beta channel exists for.

---

# Part 4 — Native I/O helper (`io/src`)

`thunder_io.cc` (583), `midi.cc` (326), `ring.h` (119). **This is the best-written code in the repository** and the review found no critical defect in it. What follows is real, but it is a list of sharp edges on a good blade.

## Why there is no CRITICAL here — the ring argument, recorded so nobody re-derives it

`InputRing` is two `Spsc` queues (`ring.h:18-66`) and it is sound:

- `push` reads `w` relaxed and `r` acquire, memcpys, then `w_.store(..., release)` — the release/acquire pair publishes the sample bytes to the consumer.
- `pop` reads `r` relaxed, memcpys, then `r_.store(..., release)` — tells the producer the slot is free.
- `alignas(64)` on both indices: no false sharing.
- `put()` pushes a block's **samples before its header** (`:82-83`), and `take()` acquires `blocks_.w_` first, so a visible header always implies visible samples.
- `space()`/`avail()` cannot underflow: the SPSC invariant `r <= w <= r + cap_` holds on both sides.
- `free_()` nulls `buf_` after `::free`, so `closeInput`'s double free is a harmless `free(nullptr)`.
- **Zero** `napi_ref`/persistent handles in the addon, so the classic N-API object leak is structurally impossible.

The remaining exposure is `I-3` (an unchecked precondition, not a live bug) and `I-4` (exceptions escaping a CoreMIDI thread).

## `I-1` · HIGH · The MIDI sender thread outranks the audio callback and busy-spins
`io/src/midi.cc:128-149`, specifically `:110-113` and `:125`

```cpp
pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
l.unlock(); while (HostNowNs() < at) std::this_thread::yield(); l.lock();
```

The last 0.5 ms before every booked message is a spin loop on a thread raised above normal priority. On Windows, `THREAD_PRIORITY_TIME_CRITICAL` (31) is *above* the WASAPI capture thread — the very thread this helper exists to keep glitch-free. A page booking a dense MIDI stream (24–48 ppqn clock out, a drum rack firing 16 notes at one timestamp — the repo's own test does exactly that) wakes this thread, spins it at time-critical, and preempts capture. The damage is silent: frames are dropped, and the only trace is a rising `overruns` counter nothing acts on.

**Fix:** cap at `THREAD_PRIORITY_HIGHEST` / `QOS_CLASS_USER_INITIATED`, and spin only the last ~50 µs (or not at all — `wait_until` at 100 µs granularity is ample for MIDI).

## `I-2` · HIGH · Channel detection silently reports 2
`io/src/thunder_io.cc:103-112` (and `ReadSide` at `:100`, called at `:233-234`)

```cpp
if (ch == 0) ch = (any || info.nativeDataFormatCount == 0) ? 2 : ch;
...
if (ma_context_get_device_info(ctx, type, &e->id, &info) != MA_SUCCESS) return 2;
```

When miniaudio cannot enumerate a device's native formats, the helper reports **2 inputs** — indistinguishable from a device that really has 2. It is also *precisely* the Chromium behaviour the helper was built to replace. The owner's 500R8 presents 28; a `get_device_info` failure offers 2 of 28, and the UI has no "unknown" state to render.

And the page does use it as a bound: `index.html:16116` (`d.name + ' (' + d.inputs + ' in)'`), `:17204` (`n = … || d.inputs || 2`), `:17440/17452` (device list), `:17471` (`fillCh`). So the guessed 2 becomes the channel cap in the recorder. The entire justification for the addon disappears behind an optimistic default.

**Fix:** return `0`/`null` for unknown, and let the page say "couldn't read the input count". Better: after `ma_device_init`, assert the opened channel count and report that as authoritative.

## `I-3` · MEDIUM (latent) · `take()` exempts the first block from its capacity check
`io/src/ring.h:90-107`

```cpp
while (nb > 0) {
  b = blocks_.peek(0);
  if (b->frame0 != next || (got > 0 && got + b->frames > maxFrames)) break;
  uint32_t n = b->frames;
  samples_.pop(out ? out + (size_t)got * ch_ : nullptr, (size_t)n * ch_);
```

The `got > 0 &&` means the **first** block is copied regardless of `maxFrames`. `Read()` sizes its ArrayBuffer from `framesWaiting()` and hands that to `take()`, so today `maxFrames` is always ≥ the first block and the invariant holds by caller convention, not by function contract. Any future caller, a second producer, or a reordering of header/sample publication turns this into a heap overflow **inside an N-API ArrayBuffer**.

**Fix:** `if (b->frames > maxFrames) break;` as the first check. One line.

## `I-4` · MEDIUM · C++ exceptions can cross the N-API boundary from a CoreMIDI thread
`io/binding.gyp:15` defines `NAPI_DISABLE_CPP_EXCEPTIONS` while the file compiles with `-fexceptions`. Every libremidi *call* is inside a `try`; the STL work around those calls is not:

```cpp
void PushIn(int port, const uint8_t* b, size_t n, uint64_t ns) {
  std::lock_guard<std::mutex> l(g_inMx);
  if (g_inQ.size() > 20000) return;
  g_inQ.push_back({port, std::vector<uint8_t>(b, b + n), ns});   // can throw bad_alloc
}
```

`PushIn` runs on **CoreMIDI's callback thread** (`:241`), where an escaping `bad_alloc` is `std::terminate` — the helper dies mid-recording, taking the take with it. Same exposure in `g_q.emplace` (`:274`), `Ids()`'s map/strings (`:65`) and the `InMsg` copies in `MidiRead` (`:296`).

**Fix:** wrap `PushIn`'s body in `try { … } catch (...) { }` — dropping is already the declared policy — and guard `g_q.emplace`.

## `I-5` · MEDIUM · The MIDI out queue is unbounded, with a one-hour horizon
`io/src/midi.cc:270-275`

```cpp
uint64_t now = HostNowNs(); double lim = (double)now + 3600e9;
uint64_t t = at > (double)now ? (uint64_t)(at < lim ? at : lim) : now;
g_q.emplace(t, Msg{h, ++g_seq, std::move(b)});
```

Nothing caps `g_q` — compare `g_inQ`, capped at 20000 (`:87`). A booking pass over a long song, a stuck transport that re-books without `midiClear`, or a loop that sends on every 25 ms pump grows this without bound, each entry a multimap node plus a `std::vector` heap block. `midiStats().queued` is the only signal and nothing reads it.

**Fix:** hard cap (~65536), drop-and-count, expose the count.

## `I-6` · MEDIUM · Ring size and per-poll allocation are driven by an uncapped channel count
`io/src/ring.h:24-27`, `thunder_io.cc:465, 485, 525`

`cfg.capture.channels = 0` resolves to `internalChannels`, and `MA_MAX_CHANNELS` is 254. `ring.init()` rounds `rate * channels` up to a power of two:

- 28 ch @ 48 kHz → 1,344,000 → **2,097,152 floats = 8.4 MB** (1.56 s of audio, not the "1 s" the plan says)
- a 128-ch virtual device (Dante / AVB / BlackHole) → **33.5 MB**; at 254 ch → **67 MB**

And every 5 ms tick allocates a *fresh* ArrayBuffer (`napi_create_arraybuffer`, `:525`) that is then structured-cloned to the page — deliberately not transferred (`io-helper.js:55`, per the PR #14 note). At 28 ch that is ~5.4 MB/s of copy plus equivalent GC churn across two processes, forever, while recording.

**Fix:** clamp accepted channels (the product needs 28; reject >64 with a clear `why`), and reuse one buffer or use a `SharedArrayBuffer`.

## `I-7` · MEDIUM · Device changes are not watched
`io/src/thunder_io.cc:326`

```cpp
if (I && n->type == ma_device_notification_type_stopped && !I->closing.load()) I->lost.store(true);
```

`rerouted`, `interruption_began` and `interruption_ended` all exist in the vendored miniaudio (`miniaudio.h:6778-6783`) and are all ignored. Consequence for the owner's actual workflow: opening with `id = ""` binds CoreAudio to *whatever the default was at that moment*. Plugging the 500R8 in afterwards makes it the new system default, but the stream keeps the old device — the app records the laptop mic while the UI says "the interface" — and `inputLost()` never fires, because nothing stopped.

**Fix:** handle `rerouted` (mark lost or re-init on the current default) and `interruption_ended` (resume); surface `rerouted` to the page as its own event.

## `I-8` · MEDIUM · Dropped audio is silent and the drop path is reachable
`io/src/ring.h:81`, `io-helper.js:11, 40-58`

```cpp
if (!blocks_.room(1) || !samples_.room((size_t)frames * ch_)) { lost_.fetch_add(frames, ...); return false; }
```

`overruns` is posted on every chunk; nothing in the addon warns, throttles or errors when it climbs. The reader can genuinely fall behind: `MAX_READS_PER_TICK = 8` per 5 ms `setInterval`, and that interval is a plain Node timer in a utility process, subject to any main-thread stall there (a big structured clone, GC). "The take is silently short" is the classic recorder bug, and here it is one counter the page must diff itself.

**Fix:** track `lastDropAt` and post a distinct `op:'drop'` event past a threshold, so the page can put it on screen.

## `I-9` · MEDIUM · A degenerate rate produces permanent silence with no error
`io/src/thunder_io.cc:445-446, 485`

```cpp
if (rate < 0 || rate > 768000) rate = 0;
```

`rate = 1` is accepted. The ring becomes `1 * channels` floats; every real callback (256 frames) exceeds it; every `put()` drops; and because `stamped` is set *before* `put()`, `read()` returns `null` for ever while `overruns` climbs. No error, no `closed` event, and the UI shows a live input.

**Fix:** reject rates below ~8000; add a watchdog (stamped but zero frames delivered for N ticks → report the input broken).

## `I-10` · MEDIUM · `GetStr` writes one byte past the string's size
`io/src/midi.cc:178`

```cpp
std::string s(n, '\0'); napi_get_value_string_utf8(env, v, s.data(), n + 1, &n); return s;
```

`data()` has `size()+1` elements but writing to `[size()]` is undefined behaviour. Safe today only because libstdc++/libc++ over-allocate; on a conforming exact-size implementation it is a one-byte heap overrun.

## `I-11` · MEDIUM · `Devices()` pairs capture/playback with `memcmp` over 256 bytes of union
`io/src/thunder_io.cc:218`

```cpp
if (strcmp(pCap[c].name, pPlay[p].name) == 0 && memcmp(&pCap[c].id, &pPlay[p].id, sizeof(ma_device_id)) == 0) {
```

`sizeof(ma_device_id)` is 256 (a union of `char[256]` members). Any uninitialised tail byte makes two entries for the *same* interface fail to pair, so the page lists it twice — once with `inputs: 28`, once with `inputs: 0`. The repo already has the right call: `ma_device_id_equal`.

## `I-12` · MEDIUM · The MIDI port id is a display name plus an ordinal
`io/src/midi.cc:63-70`

```cpp
int k = ++seen[n]; out.push_back(k == 1 ? n : n + " #" + std::to_string(k));
```

The id the page persists into a song or preset is `"Studio 1824c #2"`. Unplug the first of two identically-named devices, or change enumeration order, and `#2` silently becomes `#1` — a saved song opens a **different physical port**, or fails to open on a machine with a different device set. No backend-unique id (CoreMIDI `kMIDIPropertyUniqueID`, WASAPI device path, ALSA `client:port`) appears anywhere in the record.

**Fix:** return `name` for display and a stable `uid`; persist the uid with the name as fallback.

## `I-13` · MEDIUM · No compiler warnings in the most dangerous file in the repo
`io/binding.gyp:15` — `cflags_cc: ['-std=c++20', '-fexceptions']` and nothing else: no `-Wall`, no `-Wextra`, no `-Werror`. This is ~900 lines of hand-written N-API, raw pointers, explicit memory ordering and `memcpy` arithmetic. A sign-compare, or a shadowed `v` (there are several `UInt32 v` / `napi_value v` pairs in `thunder_io.cc`), compiles in silence.

## `I-14` · LOW · Teardown can hang on a blocked MIDI send
`io/src/midi.cc:125, 154-163` — `send_message` is deliberately called outside the lock (WinMM sysex is synchronous). If the sender thread is inside a blocked sysex send at teardown, `StopAll`'s `join()` waits with no timeout and application quit hangs. The reasoning is correct for the *lock*, not for *teardown*.

## Smaller ones

- **`I-15` LOW** — `HostNowNs`'s lazily-initialised statics (`thunder_io.cc:34-52`: `tb.denom == 0`, `freq == 0`) are plain non-atomics written from four threads, **including the audio thread**. Formal data race, benign in practice; initialise once before any stream starts.
- **`I-16` LOW** — `midiClose` closes an input outside `g_mx` (`midi.cc:259`), so the callback can still push afterwards and `midiRead()` can hand the page messages for a handle already closed. The page must tolerate unknown ids — worth stating in the API comment.
- **`I-17` LOW** — `PushIn`'s 20000 cap is on *messages*, not bytes (`midi.cc:87`): 20000 × a 4 KB sysex dump = 80 MB, dropped silently. No drop counter (see `I-8`).
- **`I-18` LOW** — `GetBytes` accepts `Array` and does one `napi_get_element` + `napi_get_int32` per byte (`midi.cc:190-196`): a 4 KB dump is ~8000 N-API calls per message. Accept `Buffer`/`Uint8Array` only.
- **`I-19` LOW** — `MidiOpenOut`/`MidiOpenIn` `Scan()` then `open_port(L.outs[i])` by index (`midi.cc:213-228`): a device-list change between the two opens the wrong port. TOCTOU.
- **`I-20` LOW** — `char idbuf[600]` (`thunder_io.cc:~415`) fits the largest id (`coreaudio[256]` → 515 hex chars) but truncation would be silent; only `len % 2` rejects it by luck.
- **`I-21` NIT** — `io/build.js:60`'s smoke test opens and closes an input but **never calls `read()`**, so a broken `take()` passes the build. `midiOpenIn('test:loop')` returns `ok` even with no loop output (`midi.cc:236-238`): a port that can never receive.
- **`I-22` NIT** — No checksum on the vendored libraries. `VERSIONS` says miniaudio 0.11.26 and the macros agree (`miniaudio.h:3748-3750`), libremidi `config.hpp:3` = 5.4.3, and `io/vendor` and `beta/io/vendor` are **byte-identical today** (verified with `diff -q`) — but nothing detects a local edit to a 96,949-line header, or prevents the two copies drifting.

---

# Part 5 — Realtime audio worklets

`chains/chains-worklet.js` (6,629), `waves/waves-worklet.js` (6,390), `master-worklet.js` (364), `pump/synth/pump-synth-worklet.js` (225), `core/core-processor.js` (853), `core/seq-core.js` (1,770). These are **generated regions cut out of `index.html`** by `tools/make-fx-cores.mjs` / `make-core.mjs` — worth knowing before editing any of them by hand.

## `W-1` · HIGH · Every plucked note allocates on the audio thread
`waves/waves-worklet.js:5797, 5801` (identical copy at `index.html:6060`)

```js
const n = Math.ceil(P) + 2, k = 0.04 + 0.96 * bright * bright, ex = new Float32Array(n); let lp = 0, pk = 1e-9;
...
if (pos > 0.01){ const src = ex.slice(), L = Math.max(2, Math.round(P)); ... }
```

`n` is the string period in samples, clamped only to `this.N - 4 = 4092`. A low note at 48 kHz is ~4,000 samples, so **each pluck allocates a ~16 KB `Float32Array` plus a full `ex.slice()` copy** — up to ~32 KB per note-on, on the render thread, with a 128-sample (2.67 ms) budget. Not a shared scratch buffer, not pooled, no `maxPeriod` cap. Fast playing on the String module pushes the scavenger into the audio callback.

**Fix:** allocate one `pluckScratch` of `this.N` in the constructor; do the pick-position subtraction in place with a small ring instead of `ex.slice()`.

## `W-2` · HIGH · A typed-array view is allocated per parameter change inside `process()`
`chains/chains-worklet.js:5941`

```js
if (raw !== st.last[i]){ st.last[i] = raw; (V || (V = new Float32Array(x.memory.buffer, x.pump_values(st.h), d.np)))[q[1]] = value(q, raw); }
```

A dragging slider changes `raw` every block, so this allocates a new view every block for the whole drag — exactly the steady-garbage pattern the same file says it fixed elsewhere (`_gather` / `_tvL` at `:6165, 6189`). `st.io = [0,1].map(...)` just below is the same problem.

**Fix:** keep `st.vw` and rebuild only when `x.memory.buffer` or the pointer changes — the pattern already used at `pump-synth-worklet.js:122` (`vv(X)`) and `:210`.

## `W-3` · HIGH · The bus output stage does not scrub NaN/Infinity
`chains/chains-worklet.js:42` (`soft`), used in `p1`'s output loop at `:6515`

```js
const soft = x => { const a = Math.abs(x); return a < .8 ? x : Math.sign(x) * (.8 + .2 * Math.tanh((a - .8) / .2)); };
```

`soft(NaN)` is `NaN`. Compare the two places that *do* guard: `master-worklet.js:338` replaces anything outside `(-64, 64)` per sample, and `pump-synth-worklet.js:217` bails to `badBlock()` after 8 resets. Chains has ~40 guard sites spread across ~100 module bodies — safety here is per-module discipline, not a property of the graph. One unguarded module (division by a clamped-to-zero parameter, `Math.pow` of a negative base, a WASM effect returning Inf) latches NaN into `busesL`, and every downstream filter and reverb state holds it forever: **silence until the user reloads**. `pumpModule` recovers itself (`:5936`); nothing else does.

**Fix:** scrub at the bus write — one `if (!(x > -8 && x < 8)) x = 0` in the `soft` loop — and count/report per Chain Out.

## `W-4` · MEDIUM · Module state is built lazily on the audio thread, and some states are enormous
`chains/chains-worklet.js:6320` (`_state`), reached from `_render` at `:6368`

```js
_state(m){ let s = this._states.get(m.id); if (!s){ s = { st:m.def.create(this.sr), def:m.def }; ...
```

`create()` is where the big buffers live: `ResonCore` builds 5 × `sr/20` delays; `PitchFxCore` builds 2 × 4096 + 4 × 8192 + two full comb/allpass banks; the delay is 1.3 s. Allocating those inside `process()` means adding a heavy module drops a block at the moment you add it — and a module that throws in `create()` throws **inside the render callback**.

**Fix:** create state in `addModule()`/`loadPatch()` (message arrival is already off the sample loop), and pre-warm the default patch in the constructor, as `XST_SIZES`/`FFTR.get` already do at `:3580` ("made now, not on the audio thread later").

## `W-5` · MEDIUM · Every patch edit is an O(n²) allocation storm on the render thread
`chains/chains-worklet.js:6131-6137`

```js
for (const k of this.mods.keys()) if (!order.includes(k)) order.push(k);
```

plus `new Map([...this.mods.keys()].map(...))` twice and `[...indeg]`. `compile()` runs on `add`, `remove`, `connect`, `disconnect` and `setText` — i.e. inside `port.onmessage`, which is the render thread. Dragging a cable across a 40-module patch does this on every mouse move that lands a connect.

**Fix:** dirty flag rebuilt at the top of `process()`, or compile in the page and ship the order.

## `W-6` · MEDIUM · The processor registry leaks unless `dispose` arrives
`chains/chains-worklet.js:6554, 6590`; `pump-synth-worklet.js:79`

`globalThis.__tcNodes` is populated in the constructor and deleted **only** in the explicit `'dispose'` handler. A node whose context is torn down mid-render, or which is dropped without the page posting dispose, keeps the whole processor — engine, `_states`, WASM effect handles — alive for the life of the audio thread. The page does send it on the paths read (`index.html:24315, 24370`), but nothing enforces it.

**Fix:** also delete when `process()` returns false, and sweep entries whose `process` is no longer called.

## `W-7` · MEDIUM · `Date.now()` inside `process()`
`chains:6299, 6303`; `waves:5981, 5983, 6342, 6380`; `master-worklet:324, 348`; `pump-synth-worklet:158, 219`

Not a realtime-safe clock, and the load figure is wall-clock arithmetic: an NTP step or a manual clock change makes `_busy` negative or huge, which can permanently trip the quality shed at `:6396` (`if (this.load > .95 …)` → `draft` for the rest of the session). Also meaningless for offline renders.

**Fix:** `currentFrame`/`currentTime` for the per-block delta.

## `W-8` · MEDIUM · Cache keys built from `ver * 4096 + size`
`chains/chains-worklet.js:6197` (`_active`), `:6178` (`_bnMap`)

They collide once a patch has ≥4096 modules, and both depend on the manual `ver` carry-over in `dispose()`/`loadPatch()` — which the code itself documents as having already shipped a bug: *"a Track In that was unpatched before and patched now stayed switched off: the chain was silent"* (`:6262-6267`).

**Fix:** a monotonic generation counter incremented only on real structural change.

## `W-9` · MEDIUM · The master meter allocates on the audio thread
`master-worklet.js:352-358`

```js
this.port.postMessage({meter:{…, inLu:this.inLu.shortTerm(), outLu:this.outLu.shortTerm(), …, sup:this.on.sup ? this.sup.bands(48) : null}});
```

`bands(n)` does `new Float32Array(n)` (`:156`); `shortTerm()` allocates too; the message object and its `meter` object are fresh. Fires at `sampleRate/128/20` → ~19 blocks → **~20 allocations/second**, whenever `this.meters` is on — i.e. whenever the Mixer or a deck is open, which is most of the time. `chains` does the same in `telemetry()` (`:6401`, posted at `:6516`), ~31×/s per chain instance.

**Fix:** hoist one object and one Float32Array into the constructor and mutate them.

## `W-10` · MEDIUM · The "TRUE PEAK" meter is a sample peak
`master-worklet.js:352`

```js
this.inPk = Math.max(this.inPk, ip); this.outPk = Math.max(this.outPk, op); this.tpMax = Math.max(this.tpMax, op);
```

`op` is the max of `|L[i]|, |R[i]|` — a **sample** peak. The intersample estimator exists (`tpPeak()` at `:228`, Catmull-Rom ×4) but is used only for the limiter's gain decision and never surfaced. `index.html:33102` renders the value as `['TRUE PEAK', v(11), 'dBTP']`. The mastering meter therefore under-reports by the usual 0.3–1 dB and will show a compliant dBTP on material that clips on reconstruction.

**Fix:** track the maximum of `tpPeak`, or label the value dBFS.

## `W-11` · MEDIUM · `chains` and `waves` are 6,400-line twins with ~86% overlap

| Measure | `chains` | `waves` |
|---|---|---|
| Lines | 6,629 | 6,390 |
| Unique source lines | 5,477 | 5,267 |
| **Unique lines present in both** | **4,699** (~86%) | |
| Module `process()` bodies | 100 | 97 |
| Modules built via the shared `effect()` factory | 33 | 33 |
| Hand-written near-duplicate module bodies | ~67 | ~64 |

Each file is one IIFE with **zero module boundaries**: DSP kernels, effect registry, WASM marshalling, message protocol and host glue in a single closure. `FlexCore` (621 lines), `PitchFxCore` (80), `ResonCore` (33) and `DegradeCore` (29) are byte-identical across the two files, and `KSString` is identical between `index.html:6040` and `waves:5792` — kept in sync by a build step, not by a module. The two-thirds built by hand carry independent magic numbers. Divergence is not a question of *if*, and `W-12` is the proof.

## `W-12` · MEDIUM · The trees have already drifted inside a generated data blob
`diff chains/chains-worklet.js beta/chains/chains-worklet.js` is exactly one line in 6,629 — line `5914`, the `PUMP_CH` parameter table: `pverb.mode` has `max 11` in root and `max 14` in `beta/`. Same file name, same everything else, **different legal range for the same effect**, so a patch saved on one tree is clamped differently on the other. `waves` is identical root↔beta; `core/seq-core.js` (1,770 vs 1,809), `core/core-processor.js` and `master-worklet.js` differ.

`PUMP_CH` is derived data and should not be inlined into a generated worklet at all.

## Smaller ones

- **`W-13` LOW** — `master-worklet.js:315` — `if (typeof v !== 'number' || (v - v) === 0) r[k] = v;` keeps non-numbers (a string is not a number but `(v - v) === 0` is false for `NaN`, so the guard passes strings). Should be `Number.isFinite(v)`.
- **`W-14` LOW** — `BLOCK` vs `ctx.block`: 4 sites in chains (`:6111, 6235, 6342, 6405`) and 7 in waves (`:5867, 6051, 6056, 6059, 6060, 6061, 6157`) loop over a literal 128 while the rest honour `ctx.block`. Safe only because every internal buffer is `BLOCK`-sized; a render block smaller than 128 processes stale samples into the output.
- **`W-15` LOW** — Changing limiter lookahead reallocates five typed arrays from `port.onmessage` (`master-worklet.js:220` → `alloc()`). Small (≤144 samples) but it is a UI control allocating on the render thread. Allocate the maximum once and vary a length.
- **`W-16` LOW** — `chains:6336` — `for (const k in io.mo) delete io.mo[k];` forces the object into dictionary mode on every structural change.
- **`W-17` LOW** — Empty catches: 12 of 37 in chains, 12 of 33 in waves. Worst is `chains:5944` — `try { st.h = x.pump_new(d.t, ctx.sr); } catch (e){ st.h = -1; }` — the reason a pump effect failed is discarded entirely.
- **`W-18` NIT** — `chains:5931` — `create()` returns `{ h:-1, last:…, pos:0, sn:-1 }`; `st.dead` is read at `:5932` but never initialised.
- **`W-19` NIT** — `_tickLoad` is called from `ChainsEngine.process()` (`:6303`), which also runs for offline renders where a wall-clock measurement is meaningless.

---

# Part 6 — The main app (`index.html`)

One inline script, lines **3908–39761**: 35,853 lines, 4.0 MB, 3,094 top-level declarations, 1,793 functions, 293 top-level `let` and 67 top-level `var`. No module boundaries, and `.eslintrc` equivalent is **six rules** (`no-undef`, `no-dupe-keys`, `no-unreachable`, `no-fallthrough`, `no-dupe-else-if`, `no-self-assign`) — no `no-unused-vars`, no `no-empty`. A 36,000-line file on six rules is the single biggest structural risk in the project.

I looked specifically for unbounded growth and found **far less than expected**: this file has clearly survived several reviews and the classic mistakes are capped on purpose — undo (32 MB budget), `smpHeld` pruned every 60 s, `IRDATA` pruned, `dkCurveMemo` capped at 24 entries, `PB.log` at 400, `tpLogs` at 200, `MOLED` at 4096, backups 10 / rescues 3 / recents 8, and overlays that remove their own capture listeners. Reporting invented leaks would waste the next agent's time. What is real is **scale, timing, and silence**.

## `A-1` · HIGH · `tpLog` goes blind for the rest of the session after 200 messages
`index.html:3181-3187`

```js
const seen = new Set(), logs = []; let n = 0;
function tpLog(where, err){
  const msg = String(err && err.message || err), key = where + '|' + msg;
  if (seen.has(key) || n >= 200) return; seen.add(key); n++;
  logs.push({…}); if (logs.length > 200) logs.shift();
```

`n` counts **all time** and never decreases, while `logs` is trimmed to 200. After 200 distinct failures — trivially reached in a long session with a flaky wasm, a wedged MIDI port or a failing `localStorage` write — every later `tpLog` returns immediately. The "copy playback report" path then hands support a list that stopped updating. For a product whose support model is "paste the report", this is the most damaging line in the file.

**Fix:** count `logs.length` (the window) not an all-time total, and keep a `dropped` counter so a clamped log is visibly truncated.

## `A-2` · HIGH · "Reset audio engine" cannot rebuild the audio graph
`index.html:24839`

```js
/* RELOAD OFFER (11 Nov, queued item 9): Reset audio engine cannot make a new AudioContext (about 300 places hold `ctx` or nodes made on … */
```

That comment is the architecture confessing. The recovery button exists because contexts wedge, and it cannot do the one thing that reliably fixes a wedged context. The ~300 captured references are the same root cause as `A-6`: no ownership boundary for `ctx` and the node graph.

**Fix direction:** a single `AudioGraph` owner whose teardown swaps `ctx` and re-registers; consumers read `graph.ctx` rather than closing over one. Large, but it is the difference between "recoverable" and "restart the app".

## `A-3` · HIGH · Autosave stringifies the whole song synchronously, mid-playback, on the sequencer's thread
`index.html:22574`, `:22723`, `:22764`

```js
function songStore(){ if (START.held) return true; return storeWrite(TK, JSON.stringify(songOut(S))); }
function flushS(){ clearTimeout(sT); sPend = false; songStore(); }
function saveS(){ … clearTimeout(sT); sPend = true; sT = setTimeout(() => { sPend = false; songStore(); }, 600); … }
```

`saveS()` has **155 call sites** — every cell edit, every recorded note. It debounces 600 ms into a full `JSON.stringify` + synchronous `localStorage.setItem`, with **no `tp.on` guard**. Compare the backup timer, which does guard: `setInterval(() => { if (!rendering && !tp.on) backupNow(false); }, BK_MS)` (`:27505`). With `NPH=4096, PROWS=32, RW=12` a full song is multi-MB of JSON, and the app's own rescue path treats **1.5 MB songs as normal** (`if (raw.length < 1500000)`, `:22590`). Typing or recording while the song plays lands a multi-MB stringify on the thread the file elsewhere calls out as the cause of late notes ("a render here … would hold up the sequencer's timer past its look-ahead", `:9097`).

**Fix:** skip or defer `songStore` while `tp.on` (flush on STOP); or serialise in the render worker / `requestIdleCallback`.

## `A-4` · HIGH · Failure is silent by default: 674 empty catch blocks
674 of 1,042 `catch` blocks are `catch(e){}` — on audio scheduling (`:8811, 8893, 8967`), storage (`:8676, 8684, 8710`), DOM (`:9023, 9031`), and around whole UI passes (`try { … } catch(e){}` wrapping `draw()` at `:9665, 16243`). `tpLog` exists precisely to make these visible and is used at ~100 sites; the other 674 are untriaged, and any of them can be hiding the failure behind a bug report. There is no lint rule, no comment marker and no type to distinguish "expected to throw" from "nobody looked".

**Fix:** a `tsafe(fn, where)` wrapper for the audio/storage paths that logs via `tpLog`, then an ESLint rule banning bare `catch {}` outside an allow-list.

## `A-5` · MEDIUM · Every edit pays a whole-song serialisation twice
`index.html:22521` (`snap`), `:22555` (`undoStep`), `:22504` (32 MB budget)

`snap()` stringifies **all** of `S` on every edit and `undoStep` does it again. The byte budget is 32 MB, so on a 1.5 MB song the 200-step history silently collapses to ~20 steps — and nothing tells the user their undo got shorter. Separately, `lenSoon` fires a full simulated `makeSeq` pass 400 ms after edits stop (`:30488`) and `songLenTab` runs a sim loop with a 200,000-step guard (`:30459`) whenever `songVer` changes.

**Fix:** structural sharing / per-phrase diffs for undo; measure the serialised length once and surface a warning when the budget prunes.

## `A-6` · MEDIUM · No module boundaries and no teardown path
3,094 top-level declarations in one scope. 693 `addEventListener` against **27** `removeEventListener`, 22 `setInterval`, 201 `setTimeout` against 87 `clearTimeout`, 45 `requestAnimationFrame` against 8 cancels.

The ratio is not proof of a leak — the delegation pattern is used correctly (listeners sit on `grid`, `document` and other stable nodes, and the grid rebuild at `:32296` is delegated rather than per-cell) — but it does mean **the app cannot be reinitialised in place**, which is exactly why "reset audio engine", "apply (reload)" and the native-core handover all need special cases.

The one pattern worth fixing: ~10 overlays use `document.addEventListener('keydown', key, true)`, and a capture-phase key handler that is not removed **swallows keystrokes app-wide**. The safety rests entirely on every `done()` being reached on every path, with no assertion and no test. One early `return` added to an overlay's close path is a keyboard-dead app.

## `A-7` · MEDIUM · Permanent timers with no lifecycle
`setInterval` sites never cleared and not visibility-gated: `:18772` (`nmScan`, 3 s), `:18773` (15 s clock re-measure), `:19002` (500 ms `mapUpd`), `:18139` (15 ms MIDI flush), `:26014` (`PB_LV_MS` meter), plus `:24629` (50 ms) and `:8988` (100 ms — this one *does* guard on `document.hidden && !tp.on`, and `:27329` guards too). `HANDOVER.md` already records "other permanent timers (500 ms io tick, 1 s lock drift) unchecked for hidden use" as open. On a phone this is measurably battery; on a laptop, heat.

**Fix:** one `Timers` registry with `pauseAll()/resumeAll()` on `visibilitychange`, and a dev assertion that it is empty when hidden and stopped.

## `A-8` · MEDIUM · The `?seqtest` harness ships, including `eval` and a busy-wait
`index.html:39642` installs `window.__seqTest` when the URL contains `seqtest`, exposing `load`, `idleSleep`, `idleState`, plus:

```js
39758:  ev(src){ return eval(src); },
39750:    let st = 0; if (stall > 0) st = setInterval(() => { const e = performance.now() + stall; while (performance.now() < e){} }, every || 1000);
```

`ev` is full-privilege `eval` behind a query string; `stall` is a deliberate CPU-burning spin. Inert without the parameter, but it is in the **desktop build** too (open item P3-3 in `HANDOVER.md`), `copy-app.js` copies `index.html` verbatim, and `ev` has no reason to exist outside a test checkout. The same block also replaces `Math.random` globally and mutates idle timers.

## `A-9` · MEDIUM · `draw()` rebuilds the whole grid HTML on every cursor move
`index.html:32296` — `gl.join('')` then `const rebuilt = gh !== gridHTML`, with the file itself noting "innerHTML + layout, ~20 ms on a phone" (`:32146`). The comparison is cheap; the string build is not, and it runs on every cursor move and every playhead row.

## `A-10` · MEDIUM · Per-cell `FXC.indexOf` on project load
`index.html:22299-22312` — `fxIdx` calls `FXC.indexOf(nm)` for every FX cell and allocates `Array.from({length:RW})` per row. A full song is 4096×32 rows × 4 slots ≈ **524k `indexOf` calls** over a ~200-entry command list plus ~131k array allocations, synchronously on the main thread at import.

**Fix:** build a name→index `Map` once.

## `A-11` · MEDIUM · Privileged port installed with no origin or source check
`index.html:18740`

```js
window.addEventListener('message', e => { if (e.data && e.data.thunderIo && e.ports && e.ports[0]) iohPort(e.ports[0]); });
```

That port is the native I/O channel — audio in, MIDI out. Today it needs an XSS first (only same-origin frames exist and the shell blocks navigation), but the native shell's own comment says the page is untrusted and a shared `.thunder` could run script in it. `S-2` means CSP will not stop that.

**Fix:** `if (e.origin !== location.origin || e.source !== window) return;` — one line.

## `A-12` · LOW · `setVtrk` invalidates and re-renders up to 40 slots on a settings toggle
`index.html:15170-15174` — `for (let i = 0; i < Math.max(nslots(), 40); i++){ dirty[i] = true; cache[i] = null; }` then `growKit()`. With 0.2–0.4 s synth renders that queues up to ~16 s of worker work and a visibly stale Synth page. The `40` is unexplained; `Math.max(nslots(), …)` is the only reason it does not under-clear.

## `A-13` · LOW · Six dead functions
`chainsFeedChanged`, `fillPresetSel`, `nslotsEarly`, `pvNav`, `seShift` (only a test references it), `slotsNow` — each appears exactly once in `index.html`, declaration only. `nslotsEarly` (`:22231`) exists purely because a `const` was not hoisted; the load-order hazard it worked around is still latent.

## `A-14` · LOW · `var` used deliberately to dodge TDZ, with the hazard in a comment
`smpHeld` ("var: save() can run before this line has", `:15180`), `storeBad` (`:15295`), `swingConv` (`:22233`). 67 in total. Correct today, invisible to any tooling, and each one is a load-order dependency that a reorder would break at runtime.

## `A-15` · LOW · `undoTrim()` is a hand-maintained invariant across seven sites
`index.html:9638, 15326, 19260, 22525, 22546, 22555, 26297` — every push must remember `undoTrim(); undo.future = [];`. `HANDOVER.md` already records that the redo branch skips `undoTrim` entirely (`:22562, 22569, 22574, 22580`). Harmless today because it moves entries between stacks; an invariant nobody can see.

**Fix:** make `undoPush(entry)` the only writer of `undo.past`.

## `A-16` · LOW · Three hand-written setting-list builders
`instRows` (`:28390-28497`), `projRows` (`:28834-28999`), `pvLines` (`:39350-39471`) each re-implement the same row/key/undo machinery. The *renderer* is shared (draw()'s `{l, get, set, min, max, fmt, info}` rows); the wiring is not.

## `A-17` · LOW · Effect descriptors copy-pasted between template strings
`index.html:24837-24877` vs `:24922-24962` vs `:25003-25043` — ~120 lines of identical effect-descriptor block for `BassProc` and `XP_acid`/`XP_mach`. It lives **inside strings**, so no linter sees it and no test can call it.

## `A-18` · NIT · `esc()` is not a general HTML escaper
`index.html:19474` escapes `& < > "` only. Safe as used — every attribute is double-quoted and `style="${s.st}"` is code-authored — but it is one single-quoted attribute away from being wrong. Deserves a comment, not a rewrite.

## `A-19` · NIT · Blob module URLs are never revoked
12 `createObjectURL` against 3 `revokeObjectURL`; notably `cpuProbe` (`:8859`) and `:16858, 16887, 18980, 21597, 21938, 25125`. Bounded per `AudioContext`, a few hundred KB — noise, not a leak, until `A-2` is fixed and contexts start being replaced.

---

# Part 7 — Repository structure, duplication, generated code

Measured with `git ls-files`, `du -b`, `md5sum` over `git show HEAD:<path>`, `diff` and `comm`.

## The three trees, measured

| tree | tracked files | size | unique files | identical to root | drifted |
|---|---|---|---|---|---|
| **root** (app + native + tests + docs) | 887 | 53.1 MB | 433 | — | — |
| **beta/** | 454 | 21.5 MB | **0** | 443 | 11 |
| **stable/** | 223 | 11.0 MB | **0** | 189 | 34 |
| total | **1,564** | **85.7 MB** | | | |

`comm` over normalised path lists: root-only 433, **beta-only 0, stable-only 0**. Both copies are strict subsets of the root tree, so 100% of those 34.2 MB (38% of the repo) is regenerable duplication. 14.8 MB across 443 files are byte-for-byte identical between root and `beta/`.

## `R-1` · HIGH · The published `beta/` cannot be reproduced from any commit

```
git show HEAD:beta/index.html | grep 'const BUILD'   → 736
git show origin/beta:index.html | grep 'const BUILD' → 704
grep 'const BUILD' index.html                        → 711
grep 'const BUILD' stable/index.html                 → 338
beta/README.md: "Made by tools/make-channel.sh from origin/beta (commit dea12aa1)"
git cat-file -t dea12aa1  →  fatal: Not a valid object name
```

The clone is **not** shallow (`git rev-parse --is-shallow-repository` → `false`), so this is not a clone artefact: the `beta` branch history was rewritten or pruned after the publish, orphaning the published copy. The code running at `https://matthettich.github.io/thunder-plus/beta/` cannot be diffed, reviewed, bisected or rebuilt, and its README's provenance claim is false.

**Fix:** have `beta-web.yml` write the real, reachable sha plus a build number into `beta/README.md` and a `beta/build.json`, and fail the job if `git merge-base --is-ancestor "$SHA" origin/beta` is false. Stop rewriting `beta`.

## `R-2` · HIGH · `main` is 7 app commits ahead of `origin/beta` — the next publish silently regresses them

```
git rev-list --count origin/beta..HEAD -- index.html chains/ waves/ core/ pump/ sw.js thunder-core-client.js
→ 7
c52b8d7f Build 711 … (#413)
852b78e4 Build 710 (PC8) … (#351)
44da5193 Build 709: pump re-pinned … (#407)
…
```

`beta` = 704, `main` = 711. The one-way `beta → main` flow documented in `HANDOVER.md` and `beta-web.yml` assumes `beta` is the superset; it is not. Because `beta/` is published from the `beta` branch, the next push to `beta` republishes a tree **missing seven `main` fixes** while looking *newer* by build number. A separate branch also carries `8591ee82 Build 712` (#417), so at least four divergent app builds exist.

**Fix:** require `git merge-base --is-ancestor origin/main origin/beta` before any beta publish, or merge `main` back into `beta`.

## `R-3` · HIGH · ~60 MB of tracked binaries, led by a download

```
23712790  sounds/FluidR3Mono_GM.sf3
 4161918  io/vendor/miniaudio/miniaudio.h
 4161918  beta/io/vendor/miniaudio/miniaudio.h    <- duplicate
 4080010  beta/index.html
 4026206  index.html
 2354370  stable/index.html
 1643872  pump/pump.wasm   (+ beta/ copy)
 1538845  sounds/BETA-TESTING-ELECTRO.thunder
```

Plus 15 screenshots at the repo root and in `beta/` (`gs-tracker.png` 169 KB, `side-1280.png`, `side3.png`, `side4-1600.png`, …) that **nothing references** — `grep -rl` finds no use anywhere.

The 23.7 MB `.sf3` is the standout: the app's own manual calls General MIDI "downloaded once, 24 MB" (`index.html:3891`), and `sw.js` deliberately excludes `sounds/` from precache because *"SoundFonts in sounds/ are kept in IndexedDB by the app"*. So the app already fetches it at runtime — while also shipping it inside the repo and every clone, forever.

**Fix:** move the `.sf3` to a Release asset (the update path already fetches release assets), `git rm --cached` it, delete the 15 screenshots.

## `R-4` · MEDIUM · `core/seq-core.js` is missing from the offline cache, and the checker cannot see it
`index.html:25814, 25819` vs `sw.js`

```js
const CORE_URL = () => 'core/seq-core.js?v=' + BUILD + '-' + CORE_REV;
… ctx.audioWorklet.addModule(CORE_URL())
```

`grep -c seq-core sw.js` → **0**. `tools/precache-check.mjs:15` matches only literal `\?v=(\d+)` in source, so a URL built with `+` is structurally invisible to the checker — and `tests/precache.test.js` only asserts that the checker passes. Every other dynamically loaded file is covered (`chains-worklet v60`, `waves-worklet v51`, `master-worklet v8`, `pump-synth-worklet v16`, `pump.wasm v12`, `lxr/* v1/2`, `thunder-core-client v11`). Offline, the audio-thread sequencer fails to load.

Also here: `wavetables/<id>.json?v=1` is fetched on demand (`:14209`) and never precached, so the first use of the Wavetable oscillator offline fails; and `chains/index.html:10` / `waves/index.html:10` link `./manifest.webmanifest` with **no** version query while the non-page fetch branch has no `ignoreSearch` (`sw.js:53`), so those two pages re-fetch the manifest every load and never get it offline.

## `R-5` · MEDIUM · One generated file has no banner, no `--check` and no test

| generated file | banner | `--check` | test |
|---|---|---|---|
| `core/seq-core.js` | yes, line 1 | yes | yes (`core.test.js`, `native-client-inert`, `patch-knobs-waves`) |
| `chains/` + `waves/` worklet regions | yes BEGIN/END | yes | yes (`fx-cores.test.js`) |
| **`lxr/lxr-engine.js`** | **no** (the header reads like an ordinary GPL source file) | **no** | **no** |

`lxr/lxr-engine.js` is produced from `lxr/src/lxr-engine.src.js` by a Python heredoc inside `lxr/build.sh` (it injects a 247-parameter firmware dump at `/*@META*/`). Edit the generated file directly and the next build silently overwrites you; edit the `.src` and forget the wasm rebuild (clang 18 + wasi-sdk 25, which nobody has locally) and the shipped engine is silently stale with nothing failing.

Note also: `chains/chains-worklet.js`, `waves/waves-worklet.js`, `core/core-processor.js` and `master-worklet.js` **do not** carry a generated banner even though regions inside them are generated (open review item P3-4). The one file a human must never hand-edit is the one without the warning.

## `R-6` · MEDIUM · 533 of 2,428 commits are bot publishes, 383 remote branches

```
total commits: 2428        "beta/: publish …": 533 (22.0%)
git log --oneline -40  → all 40 subjects are "beta/: publish <sha> from the beta branch"
git count-objects -vH  → size-pack: 176.58 MiB
git branch -r | wc -l  → 383 (local: 11)
```

Every push to `beta` commits a ~22 MB full-tree copy onto `main`. `git blame` and `git log` on the served branch are now mostly automation noise — a new maintainer scrolling history sees nothing else. Remote branches are agent/experiment leftovers (`n1/` 87, `fix/` 45, `review/` 38, `feat/` 38, `docs/` 25, …), unpruned, with `HANDOVER.md` even asking the owner to delete one by hand.

## `R-7` · MEDIUM · The published channel ships native sources and agent config to browsers
`tools/make-channel.sh` uses a **denylist** (`sounds electron tests tools docs stable beta .github HANDOVER.md package.json gs-tracker.png .gitignore`). Not excluded, therefore published into `beta/`: `io/` (5.1 MB incl. the 4.16 MB vendored header), `link/`, `dsp/`, `CLAUDE.md`, `eslint.config.mjs`, `.coderabbit.yaml`, and the 7 unreferenced `side*.png`.

**Fix:** invert it to an allowlist of runtime paths (`index.html`, `sw.js`, `manifest.webmanifest`, `icons/`, `fonts/`, `chains/`, `waves/`, `pump/`, `lxr/`, `core/`, `wavetables/`, `dsp/`).

## `R-8` · MEDIUM · `HANDOVER.md` is a 744 KB changelog

| file | size |
|---|---|
| `HANDOVER.md` | 743,788 bytes / 3,511 lines / touched by 740 commits |
| `docs/HANDOVER-ARCHIVE.md` | 563,020 bytes |
| `docs/` | 1.7 MB across 58 files |
| `README.md` | 98,518 bytes / 172 commits |

The first instruction to any agent is "read `HANDOVER.md` first". It is ~9,000 lines of dated prose across root plus archive, with build-by-build changelog entries and a second copy discipline. That is the reason this repo needs an agent to hold its own history.

**Fix:** `HANDOVER.md` → current state + owner's to-do, under 200 lines; changelog → `CHANGELOG.md` generated from commit subjects.

## `R-9` · LOW · Tracked files that should not be tracked

```
tools/drums/__pycache__/compare.cpython-313.pyc
tools/drums/__pycache__/feat.cpython-313.pyc
```

Python bytecode in git, with `__pycache__/` and `*.pyc` absent from `.gitignore`. Plus the 15 screenshots above. `tests/golden/engines.json` (679 KB) and `tests/fixtures/*` are **legitimate** golden data — not cruft; do not delete them.

## `R-10` · NIT · The bot's commit subjects are all identical
54 of the last 200 subjects exceed 72 characters, and the last 40 are the same `beta/: publish <sha> from the beta branch` wording. Human subjects are otherwise good (`Build 709: pump re-pinned (59d7ea5): BOUNCE engine fixes … (#407)`).

---

# Part 8 — What is genuinely good (do not "fix" these)

This section exists so the next agent does not tear out something that was deliberately built and verified.

**Test design.** Most tests cut code out of the real file rather than copying it, and `cut()` asserts the block is still present — `assert.ok(m, 'the code moved or changed shape, so this test needs updating')`. A rename therefore fails loudly instead of silently testing nothing. That pattern is used in ~193 of 234 test files and is the right instinct.

**Audio goldens are honest.** `tests/helpers.js hashFloats` hashes exact float bits; the README states plainly *"a golden hash says unchanged, never correct"*; `engines.json` carries `notCovered`, `notDeterministic` and the Node version. `block-size.test.js` additionally proves **bit-identical** output at 64/128/256/384-frame block sizes against a known build — stronger than most shipped audio products manage.

**Electron security is genuinely tested.** `tests/electron-file-allow.test.js` loads the real `main.js` under a fake `electron` and proves: unknown paths refused with `{error}`, a refused write leaves the file untouched, non-app frames and a null `senderFrame` refused on every channel, `path-drop` from a foreign frame allows nothing, and `will-navigate`/`will-frame-navigate`/`setWindowOpenHandler` behave. `precache.test.js` drives the real `sw.js` in a vm, including the one-404 no-longer-blocks-install fix and the offline `?shared=1` fallback.

**`electron/path-allow.js` is well built.** Absolute-only, NUL-rejected, normalised, Windows case-folded, an LRU of 64 persisted by the shell only, and `check()` returns user-facing error text. `writeProj`'s write-temp-then-rename is the correct atomic-save pattern. The permission and navigation handlers are scoped to `app://thunder` with an audio-only `media` exception — that is more care than most Electron apps take.

**The native addon's real-time design is right.** No JS is ever called from the audio thread; the ring is the only channel; the callback path is malloc-free, lock-free and syscall-free; whole-block-or-drop with true device frame numbers means gaps are explicit and never shift time. The heap-only globals in `midi.cc` (`:82-84`) document a real bug someone already hit and fixed (static destruction order with a background thread). `build.js` fails closed: a failed build deletes the staged `.node` so a half-built addon cannot ship.

**The worklets show evidence of measurement.** `_tvL`/`_tvR`/`_svO` view caches, `io.mb`/`io.mo` per-parameter buffers, `BYP_NAMES`/`KN_NAMES` "made once", `PitchFxCore.ARP` ("one array: the delay's arp mode read it every sample"), `pump-synth-worklet:207` ("a loop: `.some(closure)` made a function every block"), and `FFTR.get` tables warmed in setup ("made now, not on the audio thread later"). Someone profiled this. `tests/worklet-memory.test.js` is a real allocation-regression harness: it renders a pinned old build from git, asserts bit-identical output and that a steady block allocates no typed arrays.

**Project files are normalised against hostility.** `normSong` (`:22268-22403`) clamps, slices and filters every field of an untrusted project file; I could not find a value, index or array length a hostile `.thunder` could push out of range. User text goes through `esc()` or `textContent`; the only raw interpolations in `innerHTML` are numbers and code-authored styles. That is why `S-2` is the real gap: the *data* path is careful, only the *runtime* has no CSP.

**Lifecycle work that is usually missing is present.** Wake lock re-taken every 2 s, app-nap blocker tied to play/stop, device recovery with settle timers after sleep, MIDI outbox ordering with a hidden-page ledger, `worker.onerror → rwDown()` with job rejection so no callback is orphaned, and a working rescue path (three copies of an unreadable song before anything can overwrite it).

---

# Part 9 — What I could not verify

Read this before acting. Several findings are static-evidence only, and a few would be cheap to confirm or retire.

- **Nothing was executed.** No `npm test`, no `npm run lint`, no generator `--check`, no `io/build.js`, no `link/build.js`, no app launch, no browser. All CI claims are from workflow text plus a local `bash -e` pipeline demonstration.
- **No heap profiles were taken.** `A-6`, `A-19`, `L-5` are evidence-of-pattern, not measured growth. A five-minute DevTools memory session across view switches would confirm or retire the blob-URL and listener findings cheaply.
- **No audio device.** Every worklet claim (`W-1`–`W-19`) is from reading, not from a dropout. `W-1`/`W-2` are the two worth measuring first.
- **The 28-channel premise is untested.** Whether miniaudio's CoreAudio backend actually yields 28 channels from `channels = 0`, and in what order, needs the owner's 500R8. `I-2` is certain regardless; the *fix* depends on what the backend can report.
- **Windows WASAPI behaviour** and whether `THREAD_PRIORITY_TIME_CRITICAL` genuinely outranks the capture thread on target machines: reasoned from priority classes, not measured.
- **`net.fetch(pathToFileURL(...))` MIME inference** in the `app://` handler — whether `.wasm` is served as `application/wasm` (streaming compile) or falls back. Needs a run.
- **Whether the page's channel picker is bounded by `devices().inputs`** — I found four plausible sites (`:16116, :17204, :17440, :17471`) but did not trace which one the recorder opens with.
- **GitHub Actions history** was not inspected, so I cannot say how often the swallowed test failure has actually hidden a red run.
- **The Link addon** was read only at the session-wrapper level; `link/sdk/` is gitignored, so no native Link code was reviewed.
- **`tests/sweep/*.mjs`** (56 files) were not reviewed individually, only the shared harness and a header sample.
- **Whether `main`'s history was force-pushed or simply pruned** — both produce the missing `dea12aa1`; the repo has no reflog or backup ref to distinguish.
- **`tools/fxgen.py` / `tools/drums/*`** were not checked for other generators that write checked-in files without a `--check`.

---

# Part 10 — Suggested order of work

Sequenced so each step is independently shippable and the early ones are small. This is a work list, not a schedule.

**First — restore the safety net (hours, not days).** `C-1` (pipefail) and `H-4` (`pageerror` fails the golden run). Until those two land, no other fix can be trusted to stay fixed. Then `H-3` (declare acorn/eslint as devDependencies, fail instead of skip) and `M-4` (run CI on `main`).

**Second — stop the data loss.** `C-2` (namespace or delete `stable/`). `L-1` and `L-2` and `L-3` (close handshake, sleep blocker, quit path) as one small diff. `A-1` (one line, restores every future bug report).

**Third — make the numbers honest.** `I-2` (channel count must fail loudly, not report 2). `W-10` (label the peak dBFS or compute true peak). `R-1`/`R-2` (publish guards so the beta channel stops lying about what it is). These are the findings where a user is told something false and acts on it.

**Fourth — shrink the repo.** `R-3` (`.sf3` to a release asset), `R-7` (allowlist the channel copy), `R-9` (`.pyc`, screenshots), `R-4` (precache `seq-core.js`). Pure deletion and one line in `sw.js`; every clone gets smaller and `grep` gets quieter.

**Fifth — the audio thread.** `W-1`, `W-2`, `W-3`, `W-9`. Allocation on the render thread is the one class of bug in this app that users hear rather than read about. `W-3` (NaN scrubbing at the bus) is the highest value per line: it converts "silence until reload" into "one module sounds bad".

**Sixth — the leaks and the silence.** `S-5` (fail closed on a missing digest, sign the Windows build), `S-3`/`S-4` (drop `clipboard-read`, scope the allowlist), `L-6` (fail CI when the addons did not build), `A-8` (stop shipping `eval` in the desktop app), `A-11` (one-line origin check).

**Deliberately last — the architecture.** `A-2` (`AudioContext` ownership), `A-6` (module boundaries / teardown), `W-11`/`W-12` (one DSP module instead of two 6,400-line twins), `R-8` (`HANDOVER.md` back to a handover). These are the real answer to "spaghetti", and they are large. Doing them first would block every fix above; doing them after a few real bugs have been fixed by hand will show exactly which boundaries are worth drawing.

**One thing to check before believing any of this:** `git status` was empty and every finding above was read, not run. If the next agent disagrees with a line number, trust `grep` over this document — the repo moved 373 builds in `stable/` while this review sat still.

---

*Read-only review, 4 December 2026. No repository file was created, modified or deleted. Findings are identified by stable IDs (`C-n`, `H-n`, `S-n`, `L-n`, `I-n`, `W-n`, `A-n`, `R-n`, `M-n`) so they can be referenced in tickets and commits.*
