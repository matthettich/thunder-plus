# N4 WinMM MIDI for the Windows desktop shell (the Windows half of H7)

Branch `n4/winmm-midi` (from `native`). UNVERIFIED without hardware and without a Windows compiler on the build machine: CI (`native-desktop.yml`, Windows job) is the compile check, the owner's PC the rest. Written with the code; kept current by the same branch.

## What it is

Plain WinMM (U36-SPEC decision 9a) behind the same `MidiBackend` (`shared/midi_backend.h`) the Mac's CoreMIDI uses. Everything with a rule in it (ids, tokens, scheduling, parser, events) is the platform-neutral `MidiManager` / `MidiRegistry` / `tpa::MidiHost`, unchanged.

| File | Role |
|---|---|
| `shared/midi_winmm.cpp` | `makeWinMmBackend()`, `winMmDeviceChanged()`; outputs, inputs, sender-thread priority |
| `shared/midi_slots.h` | stable port keys from (name, occurrence); pure logic, tested on every platform (`test_midi_slots.cpp`) |
| `shared/win_midi_shim.h` | force-included (`/FI`) into the Android shell's `midi_out.cpp` on MSVC: `clock_nanosleep`, `nanosleep`, `sched_yield` (+ `posix_shim.h` for `clock_gettime`) |
| `shared/win_compat/sched.h` | empty stub so `#include <sched.h>` in `midi_out.cpp` resolves; on the include path of that one file only |
| `win/main_win.cpp` | `o.midi = makeWinMmBackend`; `WM_DEVICECHANGE` / `DBT_DEVNODES_CHANGED` -> `winMmDeviceChanged()` |
| `CMakeLists.txt` | MSVC no longer sets `TPD_NO_MIDI`; `midi_manager.cpp`, `midi_out.cpp`, `midi_in.cpp` build everywhere; `midi_winmm.cpp` + `winmm` + `avrt` into `thunder_desktop_audio` on WIN32 |
| `tests/test_midi_winmm.cpp` | Windows smoke test against the machine's real WinMM (CI runner: GS Wavetable Synth) |

The Android shell's files (`midi_out.cpp`, `midi_in.cpp`) are not edited.

## Design

**Ports and keys.** WinMM indices are not stable across hot-plug and names are cut to 31 characters. The registry ties a token to a `key` for as long as the port stays listed, so the key is NOT the index: `MidiSlotTable` keys a port by (name, nth occurrence of that name in the OS list). A pair present in the previous scan keeps its key; a new pair takes the next number (never reused, so a returning device gets a NEW token, as the registry already does). The registry makes the page's ids from the names (`n:Name`, ` #2`). `openOutput` / `openInput` look the OS index up again at open time (`MidiSlotTable::indexOf`), never trusting an index from an earlier list.

**Output.** One `HMIDIOUT` per output (`midiOutOpen`, `CALLBACK_NULL`). `PortIo::send` (MIDI sender thread, never real-time): `midiOutShortMsg` for channel / system messages (`MIDIERR_NOTREADY` retried 4x), `midiOutPrepareHeader` + `midiOutLongMsg` for SysEx, waited to `MHDR_DONE` (bound: 0.5 s + 1 ms per byte; on timeout `midiOutReset` then unprepare), then `midiOutUnprepareHeader`. The port closes with `midiOutClose` when the last reference goes (no `midiOutReset`: that is the PANIC all-notes-off). A header the driver will not release is leaked on purpose rather than freed under it.

**Unstamped.** `outputStamped()` is false, so `MidiManager` declares every device without `THUNDER_MIDIOUT_DEV_TS` (`pushList`) and attaches it unstamped (`host().attach(token, io, false)`): the core hands a message over when it is due and `tpa::MidiHost` holds it until its time (existing path: held messages, SysEx not held). Same flow as the Mac path, opposite flag.

**Input.** `midiInOpen(CALLBACK_FUNCTION)` + `midiInStart`. The callback `inProc` handles `MIM_DATA` only: it unpacks the three bytes (`shortLen` by status byte) and calls `MidiRxRing::push(hostNowNs(), bytes, n)`. No allocation, lock, log or WinMM call. `closeInput`: `midiInStop`, `midiInReset`, `midiInClose`, outside the backend's lock; the context is parked (never freed while the backend lives) so a straggler callback cannot touch freed memory.

