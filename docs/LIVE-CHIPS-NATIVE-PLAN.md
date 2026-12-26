# Live chips in the native engine: what it takes (planned 26 Dec 2026, NOT built)

**Decision (N3, 26 Dec 2026):** planned only. It is not low risk: about 900 to 1200 lines, and two of the steps touch what the audio thread may do. Until it is built a live chip pad plays its RENDER in the native apps, in the song and by hand
(the web app plays it live). The names below were read from the code of build 910 and of `native` on that day.

**What the web does** (`chiplive/chip-live-worklet.js`, 308 lines): one chip per (track, pad), chords on the chip's own channels, 18 note lanes, a note takes a free channel, else the one longest in its release, else the oldest; the chip's
rate goes through its DAC stage and a 96-tap resampler, then mono, a DC filter and a soft clip. An edit rewrites the registers of what sounds; another chip or algorithm resets it. No engine targets, no pad effects. STOP fades it in 30 ms.

**What native has already:** the same chips (three separate replaceable modules, and the BSD one), the register and pitch functions and the resampler (`engine/layer_chips.cpp`, `engine/chip_dev.h`), used today for one rendered note at a time.
No new licence question.

| Step | Lines | Risk |
|---|---|---|
| 1. A streaming chip voice allocator from the rendered layer's code (channels, stealing, register edits, hush, DC, clip) | 300 | medium |
| 2. A golden test against the web's own `ChipLive` | 150 | low |
| 3. The cores made safe for the audio thread: OPN2 takes a global lock at every write (its chip type is a global), OPL3's reset takes one (a lazy table), the BSD chips share one interface object, none has a reset without a new object | 50 to 100 | **high** |
| 4. The pool: a new kind with 18 lanes a node. The pool is built for four (`kVoicePoly`); copying the pump layout would cost about 17 MB a pad on all tracks, so it needs a light lane, and a cap on instances | 200 to 300 | **high** |
| 5. Reading the pad: every live kind is found by the voice's `engine`; a chip pad is a Layers voice with one live layer (`cl`) | 120 | medium |
| 6. Shells, SongFit, the dry path (N3's `dry.live` takes a new kind as it is), the page's gates | 100 | medium |
| 7. Tests in the pool, the host and for allocation | 200 | low |

**Order if the owner wants it:** 1 and 2 (nothing changes in the apps), then the dry path only (one node, no track memory question) for the BSD chips, then the song, then OPL3 and OPM, and OPN2 last, once its lock is gone. A song with live
chips will then sound in the native apps as on the web, which is a change from today's native sound; exports must use the same.
**CPU:** measured on the web per chip: OPM about 21 % of a core, OPN2 8 to 9 %, the others 2 to 5 %, per track and pad.
