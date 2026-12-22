# …waves and …chains: factual inventory (appendix to 2026-12-modular-gap.md)


Read-only survey, 21 Dec 2026. Web app = worktree at `f9c22bc` (beta). Native = `origin/native` at `28a4561`; its copies of both worklets are byte-identical to the beta ones (diffed).

**File shorthand.** `cw:` chains/chains-worklet.js · `ww:` waves/waves-worklet.js · `ce:` chains/index.html · `we:` waves/index.html · `ix:` index.html · `n/` native/core/src/ on origin/native.
Module names are the code's own type keys. **Read, not run:** the only code executed was loading both worklets in Node to dump `MODULES`, plus one small …waves patch (4 blocks, web engine) to check the two behaviours marked "Node run". Statements marked *(inferred)* follow from the code but were not tested.

## 0. What changed since the 13 Nov UX audit
Its engine map (`docs/audits/2026-11-13-waves-chains-ux.md`) is out of date in these points. All of these exist now:
- Summing of several cables into one input (`connect` ce:4309, we:3927) and feedback cables marked `fb` (ce:4265-4299; engine cw:6107-6120).
- Send / Receive "invisible cables" (cw:5811-5873).
- Groups that follow their members and collapse to one block (ce:4797-4853), comments and rename (ce:2375-2436), Mini / Compact views (ce:3713-3873), narrow modules (ce:2140-2156), Play / Edit lock (`setMode` ce:5741), snap / align / tidy (ce:2327-2343), Scope, Expression, maths / logic / clock modules.
- Patch knobs KN1-KN8 driven by the tracker (cw:1960-1979).
- Still absent: true nesting, exposed macro controls, a panel / performance view, an event signal, sample playback.

## 1. Module lists

148 types in …chains, 133 in …waves; 123 are in both (the generated-by-copy SHARED block, cw:5877-5894, ww:5769). Registries: cw:6094-6102, ww:5840-5843.
- **…chains only (25):** ptube psnap pgate pecho pspring pverb pgrain pvox ptune pcrush pswirl pstutter ptwang, trackIn, chainOut, scin, scout, sccomp, resample, vocoder, morph, smixer, osc, wnoise, repeat.
- **…waves only (10):** hostIn, seq, out, vco, fm, additive, noise, plaits, elements, string.
- 17 types are in both but outside the SHARED block, so each file has its own copy: vcf, vca, mixer, eq, comp, saturation, tape, chorus, crush, delay, reverb, rings, clouds, lfo, adsr, random, atten. In …waves `vcf` and `vca` are **single-channel** (one `in`, one `out`); in …chains they are stereo (compare ww:280-306 with cw:77-107).

Port kinds: **a** audio, **c** control (`cv`), **g** gate. `in(L/R)` = `in` + `inR`. "Knobs" = declared parameters; **every parameter that is not marked `fixed` in the editor also has its own modulation jack** (`p:<name>`), not repeated here. "Web line" = the definition's line in that worklet. "Native" = where its C++ factory is registered, under `n/`.

**Native has every module of both lists**: the generated tables `n/chains/ctable.inc` and `n/waves/wtable.inc` list exactly the same type keys as the worklets, and each key resolves to a registered factory. Caveat: `marbles` and `tides` fall back to a silent stub in a build without that library (`n/chains/cmods.cpp:389-393`), and the effects, `plaits`/`elements` and pump modules need their libraries in the build (`chains_have_lib`, `n/chains/cmods.cpp`; `n/waves/waves.h`, `Host::haveEffects/havePE`).