**Timestamps (decision).** The ring gets the host-clock time at arrival (`hostNowNs()` = one `QueryPerformanceCounter` read: user mode, no system call, the same read the audio callback does) and `ticksToNs` stays the identity. The alternative, WinMM's `dwParam2` (ms since `midiInStart`), was rejected: 1 ms resolution, a zero that is `midiInStart`'s not ours (a drift / offset between the driver's ms counter and QPC would put events in the past or future of the clock map), and the WinMM callback thread already runs at a high priority so the callback delay it would remove is small. One line to flip if the owner's measurements disagree.

**SysEx in (decision).** No input buffer is ever prepared or queued: the reader's parser drops SysEx anyway (`midi_in.h`), WinMM discards what no buffer receives, and `MIM_LONGDATA` therefore never arrives. This removes the documented-unsafe `midiInAddBuffer` from the callback, and the re-queue thread that would have replaced it. If SysEx input is ever wanted, queue buffers from a control thread (never the callback) and re-add them there.

**Hot-plug (decision).** `main_win.cpp` has a window procedure, so it forwards `WM_DEVICECHANGE` with `DBT_DEVNODES_CHANGED` (broadcast to every top-level window, no registration needed) to `tpd::winMmDeviceChanged()`, which only calls the manager's flag-setter. No polling thread was added: the manager's own 3 s scan runs regardless, and covers the case where WinMM lists a new device a moment AFTER the devnode event.

**Timing.** `timeBeginPeriod(1)` in the backend constructor, `timeEndPeriod(1)` in its destructor (as long as MIDI exists). The sender thread (`MidiHost::setSenderThreadHooks`, called on that thread only) joins MMCSS "Pro Audio" (`AvSetMmThreadCharacteristicsW`, reverted on leave) and falls back to `THREAD_PRIORITY_TIME_CRITICAL` when MMCSS refuses; one or the other, not both. The shim sleeps on the host clock (as `apple_shim.h` does): >= 1 ms left a per-thread high-resolution waitable timer (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`, Windows 10 1803+; else `Sleep(ms)`), < 1 ms `SwitchToThread()` spin to the deadline. The sender only sleeps like that when a message is due within a millisecond, so the spin is short.

**Real-time audit.** Audio thread: unchanged (the one `audioBlock` call into the clock map). WinMM input callback: `push` + one clock read. MIDI sender thread: not real-time (allocates for SysEx, sleeps, calls WinMM). Scan thread: lists, opens, closes (WinMM calls take milliseconds).

## Limits worth knowing

- **Exclusive devices.** The manager opens EVERY listed output and input at start. Many WinMM drivers allow one opener: a DAW (or another instance) holding a device makes our `midiOutOpen` return `MMSYSERR_ALLOCATED`, and while it is held the port is not offered; it is not retried until the port is removed and listed again. The same applies the other way round while we hold it. (The Mac does not have this.) A later change could open on demand (when a letter is assigned) instead of at list time.
- **Identical devices.** Two devices with the same name: unplugging the FIRST makes the second the first occurrence, so the registry sees the second go and the first stay, and the stay's handle is the dead one (sends fail, the page sees it as gone on the next list). WinMM gives no serial number to tell them apart. (`midi_slots.h` header comment.)
- **Names** are WinMM's (31 characters, driver-set; a USB device often shows as "USB Audio Device" or "MIDIIN2 (...)").
- **Hot-plug latency** depends on WinMM listing the device after the devnode event: worst case the 3 s scan.
- Windows 10 1803 or later for the high-resolution timer; older falls back to `Sleep()` (jitter up to a timer tick).

## Not tested without hardware (owner punch-list)

1. **MIDI out to gear** from the Windows PC: a USB MIDI interface and a synth; notes, program change, clock, Start / Stop; SysEx if the app sends any. Note what plays and what the Gear delay needs.
2. **MIDI in from a controller:** notes, CC, pitch bend, clock in; confirm `midi.in` events reach the page; nothing is dropped (`inDropped`).
3. **Clock-out jitter** (the WinMM path has no OS time stamps): measure the clock out against a hardware sequencer or a MIDI monitor over 10+ minutes at several tempos; the sender wake (`win_midi_shim.h`) and MMCSS are the suspects if it is loose.
4. **Unplug / replug while playing:** out and in; the port disappears from the list, the letter shows "not connected", the song does not stall, the port comes back on replug (and the 3 s scan catches it if `WM_DEVICECHANGE` was early).
5. **Two programs on one device:** what happens when a DAW already holds the port (see Exclusive devices).
6. **Windows before 10 1803** (if it matters) for the timer fallback.

CI covers: the whole path compiles and links on MSVC; `test_desktop_midi_manager` (fake backend, real live host) and `test_desktop_midi_slots` run there; `test_desktop_midi_winmm` calls the real WinMM on the runner (lists, opens each output, sends notes and a SysEx, opens and closes any input).
