# Third-party code

...Thunder's synthesis and effects module (`dsp/`), the tracker's track-effects module (`dsp/tfx/`) and the modular
modules' module (`dsp/mods/`), all compiled to WebAssembly (the first two loaded by `index.html`, the third embedded in
`chains/chains-worklet.js` and `waves/waves-worklet.js`), are built from the following MIT-licensed projects. The wrappers
and the build scripts, including a few small patches, are in the `dsp` folder. Effects, oscillators and modules that come
from these projects are given generic names in the app (Cross-mod, Space reverb, Lo-fi, Random generator, Function
generator…); each one's source is credited below and in the app.

## Mutable Instruments: Plaits, Rings, Clouds, Beads, Elements, Warps, Marbles, Tides (and stmlib)

https://github.com/pichenettes/eurorack. Copyright Emilie Gillet.
"Mutable Instruments", "Plaits", "Rings", "Clouds", "Beads", "Elements", "Warps", "Marbles" and "Tides" are names of
Mutable Instruments' products; ...Thunder is not affiliated with or endorsed by Mutable Instruments. Warps is the app's
Cross-mod effect. In the app Plaits is the Macro osc layer type ("Macro osc: based on Plaits by Mutable Instruments (MIT)") and Elements is the Resonator layer type ("Resonator: based on Elements by Mutable Instruments (MIT)"). Marbles is the …chains/…waves Random generator and Tides (2) the Function generator (`dsp/mods/`); the
build script makes two small patches to them (sample-rate-independent time constants in Marbles' clock follower, and a
restart for Tides' clock follower).

## Airwindows: Density, ToTape6, EQ, Pressure4, Galactic, TapeDelay2, DeRez2, PurestDrive, Air3, Verbity2, ToVinyl4, Dubly, Cabs and Tube2

In the app DeRez2 is Lo-fi, PurestDrive is Drive, Air3 is Air, Verbity2 is Room reverb, ToVinyl4 is Vinyl, Dubly is Dub tape,
Cabs is Speaker cab and Tube2 is Tube.

https://github.com/airwindows/airwindows. Copyright (c) 2018 Chris Johnson.

## DaisySP: Chorus, Decimator, Flanger, Phaser, Tremolo, Overdrive, Wavefolder, Autowah, PitchShifter, LadderFilter

https://github.com/electro-smith/DaisySP. Copyright (c) 2020 Electrosmith, Corp. Only the MIT-licensed main library is
used (not the separate DaisySP-LGPL modules).

## Cloud Seed (CloudSeedCore)

https://github.com/GhostNoteAudio/CloudSeedCore. Copyright (c) 2024 Ghost Note Audio / Ghost Note Engineering Ltd.
The app's Space reverb. Its delay buffers are shrunk at build time to fit phones (see `dsp/tfx/build.sh`).

## LXR firmware (lxr/, GPL-3.0, optional)

The Firmware drum, snare, cymbal and hat engines and the LXR kit import are the LXR-02 drum machine's firmware
(https://github.com/erica-synths/lxr-desktop-app, Copyright (C) 2012-2026 Erica Synths), compiled to WebAssembly. Unlike
everything else listed here they are under the **GNU General Public License version 3** with the firmware's additional
terms, and they live entirely in the `lxr` folder with their source, licence and notice (`lxr/NOTICE.md`). The app runs
without that folder. Thunder Plus is not affiliated with or endorsed by Erica Synths; "Erica Synths", "LXR" and "LXR-02"
are Erica Synths' names.

## Ableton Link (link/, GPL-2.0-or-later, optional, desktop app only)

The desktop app's Ableton Link setting uses a native addon built from the Ableton Link SDK
(https://github.com/Ableton/link, tag Link-4.1.1, Copyright 2016 Ableton AG, Berlin) and its bundled asio-standalone
(Christopher M. Kohlhoff, Boost Software License 1.0). Link is under the **GNU General Public License version 2 or later**
(or a separate proprietary licence from Ableton), so the addon is too; it lives entirely in the `link` folder with its
licence and notice (`link/NOTICE.md`), and the SDK's source is fetched at a pinned commit by `link/fetch-sdk.sh`. The app
runs without it (the setting then says "Not available in this build"); the website never has it. "Ableton" and "Ableton
Link" are Ableton AG's names; Thunder Plus is not affiliated with or endorsed by Ableton.

## Nuked OPL3 (dsp/nuked-opl3/, LGPL-2.1-or-later, its own replaceable module)

The OPL3 (Nuked) layer engine is Nuked OPL3 version 1.8, a cycle-accurate emulation of the Yamaha YMF262 (OPL3) chip by
Nuke.YKT (https://github.com/nukeykt/Nuked-OPL3, Copyright (C) 2013-2020 Nuke.YKT). Nuked OPL3 is under the **GNU Lesser
General Public License version 2.1 or later**; its licence text is `dsp/nuked-opl3/LICENSE`. Its source (`opl3.c`,
`opl3.h`) ships in this repository unmodified, in `dsp/nuked-opl3/`, with a small wrapper (`nuked_wasm.c`) and the build
script (`dsp/nuked-opl3/build.sh`). It is compiled to its **own** WebAssembly module, `nuked-opl3/nuked-opl3.wasm`, which is
not linked into any other module: to replace it, change or swap `opl3.c` (or the wasm file), run `sh dsp/nuked-opl3/build.sh`
and reload the app; the app calls the module only through its `nk_*` exports (chip registers, DAC mode, resampler kernel and step, render; listed in `dsp/nuked-opl3/nuked_wasm.c`). The
app runs without the module (OPL3 (Nuked) layers are then silent). In the app: "OPL3: Nuked OPL3 by Nuke.YKT (LGPL-2.1+), a
separate replaceable module". See HANDOVER.md, "If Thunder Plus is ever sold: LGPL obligations (Nuked OPL3)".

## Nuked OPN2 (dsp/nuked-opn2/, LGPL-2.1-or-later, its own replaceable module)

The OPN2 (Nuked) layer engine is Nuked OPN2 version 1.0.9, an emulation of the Yamaha YM3438 / YM2612 (Sega Mega Drive / Genesis
FM) chips by Nuke.YKT (https://github.com/nukeykt/Nuked-OPN2, Copyright (C) 2017-2022 Nuke.YKT). Nuked OPN2 is under the **GNU Lesser
General Public License version 2.1 or later**; its licence text is `dsp/nuked-opn2/LICENSE`. Its source (`ym3438.c`, `ym3438.h`) ships
in this repository unmodified, in `dsp/nuked-opn2/`, with a small wrapper (`nuked_wasm.c`) and the build script
(`dsp/nuked-opn2/build.sh`). It is compiled to its **own** WebAssembly module, `nuked-opn2/nuked-opn2.wasm`, which is not linked into any other
module (not into Nuked OPL3's either; both include Thunder Plus's own resampler code, `dsp/chip-common/chip_resample.h`, as a copy): to replace it,
change or swap `ym3438.c` (or the wasm file), run `sh dsp/nuked-opn2/build.sh` and reload the app. The app runs without the module (OPN2 (Nuked)
layers are then silent). In the app: "OPN2: Nuked OPN2 by Nuke.YKT (LGPL-2.1+), a separate replaceable module". See HANDOVER.md, "If Thunder
Plus is ever sold: LGPL obligations (Nuked OPL3, OPN2 and OPM)".

## Nuked OPM (dsp/nuked-opm/, LGPL-2.1-or-later, its own replaceable module)

The OPM (Nuked) layer engine is Nuked OPM (version 1.0), an emulation of the Yamaha YM2151 (OPM) and YM2164 (OPP) FM chips by Nuke.YKT
(https://github.com/nukeykt/Nuked-OPM, Copyright (C) 2020, 2026 Nuke.YKT). Nuked OPM is under the **GNU Lesser General Public License version 2.1 or later**; its
licence text is `dsp/nuked-opm/LICENSE`. Its source (`opm.c`, `opm.h`) ships in this repository unmodified, in `dsp/nuked-opm/`, with a small wrapper
(`nuked_wasm.c`) and the build script (`dsp/nuked-opm/build.sh`). It is compiled to its **own** WebAssembly module, `nuked-opm/nuked-opm.wasm`, which is not linked into
any other module (not into the Nuked OPL3 or OPN2 modules; all three include Thunder Plus's own resampler code, `dsp/chip-common/chip_resample.h`, as a copy): to replace
it, change or swap `opm.c` (or the wasm file), run `sh dsp/nuked-opm/build.sh` and reload the app. The app runs without the module (OPM (Nuked) layers are then silent).
In the app: "OPM: Nuked OPM by Nuke.YKT (LGPL-2.1+), a separate replaceable module". See HANDOVER.md, "If Thunder Plus is ever sold: LGPL obligations (Nuked OPL3, OPN2 and OPM)".

## ymfm (dsp/ymfm/, BSD-3-Clause, its own replaceable module)

The ymfm layer engines (OPL family, OPLL, OPN family, OPM family) are ymfm, a set of Yamaha FM chip emulations by Aaron Giles
(https://github.com/aaronsgiles/ymfm, commit 7c14828549bcfc0fde5347aa32518eb25386d68b). ymfm is under the **BSD 3-Clause License** (below; also `dsp/ymfm/LICENSE`).
Its source (`dsp/ymfm/src/`) ships in this repository unmodified, with a small wrapper (`ymfm_wasm.cpp`), minimal stand-ins for the C++ standard headers
(`stub/`) and the build script (`dsp/ymfm/build.sh`). It is compiled to **one** WebAssembly module, `ymfm/ymfm.wasm`, for the FM parts only (no ADPCM, PCM or SSG
output), which is not linked into any other module (the Nuked modules are separate). To replace it, change or swap the sources (or the wasm file), run
`sh dsp/ymfm/build.sh` and reload the app; the app runs without the module (the ymfm layers are then silent). In the app: "based on ymfm by Aaron Giles (BSD-3-Clause)".

```
BSD 3-Clause License

Copyright (c) 2021, Aaron Giles
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

---

The Comb resonator, Transient shaper, Trance gate, Multiband squash and Frequency shifter (`dsp/tfx/fx_extra.cc`), and the
…chains Steps, Clock, Repeat and Vocoder modules, are ...Thunder's own code.

All four projects above are released under the MIT License:

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES
OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## …pump effects (pump/): the owner's own code, with pffft

`pump/pump.wasm` (the pump EQ, COMP, LIMIT, CALM, TONE, BAND, WIDE, HEAT and METER bus / master effects) is built from
…pump (https://github.com/matthettich/pump, © wake, the author of Thunder Plus): not third-party code. It includes
**pffft** (Julien Pommier's FFT, in the version with Hayati Ayguen's and Dario Mambro's changes), whose licence (BSD-like, from FFTPACK)
asks for this notice with binary copies:

```
Copyright (c) 2020  Dario Mambro ( dario.mambro@gmail.com )
Copyright (c) 2019  Hayati Ayguen ( h_ayguen@web.de )
Copyright (c) 2013  Julien Pommier ( pommier@modartt.com )

Copyright (c) 2004 the University Corporation for Atmospheric
Research ("UCAR"). All rights reserved. Developed by NCAR's
Computational and Information Systems Laboratory, UCAR,
www.cisl.ucar.edu.

Redistribution and use of the Software in source and binary forms,
with or without modification, is permitted provided that the
following conditions are met:

- Neither the names of NCAR's Computational and Information Systems
Laboratory, the University Corporation for Atmospheric Research,
nor the names of its sponsors or contributors may be used to
endorse or promote products derived from this Software without
specific prior written permission.  

- Redistributions of source code must retain the above copyright
notices, this list of conditions, and the disclaimer below.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions, and the disclaimer below in the
documentation and/or other materials provided with the
distribution.

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING, BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE CONTRIBUTORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS WITH THE
SOFTWARE.
```

## Fonts

The `fonts` folder holds Jost (https://github.com/indestructible-type/Jost, Copyright Owen Earl, indestructible type*;
subset to Latin and the symbols ...Thunder uses) and JetBrains Mono (https://github.com/JetBrains/JetBrainsMono,
Copyright The JetBrains Mono Project Authors). Both are under the SIL Open Font License 1.1, included as
`fonts/OFL-Jost.txt` and `fonts/OFL-JetBrainsMono.txt`. The Matrix skin uses Share Tech Mono
(https://github.com/google/fonts/tree/main/ofl/sharetechmono, Copyright Carrois Type Design), also under the
SIL Open Font License 1.1, included as `fonts/OFL-ShareTechMono.txt`.

## Algorithms used in our own code (no third-party code)

- **Plate reverb** (…chains/…waves): written from the topology published in Jon Dattorro, "Effect Design, Part 1:
  Reverberator and Other Filters", J. Audio Eng. Soc. 45(9), 1997. No code was copied.
- **Spring reverb**, **Ensemble**, **Ring mod**, **Limiter**, **Meter** and the other Oct 2026 utilities are original code.
- **Voice engine** (…Thunder Plus synth slots): original code. Its letter-to-sound rules are written after the English
  rules in H. S. Elovitz et al., "Automatic Translation of English Text to Phonetics by Means of Letter-to-Sound
  Rules", NRL Report 7948 (US Naval Research Laboratory, 1976), a US government work in the public domain; the
  formant synthesizer follows the published design of D. H. Klatt, "Software for a cascade/parallel formant
  synthesizer", JASA 67(3), 1980. No code was copied.
- **Degrade** (pad FX, track FX, …chains/…waves module): original code.
- **Resonator** (pad FX, track FX, …chains/…waves module): original code.
- **Pluck string / String** (Karplus–Strong, after K. Karplus and A. Strong, "Digital Synthesis of Plucked-String and Drum Timbres", Computer Music Journal 7(2), 1983): original code.
- **Effects added Oct 2026 (pads, track FX and …chains/…waves modules), all original code written from published descriptions:**
  - Spectral and Extreme stretch: the short-time Fourier transform and phase vocoder (Crochiere 1980; Flanagan & Golden
    1966); the stretch follows Nasca's published description of phase-randomised extreme stretching. No Paulstretch code
    (it is GPL) was used or translated.
  - Convolution reverb: partitioned FFT convolution (Gardner 1995; Wefers 2015); its built-in impulse responses use the
    image method for early reflections (Allen & Berkley 1979) and velvet noise (Karjalainen & Järveläinen 2007), and RBJ
    "Audio EQ Cookbook" filters for the cab and telephone types.
  - Pitch correct: YIN pitch detection (de Cheveigné & Kawahara 2002) and pitch-synchronous splicing (PSOLA).
  - Vowel filter: formant frequencies after Peterson & Barney (1952).
  - Reverse echo's Swell: a feedback delay network (Jot & Chaigne 1991).
  - Rotary speaker, Granular delay, Envelope filter, and the module versions of Flex, Step gate, Retrigger, Pitch delay
    and Pitch reverb.
- **Synth engines added Oct 2026, original code:** Vector (vector synthesis and wave sequencing), Scanned (after
  Verplank, Mathews & Shaw, "Scanned Synthesis", ICMC 2000), Resynth (sinusoidal analysis and resynthesis after McAulay &
  Quatieri 1986 and Serra's spectral modelling; YIN for the pitch; Grandke 1983 for the frequency estimates), Bytebeat
  (a formula compiler of our own; the classic formulas among its presets are the short one-liners shared by viznut and
  others in 2011), and Chaos (the Lorenz, Rössler, Chua, Thomas and Duffing systems and the logistic and Hénon maps,
  integrated from their published equations).

## Third-party sounds: Adventure Kid Waveforms (AKWF), the Table engine's starter tables

`wavetables/*.json` are the Table engine's starter tables, made by `tools/akwf-tables.mjs` from single-cycle waveforms of
AKWF-FREE by Kristoffer Ekstrand (Adventure Kid), https://github.com/KristofferKarlAxelEkstrand/AKWF-FREE, dedicated to the
public domain under **CC0 1.0 Universal** (full text in `wavetables/AKWF-LICENSE.md`). CC0 asks for nothing, so they need
no notice; the credit is a courtesy. The waves are stacked into tables, reordered, thinned to 64 frames and stored as
partials; a pad that loads one keeps its own copy in the song.

## Third-party sounds: FluidR3 Mono GM (General MIDI SoundFont)

`sounds/FluidR3Mono_GM.sf3` is the General MIDI sound set used by Engine: SoundFont (downloaded by the app on first use).
It is MuseScore's MS_General v0.1 fork of FluidR3Mono_GM, from https://github.com/musescore/MuseScore (`share/sound`),
MIT-licensed; its full notice is in `sounds/FluidR3Mono_License.md`, which must travel with it.

FluidR3 (original version) by Frank Wen, Copyright © 2000-2002, 2008. Mono conversion (FluidR3Mono) by Michael Cowgill,
Copyright © 2014-17. Adaptation for MS_General.sf2 by S. Christian Collins, Copyright © 2018. Temple Blocks instrument
provided by Ethan Winer, Copyright © 2002. Drumline Percussion provided by Michael Schorsch, Copyright © 2016.
Released under the MIT license (see `sounds/FluidR3Mono_License.md`).

The SoundFont player itself (the .sf2/.sf3 parser and voice code in `index.html`) is original code written from the
SoundFont 2.04 specification. The Piano, Tine EP, Organ and Swarm engines are original code with no third-party sources.

## FM patch importers (fm-import/, our own code)

Written from the published file-format documentation / source of: Twisted Electrons MEGAfm firmware (ISC), libOPNMIDI / libADLMIDI WOPN / WOPL specs, Furnace instrument format, DefleMask TFI / DMP, VOPM. No third-party code or banks are included or bundled.

## Pump drums (core/pump-drums.js, our own code)

Ported from the owner's pump repo (`fm1/app/drums.h`). Its fast sine and power-of-two use the same constants as `fastmath.h` in fm1-base (Mozilla Public License 2.0), restated in JavaScript. No fm1-base file is included.