### 1a. …chains (148)
| Module key | Category | Inputs | Outputs | Knobs | Web line | Native |
|---|---|---|---|---|---|---|
| trackIn | In and out | - | out(L/R):a | 2 | 402 | chains/cmods.cpp:364 |
| scin (display) | In and out | - | out:a env:c duck:c | 4 | 475 | chains/cmods.cpp:365 |
| scout (display) | In and out | in(L/R):a | - | 2 | 530 | chains/cmods.cpp:365 |
| resample | In and out | in(L/R):a | out(L/R):a | 4 | 420 | chains/cmods.cpp:365 |
| chainOut | In and out | in(L/R):a | - | 2 | 455 | chains/cmods.cpp:364 |
| blipdrum (display) | Sound sources | t1:g t2:g t3:g t4:g t5:g t6:g t7:g t8:g | out(L/R):a | 77 | 2210 | modfx/mod_misc.cpp:333 |
| bytebeat | Sound sources | pitch:c reset:g | out:a | 8 | 5227 | modfx/mod_gen.cpp:174 |
| osc | Sound sources | fm:c sync:g | out:a | 4 | 313 | chains/cmods.cpp:364 |
| wnoise | Sound sources | - | out:a | 2 | 338 | chains/cmods.cpp:364 |
| width | Mix and level | in(L/R):a | out(L/R):a | 3 | 972 | modfx/mod_stereo.cpp:263 |
| meter (display) | Mix and level | in(L/R):a | out(L/R):a | 1 | 1046 | modfx/mod_stereo.cpp:265 |
| utility | Mix and level | in(L/R):a | out(L/R):a | 5 | 1098 | modfx/mod_stereo.cpp:267 |
| scope (display) | Mix and level | a:a b:a trig:g | - | 5 | 1613 | waves/wmods.cpp:861 |
| vca | Mix and level | in(L/R):a cv:c | out(L/R):a | 1 | 103 | chains/cmods.cpp:364 |
| mixer (display) | Mix and level | in1..in16:a | out:a | 18 | 130 | chains/cmods.cpp:364 |
| smixer (display) | Mix and level | in1..in16 + R:a | out(L/R):a | 34 | 152 | chains/cmods.cpp:364 |
| transient (display) | Dynamics | in(L/R):a | out(L/R):a | 4 | 698 | waves/wmods.cpp:867 |
| ott (display) | Dynamics | in(L/R):a | out(L/R):a | 6 | 704 | waves/wmods.cpp:868 |
| limiter (display) | Dynamics | in(L/R):a | out(L/R):a | 3 | 1067 | modfx/mod_stereo.cpp:266 |
| compressor (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 8 | 5600 | modfx/mod_basic.cpp:337 |
| ngate (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 6 | 5717 | modfx/mod_basic.cpp:340 |
| buscomp (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 8 | 5650 | modfx/mod_basic.cpp:338 |
| glue (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 12 | 5679 | modfx/mod_basic.cpp:339 |
| psnap | Dynamics | in(L/R):a | out(L/R):a | 13 | 5914 | chains/cmods2.cpp:261 |
| comp (display) | Dynamics | in(L/R):a | out(L/R):a | 5 | 218 | waves/wmods.cpp:863 |
| sccomp (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 7 | 500 | chains/cmods.cpp:365 |
| autowah | Filters and EQ | in(L/R):a | out(L/R):a | 3 | 665 | waves/wmods.cpp:865 |
| ladder | Filters and EQ | in(L/R):a | out(L/R):a | 5 | 671 | waves/wmods.cpp:866 |
| air | Filters and EQ | in(L/R):a | out(L/R):a | 2 | 688 | waves/wmods.cpp:867 |
| blades | Filters and EQ | in(L/R):a cutoff:c res:c | out(L/R):a | 5 | 900 | modfx/mod_filters.cpp:122 |
| vowel | Filters and EQ | in(L/R):a vowel:c | out(L/R):a | 9 | 4461 | modfx/mod_voice.cpp:421 |
| envfilt | Filters and EQ | in(L/R):a sc:a | out(L/R):a env:c | 11 | 4723 | modfx/mod_voice.cpp:425 |
| filter | Filters and EQ | in(L/R):a | out(L/R):a | 9 | 5518 | modfx/mod_basic.cpp:335 |
| cut | Filters and EQ | in(L/R):a | out(L/R):a | 3 | 5565 | modfx/mod_basic.cpp:336 |
| vcf | Filters and EQ | in(L/R):a cutoff:c | out(L/R):a | 3 | 78 | chains/cmods.cpp:364 |
| eq | Filters and EQ | in(L/R):a | out(L/R):a | 8 | 216 | waves/wmods.cpp:863 |
| onepole | Building blocks | in:a | lp:a hp:a | 1 | 1655 | modfx/mod_filters.cpp:123 |
| allpass | Building blocks | in:a | out:a | 4 | 1669 | modfx/mod_filters.cpp:124 |
| dcblock | Building blocks | in:a | out:a | 1 | 1693 | modfx/mod_filters.cpp:125 |
| midside | Building blocks | in(L/R):a | out(L/R):a | 1 | 1706 | modfx/mod_filters.cpp:126 |
| dline | Building blocks | in:a tmod:c | out:a | 5 | 1724 | modfx/mod_delays.cpp:117 |
| odrive | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | 659 | waves/wmods.cpp:865 |
| folder | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | 662 | waves/wmods.cpp:865 |
| lofi | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | 682 | waves/wmods.cpp:866 |
| drive | Drive and lo-fi | in(L/R):a | out(L/R):a | 1 | 685 | modfx/mod_voice.cpp:381 |
| vinyl | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | 710 | waves/wmods.cpp:868 |
| dub | Drive and lo-fi | in(L/R):a | out(L/R):a | 2 | 713 | waves/wmods.cpp:868 |
| cab | Drive and lo-fi | in(L/R):a | out(L/R):a | 6 | 716 | waves/wmods.cpp:869 |
| tube | Drive and lo-fi | in(L/R):a | out(L/R):a | 2 | 719 | waves/wmods.cpp:869 |
| degrade | Drive and lo-fi | in(L/R):a | out(L/R):a | 7 | 2399 | modfx/mod_misc.cpp:336 |
| ptube | Drive and lo-fi | in(L/R):a | out(L/R):a | 14 | 5914 | chains/cmods2.cpp:261 |
| pcrush | Drive and lo-fi | in(L/R):a | out(L/R):a | 16 | 5914 | chains/cmods2.cpp:261 |
| saturation | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | 225 | waves/wmods.cpp:863 |
| tape | Drive and lo-fi | in(L/R):a | out(L/R):a | 6 | 227 | waves/wmods.cpp:863 |
| crush | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | 231 | waves/wmods.cpp:864 |
| flanger | Modulation effects | in(L/R):a | out(L/R):a | 5 | 653 | waves/wmods.cpp:865 |
| tremolo | Modulation effects | in(L/R):a | out(L/R):a | 3 | 656 | waves/wmods.cpp:865 |
| xmod | Modulation effects | in(L/R):a | out(L/R):a | 7 | 674 | waves/wmods.cpp:866 |
| fshift | Modulation effects | in(L/R):a | out(L/R):a | 3 | 707 | waves/wmods.cpp:868 |
| meta | Modulation effects | in(L/R):a mod:a | out(L/R):a | 3 | 926 | modfx/mod_stereo.cpp:261 |
| phaser | Modulation effects | in(L/R):a cv:c | out(L/R):a | 6 | 941 | modfx/mod_stereo.cpp:262 |
| ringmod | Modulation effects | in(L/R):a car:a freq:c | out(L/R):a | 6 | 1123 | modfx/mod_stereo.cpp:268 |
| ensemble | Modulation effects | in(L/R):a | out(L/R):a | 5 | 1356 | modfx/mod_stereo.cpp:269 |
| dimension | Modulation effects | in(L/R):a | out(L/R):a | 3 | 2029 | modfx/mod_delays.cpp:118 |
| rotary | Modulation effects | in(L/R):a fast:g | out(L/R):a | 6 | 4519 | modfx/mod_voice.cpp:422 |
| autopan | Modulation effects | in(L/R):a | out(L/R):a | 5 | 5747 | modfx/mod_basic.cpp:341 |
| pswirl | Modulation effects | in(L/R):a | out(L/R):a | 13 | 5914 | chains/cmods2.cpp:261 |
| chorus | Modulation effects | in(L/R):a | out(L/R):a | 5 | 229 | waves/wmods.cpp:864 |
| pingpong | Delays | in(L/R):a | out(L/R):a | 6 | 991 | modfx/mod_stereo.cpp:264 |
| bbd | Delays | in(L/R):a time:c | out(L/R):a | 8 | 2055 | modfx/mod_delays.cpp:119 |
| pdelay | Delays | in(L/R):a | out(L/R):a | 7 | 3270 | waves/wmods.cpp:862 |
| gdelay | Delays | in(L/R):a | out(L/R):a | 13 | 4599 | modfx/mod_voice.cpp:423 |
| reverse | Delays | in(L/R):a | out(L/R):a | 8 | 4663 | modfx/mod_voice.cpp:266 |
| sdelay | Delays | in(L/R):a | out(L/R):a | 8 | 5485 | modfx/mod_basic.cpp:334 |
| pecho | Delays | in(L/R):a | out(L/R):a | 24 | 5914 | chains/cmods2.cpp:261 |
| delay | Delays | in(L/R):a | out(L/R):a | 6 | 223 | modfx/mod_misc.cpp:23 |
| space | Reverbs | in(L/R):a | out(L/R):a | 8 | 679 | waves/wmods.cpp:866 |
| room | Reverbs | in(L/R):a | out(L/R):a | 4 | 691 | waves/wmods.cpp:867 |
| spring | Reverbs | in(L/R):a | out(L/R):a | 6 | 1151 | modfx/mod_reverbs.cpp:206 |
| plate | Reverbs | in(L/R):a | out(L/R):a | 6 | 1201 | modfx/mod_reverbs.cpp:207 |
| lverb | Reverbs | in(L/R):a | out(L/R):a | 5 | 1275 | modfx/mod_reverbs.cpp:208 |
| preverb | Reverbs | in(L/R):a | out(L/R):a | 7 | 3282 | waves/wmods.cpp:862 |
| convolve | Reverbs | in(L/R):a | out(L/R):a | 8 | 3765 | modfx/mod_convolve.cpp:582 |
| pspring | Reverbs | in(L/R):a | out(L/R):a | 13 | 5914 | chains/cmods2.cpp:261 |
| pverb | Reverbs | in(L/R):a | out(L/R):a | 25 | 5914 | chains/cmods2.cpp:261 |
| reverb | Reverbs | in(L/R):a | out(L/R):a | 5 | 220 | waves/wmods.cpp:863 |
| comb | Resonators | in(L/R):a | out(L/R):a | 5 | 695 | waves/wmods.cpp:867 |
| reson | Resonators | in(L/R):a note:c | out(L/R):a | 7 | 2385 | modfx/mod_misc.cpp:335 |
| ptwang | Resonators | in(L/R):a | out(L/R):a | 19 | 5914 | chains/cmods2.cpp:261 |
| rings | Resonators | in(L/R):a pitch:c | out(L/R):a | 9 | 233 | waves/wmods.cpp:864 |
| pshift | Pitch and voice | in(L/R):a | out(L/R):a | 4 | 668 | waves/wmods.cpp:866 |
| harm | Pitch and voice | in(L/R):a | out(L/R):a | 10 | 2106 | modfx/mod_misc.cpp:332 |
| autotune | Pitch and voice | in(L/R):a note:c | out(L/R):a pitch:c gate:g | 6 | 4356 | modfx/mod_voice.cpp:420 |
| pvox | Pitch and voice | in(L/R):a | out(L/R):a | 23 | 5914 | chains/cmods2.cpp:261 |
| ptune | Pitch and voice | in(L/R):a | out(L/R):a | 32 | 5914 | chains/cmods2.cpp:261 |
| vocoder | Pitch and voice | in(L/R):a | out(L/R):a | 6 | 564 | chains/cmods.cpp:365 |
| beads | Granular and spectral | in(L/R):a | out(L/R):a | 10 | 649 | waves/wmods.cpp:864 |
| spectral | Granular and spectral | in(L/R):a | out(L/R):a | 6 | 3416 | modfx/mod_spectral.cpp:335 |
| stretch | Granular and spectral | in(L/R):a | out(L/R):a | 5 | 3575 | modfx/mod_spectral.cpp:335 |
| pgrain | Granular and spectral | in(L/R):a | out(L/R):a | 24 | 5914 | chains/cmods2.cpp:261 |
| morph (display) | Granular and spectral | in(L/R):a inB:a inBR:a | out(L/R):a | 7 | 5990 | chains/cmods.cpp:365 |
| clouds | Granular and spectral | in(L/R):a | out(L/R):a | 12 | 237 | waves/wmods.cpp:864 |
| tgate | Rhythmic effects | in(L/R):a | out(L/R):a | 5 | 701 | waves/wmods.cpp:868 |
| flex | Rhythmic effects | in(L/R):a pat:c | out(L/R):a | 3 | 3225 | modfx/mod_clk.cpp:89 |
| sgate | Rhythmic effects | in(L/R):a pat:c | out(L/R):a | 7 | 3239 | modfx/mod_clk.cpp:90 |
| retrig | Rhythmic effects | in(L/R):a trig:g | out(L/R):a | 6 | 3255 | modfx/mod_clk.cpp:91 |
| pump | Rhythmic effects | in(L/R):a | out(L/R):a | 4 | 5772 | modfx/mod_basic.cpp:342 |
| pgate | Rhythmic effects | in(L/R):a | out(L/R):a | 47 | 5914 | chains/cmods2.cpp:261 |
| pstutter | Rhythmic effects | in(L/R):a | out(L/R):a | 24 | 5914 | chains/cmods2.cpp:261 |
| repeat | Rhythmic effects | in(L/R):a gate:g | out(L/R):a | 6 | 360 | chains/cmods.cpp:364 |
| steps | Modulation sources | clock:g reset:g | out:c gate:g | 12 | 1410 | modfx/mod_cv.cpp:582 |
| chaos | Modulation sources | rate:c reset:g | x:c y:c z:c out:a trig:g | 5 | 5260 | modfx/mod_gen.cpp:175 |
| marbles | Modulation sources | clock:g reset:g xclock:g dejavu:c | t1:g t2:g t3:g x1:c x2:c x3:c y:c | 25 | 5395 | modfx/mod_mods.cpp:120 |
| tides | Modulation sources | trig:g clock:g pitch:c | out1:c out2:c out3:c out4:c | 11 | 5433 | modfx/mod_mods.cpp:121 |
| lfo | Modulation sources | reset:g | out:c | 4 | 243 | waves/wmods.cpp:861 |
| adsr | Modulation sources | gate:g | out:c | 5 | 261 | waves/wmods.cpp:861 |
| random | Modulation sources | clock:g | out:c | 3 | 281 | waves/wmods.cpp:861 |
| logic | Clocks and rhythm | a:g b:g | and:g or:g xor:g not:g | 1 | 1399 | modfx/mod_cv.cpp:581 |
| divider | Clocks and rhythm | clock:g reset:g | d2:g d4:g d8:g n:g | 1 | 1982 | modfx/mod_cv.cpp:598 |
| euclid | Clocks and rhythm | clock:g reset:g | gate:g accent:g | 5 | 2004 | modfx/mod_cv.cpp:599 |
| clock | Clocks and rhythm | reset:g | gate:g ramp:c bar:c | 4 | 1433 | modfx/mod_cv.cpp:583 |
| clkmul | Clocks and rhythm | clock:g reset:g | out:g | 2 | 1458 | modfx/mod_cv.cpp:584 |
| chance | Clocks and rhythm | in:g reset:g | out:g other:g | 2 | 1480 | modfx/mod_cv.cpp:585 |
| counter | Clocks and rhythm | clock:g reset:g | step:c end:g | 2 | 1499 | modfx/mod_cv.cpp:586 |
| stepsw | Clocks and rhythm | i1:a i2:a i3:a i4:a clock:g reset:g | out:a | 2 | 1517 | modfx/mod_cv.cpp:587 |
| burst | Clocks and rhythm | trig:g | out:g level:c | 4 | 1546 | modfx/mod_cv.cpp:588 |
| gatedly | Clocks and rhythm | in:g | out:g | 2 | 1567 | modfx/mod_cv.cpp:589 |
| flipflop | Clocks and rhythm | toggle:g set:g reset:g | q:g nq:g | 0 | 1586 | modfx/mod_cv.cpp:590 |
| life (display) | Clocks and rhythm | clock:g reset:g | g1:g g2:g g3:g g4:g g5:g g6:g g7:g g8:g any:g count:c | 15 | 2271 | modfx/mod_misc.cpp:334 |
| envfol | Audio to control | in:a | out:c gate:g | 5 | 727 | modfx/mod_cv.cpp:575 |
| gateex | Audio to control | in:a | out:g env:c | 3 | 744 | modfx/mod_cv.cpp:576 |
| pitchfol | Audio to control | in:a | out:c gate:g | 5 | 762 | modfx/mod_cv.cpp:600 |
| pitchtrk | Audio to control | in:a | out:c note:c gate:g trig:g env:c | 7 | 787 | modfx/mod_cv.cpp:601 |
| slew | Control utilities | in:c | out:c | 2 | 830 | modfx/mod_cv.cpp:577 |
| snh | Control utilities | in:c trig:g | out:c noise:c | 3 | 842 | modfx/mod_cv.cpp:578 |
| quant | Control utilities | in:c | out:c | 3 | 862 | modfx/mod_cv.cpp:579 |
| math | Control utilities | a:c b:c | sum:c diff:c mul:c min:c max:c | 2 | 1387 | modfx/mod_cv.cpp:580 |
| rect | Control utilities | in:c | inv:c abs:c pos:c neg:c | 0 | 1881 | modfx/mod_cv.cpp:591 |
| scale | Control utilities | in:c | out:c | 5 | 1893 | modfx/mod_cv.cpp:592 |
| compare | Control utilities | a:c b:c | gt:g lt:g | 2 | 1906 | modfx/mod_cv.cpp:593 |
| switch | Control utilities | a:a b:a sel:g | out:a | 2 | 1919 | modfx/mod_cv.cpp:594 |
| xfade | Control utilities | a:a b:a mixin:c | out:a | 2 | 1938 | modfx/mod_cv.cpp:595 |
| const | Control utilities | - | out:c | 2 | 1953 | modfx/mod_cv.cpp:596 |
| knob | Control utilities | - | out:c | 4 | 1965 | modfx/mod_cv.cpp:597 |
| expr (text) (display) | Control utilities | a:a b:a c:c d:c | out:a | 2 | 1853 | waves/wmods.cpp:861 |
| atten | Control utilities | in:c | out:c | 2 | 299 | waves/wmods.cpp:861 |
| send (text) | More / Utilities | in(L/R):a | - | 1 | 5822 | waves/wmods.cpp:861 |
| recv (text) | More / Utilities | - | out(L/R):a | 1 | 5823 | waves/wmods.cpp:861 |

### 1b. …waves (133)
Scope: "shared" = always one copy; "per voice if fed by a voice" = one copy per voice when a per-voice module feeds it.

| Module key | Category | Inputs | Outputs | Knobs | Scope | Web line | Native |
|---|---|---|---|---|---|---|---|
| out | In and out | in(L/R):a | - | 2 | shared | 510 | waves/wmods.cpp:861 |
| blipdrum (display) | Sound sources | t1:g t2:g t3:g t4:g t5:g t6:g t7:g t8:g | out(L/R):a | 77 | shared | 2102 | modfx/mod_misc.cpp:333 |
| bytebeat | Sound sources | pitch:c reset:g | out:a | 8 | shared | 5119 | modfx/mod_gen.cpp:174 |
| string | Sound sources | pitch:c gate:g | out:a | 6 | per voice if fed by a voice | 5825 | waves/wmods.cpp:861 |
| vco | Sound sources | pitch:c fm:c | out:a | 3 | per voice if fed by a voice | 98 | waves/wmods.cpp:860 |
| fm | Sound sources | pitch:c fm:c index:c | out:a | 5 | per voice if fed by a voice | 118 | waves/wmods.cpp:860 |
| additive | Sound sources | pitch:c gate:g | out:a | 4 | per voice if fed by a voice | 157 | waves/wmods.cpp:860 |
| noise | Sound sources | pitch:c | out:a | 3 | per voice if fed by a voice | 185 | waves/wmods.cpp:860 |
| plaits | Sound sources | pitch:c gate:g timbre:c morph:c harmonics:c | out:a aux:a | 6 | per voice if fed by a voice | 226 | waves/wmods.cpp:860 |
| elements | Sound sources | pitch:c gate:g strength:c | out:a aux:a | 13 | per voice if fed by a voice | 254 | waves/wmods.cpp:860 |
| width | Mix and level | in(L/R):a | out(L/R):a | 3 | shared | 864 | modfx/mod_stereo.cpp:263 |
| meter (display) | Mix and level | in(L/R):a | out(L/R):a | 1 | shared | 938 | modfx/mod_stereo.cpp:265 |
| utility | Mix and level | in(L/R):a | out(L/R):a | 5 | shared | 990 | modfx/mod_stereo.cpp:267 |
| scope (display) | Mix and level | a:a b:a trig:g | - | 5 | shared | 1505 | waves/wmods.cpp:861 |
| vca | Mix and level | in:a cv:c | out:a | 1 | per voice if fed by a voice | 302 | waves/wmods.cpp:860 |
| mixer (display) | Mix and level | in1..in16:a | out:a | 18 | per voice if fed by a voice | 316 | waves/wmods.cpp:860 |
| transient (display) | Dynamics | in(L/R):a | out(L/R):a | 4 | shared | 590 | waves/wmods.cpp:867 |
| ott (display) | Dynamics | in(L/R):a | out(L/R):a | 6 | shared | 596 | waves/wmods.cpp:868 |
| limiter (display) | Dynamics | in(L/R):a | out(L/R):a | 3 | shared | 959 | modfx/mod_stereo.cpp:266 |
| compressor (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 8 | shared | 5492 | modfx/mod_basic.cpp:337 |
| ngate (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 6 | shared | 5609 | modfx/mod_basic.cpp:340 |
| buscomp (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 8 | shared | 5542 | modfx/mod_basic.cpp:338 |
| glue (display) | Dynamics | in(L/R):a sc:a | out(L/R):a | 12 | shared | 5571 | modfx/mod_basic.cpp:339 |
| comp (display) | Dynamics | in(L/R):a | out(L/R):a | 5 | shared | 384 | waves/wmods.cpp:863 |
| autowah | Filters and EQ | in(L/R):a | out(L/R):a | 3 | shared | 557 | waves/wmods.cpp:865 |
| ladder | Filters and EQ | in(L/R):a | out(L/R):a | 5 | shared | 563 | waves/wmods.cpp:866 |
| air | Filters and EQ | in(L/R):a | out(L/R):a | 2 | shared | 580 | waves/wmods.cpp:867 |
| blades | Filters and EQ | in(L/R):a cutoff:c res:c | out(L/R):a | 5 | shared | 792 | modfx/mod_filters.cpp:122 |
| vowel | Filters and EQ | in(L/R):a vowel:c | out(L/R):a | 9 | shared | 4353 | modfx/mod_voice.cpp:421 |
| envfilt | Filters and EQ | in(L/R):a sc:a | out(L/R):a env:c | 11 | shared | 4615 | modfx/mod_voice.cpp:425 |
| filter | Filters and EQ | in(L/R):a | out(L/R):a | 9 | shared | 5410 | modfx/mod_basic.cpp:335 |
| cut | Filters and EQ | in(L/R):a | out(L/R):a | 3 | shared | 5457 | modfx/mod_basic.cpp:336 |
| vcf | Filters and EQ | in:a cutoff:c | out:a | 3 | per voice if fed by a voice | 281 | waves/wmods.cpp:860 |
| eq | Filters and EQ | in(L/R):a | out(L/R):a | 8 | shared | 382 | waves/wmods.cpp:863 |
| onepole | Building blocks | in:a | lp:a hp:a | 1 | per voice if fed by a voice | 1547 | modfx/mod_filters.cpp:123 |
| allpass | Building blocks | in:a | out:a | 4 | per voice if fed by a voice | 1561 | modfx/mod_filters.cpp:124 |
| dcblock | Building blocks | in:a | out:a | 1 | per voice if fed by a voice | 1585 | modfx/mod_filters.cpp:125 |
| midside | Building blocks | in(L/R):a | out(L/R):a | 1 | per voice if fed by a voice | 1598 | modfx/mod_filters.cpp:126 |
| dline | Building blocks | in:a tmod:c | out:a | 5 | per voice if fed by a voice | 1616 | modfx/mod_delays.cpp:117 |
| odrive | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | shared | 551 | waves/wmods.cpp:865 |
| folder | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | shared | 554 | waves/wmods.cpp:865 |
| lofi | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | shared | 574 | waves/wmods.cpp:866 |
| drive | Drive and lo-fi | in(L/R):a | out(L/R):a | 1 | shared | 577 | modfx/mod_voice.cpp:381 |
| vinyl | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | shared | 602 | waves/wmods.cpp:868 |
| dub | Drive and lo-fi | in(L/R):a | out(L/R):a | 2 | shared | 605 | waves/wmods.cpp:868 |
| cab | Drive and lo-fi | in(L/R):a | out(L/R):a | 6 | shared | 608 | waves/wmods.cpp:869 |
| tube | Drive and lo-fi | in(L/R):a | out(L/R):a | 2 | shared | 611 | waves/wmods.cpp:869 |
| degrade | Drive and lo-fi | in(L/R):a | out(L/R):a | 7 | shared | 2291 | modfx/mod_misc.cpp:336 |
| saturation | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | shared | 391 | waves/wmods.cpp:863 |
| tape | Drive and lo-fi | in(L/R):a | out(L/R):a | 6 | shared | 393 | waves/wmods.cpp:863 |
| crush | Drive and lo-fi | in(L/R):a | out(L/R):a | 4 | shared | 397 | waves/wmods.cpp:864 |
| flanger | Modulation effects | in(L/R):a | out(L/R):a | 5 | shared | 545 | waves/wmods.cpp:865 |
| tremolo | Modulation effects | in(L/R):a | out(L/R):a | 3 | shared | 548 | waves/wmods.cpp:865 |
| xmod | Modulation effects | in(L/R):a | out(L/R):a | 7 | shared | 566 | waves/wmods.cpp:866 |
| fshift | Modulation effects | in(L/R):a | out(L/R):a | 3 | shared | 599 | waves/wmods.cpp:868 |
| meta | Modulation effects | in(L/R):a mod:a | out(L/R):a | 3 | shared | 818 | modfx/mod_stereo.cpp:261 |
| phaser | Modulation effects | in(L/R):a cv:c | out(L/R):a | 6 | shared | 833 | modfx/mod_stereo.cpp:262 |
| ringmod | Modulation effects | in(L/R):a car:a freq:c | out(L/R):a | 6 | shared | 1015 | modfx/mod_stereo.cpp:268 |
| ensemble | Modulation effects | in(L/R):a | out(L/R):a | 5 | shared | 1248 | modfx/mod_stereo.cpp:269 |
| dimension | Modulation effects | in(L/R):a | out(L/R):a | 3 | shared | 1921 | modfx/mod_delays.cpp:118 |
| rotary | Modulation effects | in(L/R):a fast:g | out(L/R):a | 6 | shared | 4411 | modfx/mod_voice.cpp:422 |
| autopan | Modulation effects | in(L/R):a | out(L/R):a | 5 | shared | 5639 | modfx/mod_basic.cpp:341 |
| chorus | Modulation effects | in(L/R):a | out(L/R):a | 5 | shared | 395 | waves/wmods.cpp:864 |
| pingpong | Delays | in(L/R):a | out(L/R):a | 6 | shared | 883 | modfx/mod_stereo.cpp:264 |
| bbd | Delays | in(L/R):a time:c | out(L/R):a | 8 | shared | 1947 | modfx/mod_delays.cpp:119 |
| pdelay | Delays | in(L/R):a | out(L/R):a | 7 | shared | 3162 | waves/wmods.cpp:862 |
| gdelay | Delays | in(L/R):a | out(L/R):a | 13 | shared | 4491 | modfx/mod_voice.cpp:423 |
| reverse | Delays | in(L/R):a | out(L/R):a | 8 | shared | 4555 | modfx/mod_voice.cpp:266 |
| sdelay | Delays | in(L/R):a | out(L/R):a | 8 | shared | 5377 | modfx/mod_basic.cpp:334 |
| delay | Delays | in(L/R):a | out(L/R):a | 6 | shared | 389 | modfx/mod_misc.cpp:23 |
| space | Reverbs | in(L/R):a | out(L/R):a | 8 | shared | 571 | waves/wmods.cpp:866 |
| room | Reverbs | in(L/R):a | out(L/R):a | 4 | shared | 583 | waves/wmods.cpp:867 |
| spring | Reverbs | in(L/R):a | out(L/R):a | 6 | shared | 1043 | modfx/mod_reverbs.cpp:206 |
| plate | Reverbs | in(L/R):a | out(L/R):a | 6 | shared | 1093 | modfx/mod_reverbs.cpp:207 |
| lverb | Reverbs | in(L/R):a | out(L/R):a | 5 | shared | 1167 | modfx/mod_reverbs.cpp:208 |
| preverb | Reverbs | in(L/R):a | out(L/R):a | 7 | shared | 3174 | waves/wmods.cpp:862 |
| convolve | Reverbs | in(L/R):a | out(L/R):a | 8 | shared | 3657 | modfx/mod_convolve.cpp:582 |
| reverb | Reverbs | in(L/R):a | out(L/R):a | 5 | shared | 386 | waves/wmods.cpp:863 |
| comb | Resonators | in(L/R):a | out(L/R):a | 5 | shared | 587 | waves/wmods.cpp:867 |
| reson | Resonators | in(L/R):a note:c | out(L/R):a | 7 | shared | 2277 | modfx/mod_misc.cpp:335 |
| rings | Resonators | in(L/R):a pitch:c | out(L/R):a | 9 | shared | 399 | waves/wmods.cpp:864 |
| pshift | Pitch and voice | in(L/R):a | out(L/R):a | 4 | shared | 560 | waves/wmods.cpp:866 |
| harm | Pitch and voice | in(L/R):a | out(L/R):a | 10 | shared | 1998 | modfx/mod_misc.cpp:332 |
| autotune | Pitch and voice | in(L/R):a note:c | out(L/R):a pitch:c gate:g | 6 | shared | 4248 | modfx/mod_voice.cpp:420 |
| beads | Granular and spectral | in(L/R):a | out(L/R):a | 10 | shared | 541 | waves/wmods.cpp:864 |
| spectral | Granular and spectral | in(L/R):a | out(L/R):a | 6 | shared | 3308 | modfx/mod_spectral.cpp:335 |
| stretch | Granular and spectral | in(L/R):a | out(L/R):a | 5 | shared | 3467 | modfx/mod_spectral.cpp:335 |
| clouds | Granular and spectral | in(L/R):a | out(L/R):a | 12 | shared | 403 | waves/wmods.cpp:864 |
| tgate | Rhythmic effects | in(L/R):a | out(L/R):a | 5 | shared | 593 | waves/wmods.cpp:868 |
| flex | Rhythmic effects | in(L/R):a pat:c | out(L/R):a | 3 | shared | 3117 | modfx/mod_clk.cpp:89 |
| sgate | Rhythmic effects | in(L/R):a pat:c | out(L/R):a | 7 | shared | 3131 | modfx/mod_clk.cpp:90 |
| retrig | Rhythmic effects | in(L/R):a trig:g | out(L/R):a | 6 | shared | 3147 | modfx/mod_clk.cpp:91 |
| pump | Rhythmic effects | in(L/R):a | out(L/R):a | 4 | shared | 5664 | modfx/mod_basic.cpp:342 |
| hostIn | Notes and MIDI | - | pitch:c gate:g vel:c | 1 | per voice | 87 | waves/wmods.cpp:860 |
| seq | Notes and MIDI | clock:g reset:g | pitch:c gate:g clock:g | 12 | shared | 475 | waves/wmods.cpp:861 |
| steps | Modulation sources | clock:g reset:g | out:c gate:g | 12 | shared | 1302 | modfx/mod_cv.cpp:582 |
| chaos | Modulation sources | rate:c reset:g | x:c y:c z:c out:a trig:g | 5 | shared | 5152 | modfx/mod_gen.cpp:175 |
| marbles | Modulation sources | clock:g reset:g xclock:g dejavu:c | t1:g t2:g t3:g x1:c x2:c x3:c y:c | 25 | shared | 5287 | modfx/mod_mods.cpp:120 |
| tides | Modulation sources | trig:g clock:g pitch:c | out1:c out2:c out3:c out4:c | 11 | shared | 5325 | modfx/mod_mods.cpp:121 |
| lfo | Modulation sources | reset:g | out:c | 4 | shared | 409 | waves/wmods.cpp:861 |
| adsr | Modulation sources | gate:g | out:c | 5 | per voice if fed by a voice | 427 | waves/wmods.cpp:861 |
| random | Modulation sources | clock:g | out:c | 3 | shared | 447 | waves/wmods.cpp:861 |
| logic | Clocks and rhythm | a:g b:g | and:g or:g xor:g not:g | 1 | shared | 1291 | modfx/mod_cv.cpp:581 |
| divider | Clocks and rhythm | clock:g reset:g | d2:g d4:g d8:g n:g | 1 | shared | 1874 | modfx/mod_cv.cpp:598 |
| euclid | Clocks and rhythm | clock:g reset:g | gate:g accent:g | 5 | shared | 1896 | modfx/mod_cv.cpp:599 |
| clock | Clocks and rhythm | reset:g | gate:g ramp:c bar:c | 4 | shared | 1325 | modfx/mod_cv.cpp:583 |
| clkmul | Clocks and rhythm | clock:g reset:g | out:g | 2 | per voice if fed by a voice | 1350 | modfx/mod_cv.cpp:584 |
| chance | Clocks and rhythm | in:g reset:g | out:g other:g | 2 | per voice if fed by a voice | 1372 | modfx/mod_cv.cpp:585 |
| counter | Clocks and rhythm | clock:g reset:g | step:c end:g | 2 | per voice if fed by a voice | 1391 | modfx/mod_cv.cpp:586 |
| stepsw | Clocks and rhythm | i1:a i2:a i3:a i4:a clock:g reset:g | out:a | 2 | per voice if fed by a voice | 1409 | modfx/mod_cv.cpp:587 |
| burst | Clocks and rhythm | trig:g | out:g level:c | 4 | per voice if fed by a voice | 1438 | modfx/mod_cv.cpp:588 |
| gatedly | Clocks and rhythm | in:g | out:g | 2 | per voice if fed by a voice | 1459 | modfx/mod_cv.cpp:589 |
| flipflop | Clocks and rhythm | toggle:g set:g reset:g | q:g nq:g | 0 | per voice if fed by a voice | 1478 | modfx/mod_cv.cpp:590 |
| life (display) | Clocks and rhythm | clock:g reset:g | g1:g g2:g g3:g g4:g g5:g g6:g g7:g g8:g any:g count:c | 15 | shared | 2163 | modfx/mod_misc.cpp:334 |
| envfol | Audio to control | in:a | out:c gate:g | 5 | shared | 619 | modfx/mod_cv.cpp:575 |
| gateex | Audio to control | in:a | out:g env:c | 3 | shared | 636 | modfx/mod_cv.cpp:576 |
| pitchfol | Audio to control | in:a | out:c gate:g | 5 | shared | 654 | modfx/mod_cv.cpp:600 |
| pitchtrk | Audio to control | in:a | out:c note:c gate:g trig:g env:c | 7 | shared | 679 | modfx/mod_cv.cpp:601 |
| slew | Control utilities | in:c | out:c | 2 | shared | 722 | modfx/mod_cv.cpp:577 |
| snh | Control utilities | in:c trig:g | out:c noise:c | 3 | shared | 734 | modfx/mod_cv.cpp:578 |
| quant | Control utilities | in:c | out:c | 3 | shared | 754 | modfx/mod_cv.cpp:579 |
| math | Control utilities | a:c b:c | sum:c diff:c mul:c min:c max:c | 2 | shared | 1279 | modfx/mod_cv.cpp:580 |
| rect | Control utilities | in:c | inv:c abs:c pos:c neg:c | 0 | per voice if fed by a voice | 1773 | modfx/mod_cv.cpp:591 |
| scale | Control utilities | in:c | out:c | 5 | per voice if fed by a voice | 1785 | modfx/mod_cv.cpp:592 |
| compare | Control utilities | a:c b:c | gt:g lt:g | 2 | per voice if fed by a voice | 1798 | modfx/mod_cv.cpp:593 |
| switch | Control utilities | a:a b:a sel:g | out:a | 2 | per voice if fed by a voice | 1811 | modfx/mod_cv.cpp:594 |
| xfade | Control utilities | a:a b:a mixin:c | out:a | 2 | per voice if fed by a voice | 1830 | modfx/mod_cv.cpp:595 |
| const | Control utilities | - | out:c | 2 | per voice if fed by a voice | 1845 | modfx/mod_cv.cpp:596 |
| knob | Control utilities | - | out:c | 4 | per voice if fed by a voice | 1857 | modfx/mod_cv.cpp:597 |
| expr (text) (display) | Control utilities | a:a b:a c:c d:c | out:a | 2 | per voice if fed by a voice | 1745 | waves/wmods.cpp:861 |
| atten | Control utilities | in:c | out:c | 2 | per voice if fed by a voice | 465 | waves/wmods.cpp:861 |
| send (text) | More / Utilities | in(L/R):a | - | 1 | shared | 5714 | waves/wmods.cpp:861 |
| recv (text) | More / Utilities | - | out(L/R):a | 1 | shared | 5715 | waves/wmods.cpp:861 |

### Gaps visible from the lists
- **No sample player, sampler or user-table module**, and no table / array data type. `resample` only records out to a pad (cw:419-451). The only external audio data a module reads is `convolve`'s four song impulse responses (`globalThis.__thunderIR`, set at cw:6568).
- **Sequencers:** `seq` (waves; 8 steps, plays the voice pool itself, ww:474) and `steps` (8 control steps, cw:1409). Plus `euclid`, `life`, `marbles`, `clock`, `divider`, `clkmul`, `burst`, `counter`, `stepsw`. None is longer than 8 editable steps except `life` (8 x 16 grid).
- **No event / message modules, no note stack, chord, arpeggiator, voice allocator or MIDI CC module.** `hostIn` outputs pitch, gate and velocity only (ww:86-95).
- **…waves has no audio input** (no equivalent of `trackIn`), so it cannot process a track.

## 2. Signal model

| Question | …waves | …chains |
|---|---|---|
| Buffers | `Float32Array(128)` per port, every kind (`_bufs` ww:6014) | same (`_bufs` cw:6313) |
| Kinds | `audio`, `cv`, `gate` labels only; the engine sums any output into any input | same |
| Where the label matters | mono audio into a voice is scaled by 1/voices, control is not (ww:6062); voice "exit" detection (ww:5908) | bypass eligibility only (`bypOk` cw:6158) |
| Gate | 0 / 1 samples, threshold 0.5, modules detect the edge themselves (e.g. ww:414, cw:1420) | same |
| Pitch | see the box below | shared convention |
| MIDI / notes | not a cable; notes go into the voice pool (`noteOn`, ww:5982) | none |
| Polyphony | up to `maxVoices` | none ("Everything is mono (one shared state)", cw:75) |

**Two incompatible pitch conventions live in …waves.** Its own modules use semitones, 0 = C4 (ww:9, `hzOf` ww:26, `hostIn` ww:92, `vco`, `string` ww:5823). All shared modules use 0.5 = A4 and 0.125 per octave (cw:723, and `quant` cw:866-877, `pitchfol`, `pitchtrk`, `bytebeat`, `tides`, `marbles`, `reson`, `autotune`). Both are cabled as `cv`, so `hostIn.pitch` into `quant`, or `quant` into `vco`, connects without a warning. In a Node run `quant` fed 4 (E4 in semitones) returned 4: every whole semitone passes unchanged, so the scale has no effect. `scale` or `atten` can convert by hand.

**Block size and accuracy.**
- `BLOCK = 128` (cw:19, ww:17, `n/waves/waves.h` `kBlock`). Longer host blocks are cut into 128s (`tcChunks` cw:6492).
- Audio, `cv` and gate **input jacks** are per-sample: a gate edge inside a block acts on its own sample in the modules that loop per sample.
- **Parameter jacks are control-rate**: only sample 0 of the summed modulation buffer is read, once per block, then range-clamped and rounded to the step (`_gather` cw:6349-6359, ww:6068-6078; native `gather`, `n/waves/graph.h`). So no audio-rate modulation of a slider, and a trigger shorter than a block into a slider can be missed. Modules that do want audio-rate have a real port for it (vcf `cutoff`, vco `fm`, vca `cv`).
- Slider and knob moves apply at the next block; only `knob` glides across the block (cw:1964-1979).
- **Notes in web …waves land on the block**, not the sample (`WavesLiveProc.p1`, comment and loop at ww:6357-6361). Native cuts the block at the event, so notes are sample-exact, at 127 samples of latency (`n/waves/waves.h`, `WavesLive`, `kLiveLatency`; same for the standalone chains runner, `kChainsLatency` in `n/chains/chains.h`). In the native song host chains run per 128 quantum with zero added latency and k-rate events land on the 128 grid (`n/chains/chost.h` header, "ZERO LATENCY", "EVENTS").

**Feedback.** The editor marks the loop-closing cable `fb:true` (`fbFix` ce:4288, `connect` ce:4309). The compiler leaves it out of the ordering, so the target hears the **previous block** (128 samples, about 2.7 ms at 48 kHz). `fbAdd` passes -1..1 untouched, bends louder samples towards 2 and turns non-finite ones into 0 (cw:6111, ww:5867, native `waves_fbadd`). There is no one-sample feedback between modules; it exists only inside modules (`dline`'s own feedback, `expr`'s `y`, cw:1770).

**Fan-in / fan-out.** Any number of cables into one input or slider jack, summed (`_gather`). Exact duplicates are dropped (`Graph.connect` cw:6125). Any output can feed any number of inputs. No automatic gain compensation.

**Stereo.** Cables are always mono. Stereo is two ports by naming convention, `in`/`inR`, `out`/`outR`; an unpatched `inR` copies `in` (`inR()` cw:1041). Old patches get their right-side cables added on load (`stereoUpCables` cw:5798, `trackInStereoCables` cw:5898).

**Polyphony (…waves).**
- `VoicePool` (ww:5846): a fixed row per voice `{pitch, gate, vel, age, offAt}`. Allocation: a released row with the same pitch, then the oldest free row, then steal the oldest.
- Each module declares `scope`: `root` (always per voice: `hostIn` only), `poly`, `mono`. 100 types are mono, 32 poly, 1 root. A `poly` module becomes per-voice **only when something per-voice feeds it** (`compile`, ww:5903-5907). It is a property spread through the graph at compile time, not something the user can set.
- One module definition, N copies of state and buffers keyed `id#voice` (`_key` ww:6013, `_state` ww:6025). The per-voice part runs voice by voice in graph order, **then** all mono modules run (`_render` ww:6090-6118).
- Crossing rules in `_gather` (ww:6048-6066): voice to same voice; mono control to every voice; mono audio to every voice at 1/N; voices to mono are summed. The sum also applies to `cv` and `gate`, so the gate of several held notes adds up on a mono input.
- **Always shared in …waves, so no per-voice version exists:** `lfo`, `random`, `seq`, `steps`, `clock`, `snh`, `slew`, `quant`, `math`, `logic`, `divider`, `euclid`, `envfol`, `marbles`, `tides`, `chaos`, `bytebeat`, and every filter and effect except `vcf`, `onepole`, `allpass`, `dcblock`, `midside`, `dline` (see the Scope column).
- **Ordering hazard:** because all voices run before all mono modules, a mono-to-voice cable (an `lfo` into a voice's `vcf`) delivers the mono module's **previous** block even though the cable is not marked feedback. **Confirmed by a small Node run**: `lfo` ramp into a voice's `atten` equals the `lfo`'s previous block, not its current one. Mono-to-mono and voice-to-mono are same-block.
- Releases: a released voice sleeps after 0.25 s of silence on its exits plus any `tail`, or after 12 s (ww:6086-6108).

**…chains** has no voices: one state per module per node (cw:75). But every track node holds the **whole** song patch and runs the subset that reaches its own Chain Out (`_active` cw:6242), so a module shared by two tracks' paths exists as separate, unsynchronised state in each node.

## 3. Graph engine

**Compile** (`Graph.compile` cw:6133-6148, ww:5889-5915; native `PatchImpl::compile`, `n/waves/graph.h`): resolve Send / Receive into real cables (`srResolve` cw:5828), Kahn topological sort of the unmarked cables, leftovers appended in document order, `ver++`. Waves then works out `poly`, `tails` and `exits`. It is one flat list of modules and one flat list of cables; there is no sub-graph concept.

**Run** (`_render` cw:6362, ww:6081): interpreted. For each module in order: `_bufs`, `_gather` (zero inputs, sum cables, work out parameters), then `def.process(state, io, ctx)`. Every input is copied; there is no buffer re-use, delay compensation or merging of modules. Each output has its own buffer for the life of the module. `ctx` carries sample rate, block, transport, notes, buses.

**Edits while sounding**
| Edit | Web …chains | Web …waves | Native …chains | Native …waves |
|---|---|---|---|---|
| Parameter | in place, next block | in place (`{ed}` message ww:6334-6340) | in place (`thunder_live_chain_edit`) | in place |
| Add / remove / cable | in place: full `compile()` on the audio thread, other modules keep their state (`_sync` cw:6268). **No crossfade** | in place, same. A module whose per-voice status flips loses its state (`_sync` ww:5958-5965) | **whole patch swapped, all module state reset, a click is accepted** (native/core/include/thunder/live.h:690) | whole new runner set, 5 ms crossfade, held notes restarted (live.h:1038-1043; `kWavesSwapFadeS`, `n/engine/live_pool.h:79`) |
| Whole patch (undo, import) | `loadPatch`: everything reset (cw:6277) | `loadPatch` (ww:5971) | swap | swap |
| Bypass | one-block crossfade (`_bypRun` cw:6231) | not available | one block | not available |
| CHN switch | 20 ms crossfade | n/a | 20 ms crossfade | n/a |

Web compile allocates and runs in the audio callback's thread; `order.includes` makes it quadratic in the module count (cw:6145). `loadPatch` holds compiles until the end (cw:6283).

**CPU.** `_tickLoad` averages `Date.now()` over 1/4 s for the whole engine (cw:6413, ww:6128). **There is no per-module figure.** The static `cost` on each definition is not read by the engine. Chains drops to `draft` quality above 95 % and recovers (cw:6413-6421). Waves sheds a voice at a time down to 4, then goes to draft, then releases all notes (ww:6136-6143). Native has no shedding and no idle skip in the waves engine (`docs/port/U30-NOTES.md` item 3).

**Sleeping.** Waves: released voices sleep (above); a live node with no notes and 2 s of quiet outputs silence without running (ww:6379); only modules feeding the pad's bus run (`setOnly` / `_cull` ww:5993-6012). Chains: only modules leading to this track's Chain Out run (`_active`); a running chain never sleeps on silence (`n/chains/chost.h`: "A chains node never sleeps"). `lverb` has its own internal sleep (cw:1307). `scope` runs only while watched (`probe`).

**Error isolation.** Chains scrubs each module's outputs for non-finite samples, zeroes them, rebuilds that module's state, and rests it for a second after 4 bad blocks (`_scrub`, `_nan` cw:6386-6396). **…waves has no per-module scrub**; it only zeroes non-finite samples at the node output (ww:6386). A throw in any module silences the whole engine for that block (cw:6639, ww:6380). The library effects guard their own input and output and fall back to bypass (`effect()` cw:175-215).

## 4. Patch format

`{format, version:1, meta, transport, modules, cables, groups, custom, view}` (`blankDoc` ce:3061, we:2987).
- `modules[]`: `{id, type, scope, pos, collapsed, view?, params{}, text?, label?, pre?}`. Chains also keeps `_byp` and `_bn` in `params`.
- `cables[]`: `{from:[id, port], to:[id, port | 'p:'+param], bend, pts?, fb?}`.
- Optional: `notes[]` (ce:2375), `presets{type:[[name, values]]}` (chains, ce:3493-3499), `deck[]` (chains bottom panel, ce:2731-2751), `view.sec`, `view.bg`, `quality`, and one-off migration flags `st2`, `ti2`.
- Waves also has `voice:{mode, maxVoices, steal, glide}` and `host:{envelopes}`. **Only `voice.maxVoices` is read, and only by the editor's own preview engine** (we:5359, 5377). `mode`, `steal`, `glide` and `host.envelopes` are written and never read. Tracker playback always uses 8 voices (ww:6325; native `kWavesVoices = 8`, `n/engine/live_pool.h:43`) and offline renders use 4 (ix:5300, 5326).

**Versioning.** `version` is always 1 and never tested; changes are handled by feature flags and default-filling in `normalize` (ce:3087, we:3015) and `addModule` (cw:6203).
**Validation.** The song loader checks only `format` (ix:24812). The engine skips unknown types and malformed cables (cw:6204, 6286). Native refuses a patch over its limits.
**Forward-compatibility trap:** the chains editor **deletes modules whose type it does not know** and their cables when it opens a patch (ce:3103-3108), then saves that back. A song using a new `macro` type, opened in an older build's chains screen, would lose it. The waves editor does not filter. On native, an unknown chains type makes the song unfit for the native engine (`docs/port/PARITY-AUDIT.md:39`, reason `module`).

**Where patches live.** Chains: one per song, `S.chainPatch` (ix:21634-21644). Waves: **one per kit**, `kit.waves` (ix:21564-21570, 17248); a pad picks one of 8 output buses and shares the one patch (`xParams` bus, ww:6342; `wavesPre` ix:5289). There is no library of patches and no way for two pads to use two different …waves patches in one kit.

**Presets.** Per-module presets in chains only, on the device and in the patch (ce:3493-3535). Waves has none. No whole-patch preset browser was found in either editor.

**Grouping / nesting: confirmed none in the engine.** `groups` and `custom` are editor data; the worklets never read them.
- `groups[]`: `{id, name, color, modules[], collapsed, bounds}`. Collapsing hides the members and draws only boundary-crossing cables (`groupCross` ce:4815). It does not show named ports or controls, and one group cannot contain another *(no parent field)*.
- `custom[]`: `{id, name, color, graph:{modules, cables}}` captured by `captureCustom` (ce:4901, we:4505). **It is a paste template:** `addCustom` calls `pasteGraph`, which adds ordinary modules with new ids and no link to the source (ce:4932, 4967). Cables crossing the edge of the selection are discarded, and a module's own name (`label`) is not kept. Editing the template does not update copies. Exported and imported as `chains.custom` / `waves.custom` files (`exportCustom` ce:2913, `importCustom` ce:2918).

## 5. Host integration

| Route | …chains | …waves |
|---|---|---|
| Tracker commands | `KN1`-`KN8` set knob n of the track, `BYP` module bypass 1-15 (ix:25789-25794) | `KN1`-`KN8` on the track's live nodes (ix:26613, 26430) |
| MOD / macro / scene targets | `kn:<track>:<k>` only (ix:25463; HANDOVER.md "patch knobs S3") | same |
| Any other module parameter | not reachable from song data | not reachable |
| Bottom panel | `doc.deck`: any control, shown for the track whose chain contains it (ix:38463) | none (no `deck` in we:) |
| MIDI learn in the editor | CC to slider, **device-local** in localStorage, keyed by module id, not in the song (ce:2930-2953) | same (we:2855) |
| Notes | none | 4 lanes per track (rate, gate, trigger, legato, velocity), ww:6305-6316 |
| Live value automation lanes | none | none |

So a song can automate **8 values per track per patch** plus chains bypasses. `knob` is the only module that reads them (cw:1964). A `KN` value resets on STOP (`CHN_RESET` ix:28166).

- **Track In / Chain Out** address 1-128 (`CHAN_COUNT` cw:19). A Chain Out on another track makes a bus; `busPlan` works out sources, order and loops from the cables (ix:24075-24090), including Send / Receive edges (`srEdges`). At most 32 feeds per node (cw:6629).
- **Sidechain:** `sck` Source on 7 module types: Self, Send 1-8, Track 1-128 (cw:19-31, `ctx.key` cw:6200). Sends arrive one block late.
- **Send / Receive:** 8 letters or free text, within one patch, removed at compile time (cw:5811). In chains a cable cannot carry signal between separate tracks' paths; the editor warns (`xcCables` ce:4189).
- **Host page dependency on the flat format:** at least ten page functions walk `modules` / `cables` directly: `patchOp` ix:21597, `busOwnCheck` ix:24183, `busPlan` ix:24102, `chnDiff` ix:24203, `chainsTracks` ix:24306, `chainOutTargetsOf` ix:24315, `chainInSourcesOf` ix:24332, `chainMods` ix:38274, `chainReach` ix:38287, `chainFeed` ix:38294, `chainOrder` ix:38355, plus the native copies (`n/chains/cdiff.cpp`, `chost.cpp`). `trackIn` / `chainOut` / `scin` inside a nested graph would be invisible to all of them.
- **Transport:** `{tempo, lpb, ticks, ppq, playing, startN}`. Modules read only `tempo`, `playing` and `startN` (a play counter used to restart phases: `restarted` cw:968). `ppq` stays 0, so **clock modules free-run from PLAY; they are not told the song position**, and starting mid-bar starts them at phase 0 *(inferred)*. The rhythm effects shared with the track FX use the audio-thread core's beat position where present (`fxBeats` cw:3212, `clkSpb`).
- **…waves live vs rendered:** `wavesl` pads run one engine per track and pad (`thunder-wlive`, `wlNode` ix:26367). A `waves` *layer*, a preview, or Live engines set to Prerendered uses an offline render of one note to mono (`wavesPre` ix:5289, `wavesLiveRender` ix:5321). If the device cannot keep up, the page falls back to renders for the session (`psFallback` ix:27677).
- CUT / RES on a waves pad is a low-pass **after** the engine, not a patch parameter (`liveCut` ix:26418).

## 6. Editor

- **Two hand-kept copies** of the editor (ce: 5,871 lines, we: 5,441), with a shared block copied by `tools/sync-shared.py`. Shared block: ce:672-2553, we:668-2549.
- **Building blocks for a module's face:** slider row (`slider` ce:3251), select row (`choice` ce:3360), jack with level meter (`makeJack` ce:3154), text field for `expr`, label picker for Send / Receive, and fixed displays chosen by a `display` name: meters and dynamics curves (`buildShow` ce:1728, `buildDyn` ce:1970), scope (`buildScope` ce:1790), drum bars and Life grid (ce:1036, 1062). Parameter order and display are fixed by the type. **There is no rotary knob, XY pad, button, keyboard, envelope-drawing, table or image element to place.**
- Views: open, Compact (summary of up to 3 values, ce:2129), Mini. Long modules fold into sections (ce:2196). Widths per type, 150-600 px (ce:2156); not resizable by the user.
- Undo: 60 whole-document JSON snapshots (ce:2859-2874); embedded, the song's undo is used.
- Copy, paste, duplicate, Alt-drag copy, marquee and multi-select, align, distribute, tidy, snap, zoom (ce:2325-2343, 4959-4990). The clipboard is a page variable, so it does not pass between waves and chains.
- Touch: long-press menus, relative sliders, jack picker, Select toggle, armed cable that survives a pan, body drag, 300 px modules (HANDOVER.md:589, build 857).
- **Panel view: confirmed none.** Nearest things: `playMode` locks the same patch canvas (`setMode` ce:5741); chains' `deck` is a flat row of controls in the app's bottom panel, with stored label, range and value format (`deckDesc` ce:2737).

## 7. Native parity and the cost of one new module

- One graph implementation serves both engines: `PatchImpl` in `n/waves/graph.h`, parameterised by a `ModTable` (`wavesTable()`, `chainsTable()`).
- **Generated:** port, parameter, scope and flag tables, from the live worklets, by `native/tools/chains-gen.mjs` and `waves-gen.mjs` (`--check` is a ctest, `chains_table_current` / `waves_table_current`).
- **Hand-written:** all C++ DSP. The JS is the specification; tests compare against it.

**Places to touch for one shared module:**
1. DSP definition in the SHARED block, `chains/chains-worklet.js`, and its entry in `SHARED_MODULES` (cw:5877).
2. Editor entry (label, ports, params **typed again**, formats, choices) in ce:, SHARED EDITOR block: `SHARED_MODULES`, `SHARED_FAMILY`, `SHARED_PORT_LABEL`, `SHARED_PALETTE`, `PAL_LAYOUT` (ce:1392), `PAL_HINT`, `MODULE_USE` / about text, optional `SUMMARY_KEYS`, `MODULE_WIDTH`.
3. `python3 tools/sync-shared.py`; tests fail if the blocks differ (`tests/app-logic.test.js:336`).
4. Web goldens `tests/golden/chains-modules.json`, `waves-modules.json`; module tests; worklet cache-buster versions, build number and service-worker cache.
5. Native class in `native/core/src/modfx/mod_*.cpp` (with its own hand-typed port and parameter tables, checked against the generated ones) and its registration (`modfx.cpp:20-39`).
6. Regenerate `ctable.inc`, `wtable.inc`; add its memory figure to `n/chains/cmem.inc` (an unlisted type counts as 64 MiB); `weightOf` in `graph.h` if heavy.
7. Native goldens from `native/tools/chains-dump.mjs`, `waves-dump.mjs`, plus `web-ref` pins.

So port and parameter definitions exist in **three hand-typed places** (worklet, editor, modfx C++) plus two generated ones. A chains-only or waves-only module skips step 3 and uses `n/chains/cmods.cpp:363-366` or `n/waves/wmods.cpp:859-869` instead of modfx.

## 8. Hard limits

| Limit | Web | Native |
|---|---|---|
| Modules per patch | none found | 1024 (`kMaxModules`, `n/waves/waves.h:34`) |
| Cables | none found | 16384 (:35) |
| Module instances (poly = one per voice) | none found | 4096 (:36) |
| Weight budget | none | 4096 (:37). `plaits` / `elements` weigh 64, library effects 32, large JS effects 16, others 1 (`weightOf`, graph.h:59). At 8 voices, 8 per-voice `plaits` fill it *(arithmetic)* |
| Ports per side | none | 32 (`kMaxPorts`, `n/modfx/modfx.h:24`); `smixer` already uses all 32 inputs |
| Voices | 8 live, 4 rendered, 1-16 in the editor preview | 8 live (pool max 64) |
| Note lanes per track | 4 (`WL_LANES` ww:6300; `kLiveLanes`, waves.h:215) | 4 |
| …waves output buses | 8 | 8 |
| Tracks / sends / bus feeds | 128 / 8 / 32 | same |
| Patch knobs / bypass numbers | 8 / 15 | same |
| Typed text | 200 characters | same |
| Library effect parameters | 12 (cw:190) | same map |
| Chains memory | none | 1 GiB default per patch (`kDefaultMemoryBudget`, `n/chains/chains.h:55`); the host has one total budget |
| Live parameter edits | none | id 47 bytes, name 31 bytes, 256-entry ring (live.h:701-706); chains runner events 39 / 23 characters (`ChainsEvent`, chains.h:261) |

**Assumptions that block the wanted features**
- **Nesting:** flat module map and cable list everywhere; ports and parameters come from a static per-type table (`def.inputs`, `def.params`; native `const WInfo*`), so a type cannot have per-instance ports or knobs. …waves already uses `#` inside its state keys (`id#voice`, ww:6013) and drops states by `key.split('#')[0]` (ww:5966), so `#` cannot be a path separator there.
- **Polyphonic domains:** one global `VoicePool` and one `N` per engine; `_render` has exactly two passes (all voices, then all mono).
- **Events:** no signal other than a 128-float buffer; one gate can fire at most once per two samples, carries no value, and two at one sample cannot be ordered.
- **Sample-accurate parameters:** `_gather` reads sample 0.
- **Tables / samples in patches:** parameters are numbers (`typeof ... === 'number'`, cw:6207) and one 200-character string; no blob or reference to a pad sample. Undo copies the whole document 60 times and each hand-off is a JSON clone, so audio data inside the document would be multiplied.
- **Panels:** no layout data in the patch; displays bind to a type, not to a parameter chosen by the user; live values come from telemetry about 31 times a second, only while watched (cw:6543, 6647).

## 9. What would have to change in the engine

**A. Nesting / macros**
- *Option: flatten at load, as Send / Receive already does.* Expand macros into prefixed ids before `Graph.compile`, next to `srResolve` (cw:5828, ww:5720, native `PatchImpl::srResolve`), and rewrite boundary cables. DSP and `_render` stay as they are. Needs: `loadPatch`, `addModule`, `connect`, `setParam`, `setText` to accept nested addresses; `telemetry` to report them; `_sync` / `_key` (ww:5958-5966, 6013) to accept the separator; native `readPatchDoc`, `addNode`, `moduleList` / `setParamAt`, `chainEdit` id length.
- *Option: a macro as a module with its own inner graph.* Needs per-instance `inputs` / `outputs` / `params` in `_bufs`, `_gather`, `buildNode` (ce:3583), and in native `WInfo`, `Slot`, `kMaxPorts`. A loop crossing the macro edge would gain a block of delay.
- Exposed knobs: a parameter fan-out in `setParam` and in `_gather`'s modulation path, with range mapping.
- Either way: `normalize` (unknown-type deletion, ce:3103), `captureCustom` / `pasteGraph` (keep boundary cables and names, link to a definition), `chnDiff`, `patchOp`, and every page walker listed in section 5, plus `n/chains/cdiff.cpp` and `chost.cpp`.

**B. Polyphonic domains**
- `VoicePool`, `WavesEngine._ctx.notes`, `hostIn.process`, `Graph.compile` (the `poly` spread), `_key`, `_bufs`, `_state`, `_gather` (six voice / mono cases), `_render` (two fixed passes), `_shed` / `_recover` / `_resetPoly`, `WavesLiveProc.p1` (lane to voice row); native `PatchImpl::compile`, `buildSlots`, `gather`, `WavesEngine::render`. The mono-into-voice one-block delay is part of the two-pass order.
- User-selectable per-voice LFO etc.: change `scope` in the definitions (web), the generated tables follow; renders of existing patches would change, so it would need a per-module opt-in.
- Chains would need a voice pool and a note source; it has neither (`ChainsEngine._state`, `_bufs`).

**C. An event signal type**
- A new port kind and a per-port event list (sample offset, value) beside the buffers: `_bufs`, `_gather` (merge by time instead of sum), `fbAdd`, `_jackPeaks`; `IO` and `Slot` in native (fixed-size queue, no allocation on the audio thread); `KIND`, `CABLE`, `jackPos`, `nearestJack`, `connect` in both editors (type checks or automatic conversion, none exist today).
- Sample-accurate notes on the web: `WavesLiveProc.p1` would have to cut blocks as native `WavesLive` does. Song position: `setTransport` / `chainsTempo` would have to send a beat position.
- Parameter events: `_gather`'s once-per-block read.

**D. User panels**
- Data: a `panel` section in the patch (elements bound to `id` + parameter), generalising `doc.deck` / `deckDesc` (ce:2731-2751), and adding it to waves.
- Drawing: a renderer independent of `buildNode`, re-using `slider`, `choice`, `buildShow`, `buildScope`; host side `deckChains` (ix:38463) and `dkcSet` (ix:38318).
- Engine: per-element read-outs (`telemetry()` and `show()` report per module type; per-sample display data exists only for `scope`), and native telemetry (`THUNDER_LIVE_CHTEL_*`, `TelMerge`), which covers **chains only**. Song control beyond 8 values: `KN_NAMES`, `parameterDescriptors`, `CHN_RESET`, `tgtParse` / `tgtEvs`, native `kKnobs`.

## 10. Not checked
- No listening and no CPU measurement. The mono-into-voice delay was confirmed on the web engine only; native runs the same order by design but was not run. Mid-bar clock start is read from code only.
- The DSP of individual modules was sampled, not reviewed. Native host code (`live_host.cpp`) was read only through its header comments and searches.
- *(Inferred, worth a test)* When native cuts a waves block at a note, a feedback cable carries the previous **cut** block, so loop delay may be shorter than 128 samples there and differ from the web.
