# Track and master meters on the native engine (build 722): notes

Facts (checked 1 Dec against `beta` 2ae882e and `native` e6faf76):

- **The core posts it.** `native/core/include/thunder/live.h:609-614`: `THUNDER_LIVE_EV_METERS` (4), 304 bytes, `float a[70]`, "slots 0 .. 31 tracks, 32 the preview bus, 33 master L, 34 master R: [2s] peak, [2s + 1] rms" (linear; track = mono downmix (L+R)/2 over the last 512 samples, master channel over 1024: `native/core/src/meter/meter.h:14-31`, the analysers' own windows). Only with `F_METERS` and METERS switched on by `thunder_live_meters_want(hz)` / `thunder_live_meters_set` (live.h:753-761; `live_host.cpp:1002, 1136`: `metersOn_` is false until asked; fed in the quantum at `live_host.cpp:1444`). Rate <= 30.
- **Android shell turns it on at each PLAY, 10 Hz:** `native/android/app/src/main/cpp/live_jni.cpp:608` (`thunder_live_meters_want(L, 10.0)`), flags include `F_METERS` (`live_engine.cpp:60`).
- **Android forwards it:** `live_events.cpp:50-54`: `{"t":"meters","seq":N,"at":frame,"a":[70 floats]}` (a non-critical record: a full queue drops it first). Test `native/tests/test_android_live_engine.cpp:247` sees a `meters` event in the drained queue.
- **Desktop shells share that JSON** (`live_events.cpp` and `live_engine.cpp` are compiled in place, `native/desktop/CMakeLists.txt:27`) **but did NOT switch METERS on**: `desktop/shared/live_host.cpp` `LiveHost::play` had no `meters_want`; the only callers are the page's `meters.want` (`bridge_session.cpp:192-196`), which the client sends only when an FX / chains / master panel or notes want something (`thunder-core-client.js` `mtrFlush`: "nothing was ever asked and nothing is wanted: the shell's own hello state stands"). So on the Mac a run had no `meters` records at all. Fixed on `native` (branch `n1/track-meters-shell`): `LiveHost::play` calls `thunder_live_meters_want(L, 10.0)` as Android does; `test_desktop_live_host` now checks a `meters` event appears after PLAY.
- **`meters.want` page side:** every `meters.want` the client sends carries `rate: 10` (`METER_RATE`), also under METERS OFF (only the lists go empty), so the rate stays on once asked. `meters.want` does not gate the 70-float record by track: all 35 slots are always in it.
- **The page had no handler:** `thunder-core-client.js` listed no `meters` event (confirmed). Added `on('meters', onMeters)` (not behind `caps.meters2`; only while `playSent`), which checks all 70 numbers and calls `host.metersIn(array)`.
- **Page (`index.html`):** `metersNativeIn` stamps the record; `ncMeters()` = `NCON() && tp.nc` (the test `mstM()` uses). In `draw()`'s meter block the per-track peak `p` is `a[2t]` and the master peak is `a[66 + 2s]` instead of the analysers' reads, **once per record** (the analyser read is the equivalent of one `p`), then the existing decay (0.86 per 8.3 ms), 1.5 s hold, floors 0.002 / 0.0002, `lvA`, `mlA`, `mDirty` and painting run unchanged. A record older than 600 ms is not used (the levels fall to 0). `meterHold()` still skips the tracks (the master is read, as before). With the native engine off the code path is the analysers as before.

## Meters still empty on the native engine (not built: gaps G6 / G7)

- Mixer **TRIM** input light (`b.ipk`; reads the analyser after TRIM: the record has no input side).
- **Deck strip** meter (bottom panel; two analysers; the record has mono per track and no L / R).
- **Header meter (HM)** top bar (own analysers on the master; its CLIP latch).
- **Spectrum / scope** (`specAnalyser`, Deck scope, master window spectrum, `idleQuiet`, PB level report `pbLevel` / `pbLvRead` in the playback report read `rt.man`: silent).
- **Drum-kit / pad meters** and the record-into-pad meter are unrelated to the song and unchanged.
- FX bar slot meters and chains / master-panel meters already have their own records (`fx.lvl`, `ch.lvl`, `master.lvl`, caps.meters2) and are not touched.
- Preview-bus slot 32 is not shown anywhere.

## Notes for the lead

- 10 Hz with a 10 ms window per record: a track's bar steps once per 100 ms and falls between records with the page's fast decay (0.86 per 8.3 ms: about 16% left after 100 ms), so it will look pulsing, not smooth like the analysers. Asking for 30 Hz (`METER_RATE`, Android `live_jni.cpp:608`) would smooth it; not done (out of scope: rate is the design's 10 Hz).
- If `rt` (the page's audio graph) is null in native mode nothing is painted: `rt` is built by `rtInit` on the first touch (`index.html` ~25171), so in practice it exists; not verified on the device.
- Not verified: anything on a device.
