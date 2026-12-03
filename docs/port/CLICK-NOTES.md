# CLICK-NOTES: the metronome click rendered by the native core (PADFLASH-DESIGN section 4, item C)

2 Dec 2026. Branch `n1/native-click` (native), page half `beta-native-click` (build 724). For the lead's top-model review: the audio-thread part is `native/core/src/live/metro_click.h` (whole file) and the 7 hook lines in `live_host.cpp`.

## What section 4 decided, and what was built
Core-rendered click, a new control `thunder_live_metro(L, spec)` (replacement state, `LiveCmdType::Metro`), page message `metro`. Built as written, with these choices where the design left room:

| Thing | Built |
|---|---|
| Control | `thunder_live_metro_spec {size, mode 0/1, float level 0..1, accent_every 0..64}`; `THUNDER_LIVE_CAP_METRO 0x2000`; needs no song and no F_METERS. E_ARG: NULL, bad size, mode > 1, level NaN / outside 0..1, accent_every > 64. |
| Message (both shells) | `{t:"metro", on: bool or 0/1, lvl: 0..1, every?: 4}` (lvl missing: refused; lvl and every clamped). Reply: none (like `pdc.set`: an error event on failure). `hello.caps.metro` (both shells). |
| Beat grid | `SEV_BEAT` (t, v) in `stepLoop`, BEFORE `dispatch`. Beats between two consecutive beat events lie on the straight line the Seq itself used to make `v` (exact: v advances with the tempo that holds over the step), so no bpm is read; a step that sits on a beat (|v - n| < 1e-6) clicks at its own time. The count starts at 0 at every PLAY (`tryStartPlay`) and every STOP, as the page's `met.next = 0`, runs while the click is off, and re-anchors if v goes backwards (a snapshot take-over). |
| Accent | beat n with `n % accent_every == 0` (the page: `met.next % 4`), counted from PLAY, not from a bar line. |
| Voice | `metro_click.h`: triangle (band-limited: odd sines below Nyquist, the page's PeriodicWave), 1568 Hz accent / 1046 Hz, gain 0 -> level x (0.55 accent / 0.35) over 2 ms linear, then exponential to 0.0001 at 60 ms; same on L and R; 2 voices (oldest stolen), 16 pending (a full list drops, counted). Sample 0 of a click is silent (the gain starts at 0): the first non-zero sample is the beat's frame + 1. |
| Beat frame | `llround(t * sr)` (the same rule as the ROWS / NOTES records). |
| Mix-in point | `LiveHost::render`, after `mix_->render` (master chain, safety limiter) AND after `meters_feed`: not compressed, not PDC-delayed, not in the meters, not in the test tap, not in an offline render (the SongRenderer never sees it). |
| Off | `busy()` false (off, nothing pending, no voice): `render()` is not called, the output is untouched. This is the open choice taken "so the core's output is bit-identical when the click is off". |
| Stop / hold | STOP drops what waits (a click already sounding finishes its 60 ms: no cut, no pop); EXACT STOP (HELD) drops clicks at or after the edge frame. |

## Tests (all in `native/tests`, ctest)
- `live_metro` (23 checks): API validation and the cap bit; **off is bit-identical** (ELECTRO 8 s: never called, mode 0 sent first, on then off after the 60 ms tail: the same samples; the chunks before the switch-on equal too); **on**: output(on) - output(never) is exactly the click: each of the 17 beats in the run starts one sample after its beat frame (beat frames from the F_DUMP_STEPS SEV_BEAT events, interpolated as above, tolerance 1 frame because the dump rounds t to 1e-6), the waveform equals an independent reference (plain sine sum, level, 1568 / 1046 Hz, envelope) to 2e-5, the accent is on beats 0, 4, 8.. (variant 2: level 0.5, no accent), and every sample outside the clicks' 60 ms is bit-equal to the off run (the click goes in after the chain); on at a later chunk gives the same samples as a run that was on from the start (the count runs while off); after a STOP no click starts.
- `live_metro_alloc`: 0 allocator calls inside `process()` over ~7000 quanta with the click on, re-sent, off, on, stop, play (Linux glibc; skipped elsewhere, exit 77).
- Shell tests: `test_translator.cpp` (`metro`), `test_session.cpp` (hello caps), `BridgeTranslatorTest.kt`.
- Existing parity / render tests (live_*, desktop_*) run unchanged; see the PR for the numbers.
- Page: `tests/native-client-metro.test.js` (page PR).

## GUESS and not verified
1. **GUESS: level scale.** The page's click goes through `master` (the output gain, `aset.vol / 100`) as well as `recS.lvl`; the native click uses level x 0.55 / 0.35 only. If the native shells apply an output volume the page's setting is not forwarded (not looked for). Compare loudness against a kick on the Fold.
2. **GUESS: latency.** The click is on the beat's own engine frame, not delayed by `latencyFrames()` (the master chain's look-ahead plus PDC), as the design says ("not delayed by the PDC"). With mastering / the safety limiter / pump effects that report latency the song is heard that much AFTER the click (the web path has the same offset with `moFxLat()`). With the default song it is a few ms at most. A one-line change if the owner hears it early: add `latencyFrames()` to the frame in `place()`. **DONE 2 Dec (owner on 1113: the click is always a little early, ELECTRO):** `stepLoop` adds `latencyFrames() / sr` to each SEV_BEAT's time before `click_.beat()` and to the EXACT STOP cut, so the click is heard with the song. Differs from the web click (which is not delayed by `moFxLat()`).
3. **GUESS: the tail after the 60 ms** (the page holds gain 0.0001 until 80 ms; not rendered, -80 dB).
4. **GUESS: stop** lets a sounding click decay (the page cuts it with `metStop`).
5. Count-in not built (design: a later extension). A native PLAY with REC and a count-in bar still takes the page's fall-back rule (`blocked()`), unchanged.
6. The click is added after the safety limiter, so a full-scale mix plus a click can exceed 1.0 (the page has the same sum at the destination).
7. Not run: the Kotlin / JNI / CMake Android build and the Kotlin unit test (no Android SDK here: CI), the desktop shell on a real device, any listening test on the Fold or the Mac. Nothing was heard.
8. Songs whose step is longer than a beat (lpb < 1) would make several beats fall inside one step interval: handled by the interval loop (up to 16 pending), but not exercised by a test.
