# note.on / note.off through the shells' page bridges (n1/note-on-bridge, parity item 3, bridge half)

Status (10 Dec 2026): both shells (desktop `native/desktop/shared/bridge_translator.cpp` + `bridge_session.cpp`; Android `BridgeTranslator.kt` + `LiveBridge.kt` + `live_jni.cpp`) turn these two page messages into
`thunder_live_note_on` / `thunder_live_note_off` (`native/core/include/thunder/live.h`, section "HAND-PLAYED NOTES", `THUNDER_LIVE_CAP_NOTE_ON` bit 25). The page client (what sends them, and when) is NOT built yet:
this file is the contract for whoever builds it on `beta`. The core's behaviour (takeover, voice rule, choke, what is not done) is the live.h comment; this file is only the wire.

## Detecting it

`hello` reply `caps.noteOn` is `true` when the core has `THUNDER_LIVE_CAP_NOTE_ON` (every current build). It is a build capability, not a state: it does NOT say a song is playing or that pads are loaded.
An old shell (before this change) has no `noteOn` and refuses `note.on` / `note.off` with an `err` event (`notes from the host are not in the live API ...`): treat a missing `caps.noteOn` as "play the key on the page's own engine".

## note.on

`{t:'note.on', track, pad, note?, vel?, pan?, col?, flags?, at?}` (a send: no `id`, no reply)

| field | type / range | default | meaning |
|---|---|---|---|
| `track` | integer 0..31 | required | the track whose mixer strip, effects, chains and meters the note sounds through; also the track a mono note takes over |
| `pad` | integer 0..255 | required | the kit slot (the slot numbers of `kit.load` / `pad.set`) |
| `note` | number 0..127 | 48 | the pattern's note number: 48 plays the pad as recorded, rate 2^((note-48)/12). Fractions are allowed |
| `vel` | number 0..1 | 1 | the voice's gain; >= 0.75 is an accent |
| `pan` | -1, or integer 0..255 | -1 | 128 is the centre; -1 is the centre too (the shell sends 128) |
| `col` | -1, or integer 0..7 | -1 | names the voice so a later `note.off` can release only it; -1: unnamed (only a `cols` 0 note.off releases it) |
| `flags` | integer 0..3 | 0 | bit 0 (1) POLY: do not take the track over, up to four voices; clear = MONO: the track's sounding voices and the pad's choke group let go (4 ms) as this note starts. bit 1 (2) REVERSE |
| `at` | host frame (number) | absent or null = now | THUNDER_LIVE_NOW: the next quantum's first sample. A future frame is sample-exact (the page maps its time to frames with the `clock` event, CORE-BRIDGE section 7; an `at` in the past is applied at the next quantum, live.h) |

Out-of-range or non-numeric values are not clamped: the message is refused (below). Extra fields (the page's `target`, `slide`, `len`) are ignored.

## note.off

`{t:'note.off', track, cols?, at?}`: `track` 0..31 required; `cols` an integer MASK 0..255, bit n set = release the voices started with `col` n; 0 or absent = every voice of the track (the sustained, unnamed and
song voices too: this is the page's "release all on this track"); `at` as above. The voices let go over their release at `at`. A note.off with nothing sounding is fine (no error).

## What the page gets back

* No reply to either message (neither carries an `id`; do not send one).
* A refused or failed message is an `err` event `{t:'err', where:'note.on' | 'note.off', msg, fatal:false}`:
  * the shell's own range / type checks (`note.on needs track and pad`, `note.on: track must be 0..31`, `pad must be 0..255`, `note must be 0..127`, `vel must be 0..1`, `pan must be -1 (centre) or 0..255`,
    `col must be -1 (none) or 0..7`, `flags must be 0..3 ...`, `note.off: cols must be a mask 0..255`). If an `id` was sent anyway, an error reply with that id follows too (every refused message does that).
  * the core's refusal: `rc -2 (not allowed now ...)` a dead handle, `rc -8` (E_BUSY: the command ring was full; nothing changed, the note did not sound: drop it or retry on the next key, never queue it).
  * the engine is down (an `engine.reset` is in progress): `the live engine is down; the page re-sends its state after {t:'engine',up:true}`. Do not retry the note; play the key again after the engine is back.
* NOT an error, and silent: a note whose pad has no sound in the core (no `kit.load` / `pads.commit` yet, an empty slot, a track outside the pad's mask): the core counts it (`stats.notes_no_pad`; for a live-engine pad outside its track mask, `stats.notes_live - notes_live_played`, n1/live-pad-masks) and plays nothing.
  The page's own engine is the fallback for that: send note.on only for a pad whose voice the page knows the core rendered (the `kit` event's `empty` list names the slots it could not).
* The pad flash of a hand-played note is the page's own (the core's `notes` record belongs to the song's notes; live.h "NOT DONE HERE"); no recording into the pattern, no pump NOTES FROM routing, no MIDI-out gear instruments.

## Does it need the native engine, a song, a play?

* It needs the shell's live engine up (`hello {live:true}` answered, and not mid `engine.reset`). It does NOT need a song or a running play: an idle engine with a loaded kit plays the note; a stopped song is fine.
  It needs the kit's pads published (`kit.load`, and `pads.commit` after `buf.use`).
* While a play is running the note joins the song's mixer: the same track strip, effects, chains, PDC, meters and master. A mono note takes the track over from the song for its length (the song keeps stepping;
  its next note on the track plays as usual). A STOP (`stop`) clears timed (`at` in the future) notes still waiting; a sounding hand-played voice is let go by the stop like any voice.
* If the song fell back to the page's engine (a `fit` verdict that is not ok: the page plays the song, and the native engine, if up at all, plays nothing of it) the track's strip in the native engine is not carrying the song,
  so a hand-played note through the core would be heard on a different path (output, effects, mixer) than the song around it. The page should therefore send `note.on` / `note.off` only while the native engine plays the
  song, and play the keys on its own graph while it has fallen back (as today). Choosing is the page's job: the shell sends whatever it is given while the engine is up. (A page that wants native keys over a
  fallen-back song has no way to get the track's effects: the core's strips come from the song it was given.)
* Mono notes and the song: the page's `coreTake` (taking the song's track over) is done by the core for a mono note; the page need not send anything to take over.
* `note.off` never touches the song's notes unless `cols` is 0 and the song's voices are sounding on that track (they are "every voice of the track").

## Tests

Desktop: `native/desktop/tests/test_translator.cpp` (every field, defaults, refusals), `test_note_on_session.cpp` (ctest `desktop_note_on_session`: hello `caps.noteOn`, an idle engine plays a note.on, err event + error
reply for a refusal, engine down). Android: `BridgeTranslatorTest.noteOnAndOff` (JVM; CI). The JNI functions `nativeNoteOn` / `nativeNoteOff` are one-line calls (built and exercised by CI only; the core is covered by `live_noteon`).
