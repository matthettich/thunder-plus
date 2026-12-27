# The owner's own SoundFonts in the native engine (N5, 27 Dec 2026; page build 914; hello `caps.fonts`, `caps.dryFont`)

Before this a pad on a font of the owner's own sent the whole song back to the page's engine: the fonts live in the page's IndexedDB, which a shell cannot read. Now the page sends what the kit plays of them. Without the caps nothing here is sent and everything is as in build 913.

## Decided before building

1. **How a big font gets in: it does not. One preset of it does.** `sfCut` (index.html) cuts the preset a pad plays out of the font: a small SoundFont file of its own, made of the font's own records (bags, generators, modulators as they are; only instrument, sample and link numbers renamed) and only the samples its zones play, with the other half of each stereo sample. A 300 MB font whose piano is 40 MB sends 40 MB. The whole preset goes, not only the keys the song uses today: a key played by hand, a transpose or a generator would otherwise find a hole, silently.
   The engine reads the cut file with the reader it has (`sf/sf_parse.cpp`, checked against the page's), so no second format and no second set of rules exists. Tests: every preset of the test font and of the General MIDI font comes back zone for zone, number for number, sample for sample (`tests/native-own-fonts.test.js`).
2. **N4's way of filling the engine's memory fits by half.** One block is made at `font.open` and each piece is copied from the message straight to its place, as `player.open` / `player.data` do. Playing while it still arrives does not fit: a chord needs any zone at any moment, and a sample here is also decoded (16 bit, or Ogg Vorbis, to float). So it is used once it is whole.
3. **Where it is decoded: on a thread of its own** (`own_fonts.h`), not the control thread (which must go on collecting and answering; General MIDI presets are still decoded there, as before) and not the bridge's (which must go on taking notes and STOP). `thunder_live_font_make` needs no engine; `thunder_live_font_take` then only moves a pointer.
4. **What it costs.** In the engine: float samples, so twice the size of 16-bit sample data, plus a few KB of tables, ONCE per preset however many pads play it (General MIDI presets still cost per pad). While it arrives and decodes, the cut file as well (half as much again, outside the budget, freed at once after). It counts against the pads' budget: 128 MB on a phone, 512 MB on a computer. So **on the Fold a preset of up to about 55 MB of 16-bit samples fits** beside an ordinary kit.
   On the page, as before this work: the whole font as loaded, and the preset's samples decoded for the pad's picture and the fallback. That part was not made smaller here.
5. **Who frees it and when.** The page: 5 s after no pad of the kit plays the preset (so stepping through presets and Undo do not send it again), at once when the font was removed from the device or loaded again with other contents. The engine keeps the samples until the last voice, pad snapshot or export that reads them is done, then frees them. An engine that is rebuilt has none: the page sends them all again. A new page (hello): what is there goes as soon as the new kit does not play it.
6. **What plays while it is on its way.** PLAY waits up to 2.5 s for it. Not there yet: the page's engine plays that PLAY, the next one is native. A preset put on a pad while the song plays: that pad plays the page's own render of it (one note, repitched) until the preset is there (a few MB: well under a second on the test computer; 84 MB of samples: 7 to 9 s there; the Fold is not measured), and the song does not stop. The Synth page: the same render.
7. **A preset that does not fit** is refused at `font.open`, before a byte is sent (the page says what it decodes to). The song falls back as before and the message names the font, its size and what is left. It is asked for again when another font was freed.

8. **Not done (review, 27 Dec):** stopping the engine (a device change, closing the app) waits for a decode that is running: under 3 s on the test computer for the biggest compressed preset, nothing worth naming for 16-bit fonts. A cancel flag in `prepare_preset` would end it.

## Messages (page to shell; every `t` is the message's FIRST key)

| message | fields | answer |
|---|---|---|
| `font.open` | `key` (integer 0..2^31-1, the page's name for this transfer), `name` (`<font id>\|<bank>\|<prog>`, the numbers as the VOICE has them, rounded; at most 512 bytes), `n` (the file's bytes, 12..2^30), `pcm?` (what it decodes to; 0: not known) | `font {key, rc}` |
| `font.data` | `key`, `o` (first byte; in order), `n` (1..4194304; the page sends 1 MB). **The bytes follow as the very next binary message** | `font {key, rc, o, n}` |
| (decoded) | | `font {key, rc, st:2, held}` |
| `font.close` | `key` | none (a refusal is an `err`). A pad that still plays it loses it |
| `fit` | none | the `fit` event again |

`rc`: 0, -1 arguments / no such transfer / out of order, -2 the engine is down, -4 the budget (then `room`: the bytes left), -5 memory, -7 not a SoundFont, -8 busy (ask again). Open and data are ALWAYS answered. A binary message belongs to the last header (`put.header`, `player.data` or `font.data`).
The kit does not change: a voice names its font as in the song file (`sfFont`, `sf.bank`, `sf.prog`), and the shell finds the font by that name (`pad_filler.cpp` `ownFontName`). A bank or program the font lacks: the page resolves it (`sfPreset`) before it cuts, so the engine never has to.

## SoundFont pads on the dry path (`caps.dryFont`, note.on `track` -1 with flag 16)

Any SoundFont pad, General MIDI too. The dry bus has a pool of the song's own SoundFont voices (`sf/sf_live.h` `SfPool`, a "track" per voice): the zones of the key and level, loops, envelopes, filter, the pad's level: sample for sample the song's note on a flat track (ctest `live_ownfont`). A key with no zone is silent. Mono + Legato moves the pitch inside the zones that sound. Without the flag, or when the engine has no preset for the pad: the pad's render, as before. SLICES and SYNC previews of a SoundFont pad stay on the page.

## A live pump synth with a File sound (Freeze, Zip, Prism, Break)

Found by the audit, and worse than a fallback: a SONG with such a live pad played natively WITHOUT the sample (the kit text has no sample data). The page now marks the voice (`noFile: 1`, only in what the shell gets); the shell then makes no live engine for it and the page's render, which has the sound, plays; keys and previews too. The price: its knobs are heard after a render, not in the sounding note. Sending the sample is possible later (`dry.live` and `kit.load` could carry it; up to 4 MB of text each time the kit is sent).

## The audit (27 Dec 2026): everything that can still send a song, or a sound, to the page's engine

| what | how often the owner's songs hit it | what it takes | when |
|---|---|---|---|
| own SoundFonts (`font`) | every song with one | this | **done (N5)** |
| a preset over the budget (own, or General MIDI: the whole piano is 191 MB, the phone has 128) | a General MIDI piano on the Fold: likely; on a computer: no | 16-bit samples in the engine for SF2 (half the memory; not for SF3, whose Vorbis decodes to float), or only the keys a song uses with the rest on demand. Audio-thread code | later |
| `notes-from` (a pump effect that takes its notes from a track) | rare: only songs that use NOTES FROM | the engine's queue exists (`FxHost::pmidi`); missing are the plan's destinations, held notes and the export: 150 to 200 lines of audio-thread code | later, its own step |
| BOUNCE with NOTES FROM | rare | not even a fallback: `pumpHasNin` does not list BOUNCE, so the song plays natively and BOUNCE hears no notes. Goes with the line above | later, same step |
| a live pump synth with a File sound | rare | wrong sound, no fallback; see above | **done (N5)** |
| "pad memory" (more pads than the budget) | big kits on the phone | a bigger budget on phones with the memory for it, judged from the device | later, small; the owner's word on how much |
| `too-big` (16 MB of song text), `unreadable`, `module`, `engine`, `pad-effect`, `no-lxr` | never seen in these builds | they guard against something newer than the app | never |
| the engine is not running, did not answer, stopped on this song earlier | only after a fault | the fallback is the point | never |
| Ableton Link | desktop: plays natively. Android has no Link | none | never |
| a PATTERN take from a browser input | only without a native input | none | never |
| count-in, clock follow, STEM | no: every current shell has them | none | never |
| previews: a SoundFont pad with no track | INST, generators | this | **done (N5)** |
| previews: a live engine, or a SoundFont pad, with SLICES or SYNC; a stretched SYNC preview while the engine does not hold the song | rare | a note shape for dry live engines; a stretch on the dry path | later (N6 needs them) |
| the metronome while the page plays the song | goes with the fallback | none | N6 |
