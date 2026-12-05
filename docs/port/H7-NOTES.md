# H7 (Mac first): desktop audio and MIDI in the native shell

Branch `n4/h7-mac-audio-midi`, PR into `native`. Windows (WASAPI, WinMM or WinRT MIDI) comes after the effects-library unit; its shell still compiles (`TPD_NO_MIDI`, the MIDI interfaces stay, miniaudio enumeration is neutral).

## Status

- Platform-neutral logic and the host tests: done, 12 desktop tests green on Linux (`ctest -R desktop_`).
- CoreAudio device code (`audio_miniaudio.cpp`, `#if __APPLE__` parts) and CoreMIDI (`midi_coremidi.cpp`): written, compiled only by the macOS CI job. NOT run on hardware.
- Page side: not done (no page client exists on `native`). The protocol below is what the page calls.
- Hardware gates still open (owner): A5 30 minutes at 128 and 256 frames, MIDI loopback jitter on CoreMIDI, the 28-input capture on the Cranborne 500R8, mic permission prompt, unplug tests.

## Design

One clock: `tpd::hostNowNs()` (`shared/host_clock.h`, `CLOCK_UPTIME_RAW` on Apple = mach absolute time without sleep, `steady_clock` elsewhere). Audio wall time, MIDI send times, the clock map and MIDI-in stamps are all on it.

Files (`native/desktop/shared/` unless noted):

| file | what |
|---|---|
| `audio_devices.{h,cpp}` | `AudioDevice` rows (`out:<hex>` / `in:<hex>` of the raw `ma_device_id`), merge of the in and out sides of one interface, `dev.list` JSON, `dev.open` validation, `AudioSettingsStore` (`audio.json`, atomic write) |
| `audio_miniaudio.cpp` | miniaudio on CoreAudio: enumerator, `MaOut` (device, rate, buffer, hardware latency from CoreAudio, stop/reroute notifications), `MaIn` (every channel of an input) |
| `input_ring.h`, `input_capture.{h,cpp}` | capture callback does a ring push only; a drain thread makes meters (about 15 Hz), appends armed channels to the take, fills gaps with silence, counts drops; 1 GiB cap per take |
| `midi_registry.{h,cpp}` | C++ port of `MidiModel.kt`: ids `n:<name>` (` #2` for twins, 95 bytes), tokens that are never reused, the `midi.ports` JSON |
| `midi_rx.h` | lock-free SPSC byte ring for MIDI in |
| `midi_backend.h`, `midi_coremidi.cpp` | the OS interface and the CoreMIDI implementation |
| `midi_manager.{h,cpp}` | `MidiManager`: wires `tpa::MidiHost` (the Android plain-C++ pieces, compiled in place, core untouched) to the backend, the live host and the bridge |
| `live_host.{h,cpp}` | `AudioConfig`, `MidiService` / `MidiControl` hooks, fall-back to the default output, A5 logger (`rtlog.h`) around the audio callback |
| `bridge_session.cpp`, `bridge_translator.cpp` | the new messages, the device watcher |
| `shell_core.cpp` | builds the settings store, capture, MIDI manager; the A5 log thread |

Order of an engine rebuild (page sees it in this order): `{t:'engine',up:false}`, then `{t:'engine',up:true,sr}`, then `{t:'dev',kind:'reopened'}`. A device that vanished: `dev lost`, `device stopped`, engine down, engine up, `dev reopened`.

Teardown order (`LiveHost::teardownLocked`): stop and transport(false) so the core queues its MIDI Stop, close the output (audio callback has ended), `engineStopping`, stop the host threads, free the output object, `engineDetached` (joins the MIDI sender, which flushes the Stop), destroy the engine.

## Protocol additions (CORE-BRIDGE v1, additive)

