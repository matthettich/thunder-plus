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

## The shape (n1/note-on-chop, 11 Dec 2026; hello `caps.noteChop`)

A hand-played key whose song note would carry a SHAPE: a SLICES / SYNC instrument's key, an instrument with a start OFFSET, a short (not held) synth-slot note. The page works the shape out itself
(its own `applyChop` on a copy of the preview event: the function the core's sequencer follows for a song's note, CHOP-NOTES.md) and sends it in the same `note.on`; the shell calls
`thunder_live_note_on_x` (live.h "HAND-PLAYED NOTES", caps2 bit 0 `THUNDER_LIVE_CAP2_NOTE_CHOP`). The core plays it on the song note's own voice path (`ofs`, `SH_CHOP` + the cut, `SH_ST`, `SH_REL`);
it does not look the instrument up, so a shaped note needs no song and no chop table.

**Detecting it:** hello `caps.noteChop` is `true` (both bridges: desktop `BridgeSession::hello`, Android `LiveBridge.hello`, from caps2 bit 0). Absent or false (an older shell): send none of the fields
below; the page plays such keys on its own engine, as in build 801. An older shell ignores the extra fields (it would play the key unshaped), so the page must not send them without the cap.

| field | type / range | meaning |
|---|---|---|
| `note` | number 0..127 | for a SLICES / SYNC key: the RATE applyChop gives, as `48 + 12 log2(rate)` (a sliced key plays its slice at the instrument's transpose, not at the key's pitch; SYNC 1 scales it by loop / target) |
| `ofs` | number 0..255 | the start OFFSET (STA): the voice starts at `ofs / 256` of the pad (ignored with `ofsSec`, as a song note's) |
| `ofsSec`, `durSec` | both or neither: 0..1e6, and above 0 up to 1e6 | applyChop's window: start `ofsSec` seconds into the pad (reversed: from the far end of the window) and END `durSec / rate` after the start (applyChop's cut) |
| `st` | object, needs `ofsSec` / `durSec` | a SYNC 2 / 3 note's stretch key (the page's `ev.st`): `mode` 2 or 3, `bpm` above 0 up to 1e4, `beats` above 0 up to 1e6, `grain` 0..255 (default 1), `sx` 0 or 1 (default 0); with `sx` 1 (OLDSCHOOL) also `gs` 0..1000, `rp` / `x` 0..255, `pt` -128..127 (defaults 0). The core plays the pad's stretched buffer for that key (made for the published song's stretched instruments at its tempos), else the nearest tempo's, else the pad unstretched: counted as a song note's (`notes_stretch_exact` / `_stale` / `notes_stretched`) |
| `rel` | number above 0 up to 1e6 | seconds after the start at which the voice lets go (its release): the page's short synth-slot note sends 0.45 (its own `rel: t + 0.45`); a held key sends none and lets go with `note.off` |

Absent and `null` are the same. Anything else is refused (`err {where:'note.on'}`, the note does not sound): `ofs must be 0..255`, `ofsSec must be 0..1e6 and durSec above 0 up to 1e6 (both or neither)`,
`rel must be above 0 up to 1e6 seconds`, `st needs ofsSec and durSec`, `st.mode must be 2 or 3`, `st.bpm must be above 0 up to 1e4 and st.beats above 0 up to 1e6`, `st.grain must be 0..255 and st.sx 0 or 1`,
`st.gs must be 0..1000, st.rp and st.x 0..255, st.pt -128..127`. The page client checks the same ranges first and plays a key it cannot send on its own engine.

Audio side: the shape travels IN the note's command (`LiveCmd::nx`, live_host.h `LiveNoteX`): a timed note waiting for its frame keeps it; a STOP that clears the waiting list drops it with the note. Nothing is allocated.

## Dry notes: `track` -1 (N1, 26 Dec 2026; hello `caps.noteDry`, caps2 bit 6 `THUNDER_LIVE_CAP2_DRY`)

A hand-played pad that belongs to NO track (the Synth page, the previews): the same two messages with `track: -1`. No strip, no effects, no chains, no song master: the core's own safety limiter, then the output
(`live/dry_bus.h`; live.h "DRY NOTES"). It needs no song, no play and no verdict, so it also works for a song that fell back to the page's engine, for a pad no track plays, stopped or playing; a `stop` does not end it.

