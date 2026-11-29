# Thunder Plus — read-only audits (29 Nov 2026)

*Parts 3-5 (PR #388, `n2/f4d-peak`, the `FxHost` sleep rule) were added after Parts 1-2; the provenance for each part is in the appendix.*

Two independent, read-only audits of **github.com/matthettich/thunder-plus**, prepared for hand-off to another agent. Both were produced by reading source and git metadata; **no code was built or executed** for either, and **no tracked file was modified, committed or pushed**.

| | |
|---|---|
| Repository | `github.com/matthettich/thunder-plus` |
| Branches read | `native` @ `8183685c`, `beta` @ `d4ce0aa8`, `main` @ `4dc9b058` (fetched 29 Nov 2026) |
| Part 1 | Code review of PR #384, "N4: WinMM MIDI for the Windows desktop shell" (squash commit `e9869d9f` on `native`) |
| Part 2 | Status audit of `docs/port/PICKUP.md` (last commit `51ef1340`, 26 Nov 21:40) against merged/open PRs as of 29 Nov |
| Method | `git show`/`git log`/`git grep` at the named commits; GitHub REST `/pulls` for PR state and `merged_at`; source read line by line for Part 1 |
| Limits | No Windows/MSVC toolchain and no MIDI or Mac hardware was available. Part 1 findings are static-analysis confidence ratings, not observed failures. Part 2 evidence is metadata plus the quoted files/lines; anything not confirmable is marked **unverified**. |

**How to use this with another agent:** it is plain Markdown, self-contained (no images, no external links). Every finding in Part 1 gives `file:line`, the failure, a confidence rating and a suggested fix; every row in Part 2 gives a status, the PR number and the evidence used.

Cross-cutting facts the two parts share: `native` also contains **H8 (#350, merged 29 Nov)**, **W-TFX (#345)**, **WinMM MIDI (#384)** and eleven review-package PRs (#374–#383); **H9 is open PR #386 (WIP)** and **PC8 is open PR #351**.

---

## Part 1 — WinMM MIDI review (PR #384)

### The review as written (from `winmm-review.md`)

Read-only review. No tracked file was modified and nothing was committed.

- Squash commit on `native`: **`e9869d9f`** (`N4: WinMM MIDI for the Windows desktop shell (#384)`); PR head `b610b938` on `n4/winmm-midi`.
- Files read at that commit: `native/desktop/shared/midi_winmm.cpp`, `midi_slots.h`, `midi_backend.h`, `midi_manager.cpp/.h`, `midi_rx.h`, `midi_registry.cpp/.h`, `host_clock.h`, `win_midi_shim.h`, `win_compat/sched.h`, `posix_shim.h`, `native/desktop/win/main_win.cpp`, `native/desktop/CMakeLists.txt`, `native/android/app/src/main/cpp/midi_out.h/.cpp`, the tests, `.github/workflows/native-desktop.yml`, `docs/port/WINMM-NOTES.md`.
- **Not verified by running:** there is no Windows toolchain or MIDI hardware here, so nothing below is from an execution of this code. The MSVC compile is taken from the PR's CI claim, not re-run.

Findings are ordered by how much damage they do, then by confidence. "Confidence" is about the code path being reachable in practice, not about whether the code says what I quote — the quotes are exact.

---

### 1. A port that goes stale while its key stays the same is never reopened (resume from sleep; fast replug) — HIGH impact, MEDIUM-HIGH confidence

**Where:** `midi_winmm.cpp:81` (send maps every non-busy error to `-1`), `midi_manager.cpp:152-160` (`outOpen_` gate) and `:165-169` (`in_` gate), `midi_slots.h:24-42` (key = name + occurrence), `main_win.cpp:242` (resume only tells the page), `midi_slots.h:49-52` (`indexOf` is only used at open time).

**What goes wrong.** The manager opens a port once and then only ever touches it again when the registry says the port was **removed from the OS list**:

```cpp
// midi_manager.cpp:156
auto o = outOpen_.find(e.token);
if (o != outOpen_.end() && o->second) continue;      // "already open" = never looked at again
```

There is no second signal. `MidiBackend` has no "this port died" call, and `MidiManager` never inspects send results (`sendTo` returning `-1` only increments `dropped_gone`/`send_errors` inside `midi_out.cpp`). So the only way a handle is closed is `dout.removed` / `din.removed` — which requires the *key* to disappear from the OS list. The key is `(name, occurrence of that name)` (`midi_slots.h:24-42`), which is stable by design and is exactly the same value after the device comes back.

Two realistic ways to land in the bad state:

- **Resume from sleep.** `WM_POWERBROADCAST` / `PBT_APMRESUMEAUTOMATIC` pushes `thunder:power` to the page and nothing else (`main_win.cpp:242`). USB MIDI devices are re-enumerated across sleep with the same names, so the keys survive; the `HMIDIOUT`/`HMIDIIN` handles do not. The app then shows the port as connected, `MIDIERR_NOTREADY`/`MMSYSERR_INVALHANDLE` comes back from every send (or the driver silently swallows them), and the only cure is restarting the app.
- **Unplug/replug faster than one scan** (flaky cable, hub brown-out, a 3 s scan plus WinMM's own lag in dropping the dead entry — the notes themselves say WinMM lists changes a moment *after* the devnode event). No scan ever sees the absence, so `slots_`/`tokens_` keep the key, `outOpen_[token]` stays `true`, and the dead handle is kept forever.
- Same for input: the callback simply stops firing; nothing reopens it.

**Suggested fix.** Give the backend a "retire this port" path and let the manager react, e.g.:

- In `WinOut::send`, on `MMSYSERR_INVALHANDLE` / `MIDIERR_NODEVICE` (not on `MIDIERR_NOTREADY`), mark the port dead and tell the backend to forget the key: erase the `(name, occurrence)` entry from `outSlots_` so the next `match()` hands out a new key. That makes the registry emit `removed` + `added` and the existing close/reopen machinery runs. Same for `stopClose`/input when `midiInStop` fails.
- Cheaper and independent: on `PBT_APMRESUMEAUTOMATIC`, close every input and output and let the next scan reopen them (the manager has no "reopen everything" entry point today; one is worth adding).
- A timeout/heartbeat on `midiOutShortMsg` errors (N consecutive failures) is a reasonable backstop for drivers that return `MMSYSERR_NOERROR` on a dead handle.

This is the finding I would fix first: it is the one a musician will hit in normal use (close the laptop lid), and it fails silently.

---

### 2. `InCtx` is freed on the failed-open path — the one place the "never freed while the backend lives" rule is broken (use-after-free window) — MEDIUM confidence

**Where:** `midi_winmm.cpp:165-170`.

```cpp
auto c = std::make_shared<InCtx>();           // ring + raw r
...
if (midiInOpen(&h, (UINT)idx, (DWORD_PTR)&inProc, (DWORD_PTR)c.get(), CALLBACK_FUNCTION) != MMSYSERR_NOERROR || !h) return false;
c->h = h;
if (midiInStart(h) != MMSYSERR_NOERROR) { midiInClose(h); return false; }   // <-- result ignored, c destroyed here
```

Everywhere else the code is careful: `closeInput` parks the context (`:177`) precisely so a straggler `inProc` cannot touch freed memory (`:117-118`, `:186`). This path does not. Once WinMM has the instance pointer, a callback already queued on the driver's thread (or one that keeps coming because `midiInClose` returned `MIDIERR_STILLPLAYING` instead of closing) dereferences `c->r` after the `shared_ptr` is gone — `inProc` then writes through a dangling `MidiRxRing::buf_`.

It is narrow (needs `midiInStart` to fail *and* the driver not to honour the close), but it is a genuine UAF and the fix is two lines:

```cpp
if (midiInStart(h) != MMSYSERR_NOERROR) {
  midiInStop(h); midiInReset(h); midiInClose(h);
  { std::lock_guard<std::mutex> g(m_); parked_.push_back(c); }   // tombstone, same as closeInput
  return false;
}
```

If `midiInClose` succeeded, `ring`/`r` can be cleared at the same time (see #3), because no callback can run after a successful close.

---

### 3. `parked_` grows without bound: every closed input keeps a 64 KiB ring for the life of the app — CERTAIN (code), LOW-MEDIUM severity

**Where:** `midi_winmm.cpp:177` (`parked_.push_back(c)`), `:209` (`parked_` is never cleared), `midi_manager.cpp:167` (`p->ring->init(1 << 16)`), `midi_rx.h:20-24`.

`closeInput` parks the `InCtx`, and the `InCtx` owns the only remaining reference to the `MidiRxRing` (the manager's `InPort` is erased). Nothing ever releases them. Each close therefore costs a permanently-held 64 KiB buffer plus the ring object. Duplicate-name reshuffles (`midi_slots.h:33` — every duplicate is closed and reopened when the count changes) and repeated hot-plug both drive this; a device with a flaky cable can burn megabytes over a long session.

The parking itself is correct — it is the *ring* that need not be kept. Fix: after `midiInStop`/`midiInReset`/`midiInClose` return, and only then, do `c->ring.reset(); c->r = nullptr;` before parking (the `nullptr` check already protects `inProc`), or retire parked contexts after a few seconds.

Related churn (same area): a listed input whose open keeps failing (`:165-169`) allocates and zero-fills a fresh 64 KiB ring every 3 s scan attempt.

---

### 4. `midiOutClose` / `midiInClose` results ignored — leaked handle, and the device stays allocated to us — MEDIUM confidence

**Where:** `midi_winmm.cpp:66` (`~WinOut() { if (h_) midiOutClose(h_); }`), `:184-188` (`stopClose`).

Both return values are discarded. `midiOutClose` returns `MIDIERR_STILLPLAYING` while a buffer is still queued, and this file has a path that guarantees exactly that: `sendLong`'s deliberate leak at `:107-109` leaves a prepared header queued when `midiOutUnprepareHeader` does not release it. When close fails the handle leaks for the rest of the process, and because our process still owns the open device, the user's DAW is refused it until this app exits — the opposite of the behaviour users expect after unplugging gear.

**Fix:** treat a failed close like the close path in `stopClose` should already: on failure call `midiOutReset(h_)` / `midiInStop`+`midiInReset`, retry the close a bounded number of times, and count the failure somewhere user-visible. Also worth doing in `~WinOut`: it is the *last* place a note-off could be flushed, so a `midiOutReset` there would both unblock the close and stop stuck notes (contrary to the comment, `midiOutReset` at destructor time cannot erase note-offs the core has already sent — they are long gone; it only affects what is still queued).

---

### 5. A SysEx that times out is reported as "device gone" (and blocks the whole sender while it waits) — HIGH confidence on behaviour

**Where:** `midi_winmm.cpp:100-110`.

```cpp
if (*(volatile DWORD*)&l->hdr.dwFlags & MHDR_DONE) rc = 0;
else midiOutReset(h_);        // keeps rc = -1
...
return rc;                    // -1
```

`sendTo` (`midi_out.cpp`) turns any `send() < 0` into `-1`, which the core counts as the port being gone (`dropped_gone`) and stops feeding it — but here the device is *alive*: `midiOutReset` just succeeding proves the handle is fine. A slow-but-working driver, a large dump, or a busy virtual port turns one late SysEx into a permanently quiet port (see #1: nothing reopens it).

While the wait runs, the sender thread does nothing else — no clock, no other port, up to `0.5 s + 1 ms/byte` plus up to 200 ms of unprepare retries. Clock out for every port stops for the duration of any SysEx, which for a device that never sets `MHDR_DONE` is ~0.7 s of silence per SysEx.

**Fix:** after `midiOutReset`, return `0` (dropped, counted like the busy case) rather than `-1`, so the port is not written off. Independent improvement: size the wait from the byte count at 31.25 kbaud instead of a flat `1 ms/byte`, and consider not blocking the sender for the whole transfer (a second thread or a completion callback per port).

---

### 6. The busy (MIDIERR_NOTREADY) retry can cost 5 ms of `Sleep` per message on the single shared sender — MEDIUM confidence

**Where:** `midi_winmm.cpp:76-80` (short), `:95-99` (long).

```cpp
while (r == MIDIERR_NOTREADY && hostNowNs() < until) { Sleep(1); r = midiOutShortMsg(h_, m); }
```

Correct in intent (busy must not look like gone), but: it runs on the one sender thread that feeds *all* ports; a device that stays `NOTREADY` (a softsynth under load, or a driver that reports `NOTREADY` for an unplugged device rather than `INVALHANDLE`) costs up to 5 ms per message, per port. Four ports of MIDI clock plus any gear delays and the sender is saturated, so clock jitter and held-message latency grow. `Sleep(1)`'s real granularity is whatever `timeBeginPeriod(1)` gives (1 ms) — if that call ever fails, each "1 ms" can be ~15 ms and the 5 ms budget becomes a ~15 ms stall.

**Fix:** keep a per-port "busy" counter: after N consecutive busy drops, stop retrying for that message (or retry at the next pump) so one bad port cannot dominate the shared sender. Consider a shorter budget (1-2 ms) for clock/real-time messages.

---

### 7. Hot-plug ordering: inputs are opened before the removed ones are closed — HIGH confidence on ordering, MEDIUM on impact

**Where:** `midi_manager.cpp:163-173`.

```cpp
for (const auto& e : din.removed) { ... closing.push_back(...); in_.erase(it); }   // erased, not yet closed
...
for (const auto& e : regIn_.entries()) { ... be_->openInput(e.key, p->ring); }     // may be the same OS index
...
for (auto& p : closing) be_->closeInput(p->e.key);                                  // closed only here
```

The outputs got this right — `detach` happens at `:149`, before the open loop at `:155`. Inputs do not. When a key changes while the OS index stays the same (duplicate-name reshuffle at `midi_slots.h:33`, or a driver changing the reported name), the replacement open lands on an index our own live handle still holds. WinMM drivers that allow only one opener refuse it (`MMSYSERR_ALLOCATED`), so the port stays dark for a full 3 s scan interval and the UI shows it "not connected" in between. On shared-input drivers it silently opens a second handle for a moment; harmless, but it is the same code path.

**Fix:** move the `closing` loop above the open loop (still outside `mu_`), i.e. two passes over the diff: close removed first, then open. That makes inputs behave like outputs and removes the dropout.

---

### 8. Timer resolution / MMCSS: paired, but held for the whole process and never uninstalled — LOW severity

**Where:** `midi_winmm.cpp:143` (`timeBeginPeriod(1)`), `:149` (`timeEndPeriod(1)`), `:222-224` (`setSenderThreadHooks`), `:131-137`.

What is right: the pair is balanced for the one instance that exists (`shell_core.cpp:37-38` calls `opt_.midi()` exactly once, and the backend dies with `ShellCore`); MMCSS is entered and left on the sender thread itself with a thread-local handle, and the fallback is only taken when MMCSS refuses. `win_midi_shim.h` hangs its `HiResTimer` off the same thread and falls back to `Sleep` under that 1 ms period, and its `clock_nanosleep`/`nanosleep`/`sched_yield` are `static inline` in a file force-included into `midi_out.cpp` only, so they cannot collide with another TU.

Remaining nits:

- `timeBeginPeriod(1)`'s return is ignored and `timeEndPeriod(1)` is called unconditionally, so a failed begin produces an unmatched end (it can drop a period another component of the process asked for).
- The period (and, after `~WinMm`, the sender's MMCSS) is process-wide and held for the whole app lifetime, because the backend is created at startup whenever a real audio factory exists (`shell_core.cpp:37`) even if the user never touches MIDI. On a laptop that is a measurable power cost. Creating the backend lazily (first MIDI use / first port assignment) would remove it — and would also fix the "we open every device at launch" behaviour noted in `WINMM-NOTES.md` ("While we hold a device, other programs may be refused it").
- `setSenderThreadHooks` is global and never cleared; after the backend is gone, any later sender thread still gets "Pro Audio". Harmless today (the functions are static and the handle is thread-local), but it is a dangling global contract worth a comment or a matching `setSenderThreadHooks(nullptr, nullptr)` in the destructor.

---

### Checked and clean (so you know what was covered)

- **`MidiInProc` (`midi_winmm.cpp:121-127`)** does exactly one `QueryPerformanceCounter` read (`hostNowNs()` = `std::chrono::steady_clock`, no syscall on MSVC) and one lock-free `MidiRxRing::push`. No allocation, no lock, no log, no WinMM call, no `midiInAddBuffer`; `shortLen` is pure arithmetic and correct for 1/2/3-byte messages; `MIM_OPEN`/`MIM_CLOSE`/`MIM_ERROR` return immediately; `MIM_LONGDATA` cannot arrive because no input buffer is ever queued. The only lifetime hole in this area is #2 above.
- **`wideToUtf8` (`:37-45`)** is correct: `CP_UTF8`, `-1` length, resize to `n-1`, empty name → `""`. The unterminated-`szPname` overread is avoided because both capability structs are `memset` to zero before `GetDevCapsW` (`:192`, `:198`), and `fix()` restores the real OS index when a caps call fails and leaves a gap.
- **`MidiSlotTable` (`midi_slots.h`)** is sound: monotonic keys, occurrence-aware matching, reshuffle exactly when a duplicate count changes, index resolved at open time. The duplicate-swap case it cannot detect is undetectable by name and harmless (same model, both handles valid).
- **Threading in the manager**: `rx_` is only touched under `rxMu_`; sends never happen inside the lock; `closeInput` is called outside `mu_`; the change handler only sets a flag. No deadlock or UAF found between the WinMM callback, the reader thread, the scan thread and `PortTable` (whose sender holds its own `shared_ptr` copy, so `~WinOut`/`midiOutClose` cannot run under a `send`).
- **UI thread**: no WinMM call happens on it — enumeration, open, close and `midiInClose` all run on the scan thread (`scanMain`), and the window proc only takes a mutex and notifies a condition variable. A wedged driver therefore stalls MIDI scanning, not the window; shutdown is bounded by `shutdown(3000)` + `ExitProcess` (`main_win.cpp:239`).
- **Build wiring**: `midi_winmm.cpp` + `winmm` + `avrt` live in `thunder_desktop_audio`, which links `thunder_desktop_shared` (so the WinMM test gets `tpa::MidiHost`); `sched.h` stub and `/FI` shim are scoped to `midi_out.cpp` only.

---

## Part 2 — `docs/port/PICKUP.md` status audit

### The audit as written (from `pickup-audit.md`)

Read-only audit. No tracked file changed, nothing committed.

**State audited**

| | |
|---|---|
| Brief | `docs/port/PICKUP.md` on `native`, last commit **`51ef1340`, 26 Nov 21:40** ("WEB-MARBLES follow-up recorded") — so every "next"/"open" list in it is **3 days stale**. |
| `native` HEAD | `8183685c` (docs: F4d step 2 result (#387)) |
| `beta` HEAD | `d4ce0aa8` (HANDOVER: build 704, desktop v1.3.22) |
| PR data | GitHub REST `/pulls?state=all` (title, base, `merged_at`), read 29 Nov; open list `/pulls?state=open`. Merged = `merged_at` set; "open" = `state=open`. |

Status vocabulary: **merged (#N)** — in the branch named; **open PR (#N)** — PR exists, not merged; **not started** — no PR and no commit; **unverified** — cannot be confirmed from git/API.

---

### 1. Every item the brief lists as open or next

| # | Item (brief's wording, 26 Nov) | Status on 29 Nov | Evidence | Corrected one-line wording |
|---|---|---|---|---|
| 1 | **PC7** — "the client for the desktop shell's audio / MIDI messages (`dev.list`, `dev.open`, `rec.*`, `take`, `midi.cfg`, `midi.ports`, `midi.in`, `rt.*`)" — next #1 | **merged** | PR **#343** into `beta`, merged **26 Nov 22:29**, build 685, 7 files (`thunder-core-client.js`, `index.html`, `sw.js`, `PC7-NOTES.md`, tests). Also on `main` (main is a publish of `beta`'s HEAD: `4dc9b058` = `d4ce0aa8`; the client's `dev.list`/`midi.cfg`/`rec.arm` are present in `main`). | "**PC7 is merged (#343, beta, 26 Nov; build 685)**; punch list is in `HANDOVER.md` on `beta`." |
| 2 | **W-TFX** — "plan (build dsp/ for Windows: clang-cl or MSVC fixes); Fable judges before anything is built" — next #2 | **merged** (built, not just planned) | PR **#345** into `native`, merged **27 Nov 05:09**; adds `windows-clangcl` CI job, `W-TFX-PLAN.md` + `W-TFX-NOTES.md`, builds `thunder_dsp_tfx/_pe/_mods`. | "**W-TFX is merged (#345, native, 27 Nov)** — dsp built on Windows with clang-cl; the MSVC job still has no tfx library." |
| 3 | **H8** — "files / single instance / association / updater; the hardened-runtime audio-input entitlement" — next #3 | **merged** | PR **#350** into `native`, merged **29 Nov 14:31**, 21 files (`file_assoc`, `launch_args`, `update_check`, `Thunder.entitlements`, `sign.sh`, tests). | "**H8 is merged (#350, native, 29 Nov).**" |
| 4 | **H9** — "WKWebView pass, Mac menus sweep driver" — next #3 | **open PR** | PR **#386** into `native`, `n4/h9-wkwebview`, opened 29 Nov 14:34, **5 commits, non-draft, mergeable**, WIP ("Work in progress"); adds `tests/sweep/wk/*` (gate, keymap, link, quit, ready, page, probe), `js/wk_shims.js`, `main_mac.mm`, ccache for macOS CI. Body names `docs/port/H9-NOTES.md`, but **that file is not in the PR**. | "**H9 is open PR #386 (WIP, 5 commits; no H9-NOTES.md yet)** — Mac sweep driver landed, WKWebView differences list not written." |
| 5 | Small page items: **`fx.dyn` 600 ms age limit** — "still open" | **open PR** | PR **#351** into `beta` (`pc8/native-small`, "Build 689 (PC8): four small native-client items"), opened 27 Nov, **2 commits, no update since 27 Nov**. Item 1 of its body is `FXD_AGE = 600 ms`. `FXD_AGE` appears **0 times** in `beta:index.html`. | "**PC8 open PR #351** carries it; not on `beta` or `main`." |
| 6 | Small page items: **`recovery.drop` when `dirty` goes false** | **open PR** | Same PR **#351**, body item 2 ("`recovery.drop` once the unsaved state clears…"). Not on `beta` (no commit since #333/PC6). | Same as above. |
| 7 | Small page items: **`master.resetPeak` on native** | **half done — open PR (page side) + not started (native side)** | PR **#351** item 3: "`master.resetPeak`: **no shell supports it**… `NC.mstResetPeak()` sends it only with `caps.masterResetPeak === true`… **Nothing happens today**." `caps.masterResetPeak` and `mstResetPeak` are 0 hits in `beta:index.html`; `resetPeak` in `native/` is only the core master meter (`live.h`, `master.h`), not a desktop/MIDI API. | "**`master.resetPeak`: page half in open PR #351 (no-op until a shell sets the cap); native support not started.**" |
| 8 | "**New owner punch-list items (Mac, add to HANDOVER.md on `beta` with PC7's build):** Cranborne output, built-in output, unplug/replug while playing, latency figure, all 28 inputs + take timing, the mic prompt, the 30-min A5 gate, CoreMIDI loopback jitter" — "None can be run until PC7 exists" | **items added; all still unticked — owner tests not run** | `beta:HANDOVER.md` block "**Mac, native desktop build (build 685, PC7 …)**" at lines **1067–1075** has all 8 items, each `- [ ]` (**0** `- [x]` in 1060–1090). PC7 exists (#343), so the "cannot be run" precondition is gone. | "**PC7 (#343) merged; the 8 Mac punch-list items are in HANDOVER build 685, all unticked — owner hardware tests still pending.**" |
| 9 | H6 leftover: **bundled-file reads on the UI thread** | **not started** | `H6-NOTES.md:95` ("NOT moved: the bundled-file read in `WebResourceRequested` / the scheme handler"); `native/desktop/shared/app_scheme.cpp` has **no commit since #339**. | "Still open (H6-NOTES L-…): bundled-file read on the UI thread." |
| 10 | H6 leftover: **CSP report-only (L-4)** | **not started** | `H6-NOTES.md:102` "L-4 the CSP is still report-only"; `app_scheme.cpp` untouched since #339. | "L-4 still open." |
| 11 | H6 leftover: **L-6 base64 strictness** | **not started** | `H6-NOTES.md:102` "L-6 base64 strictness"; no later commit. | "L-6 still open." |
| 12 | H6 leftover: **L-7 (no Range support, 404 without CORS header)** | **not started** | `H6-NOTES.md:102`; `app_scheme.cpp` untouched. | "L-7 still open." |
| 13 | H6 leftover: **L-10 (actions / runner images / NuGet not pinned by hash)** | **not started** | `H6-NOTES.md:102`; workflow pins not changed for these (only the Windows clang-cl job and ccache were added). | "L-10 still open." |
| 14 | H6 leftover: **"The Windows menus sweep is non-blocking and stalls after the File menu"** | **still open, by design** | `native:.github/workflows/native-desktop.yml:104-110` — step "Menus sweep inside the shell (WebView2 over CDP)", `continue-on-error: true`, `timeout-minutes: 15`; `H6-NOTES.md:79` says the stall "is not diagnosed". No commit since #339 touched `native/desktop/tests/sweep` except H8/WinMM/W-TFX/H7 shell files. | "Windows menus sweep still non-blocking (`continue-on-error`), stall after the File menu still undiagnosed." |
| 15 | H6 leftover: **"Mac needs its own sweep driver (H9)"** | **open PR** | In PR **#386** (`tests/sweep/wk/*`, `hooks.mjs`, `register.mjs`, `ui-lib-shell.mjs` — the WK driver). | "Mac sweep driver is in open PR #386." |
| 16 | **PC5** — "`meterRt` stub, `ctx === null` audit; Fable" (06:45 "Next units") | **not started** | No PR (none of #321, #325, #327, #333, #343, #351 is PC5); `beta:thunder-core-client.js` has **0** occurrences of `meterRt`; `N2-PAGE-CLIENT.md:367` still lists PC5 as the `meterRt`/`ctx === null` unit. | "**PC5 not started** (no PR; `meterRt` absent from the beta client)." |
| 17 | **S-1 Electron file hole** — "Fix is a web-app fix for `beta` + `main`, worth doing soon. Ask the owner." (06:45 item 2) | **merged** | PR **#340** into `beta`, merged 26 Nov (build 684); **#341** beta→main; released as desktop **v1.3.15** (brief's own 10:45 section records it). | "**S-1 fixed: #340 (build 684) → #341 to main → desktop v1.3.15**; the 06:45 paragraph is out of date." |
| 18 | **WEB-MARBLES** — "the same clamp in dsp/mods/build.sh + rebuild mods.wasm, **by PR into beta**" | **not started (web side); native side already fixed** | `beta` has no commit touching `dsp/mods` since long before 26 Nov (`git log beta -- dsp/mods` = one old commit); no clamp in `beta:dsp/mods/build.sh`; no PR mentions Marbles. Native already clamps (`native/third_party/prepare.sh:266-276`, `phase <= 0` → `table[0]`). The brief's "**PR #344**" is **F1** ("APK bundles beta's page"), i.e. the PR whose ASan run found it — **#344 is merged (27 Nov)** and is not the fix. | "**WEB-MARBLES web clamp still not done** (native clamped in `prepare.sh`); **#344 is F1 (where ASan found it), not the fix PR** — the fix PR does not exist yet." |
| 19 | **N4 gate** (06:45 "Next units") | **unverified / no artefact** | The string appears only in this one PICKUP line; no PR, no section in `WORKPLAN.md` by that name (WORKPLAN has generic stage gates, §4/§5). | "N4 gate: no defined checklist or PR found — needs a definition before it can be called open or done." |
| 20 | **Owner's to-do** (06:45): "(1) a new test APK + `ANDROID-CHECKLIST.md`; (2) Android signing secrets; (3) builds 677/678 + desktop native artifacts" | **partly stale / unverified** | The owner ran an APK test on 26 Nov (F1 #344 body: "The owner's 26 Nov APK test ran page build 616 on WebAudio"); builds have moved to **704** and desktop **v1.3.22**. No record of the checklist result or the signing secrets in git. | "Owner APK test happened (26 Nov, F1); current build is 704, desktop v1.3.22; checklist result and signing secrets **unverified**." |
| 21 | "Where the port stands: **Left: steps 10 and 11 … U34, U35, U37**" (21–24 Nov paragraph) | **stale** | **U35** (MIDI scheduling) merged **#264**; **U37 P1–P5** merged **#276, #280, #283, #301, #302, #308**; **U34a** merged #237/#238. **U34b (stems): unverified** (no U34b PR found in the fetched set). | "U34a, U35 and U37 are merged (#237/#238, #264, #276–#308); only U34b (stems) may be open — unverified." |

---

### 2. Merged since 26 Nov 21:40 that the brief does not mention

The brief's newest section names only #342 (H7) and PC7/W-TFX/H8/H9 as future work; it also mis-numbers WEB-MARBLES as #344. Everything below merged **after** the brief's last commit and is absent from it.

| PR | Into | Merged | What |
|---|---|---|---|
| **#344** | `native` | 27 Nov | F1: APK bundles beta's page (build 684, native client); shell panel starts collapsed — the PR the brief calls "#344 (WEB-MARBLES)" |
| **#346** | `beta` | 27 Nov | DIAG-1: native client report line + `hello` retry (build 686) |
| **#347** | `beta` | 27 Nov | Build 686: silent effect pick-up, bus toast, in-use outline, Pad preset arrows |
| **#348** | `main` | 27 Nov | beta→main build 686 |
| **#349** | `native` | 27 Nov | CI: one fixed link to the newest beta test APK (APK-LINK) |
| **#352** | `beta` | 27 Nov | Build 689: pump code over the port as bytes (Chrome 153) |
| **#354** | `main` | 27 Nov | 27 Nov code review: builds 690–698 |
| **#355** | `main` | 27 Nov | Build 699: tempo-synced envelopes |
| **#356** | `main` | 27 Nov | beta→main build 700 |
| **#357** | `beta` | 27 Nov | Build 701: Enter on an FX slot opens the effect list |
| **#358** | `main` | 27 Nov | beta→main build 701 |
| **#359** | `main` | 27 Nov | Build 702: Song sections |
| **#360** | `beta` | 27 Nov | Build 703: FOLLOW with a stray block; PLY on live synths |
| **#361** | `main` | 27 Nov | beta→main build 703 |
| **#362** | `beta` | 28 Nov | Build 704: step components |
| **#363** | `main` | 28 Nov | Build 704: beta→main |
| **#365** | `native` | 28 Nov | F4: grow Android output buffer on xruns (+ tuner line) |
| **#367** | `native` | 29 Nov | F4c: 16 ms AAudio callbacks on the low-latency path |
| **#368** | `native` | 29 Nov | Sync: merge `beta` (build 704) into `native` |
| **#369** | `native` | 29 Nov | Desktop: bundle `thunder-core-client.js` (Mac alpha on the page engine) |
| **#371** | `native` | 29 Nov | Native seq: step components (FXC 90–98) + PLY rvd |
| **#372** | `native` | 29 Nov | F4d step 1: ADPF performance hint on the live audio thread |
| **#373** | `native` | 29 Nov | F4d step 2: burst-sized callbacks again, hint + buffer tuner kept |
| **#374–#379, #380–#383** | `native` | 29 Nov | Review packages 1–11 (Android engine generation/poller, output latency, chunked desktop render write, `songFit` outside the life lock, recovery/file bookkeeping, Android main-thread + overlay hygiene, bridge resource hygiene, message-support table, audio device hardening, shell exit codes + Mac/Win ruggedness) |
| **#384** | `native` | 29 Nov | **N4: WinMM MIDI for the Windows desktop shell** (the Windows half of H7) |
| **#385** | `native` | 29 Nov | Bridge follow-ups from #381 (CORE-BRIDGE 9.4 items 1, 3, 6) + F4d profiler |
| **#387** | `native` | 29 Nov | docs: F4d step 2 result |

Also merged but only in passing: **#345** W-TFX, **#350** H8 (both in table 1 as items the brief lists as future work).

**Open PRs the brief does not know about (not merged):** **#386** H9 (native, WIP), **#351** PC8 (beta), **#353** "Build 690: pump re-pinned; FREEZE no longer stops the audio" (beta), **#364** "Build 705: pad ALT + arrows move around the song" (beta), **#388** "F4d: real device callbacks, tuner ceiling, hint headroom" (native). Still open from before: **#225** pump re-pin (native, since 18 Nov), **#11**, **#7**.

---

### 3. Other stale statements in the brief (not item lists, but wrong)

- Line 22: "**35 of 37 units merged … about 92% on 26 Nov**" — the unit count is unchanged but N2/N4 landed after it; the caveat "(the lists below are older: see START HERE)" is doing a lot of work. Percentages: **unverified**.
- Line 31: "**Fastest route … N1 steps 10 and 11, then N2**" — N2 merged (#312–#322) and the desktop shells (H6 #339, H7 #342, H8 #350, WinMM #384) exist; H9 is the last N4 unit open.
- Line 23–25 "**Before wiring, the lead still has to read … U07/U08/U09, `fxpump.cpp`, `fxhost.cpp`**" — whether those reads happened is **unverified** (not recorded as done anywhere I can see).
- Line 35 "**No Fable work is open**" / line 36 "Switch back to Fable for: W-TFX's approach" — W-TFX merged without a visible record of the plan judgement; **unverified**.

---

### 4. Unverified (could not confirm from git or the GitHub API)

1. **All 8 Mac punch-list items** — owner hardware tests, all unticked; cannot be run here (no Mac, no 500R8).
2. **U34b (stems)** — no PR found in the 300 most recently updated PRs; may be old/closed under another name.
3. **"N4 gate"** — no definition, checklist or PR; only the one PICKUP line.
4. **Android signing secrets / `ANDROID-CHECKLIST.md` result** — nothing in git; owner-only.
5. **H9's completeness** — the PR is WIP with 5 commits; whether the "WKWebView differences list" exists anywhere is unknown (its named notes file is missing from the PR).
6. **PC8 (#351) merge-readiness** — 2 commits, untouched since 27 Nov, no CI result read here.
7. **Whether #353/#364 are superseded** — both open against `beta` while `beta` HEAD is build 704 and #364 is "Build 705"; cannot tell from the API alone.

---

### Summary (one paragraph)

Of the brief's "next" list: **PC7 (#343), W-TFX (#345) and H8 (#350) are merged**; **H9 is open PR #386 (WIP)**; the **three small page items are open PR #351 (PC8)**, with `master.resetPeak` also missing on the native side; the **Mac punch list was added and is entirely untested**; the **H6 leftovers (bundle-read on UI thread, L-4/L-6/L-7/L-10) are not started**, the **Windows menus sweep is still non-blocking and still stalls**, and the **Mac sweep driver sits in #386**; **PC5 and the WEB-MARBLES web clamp are not started**. Since the brief was written, 38 PRs have merged into `native`/`beta`/`main` (36 in the table above, plus W-TFX #345 and H8 #350) — including WinMM MIDI (#384), H8 (#350), 11 review packages (#374–#383) and builds 686–704 — none of which it mentions.

---

## Part 3 — PR #388 review: real device callbacks, tuner ceiling, hint headroom

| | |
|---|---|
| Subject | PR #388 *"F4d: real device callbacks, tuner ceiling, hint headroom (Android live engine)"* |
| Head | `9b5f83cc` (branch `n2/f4d-callback-size`), base `native` `8183685c`, 2 commits (`f39eb3bc`, `9b5f83cc`) |
| State | open, not a draft, created 29 Nov 2026 16:13Z (GitHub REST `/pulls/388`) |
| Files read | `native/android/app/src/main/cpp/buf_tune.h` (new), `.../live_jni.cpp` (whole file at the head), `.../prof_live_callback.cpp`, `docs/port/SCREENOFF-NOTES.md`, the JS worklet's `p1` in `index.html` for comparison |
| Not built or run | no Android device / NDK here: everything below is static reading of the C++ and of AAudio's documented behaviour |

The PR is right about its diagnosis (miniaudio's intermediary buffer, `noFixedSizedCallback`, `cap - burst`, the floor judged with the callback actually seen) and the arithmetic in `buf_tune.h` is clean, small and host-tested. What follows are the places where the new state or the new numbers can still go wrong on a real stream.

### 1. `g_cbMax` is a read-modify-write on the audio thread, and it is zeroed from another thread — a re-route can leave the tuner judging with no callback size at all — MEDIUM-HIGH impact, CERTAIN (the race), MEDIUM (how often it bites)

**Where:** `live_jni.cpp:235` (callback), `live_jni.cpp:247` (`onDeviceNotification`), `live_jni.cpp:336` (`nativeStart`), `live_jni.cpp:403` (`nativeReopenStream`); used by `tuneLocked` at `live_jni.cpp:120` and `buf_tune.h:22-31`.

**What goes wrong.** The callback does:

```cpp
if ((int)frames > g_cbMax.load(std::memory_order_relaxed)) g_cbMax.store((int)frames, std::memory_order_relaxed);
```

That is a non-atomic read-modify-write. On its own it is harmless (one callback thread, and losing a beat only makes the maximum one callback late). It stops being harmless because commit `9b5f83cc` moved the zeroing *out* of `tuneLocked` and onto three other threads — and one of them, `onDeviceNotification`, runs on **miniaudio's notification thread during a re-route**, while a callback may still be in flight on the old stream:

* notice zeroes `g_cbMax`, the **old** stream's callback (a straggler) then raises it again with the **old** size → the tuner sizes the new stream's floor from the previous stream's callback size (too big: needless latency, or, if the new stream's callbacks are larger, too small);
* or the new stream's first callback raises it, and the notice that is still on its way zeroes it → `cbMax == 0` → `tuneFloor` loses the `2 * cbMax` term (`buf_tune.h:23`) → the buffer can end up smaller than two callbacks, which is precisely the xrun cause `buf_tune.h:5` says the floor exists to remove.

The `x < g_tune.lastX` and generation tests in `tuneLocked` know about a new stream; `g_cbMax` does not carry a generation with it.

**Fix.** Make the callback's update generation-tagged and atomic, e.g. one `std::atomic<int>` holding `(gen << 24) | frames` with a CAS loop, or `std::atomic<int> cbGen, cbMax` read together and ignored when `cbGen != g_tuneGen`. Zero it only in `nativeStart` / `nativeReopenStream` (both already do, `341` and `403`), not in the notification. Print the generation and `cbMax` together in the tune line so a mismatch is visible on the device.

### 2. `stuck` latches the ceiling on the first answer that is not a grow — one transient refusal turns the tuner off for the life of the stream — MEDIUM impact, MEDIUM confidence

**Where:** `live_jni.cpp:121-129` (`setTo`, `stuck`), `live_jni.cpp:118-119` (`ceil = min(ceil, stuck)`).

**What goes wrong.** `setTo` treats any positive answer that is not larger than the current size as "AAudio refused to go past this size on this stream" and stores `g_tune.stuck = b`; from then on `ceil` is clamped to `stuck` for the whole stream, `setTo` returns false every round and `g_tune.grows` stops counting. But `AAudioStream_setBufferSizeInFrames` also returns the size it kept (positive) when the request cannot be honoured *right now* — a stream that is starting, pausing, or being re-routed is exactly the state in which the tuner runs after a run of xruns, and a re-route is also when AAudio may hand out a different burst. One such answer permanently caps the buffer below the size that would have fixed the xruns, and nothing in the tune line shows it (`max` prints `ceil`, so the cap silently equals the current size).

Two smaller things in the same block: `stuck` stores `b` (the size we asked from) rather than `r` (the size AAudio says it kept, which may be smaller); and the latch is never cleared on a later successful grow, so a `stuck` from an early, tiny buffer stays even after the stream's burst changes.

**Fix.** Latch only when the refusal is structural: `r == b && b >= cap - burst` (the documented ceiling from `buf_tune.h:3-4`), or clear `stuck` after a few rounds / a second without xruns and let the next run of xruns try again. Store `r` rather than `b` when latching. Add `stuck` to the tune line.

### 3. `noFixedSizedCallback` puts no floor on the callback size, and the load / hint numbers no longer mean what the owner test assumes — MEDIUM impact, CERTAIN (the semantics changed)

**Where:** `live_jni.cpp:87-99` (`kForceCallback`, `noFixedSizedCallback`), `live_jni.cpp:220-238` (`dataCallback` load and hint), `docs/port/SCREENOFF-NOTES.md:154-158`.

**What goes wrong.** With `kForceCallback = false` and `noFixedSizedCallback = MA_TRUE`, `dataCallback` is called with **whatever AAudio chooses**: the burst on the MMAP low-latency path (the intended behaviour), but on the legacy path or on some devices a handful of frames, or — as the file's own comment records — the whole capacity. Three consequences:

* `frames == 0` makes `period == 0` (`live_jni.cpp:231`), `now = work / period` infinite, and `g_load`/`g_loadAvg` stay `inf` from then on (`now > prev` keeps the infinite value). `nativeTune` would print `load peak inf%`, and `nativeLoad` feeds the page.
* `frames` of a few samples (8, 16) divides the per-callback fixed cost — `rtlog_begin/end`, `hostFrameNow`, `audioBlockLive`, the engine's per-call setup, the two binder-free atomics in `hintCallback` — by 0.17-0.33 ms instead of 2 ms, so `g_load` reads in the hundreds of percent for a healthy stream, and the ADPF target becomes `frames/sr*50%` (83 µs at 8 frames), which no governor can meet: the session then asks for the maximum clock and the hint stops being a headroom control.
* The owner test at `SCREENOFF-NOTES.md:158` passes or fails on "avg load under ~50 %". With burst-sized callbacks that percentage is a different quantity from the one in the 84 % figure at line 154 (which was measured against a 1536-frame intermediary callback), and since the hint's target is now 50 % of the period, "load 50 %" now means "exactly at the ADPF target", not "half the budget". The test's pass line should be re-stated, otherwise a healthy Fold run can be read as a regression, or a real one as a pass.

**Fix.** Clamp the size at the top of `dataCallback`: `if (frames < 16) { memset(out, 0, 2*frames); return; }` (or render into a scratch and accumulate); guard `period > 0` before dividing; state in the tune line which period the percentage is against (`load peak X% of a Y ms callback`). Rewrite the owner test's pass line in `SCREENOFF-NOTES.md` in the same PR that changes the meaning.

### 4. The hint hand-off is sound, but a failed `updateTargetWorkDuration` is recorded as if it had worked — LOW-MEDIUM impact, HIGH confidence

**Where:** `live_jni.cpp:151` (`sessTarget`), `live_jni.cpp:187` (its store), `live_jni.cpp:201-212` (`hintCallback`).

The publish order is correct — `sessTarget.store(relaxed)` happens before `sess.exchange(acq_rel)` (`live_jni.cpp:186-187`), and the callback reads `sess` with `acquire` before `sessTarget` (`live_jni.cpp:208-209`), so the release/acquire pair does publish the target; nothing to fix there.

What is wrong is the update:

```cpp
if ((periodNs > 2 * g_hint.cbTarget || 2 * periodNs < g_hint.cbTarget) && g_hint.update) { g_hint.update(s, periodNs); g_hint.cbTarget = periodNs; }
```

`g_hint.update`'s return value is ignored and `cbTarget` is set to the new value unconditionally. If the binder call fails (a dead session, a service that went away), the callback now believes the session has the new target, and the 2x rule means it will **never** try again — the session keeps running with a target from a callback size that no longer exists, and the 50 % headroom silently becomes whatever it was. `hintPollLocked` cannot repair it either: it only acts when the callback tid changes.

**Fix.** `if (g_hint.update(s, periodNs) == 0) g_hint.cbTarget = periodNs;` — leave `cbTarget` alone on failure so the next callback retries; count the failure (there is already `fails`, but it is the report's).

### 5. A stale `sessTarget` can survive `hintCloseLocked`, and the 2x rule keeps it — LOW impact, LOW-MEDIUM confidence

**Where:** `live_jni.cpp:192-198` (`hintCloseLocked`), `live_jni.cpp:209`.

`hintCloseLocked` resets `sessTid`, `cbTid`, `periodNs`, `cbSess`, `cbTarget` — but not `sessTarget`. The next stream's first callback loads `sess` (a new session, created with a target taken from `g_hint.periodNs` at poll time, which is up to 500 ms old and is now 50 % of a *variable* callback size) and compares against `cbTarget = sessTarget`. With the old `!=` test any difference corrected the session on the first callback; with the 2x rule a 10 % or 50 % stale target is kept for the life of the session. That is a deliberate trade (a binder call per callback is worse), but it should be bounded: also update when the difference is more than, say, 25 %, and reset `sessTarget` in `hintCloseLocked` so a reused session pointer cannot inherit it.

### Checked and clean (Part 3)

* `buf_tune.h` arithmetic: `tuneCeil` (`cap - burst`, capacity of 2 bursts or less taken whole, never below `2*burst`), `tuneFloor` (two bursts, two of the largest callback, the start time, in whole bursts, clamped to the ceiling), `tuneGrow` (+25 %, at least one burst, clamped), `tuneHoldsTwo`. No overflow at 48 kHz / 80 ms; `burst > 0` is guaranteed by `tuneLocked`'s guard.
* The `setTo` "only a grow counts" fix is right: `g.aaSetBuf` returning the old size is no longer counted as a grow, so `grows` means what it says.
* `noFixedSizedCallback = MA_TRUE` is set in `applyCallbackSize`, which is the only place a device config is built (start and reopen both go through it); with `kForceCallback = true` the old 16 ms path is still intact.
* `dataCallback`'s order — engine work, `rtlog_end`, load figures, `g_cbMax`, then `hintCallback` — keeps the hint's own cost out of the load number, as the comment says.
* `nativeTune` prints the new fields (`max`, `largest`, `BUFFER UNDER 2 CALLBACKS`, `target %`) with `%.1f`/`%d` matching their types; the buffer is still 600 bytes and the string stays well inside it.
* No allocation, no lock and no JNI added to the callback: the only additions are two relaxed atomics and one integer build of the target.
* `prof_live_callback.cpp` changes are instrumentation only (`PROF_IDLE=1`); nothing in the audio path depends on them.

---

## Part 4 — `n2/f4d-peak`: keeping the METERS record on for the page's play

| | |
|---|---|
| Subject | branch `n2/f4d-peak`, head `6cc5e8f3` *"F4d: shell peak readout: keep the METERS record on for the page's play"* |
| Diff | 3 files, +12/-3: `BridgeTranslator.kt`, `LiveBridge.kt`, `BridgeTranslatorTest.kt` |
| State | no PR was fetched for this branch, so merge state is unverified |
| Files read | the diff, `live_jni.cpp:717` (`nativeMetersWant`) and `:732-737` (`nativeMetersSet`), `BridgeTranslator.kt:31-40` and `:200-230` (the `meters.set` translator), `MetersWant`/`MetersSet` call sites |

The intent is right: the status line's master peak reads the engine's METERS record, and the page's own `play` never switched it on (only the shell's `nativePlay` did), so the peak showed 0.00. The change routes every `meters.want` / `meters.set` and the page's `play` through `shellMetersHz`, which maps 0 to 10 Hz. That fixes the rate. It does not touch the other half of the record — the `kinds` mask — and that is where the peak actually comes from.

### 1. Forcing the rate to 10 Hz does not switch the master peak on: the `kinds` mask still decides — HIGH impact (the fix can still read 0.00), HIGH confidence

**Where:** `BridgeTranslator.kt:34-36` (`SHELL_METERS_HZ`, `shellMetersHz`), `LiveBridge.kt:131` (`MetersSet`), `BridgeTranslator.kt:40` (`MK_MASTERM = 8`), `BridgeTranslator.kt:225` (`if (mv) kinds = kinds or MK_MASTERM`).

**What goes wrong.** `nativeMetersSet(hz, kinds, fxTracks, chainsTracks)` replaces the whole meter spec (`live_jni.cpp:732-737` fills `thunder_live_meters_spec` from all four arguments). `shellMetersHz` rewrites only `hz`; the page's `kinds` goes through untouched. The master peak is `MK_MASTERM` (bit 3), and the translator adds that bit **only when the page's own spec asked for the master meter** (`mv` at `:225`). So for a page that turned meters off with `kinds = 0` — or that only ever asked for `fx`/`dyn` — the branch now calls `nativeMetersSet(10.0, 0, …)`: a 10 Hz record that still carries **no master peak**, and the status line keeps reading 0.00 while the audio thread pays for a record whose payload is empty. The same applies to `MetersWant`: `thunder_live_meters_want` changes the rate only (`live_jni.cpp:717`), so a page that asked for `fx` meters at 0 Hz now gets `fx` meters at 10 Hz and no master bit.

**Fix.** The shell needs its own bit, not a rate override: on the shell's own calls, merge `kinds or MK_MASTERM` (and `fxTracks` bit 32, the master's, as documented at `:64`) instead of passing the page's mask through; better still, when the page's spec is off, send a shell-only spec (`nativeMetersSet(SHELL_METERS_HZ, MK_MASTERM, 0, 0)`) rather than re-enabling the page's whole payload at 10 Hz.

### 2. `Play` resets a faster page rate to 10 Hz, and its result is the one bridge call nobody checks — MEDIUM impact, HIGH confidence

**Where:** `LiveBridge.kt:113`.

`is LiveCall.Play -> … else { LiveNative.nativeMetersWant(BridgeTranslator.SHELL_METERS_HZ); check(type, LiveNative.nativePlayEx(…)) }`

Two problems in one line:

* **It lowers the page's rate.** If the page asked for 30 Hz (`meters.want`), every `play` drops the record to 10 Hz and the page is never told; its meters and any dynamics display run at a third of the rate until the page happens to send another `want`/`set`. The shell only needs *some* record, so the rate should be `max(pageHz, SHELL_METERS_HZ)`, not the shell's value.
* **The return value is discarded**, alone among the bridge's native calls (everything else goes through `check`, which turns a failure into an `err` event). `nativeMetersWant` can return `-2` (no engine) or an `E_ARG`/`E_STATE`; on the `Play` path that failure is invisible, and it is called *before* `nativePlayEx`, so a page that is refused by audio focus never learns why its peak stays at 0.00.

**Fix.** Keep the page's rate in the bridge and send `max`; wrap with `check` (or at least log on failure).

### 3. The page's meters can no longer be turned off at all — the off switch is gone, and with it the screen-off saving F4d is about — MEDIUM impact, CERTAIN (by design; worth a decision)

**Where:** `BridgeTranslator.kt:35`; the new test `BridgeTranslatorTest.shellMetersNeverOff`.

`shellMetersHz(0.0) = 10.0` and `shellMetersHz(-1.0) = 10.0`, so `meters.want(0)` — documented in the PR's own comment as `0 = off` — and `meters.set(0, …)` both now mean "10 Hz". The test asserts exactly that (`assertEquals(10.0, BridgeTranslator.shellMetersHz(0.0))`), so the loss of the off state is locked in rather than noticed.

The consequence is small in isolation (10 master peaks a second) but not free, and it is the wrong shape for the stage this PR belongs to: `SCREENOFF-NOTES.md` is about the screen-off cost, and the one thing the page does to help — turn its meters off — no longer reaches the engine. If the page's last spec was a large one (8 tracks of `fx`/`dyn`/`chains`), `MetersWant(0) → 10` re-arms all of it at 10 Hz for as long as the app lives.

**Fix.** Separate the two ideas: the shell's own master peak (a shell spec, always on at 10 Hz) and the page's record (still allowed to be 0 = off). Then `MetersWant(0)` can keep the shell bit alive and drop everything else, and the F4d screen-off saving survives.

### 4. The test covers the helper, not the wiring — LOW (test gap)

`shellMetersNeverOff` pins `shellMetersHz` (0, -1, 30). It cannot see finding 1 (a `kinds` mask without `MK_MASTERM`), finding 2 (the `Play` path lowering a 30 Hz rate) or finding 3 (what "off" now does to a large spec). A translator-level test that builds a `meters.set` call and asserts the emitted `kinds` includes `MK_MASTERM`, and one that plays after a `meters.want(30)` and asserts the want is not lowered, would catch all three.

### Checked and clean (Part 4)

* `shellMetersHz` is `Double` in, `Double` out and is used for both `MetersWant` and `MetersSet`, so the two paths cannot disagree about the rate.
* `Play` sets the rate only when audio focus was granted (`beforePlay()` first), so a refused play does not change the meter state.
* `nativeMetersSet`'s `chains_hz = 0` (the core's 16 a second) is untouched by the branch; the `shellMetersHz` change does not disturb the chains rate.
* Nothing here runs on the audio thread: both calls are `eng->call` marshalled onto the engine, and the peak itself is read from the existing record.

---

## Part 5 — why a track with a Cab or a modular slot never meets the 1 s silence sleep in `FxHost::process`

**Where:** `native/core/src/fx/fxhost.cpp` (`p1`: the sleep test at 372-373, the per-slot nap at 318-325, the `idle_` update at 422, `clockedNeed` at 347-357, the slot dispatch at 404), `native/core/src/fx/fxhost.h:217/271`, `native/core/src/fx/fxsong.cpp:159-175` (`modRun`), `dsp/tfx/aw_Cabs.cc`, `native/core/src/modfx/mod_misc.cpp:284-294`, and the JS original in `index.html` (`p1` 21386-21423, `idle` 21488) for comparison.

### The rule, exactly

```cpp
const int ck = clockedNeed();                                  // fxhost.cpp:372
if ((rest && t0 - restAt_ >= 10) ||
    (ip < 1e-7 && (double)idle_ >= sr_ && (ck == 0 || …)))     // 373: the 1 s sleep
  { … asleep_ = true; return true; }
…
idle_ = ip < 1e-7 && op < 1e-6 ? idle_ + n : 0;                // 422
```

`ip` is the peak of the **block's input** (369-370, the `oL`/`oR` handed in), `op` is the peak of the **whole node's output after every slot** (421-422). So the node sleeps only when

1. the input has been below -140 dBFS, **and**
2. `idle_` has run for a full second **without a single block** whose output peak reached 1e-6 (-120 dBFS), **and**
3. `ck == 0` — nothing tempo-locked is on.

`idle_` is reset, not just paused: one block out of 750 in that second with `op >= 1e-6` restarts the count (`idle_ = … : 0`). A steady floor of -119 dBFS therefore keeps the node awake **forever**, which is exactly what the "stopped engine costs 6 %" figure in `SCREENOFF-NOTES.md:154` is made of.

### Why Cabs and modular slots cannot satisfy it

`clockedNeed` is not the reason: it only counts slots 93-95, 100-102 and a clocked pump (`fxhost.cpp:350-352`, `fxhost.h` `fx_is_clocked`), and neither the Cab (tfx id 32) nor a `mod:` slot (`kModT0` 300+) is in that set — for those hosts `ck == 0`, the easy branch. The blocker is the **output gate**.

* **The Cab is Airwindows Cabs, and Airwindows effects never hand back digital silence.** `dsp/tfx/aw_Cabs.cc` is a six-line wrapper — `plug.processReplacing(io, io, n)` on the same buffers (`aw_Cabs.cc:7-11`). Airwindows' process loop replaces any input below ~1.18e-23 with its `fpd` dither (order 1e-17) and keeps filter/`room` state, so on silence the block comes back *not zero*. The gate is only -120 dBFS, and any steady floor above it holds `idle_` at 0. (The Airwindows source itself is not in this repository — `dsp/tfx/build.sh:9-13` clones it at build time — so the exact floor cannot be read here; it must be *measured*, see below.)
* **The same is structural for the modular slots that generate rather than process.** `mod_misc.cpp:284-294` implements the `dg` (degrade) module, which adds its own noise (`lv = nn*nn*0.25`, `qnoise` default 0.15) whatever the input is; `blip`/bytebeat/chaos and the CV sources do the same by nature, and the reverb family with feedback at or near 1 (spring, BBD) is named by the JS itself as an effect "that never falls silent by itself" (`index.html:21401`, the muted-rest comment). `modRun` (`fxsong.cpp:159-175`) copies the module's output straight back over `Lb_`/`Rb_`, so whatever the module writes is the node's output peak.
* **The per-slot nap cannot save the node, because it is a different, much smaller gate.** `slotNap` only advances `s.zq` when the slot's own output is below **1e-9** and sleeps the slot after **30 s** (`fxhost.cpp:324-325`); the node needs **1e-6** and **1 s**. The slot gate is the stricter one, so a Cab whose floor sits between 1e-9 and 1e-6 *would* nap after 30 s and *would* let the node sleep at 1 s — which is why the 30 s figure is a red herring for this question and the interesting band is "anything at or above 1e-6".
* **Some slots are exempt from napping by design**: `s.nn` slots (vinyl, p-crush) run unconditionally (`fxhost.cpp:319`) and so do the JS cores 99 (Degrade) and 103 (Vintage sampler) — the comment at `fxhost.cpp:404` says they "make their own noise". A host holding one of these can never reach `op < 1e-6` at all.
* The JS is identical (`index.html` 21386-21423, `idle` 21488), so this is **not a port regression** — it is a rule that assumes every effect's output decays to zero, which is true for the Airwindows reverbs and false for a dither-plus-state effect and for anything that generates.

### The missing flag

Both tables already carry the information that would fix this and neither is read:

* the page's FX table has `tail: true` on the tail effects (`index.html:4708`, `4640`) — no reader in `native/core/src/fx`;
* `ModDef` has a `tail` member and `kModDefs` sets it per module (`modfxtable.inc:5`, `259-290`) — again no reader (`git grep tail` in `native/core/src/fx` finds only comments and the unrelated `tailD` in `u17cores.cpp:183`).

So the native host has no way to say "this slot may never fall silent, ignore it" or "this slot's tail is done, ignore it".

### Fixes, in the order I would try them

1. **Judge the node by its input plus the slots' own verdict, not by the summed output.** `slotNap` already computes, per slot, whether the slot is silent (`s.zz`/`s.zq`); let `p1` sleep when `ip < 1e-7` and every slot is either napping or has reported "silent" for this block. One noisy slot then cannot pin the node, and the master peak of the effect stays free to be whatever it is.
2. **Or make the gate per-slot rather than node-wide**: accumulate `idle_` from the peaks *before* the first generating slot, and treat `s.nn` / core 99 / core 103 as always-silent for this purpose (they are already always-running, so their output is by definition not evidence that the song is playing).
3. **Or wire the `tail` flags that already exist**: a `tail` slot (Cab, spring, plate, convolve…) lets the node sleep after 1 s of input silence; a non-tail generating slot excludes itself from the gate. That is a two-line change to `clockedNeed`-style code plus a field in `Slot`, and it matches what the JS intended.
4. Independently of the fix: **measure the floor**. On a device, log `ip`, `op` and each slot's output peak for a stopped song with a Cab alone and with one modular effect at a time (the existing `PROF_IDLE` hook in `prof_live_callback.cpp` is the place). That tells you which effects are above 1e-6, which are between 1e-9 and 1e-6 (nap-only), and which are truly zero — the three cases need different answers, and the JS reference makes the same measurement cheap on the web build (`index.html` p1 has the same `ip`/`op`).

### Confidence

* The rule, the `ck` set, the 1e-6/1e-9/30 s mismatch and the absent `tail` readers: **established from the code**.
* That the Cab's floor is above 1e-6: **probable, not verified here** — Airwindows' dither is ~1e-17 by itself; a Cab output above -120 dBFS needs its filter/`room` state or a `setParameter`-driven offset to hold a DC/noise floor, and the Airwindows source is not in the tree. Measure before fixing.
* That at least one class of modular slot is above 1e-6 (degrade noise, bytebeat/blip generators, feedback-1 reverbs): **established for `dg`** (`mod_misc.cpp:284-294`: the noise term is independent of the input), **probable** for the rest.

---

## Appendix A — provenance (Parts 1-2)

| Item | Value |
|---|---|
| Part 1 subject | PR #384 squash commit `e9869d9f6abefbfa2d5924af5509c0e94071a3f5`; PR head `b610b938` (`n4/winmm-midi`); notes `docs/port/WINMM-NOTES.md` at that commit |
| Part 1 files read | `native/desktop/shared/{midi_winmm.cpp, midi_slots.h, midi_backend.h, midi_manager.cpp/.h, midi_rx.h, midi_registry.cpp/.h, host_clock.h, win_midi_shim.h, win_compat/sched.h, posix_shim.h}`, `native/desktop/win/main_win.cpp`, `native/desktop/CMakeLists.txt`, `native/android/app/src/main/cpp/midi_out.{h,cpp}`, the PR's tests, `.github/workflows/native-desktop.yml` |
| Part 2 subject | `docs/port/PICKUP.md` at `51ef1340` (26 Nov 21:40), compared with `native` HEAD `8183685c` |
| Part 2 evidence | GitHub REST `/pulls?state=open`, `/pulls?state=closed&sort=updated` (titles, bases, `merged_at`, file lists) and `/pulls/{343,351,386,350,345,344}`; `beta:HANDOVER.md` lines 1067–1075; `H6-NOTES.md` lines 79/95/102; `native-desktop.yml` sweep step; `native/core/third_party/prepare.sh` Marbles clamp |
| Audit date | 29 Nov 2026 |

Parts 1 and 2 were written as separate files first (`winmm-review.md`, `pickup-audit.md`) and concatenated here with a shared header, heading levels shifted down one so the whole report has a single title. Parts 3-5 were added on 29 Nov 2026 evening from the same read-only pass: the PR reviews are static (nothing built or run) and each finding carries its own confidence line.

---

## Appendix B — provenance (Parts 3-5)

| Item | Value |
|---|---|
| Part 3 subject | PR #388 head `9b5f83cc` (`n2/f4d-callback-size`), base `native` `8183685c`; commits `f39eb3bc` and `9b5f83cc` |
| Part 3 evidence | GitHub REST `/pulls/388` (state open, not draft, created 2026-11-29T16:13Z); `git diff 8183685c…9b5f83cc` for `buf_tune.h` and `live_jni.cpp`; full `live_jni.cpp` at the head (JNI entry points, `dataCallback`, `hintCallback`, `hintPollLocked`, `hintCloseLocked`, `tuneLocked`, `nativeTune`); `docs/port/SCREENOFF-NOTES.md:137,154,158`; the JS `p1` in `index.html:21386-21423` and `21488` |
| Part 4 subject | branch `n2/f4d-peak`, head `6cc5e8f3`; 3 files, +12/-3; no PR fetched, merge state unverified |
| Part 4 evidence | the branch diff; `live_jni.cpp:717` (`nativeMetersWant`) and `:732-737` (`nativeMetersSet`) on that branch; `BridgeTranslator.kt:31-40` and the `meters.set` translator around `:200-230`; the new `BridgeTranslatorTest.shellMetersNeverOff` |
| Part 5 subject | `FxHost::process`/`p1` and the slot tables at `refs/tmp/pr388` (identical in `native` HEAD for the files involved) |
| Part 5 evidence | `native/core/src/fx/fxhost.cpp` (347-357 `clockedNeed`, 372-373 the sleep test, 318-325 `slotNap`, 404 the dispatch, 421-422 `idle_`), `fxhost.h:217/271`, `fxsong.cpp:159-175`, `modfxtable.inc:5,259-290`, `modfx/mod_misc.cpp:284-294`, `dsp/tfx/aw_Cabs.cc`, `dsp/tfx/build.sh:9-13`, `index.html:4586,4708,21401` |
| Not done | nothing built, run, profiled or measured: no Android device, NDK, MIDI or Mac hardware in this workspace. Parts 3-5 are static reads; every claim that a runtime value crosses a threshold is marked probable and comes with the measurement that would settle it |