Down (all asks carry `id`):
- `dev.list` -> `{ok, devices:[{id,inId,outId,name,backend,inputs,outputs,ins,outs,rates,isDefaultIn,isDefaultOut,exclusive}], out, in, audio:{open,name,id,sr,buf,latOut,latHw,exclusive,shared,why?}, input:{...}}` (`exclusive` per device and the `audio` fields: see N4 below)
- `dev.open {out?, in?, sr?, buf?, exclusive?}` -> `{ok, rebuilt, fellBack, requested, exclusive, shared, why?, audio, input, inError?}`. `sr` 0 or 8000..384000, `buf` 0 or 16..8192; 0 = the device's own. The same config again is a no-op (no rebuild). `buf` 0 never resizes the interface's buffer: the device's current CoreAudio size is used. The choice is saved to `audio.json`.
- `rec.arm {ins:[ch...]}`, `rec.start`, `rec.stop` -> `{take, frames, sr, nch}`; `take {take, ch?, off?, n?}` -> reply `{ok, sr, nch, frames, hostNs0, latencyFrames}` plus `take.chunk {rid, c, off, b}` events (float32 base64, 64 MiB per call); `take.free {take}`.
- `rt.reset`, `rt.snapshot` -> the A5 logger's fields (`sr`, `calls`, drift, worst callback, overruns).
- `midi.cfg` is applied by `MidiManager` (still refused in a shell with no MIDI).
Up:
- `hello.caps`: `midi`, `inputs`, `devices`, `rt` are true when the shell really has them; hello also carries the `audio` and `input` bodies.
- `{t:'dev',kind:'changed',devices:[...]}` (list changed), `kind:'lost'` (`which:'out'|'in'`, `id`, `fellBack?`), `kind:'reopened'`, `kind:'changed',wantedBack:'out'` (the wanted device is back; nothing is switched).
- `{t:'rec',pk,frames,rec,full,dropped}` about 15 Hz while armed; `{t:'rec.done',take,partial:true,why,...}` when the input vanishes mid-take.
- `{t:'midi.ports',devs,ins,ports,late,sent}` on change and every 3 s; `{t:'midi.in', ...}` (the Android shape: `f` host frame, `wall` ns, `port` token, message).

## N4: WASAPI exclusive and the Windows output latency

Message fields (all additive; a page that never sends or reads them behaves as before):
- `dev.open {exclusive: true|false}`, optional, default false; anything else than a boolean is refused (`ok:false`). It is part of the config: the same config again is a no-op, a change of `exclusive` rebuilds the output. Saved in `audio.json` (`exclusive`; a file without it reads as false) and reopened at start.
- `dev.list` devices carry `exclusive: bool`: exclusive mode is possible for this device. Windows WASAPI devices: true. CoreAudio and the null device: false. The page may show the option only where it is true.
- The `audio` body (hello, `dev.list`, `dev.open`, `dev` reopen replies) carries `exclusive` (what RUNS), `shared` (true only when exclusive was ASKED FOR and is not what runs) and `why` (present exactly when `shared` is true). `dev.open` mirrors `exclusive`, `shared`, `why` at the top level of its reply. Never silent: an exclusive open that fails (device in use by another app, format refused, no exclusive support on this platform) retries in shared mode and the reply says `shared:true, why:"exclusive mode did not open (<miniaudio error>): the device is running in shared mode"`. On the Mac `exclusive` is always false; asking gives `shared:true, why:"exclusive mode exists only for WASAPI on Windows (CoreAudio has no such mode)"`. If even the shared open fails, the usual `ok:false` error carries both reasons.
- `audio.latHw`: the device's own delay inside `latOut` (see below), 0 when unknown.

Code: `AudioConfig::exclusive`; `openMaybeExclusive` (audio_devices.{h,cpp}: pure logic, tested on Linux, also used by the test output so the session test goes through the same fall-back rule); `MaOut::open` sets `ma_share_mode_exclusive` on `cfg.playback.shareMode` for the first attempt. The device fallback of `LiveHost::start` (saved id gone: the system default) keeps `exclusive` as asked.