**Detecting it:** hello `caps.noteDry` is `true` (caps2 bit 6). Absent or false (an older shell): do not send it (that shell refuses `track: -1` with an `err` event and the note does not sound); the page plays it itself, as before.

`{t:'note.on', track:-1, pad, voice, note?, vel?, pan?, flags?, from?, glide?, release?, at?, + the shape's fields}`

| field | type / range | default | meaning |
|---|---|---|---|
| `voice` | integer 0..31 | required | the name the page gives this note (it keeps the handles). A note on a voice that still sounds lets the old one go (one already in its release keeps that: `cut` it first to end it) and drops what was booked on it from its start on; voices never touch each other: choke, retrigger, Mono are the page's rules |
| `pad`, `note`, `vel`, `pan`, `at` | as a track's note | | `at` in the future: booked in the voice at once, sample-exact; several may wait on one voice (PLAY SLICES), each ending the one before |
| `flags` | 0, or 1 + 2 + 4 + 8 | 0 | 1 POLY (N3, only with `caps.dryLive`: see "Live engines on the dry path"; no effect on a pad that plays its buffer); 2 REVERSE; 4 the limiter is out of the path (the song's LIMITER off); 8 TIE: no new note, the voice's sounding note goes to `note` over `glide` seconds, its level kept (Mono + Legato). A shell without `caps.dryLive` refuses POLY |
| `from` | -1, or 0..127 | -1 | with `glide` above 0: start at this note's pitch and slide to `note` |
| `glide` | seconds 0..60 | 0 | |
| `release` | seconds 0..600 | 0 | above 0: a synth pad with this release (its `note.off`, and its gate `rel`, fade over it); 0: a drum pad. The page sends its own `relOf`: the kit in the shell may be older |
| `ofs`, `ofsSec` + `durSec`, `st`, `rel` | the shape, as above | | not with TIE |

`col` is ignored. `{t:'note.off', track:-1, voices, cut?, at?}`: `voices` a mask 0..4294967295 (bit = voice), required; `cut` true: in 4 ms, notes already in their release too, booked notes dropped; else what sounds at `at` goes over its release and booked notes stay.

**After an edit:** the core plays a dry note after it adopted the pads published before it, and both shells run messages in order: `put`, `buf.use`, `pads.commit`, `note.on` sent one after another plays the new render.

**What sounds:** the pad's buffer in the core (what `buf.use` / the shell's render put there), whatever the pad's route; a pad with none is silent, counted in the event below.

**Level:** that of the same pad in a song on a flat track (VOL E0, TRIM 80, PAN 80) with MASTER and OUT at FF, sample for sample below the limiter's ceiling (ctest `live_dry`). A MONO render is 3 dB per side lower than on the page's `padOut()`:
the sequencer's player pans it (equal power at the centre), `padOut()` does not.

