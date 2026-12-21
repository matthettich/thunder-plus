# FM patch importers and the FM chip factory presets (20 Dec 2026)

Code: `fm-import/fm-import.js` (parsers, no DOM, no audio) and the block "FM PATCH IMPORT ... REMOVABLE" in `index.html`.
Tests: `tests/fm-import.test.js` (fixtures built in `tests/fm-fixtures.js`, no third-party data), `tests/fm-factory-presets.test.js`.
Imported patches are the user's library (song presets, Layer scope, one group per file or bank). Never bundled. To remove the feature: delete `fm-import/`, the `<script>` tag, the marked block and the `sw.js` entry.

| Format | Reader reference | Feeds |
|---|---|---|
| MEGAfm `.syx` (0x5B / 0x5C NRPN dump, old 0x64 bank dump) | Twisted Electrons MEGAfm firmware (ISC): SYSEX.md, NRPN.md, src/sysex.cpp, FM.cpp | OPN2 (Nuked), ymfm OPN / OPNA / OPNB / OPN2 / OPN2C |
| VOPM `.opm` | VOPM text format | OPM (Nuked, ymfm OPM / OPZ); offered on OPN engines, losses noted |
| DefleMask `.tfi`, `.dmp` | TFM Music Maker / DefleMask file docs | OPN2 family (DMP arcade = OPM) |
| Furnace `.fui` | Furnace manual, instrument format | OPN family, OPM, OPZ, OPL / OPL2 / OPL3 (OPLL ROM voices and other types skipped, with a message) |
| WOPN `.wopn` `.opni` | libOPNMIDI WOPN spec v1, v2 | OPN2 family; a bank = a group |
| WOPL `.wopl` `.opli` | libADLMIDI WOPL spec v1 to v3 | OPL2 / OPL3 (Nuked OPL3, ymfm OPL) |

Operator order: the chips list slots 1, 3, 2, 4; the layer fields use chain order 1>2>3>4. Detune: register DT1 0..3 = +n, 4..7 = -(n-4); Furnace / TFI / DMP 0..6 around 3; MEGAfm fader byte through its detune table.

## MEGAfm fields that do not map
Fat (unison detune), voice mode (poly / mono / unison), the three firmware LFOs and their links, arpeggiator, glide, fine tune, octave offset, preset volume, note priority and panel settings. The import toast lists them. Vibrato depth maps approximately to the chip's FMS / LFO speed. Fader-to-register conversion follows the firmware (`TL = 127 - v/2`, `AR = 31 - v/8`, and so on).

## Blast Beats (YMF262 OPL3)
The SD-card song and kit format is not documented. Waiting for the owner's sample files (HANDOVER, Owner's to-do). WOPL import covers OPL3 banks meanwhile.

## Factory presets
40 original presets (`FM_NEW` in `index.html`), all ymfm types (BSD), so removing the LGPL Nuked modules never breaks them:
FM Lush (10), FM Dirty leads (9), FM Bass (7), FM Keys & bells (9), FM Percussion (5). They sit in the Layer scope as `FM chips: <group>` and as voice-preset groups. Engines: OPN2, OPNA, OPNB, OPM, OPL3, OPL2. Levels were set by an offline render (no clipping, not silent); `tests/fm-factory-presets.test.js` re-checks each.