Windows `latOut` (`AudioOut::latencyFrames`, was only the period x periods): computed on the control thread in `open()` and again after `start()` (WASAPI's figures are settled once the stream runs), stored in atomics. It is, in the engine's frames,
`max(internalPeriodSize x internalPeriods, ma_device::wasapi.actualBufferSizeInFramesPlayback)` (the frames the engine's buffer holds before the device: in low-latency shared mode miniaudio's period is not the real buffer) plus `IAudioClient::GetStreamLatency()` (`latHw`: the pipeline's delay beyond that buffer: the audio engine and endpoint in shared mode, the device's own buffering in exclusive mode), converted from device frames at `internalSampleRate` to the engine's rate. 0 for `latHw` when the call fails or says more than one second. Not included: the DAC / converter delay of the hardware itself (nothing in WASAPI reports it) and a USB interface's own safety buffer; the `GetStreamLatency` figure may already include part of the endpoint buffer in some drivers, so the sum can be a little high (double counting) rather than low. THIS IS UNVERIFIED: the owner's A5 / playhead test on Windows hardware decides whether the number is right (compare the playhead with a loopback recording; if it is off by about the buffer, one of the two terms is double counted and the fix is one line in `MaOut::refreshLatency`).

Real-time: no line that runs on the audio thread changed. `MaOut::data` is untouched; the new code is `MaOut::open`, `MaOut::start`, `MaOut::refreshLatency` (control thread) and plain atomics read by the engine's poller. Windows tests (`test_audio_win.cpp`) were NOT extended: PR #562 (Windows device list) is not in `native` yet; a follow-up adds an exclusive-open smoke test there.

## Real-time code list (for the F-review)

Audio thread: `LiveHost::audioCb`, `MidiManager::audioBlock` (calls the existing `tpa::MidiHost::audioBlockLive`), `MaOut::data`, `MaIn::data`, `InputCapture::onCapture` (ring push only).
OS MIDI thread: `CoreMidi::read` (the CoreMIDI read proc) calls `MidiRxRing::push` only: no allocation, lock, log or system call.
miniaudio notification thread: `MaOut::notify`, `MaIn::notify` set atomics only.
No new entry was needed in the core.

## Tests here (Linux, no hardware)

`test_audio_devices`, `test_midi_registry` (incl. a 200000-packet two-thread ring), `test_input_capture` (28 channels, 2 s at real rate, gap and drop accounting), `test_audio_session` (dev.list/open, no-op, fall-back at hello, hot-plug order, input lost mid-take, takes, rt.snapshot), `test_midi_manager` (real live host paced in real time, a MIDI-instrument song through the core scheduler to a fake port: notes arrive 500.0 ms apart within 0.2 ms, 24 ppqn clock 20.833 ms mean with 0.06 to 0.10 ms sd; midi.in; hot-plug; teardown; restart).

## Decisions for the lead

1. One host clock, `CLOCK_UPTIME_RAW`.
2. MIDI in reaches the page as `midi.in` events via ring plus reader thread (the core has no MIDI input).
3. A requested buffer of 0 never resizes the interface (owner rule).
4. Device ids are the hex of the raw `ma_device_id`; the saved id survives reboots only if CoreAudio keeps the UID.
5. A missing device falls back to the default output; the requested id stays saved and is reported (`fellBack`, `requested`).
6. No automatic switch back when the wanted device returns; the page is told once (`wantedBack`).
7. The MIDI clock map uses the fallback (callback start plus the latency floor) because miniaudio exposes no output timestamp pair; expect a constant offset of up to one buffer. Measure on hardware.
8. CoreMIDI ports are declared timestamp-capable; no flush on CLEAR (events already handed to CoreMIDI play).
9. Takes cap at 1 GiB (about 11 minutes of 28 channels at 48 kHz); `take` is chunked at 64 MiB per call.
10. The input opens at the engine's rate on its own clock; `hostNs0` is capture start minus input latency, so a long take drifts against the output clock.
11. The A5 logger: `--a5-log <file>` makes the shell write `rt.snapshot` every 10 s.
12. MSVC builds without MIDI for now (`TPD_NO_MIDI`).
13. `NSMicrophoneUsageDescription` is added to Info.plist by a post-build step; the hardened-runtime audio-input entitlement belongs to H8.
14. Page-side client work is not in this PR.

## Resume

Build: `cmake -S native -B build -DTHUNDER_BUILD_TESTS=OFF -DTHUNDER_BUILD_DESKTOP_TESTS=ON -DTHUNDER_DESKTOP_SHELL=ON`, then `ctest -R desktop_`. On a Mac, run the app with `--a5-log /tmp/a5.txt` for the 30-minute gate. Known loose ends: `rtlog_reset` races with the audio thread (same accepted race as Android); `MidiManager::rescan` holds `mu_` across a blocking control call.

## The F-review (Fable, 26 Nov): ACCEPTED, one change

Read line by line: `LiveHost::audioCb`, `MidiManager::audioBlock` → `tpa::MidiHost::audioBlockLive` / `publishMap`, `MaOut::data`, `MaIn::data`, `InputCapture::onCapture` + `InputRing::put`, `CoreMidi::read` + `MidiRxRing::push`, `MaOut::notify`, `MaIn::notify`; also `LiveHost::start` / `teardownLocked`, the tick hook, `CoreOut::send`, the sender loop, `apple_shim.h`.

**Real-time paths: clean.** The callback's order is the Android shell's (`hostFrameNow` before render, `audioBlockLive` with `engineOffsetRT` after). Nothing on the audio, capture, CoreMIDI or notification threads allocates, locks, logs or makes a system call beyond the clock read (`clock_gettime_nsec_np(CLOCK_UPTIME_RAW)` = mach_absolute_time). Teardown order is right: stream closed, atomics cleared, reader off, engine threads joined, only then the output object freed (the poller reads it) and the sender joined before destroy. A failed `start()` goes through the same teardown.

**Changed by the lead: the capture start time** (`InputCapture::onCapture`, `stop`, `drain`). The notes called `hostNs0` "the Electron helper's rule", but the port had dropped the rule: it stamped the stream with the FIRST callback's time, which is when the first buffer ENDS (a take one buffer late: 2.7 ms at 128, 5.3 ms at 256) and never moved again (decision 10's drift). Now it is the helper's rule proper (`io/src/thunder_io.cc` OnCapture): frame 0 = callback time − (f0 + frames) / rate, the lower envelope over the callbacks, let up 100 ppm; a take uses the value as it stood at its first frame. Arithmetic and one atomic store on the capture thread. The test's fake now times each callback at the end of its frames. 12 / 12 desktop tests pass here.