**The event** `{t:'dry.lvl', f, pk, voices, notes, noPad}`: about 30 a second while the bus sounds and once with `pk` 0 after. `pk`: the largest |(L+R)/2| before the limiter (what the page's analyser on `padOut()` read). `notes` / `noPad`: cumulative.

## Live engines on the dry path (N3, 26 Dec 2026; hello `caps.dryLive`, caps2 bit 7 `THUNDER_LIVE_CAP2_DRY_LIVE`)

With this the bass, voice, acid, machine, the pump synths' twins and …waves live play a dry note (track -1) with their live ENGINE, not their render: the same node code as in a song, so level and sound are the song's own note
on a flat track, sample for sample (ctest `live_dry_live`). It extends the contract above; nothing in it changes for other pads. Without the cap nothing here is sent and a live pad's dry note plays its buffer, as before.

`{t:'dry.live', pad, voice?, waves?, bpm?}`: `voice` the pad's voice as in a kit (the engine is read from its `engine`), `waves` the kit's patch (for …waves live), `bpm` 10..999 (120): the tempo while no song plays; a running
song's own is used otherwise. Answered by ONE event `{t:'dry.live', pad, rc, pads:[...]}`: `rc` 0, or the core's code (-1 no live engine, -4 / -5 its memory, -8 busy: ask again, -2 no engine), `pads` the pads live here now. A pad
that is refused is not live any more. No `voice`: the pad's engine goes (`pad` -1: every one).
Messages run in order, so a `note.on` sent right after plays what the `dry.live` before it said. The page waits for the FIRST answer of a pad (a refused one has to be played by the page), never for a later one.

* **Knobs:** send `dry.live` again with the new voice: the same engine takes the values at once, in the note that sounds. Another engine, instrument, File sound, lyrics or patch: a new engine; what sounds stays on the old one until it ends.
  `waves.edit` reaches these pads too: a parameter at once; after any other edit the pad leaves the list and the next `dry.live` brings the patch.
* **Notes:** POLY takes one of the engine's four lanes (voice, pump, waves). Without it, and always on bass, acid and machine, a note takes the pad's engine over and the pad's other voices let go, as a mono note does on a track. Pads never
  touch each other. TIE is the song's slide (mono notes). `vel` is the level; the engine's velocity is that of a song note without a VOL column (a hand note on a TRACK also gives it to a pump synth as velocity, and accents acid from 0.75).
  `release` is not used: the engine has its own, and `note.off` lets go over it. With `cut` the pad's sound also fades in 20 ms, when no other voice holds it. A note booked for later is taken back by an earlier `note.off`; an off booked for later cannot be brought forward. REVERSE, slices and offset are nothing to a live engine.
* **Not here:** live chips (the core has none; their render plays), the built-in sequencers of ACID / BREAK live (they follow a song's PLAY, not a preview).

**Where a dry node lives, who makes it, when it goes (decided before building):** four slots in the dry bus (`live/dry_live.h`), each one small LivePool holding one pad on one track. The alternatives were a 34th track in the song's
pool (every pad tried would rebuild every node of the song, wait behind a sounding tail, and count against the song's memory: a preview could cost the song a pad) and nodes per dry VOICE (32 nodes a pad, and a chord on the bass that no song can play).
The control side makes a whole pool and passes a pointer; the audio side never allocates or frees; a replaced pool rings out as a tail (at most 8; from the fifth held one on the oldest fades in 20 ms) and is freed on the control side. A pad that failed, that goes on sounding after a cut (a patch with no gate), or that sounds 20 s after its last note ended is given a fresh pool by itself. The fifth
pad takes the slot of the one asked for longest ago. The budget is its own: 64 MiB, outside the song's.

| engine | memory (48 kHz) | CPU of one note, this 2-core Linux box | made in |
|---|---|---|---|
| bass / acid / machine | 0.2 MB | 2.4 / 0.5 / 0.7 % | 0.1 ms |
| voice | 0.45 MB | 1.4 % | 0.3 ms |
| pump MONO / POLY | 0.35 MB (COIL 6.5, ZIP and BREAK 3 to 4) | 1.2 / 0.9 % | 0.1 ms (a File sound or a warm source: tens to hundreds) |
| …waves | the patch: 1.1 MB for a five-module one | 0.7 % | 0.4 ms |
| asleep | | not measurable | |

## Live-engine pads (n1/live-pad-note-on, 11 Dec 2026; hello `caps.livePad`, caps2 bit 1 `THUNDER_LIVE_CAP2_LIVE_PAD`)

A `note.on` for a live-engine pad (bass, vox, acid, mach, a pump synth's live twin, …waves live: the page's `isLivePad`) needs no new field: the core already plays it on the song note's own path
(`Players::note` -> `LivePool::note`). What the page lacked is WHERE it sounds: the core hosts a live pad only on the tracks of its track mask (the shells' `LiveMaskState`: the tracks the song can play it on,
widened at PLAY), in the pool the AUDIO side holds (a rebuilt pool is adopted at a quantum's top, later while a swap tail sounds). A note on any other track is silent (stats `notes_live - notes_live_played`).
So the core reports it: `thunder_live_live_ready(L, masks, n, &gen)` (live.h, CONTROL, no allocation) gives per pad the tracks (bits 0..32) a note plays the engine on NOW, and a `gen` that moves when any mask does.

- **The event.** The shared `LiveEngine` (both shells) asks after every control task and every idle collect (every 5 ms at most; masks NULL: a counter read) and, when `gen` moved, pushes ONE critical event
  `{t:"live.ready", gen, pads:[[pad, mask], ...]}` (mask: tracks 0..31 as an unsigned number; pads with no ready track are not listed). Nothing is sent before the first live pad exists.
- **The ask.** `{t:"live.ready"}` (no fields; both translators, `Op::LiveReady` / `LiveCall.LiveReady`) makes the next look send the event even if nothing moved: the page sends it after hello and after
  `engine up:true`, so a page that attached to a running engine learns the state.
- **The page** (build 807, `thunder-core-client.js` `NC.livePadOk(pad, track)`, `index.html` `ncHandNote`): sends a live pad's `note.on` only where the report says; its short (not held) note carries `rel` 0.45 as a synth
  slot's does; a live pad with SLICES / SYNC / OFFSET, no report, or no ready track stays on the page.
- **Exactness.** The report is the HELD pool's: the control side keeps the masks of the pool it offered last and of the one it knows the audio side took (the offer slot empty: only the audio side empties it). Between
  an adoption and the next look the report is the pool before (a track a newer pool adds reads as not ready for a few ms: the page plays that key).
- **Timing.** A live engine's shell runs ahead of the mixer by its `latency()` (`LivePool::runNode` pre-roll). A hand note whose frame falls inside that run-ahead at the top of its quantum, which a `NOW` note always
  does, is booked late and sounds at the engine's clock (stats `live_late`): for the bass, measured, 32 frames (0.67 ms at 48 kHz) after a sample pad's would; the other kinds by their own run-ahead (not measured). A timed note (`at`) later than that is sample-exact
  (`live_noteon` section 10 compares it with the song's own note: correlation 1.0).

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

Desktop: `native/desktop/tests/test_translator.cpp` (every field, defaults, refusals; the shape's fields and refusals), `test_note_on_session.cpp` (ctest `desktop_note_on_session`: hello `caps.noteOn` and `caps.noteChop`, an idle engine plays a note.on and a shaped note.on, err event + error
reply for a refusal, a half shape refused, engine down). Core: ctest `live_noteon` section 9 (the shape: the checks, the window, the cut, reversed, the same as the song's own sliced note, the offset, the release, a timed shaped note, the stretched buffer, the allocation audit) and section 10 (live-engine pads: the report follows the held pool, widen / all / none / replaced offer / parameter update / clear, E_ARG; a hand-played live bass note equals the song's own; a track outside the report is silent; a NOW note within the run-ahead; no allocation). `desktop_note_on_session`: hello `caps.livePad`, the `live.ready` event after kit.load and on `live.ready {}`, a note.on for a ready live pad plays its engine. Android: `BridgeTranslatorTest.noteOnAndOff` (JVM; CI; the shape's 14-double layout and refusals). The JNI functions `nativeNoteOn` / `nativeNoteOff` are one-line calls (built and exercised by CI only; the core is covered by `live_noteon`).
Dry notes (N1): `test_translator.cpp` and `BridgeTranslatorTest.dryNoteOnAndOff` (every field, default and refusal of `track` -1); `desktop_note_on_session` (hello `caps.noteDry`; on an idle engine a put pad, `buf.use`, `pads.commit` and a dry `note.on` sent back to back sound, `dry.lvl` arrives, `note.off` with `cut` silences). The sound is ctest `live_dry`; the Android JNI `nativeNoteOnDry` / `nativeNoteOffDry` are built by CI only.
Live engines on the dry path (N3): core ctest `live_dry_live`; `test_translator.cpp`, `BridgeTranslatorTest.dryLive`; `desktop_note_on_session` (hello `caps.dryLive`, `dry.live` and a note sent back to back on a pad with no buffer); page `tests/native-dry-live.test.js`. End to end, by hand: `native/desktop/tests/e2e/dry-live.mjs` (the real page on the real desktop session). A message's `t` must be its first key: `typeOf` reads the first 256 characters.
