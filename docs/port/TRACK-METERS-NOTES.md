# Track and master meters on the native engine (build 722): notes

Facts (checked 1 Dec against `beta` 2ae882e and `native` e6faf76):

- **The core posts it.** `native/core/include/thunder/live.h:609-614`: `THUNDER_LIVE_EV_METERS` (4), 304 bytes, `float a[70]`, "slots 0 .. 31 tracks, 32 the preview bus, 33 master L, 34 master R: [2s] peak, [2s + 1] rms" (linear; track = mono downmix (L+R)/2 over the last 512 samples, master channel over 1024: `native/core/src/meter/meter.h:14-31`, the analysers' own windows). Only with `F_METERS` and METERS switched on by `thunder_live_meters_want(hz)` / `thunder_live_meters_set` (live.h:753-761; `live_host.cpp:1002, 1136`: `metersOn_` is false until asked; fed in the quantum at `live_host.cpp:1444`). Rate <= 30.
- **Android shell turns it on at each PLAY, 30 Hz (the core maximum; was 10, changed after review):** `native/android/app/src/main/cpp/live_jni.cpp:608` (`thunder_live_meters_want(L, 30.0)`), flags include `F_METERS` (`live_engine.cpp:60`).
- **Android forwards it:** `live_events.cpp:50-54`: `{"t":"meters","seq":N,"at":frame,"a":[70 floats]}` (a non-critical record: a full queue drops it first). Test `native/tests/test_android_live_engine.cpp:247` sees a `meters` event in the drained queue.
- **Desktop shells share that JSON** (`live_events.cpp` and `live_engine.cpp` are compiled in place, `native/desktop/CMakeLists.txt:27`) **but did NOT switch METERS on**: `desktop/shared/live_host.cpp` `LiveHost::play` had no `meters_want`; the only callers are the page's `meters.want` (`bridge_session.cpp:192-196`), which the client sends only when an FX / chains / master panel or notes want something (`thunder-core-client.js` `mtrFlush`: "nothing was ever asked and nothing is wanted: the shell's own hello state stands"). So on the Mac a run had no `meters` records at all. Fixed on `native` (branch `n1/track-meters-shell`): `LiveHost::play` calls `thunder_live_meters_want(L, 30.0)` as Android does; `test_desktop_live_host` now checks a `meters` event appears after PLAY.
- **`meters.want` page side:** every `meters.want` the client sends carries `rate: 30` (`METER_RATE`, was 10), also under METERS OFF (only the lists go empty), so the rate stays on once asked. `meters.want` does not gate the 70-float record by track: all 35 slots are always in it.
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

## Rate and cost (30 Hz, after review)

- **`meters.want`'s rate is not ignored:** Android `BridgeTranslator.kt` MetersWant -> `LiveBridge.kt:136` `nativeMetersWant(c.hz)` -> `live_jni.cpp:849` `thunder_live_meters_want(L, hz)`; MetersSet carries it as `spec.rate_hz` (`LiveBridge.kt:137`); desktop `bridge_session.cpp:192-196` the same. Both clamp to 30. So the page's rate must be 30 or a panel's `meters.want` would drop the shell back: `METER_RATE = 30`.
- **Bytes:** a record is about 70 x ~8 characters + 40, roughly 0.6 KB of JSON, so about 17-18 KB/s at 30 Hz through the bridge (about 6 KB/s at 10 Hz).
- **Audio thread:** the JSON is built by the poller thread (`live_engine.cpp:452` `pollLoop` -> `thunder_live_poll`, then `live_events.cpp:50-54`), not in the audio callback; the core only copies a fixed 304-byte record into its ring (`live_host.cpp:1444`, test `live_chlvl_alloc` / `live_masterm_alloc` cover no allocation). The event queue drops the oldest non-critical entry when full (`live_events.h:27`).
- **Page:** a record is stored on arrival (`metersNativeIn`) and consumed only inside `draw()`'s existing 33 ms scan gate (`mt - mScanT >= 33`), once (`nmN !== nmU`), so at most one record per scan, about 30 a second; a newer record replaces an unconsumed older one (its peak is lost).

## Open item (core, NOT built)

- The record's peak is the last 512 samples only (the analyser window). A running peak since the previous post (as CHLVL has) would catch every hit between records. Worth doing in the core later.

## Notes for the lead

- Each record is a ~10 ms window: at 30 Hz a hit between windows can still be missed (see the open item above).
- If `rt` (the page's audio graph) is null in native mode nothing is painted: `rt` is built by `rtInit` on the first touch (`index.html` ~25171), so in practice it exists; not verified on the device.
- Not verified: anything on a device.