**Decisions judged:**
- **7 (clock map = callback start + latency floor): accepted for now.** The map is replaced every 20 ms from ONE callback's time, unsmoothed, so MIDI timing carries that callback's wake jitter. Fine while the callback is 1:1 with the device's I/O cycle (the device's own rate, and its own buffer or the one we set). NOT fine when a rate other than the device's is asked for: miniaudio does not change the Mac's device rate (`allowNominalSampleRateChange` is off, rightly), it resamples, and then callbacks come in bursts: expect MIDI jitter up to one buffer, and a linear resampler on the output. **PC7: offer only the device's own rates (the `rates` list) or 0.** If the hardware loopback shows jitter at the native rate too, smooth the map in `native/desktop` (lower envelope, as the capture side) rather than in the core.
- **10 (input on its own clock): settled by the change above** (the envelope follows the device). In and out on one interface share a clock anyway.
- **13 (sender at USER_INTERACTIVE QoS, not real-time): accepted.** CoreMIDI ports are stamped: the pump hands messages over up to 20 ms early with their time and CoreMIDI does the timing; the sender's wake jitter does not reach the wire.
- **`apple_shim.h`: accepted.** A relative `nanosleep` to an absolute target on the host clock; an early return (signal) only makes the loop come round again. `mach_wait_until` would be the tidier call; no need.
- **`rtlog_reset` race:** accepted as on Android (figures of one snapshot, never memory). **`rescan` holding `mu_` across the control call:** accepted; no deadlock (no control task takes `mu_`), the worst case is `midi.ports` / `midi.cfg` waiting up to 1.5 s behind a busy control thread. Fix only if seen.

**Small, left as they are:** `parked_` grows by one small struct per unplugged MIDI input; a partly failed `InputRing::init` leaks its first ring; `InputRing::lost_` is not zeroed on reopen (the session reports `dropped_`); the latency tick blocks the poller up to 1.5 s when the control thread is gone (teardown only).

## Windows device list / input (N4, branch `n4/win-devices`)

`win/main_win.cpp` now sets `o.devices = makeMiniaudioEnumerator()` and `o.input = makeMiniaudioIn()` exactly as the Mac does, so Settings > Audio lists devices and inputs on Windows (miniaudio WASAPI backend, shared mode for capture; `MA_ENABLE_WASAPI` was already set). `audio_miniaudio.cpp` needed NO change: its CoreAudio-only parts are `#if defined(__APPLE__)` with a neutral `#else` (buffer size / hardware latency report 0 on Windows, so the page shows the period only). No shared file was edited. Audio and capture callbacks (`MaOut::data`, `MaIn::data`) are untouched.

Test: `tests/test_audio_win.cpp` (`desktop_audio_win`, Windows only, built by dependency from `test_desktop_midi_winmm`, which the CI job already names): real enumeration twice, the "no device" error path (malformed ids and an id that names nothing, output and input), default open / close without starting; passes with zero devices (the runner). Not verified: WASAPI exclusive mode, 28-input capture on real hardware, device hot-plug on Windows (the page's device watcher polls; `WM_DEVICECHANGE` only wakes MIDI).
