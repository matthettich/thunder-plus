# Song view: left to right, beside Arrange, with automation lanes

**Status:** design only, 21 Dec 2026. Drafted by Opus, reviewed by the lead (Fable) the same day. Nothing is built. The owner decides section 9's list before any stage starts.
**Mockups:** https://claude.ai/artifact/VeBR9YyhefEDqTEsNCbtv6 (computer and folded phone). Described board by board in `MOCKUPS-2026-12.md`.

**Lead's review (21 Dec).**
- **Agreed:** a second view of the same song, columns as song rows, command lanes before curves, canvas in its own file.
- **P0 (the song loader keeps fields it does not know) is taken out of this design and done now,** as part of the code-quality work: it protects every later song-format change, this one included, and each week it waits is more installed copies that would strip new fields.
- **Two findings here are unverified readings and must be reproduced before anyone fixes them:** `FXV` not restored when playing from mid-song (web and native), and a mouse copy to another track in Arrange skipping "unique per track". Both would be audio or behaviour changes the owner decides (decisions 6 and 8).
- **Correction accepted:** the code-quality review's D1 said undo pushes are hand-written at seven sites; song edits already get undo from `saveS()`. D1's main point (no single edit path for the rules) stands.
- **Stage 4 (curves) touches the sequencer on web and native:** that part is the lead's to write, and it needs its own yes from the owner after he has used command lanes.
**Read against:** `beta` at 1fa63bc (build 857) and `origin/native` at 83b7c43. Line numbers are `index.html` unless a file is named, and will drift.
**Evidence:** everything here comes from reading the code. Nothing was run or timed for this document; timings quoted are earlier measurements recorded in the code or `HANDOVER.md`. Sizes marked "about" need checking on the device.
**Working name:** TIMELINE for the view, `sv` as the code prefix. The name is an open decision (8.1).

## The short version

1. The timeline is a second **view of the same song**: song rows become columns, tracks become rows. Blocks, phrases, cursor, selection, clipboard and undo are the ones Arrange uses. Stages 1 to 3 add nothing to the song file.
2. It fixes what is awkward about Arrange by drawing **the inside of each phrase**, a **bars ruler**, a **whole-song strip** that is always in sight, and a FIT zoom at which nothing pages at all.
3. Automation comes in two steps. **Command lanes** first: draw and edit the effect commands already in the phrases, with no new data and no native change. **Song curves** later: smooth breakpoints in song time on the MOD screen's targets, which need a small, contained sequencer change on web and native.
4. **Older builds delete song fields they do not know** (`normSong`, 24750). A build that carries unknown fields must be out on every app before any build writes curves. For builds already released there is no fix.
5. The view is a canvas in its own file, talking to the page through a short host object.

---

## 1. Goals and non-goals

### Goals, in the owner's terms

- See whole phrases, as bars, without the page turning under you. On 14 Nov he said it is "difficult to see whole phrases" in Arrange. Zoom-out (38613) and earlier page turns (30861 to 30888) helped, but a block is still one cell with a number in it.
- See the shape of the song: which parts come in where, which phrase is repeated, what is muted.
- Move, copy, clone and repeat blocks with the gestures and keys he already has.
- Draw a parameter's movement across the song and see it under the blocks it affects.
- Work on the folded phone, unfolded, half open and on a computer.
- Less clutter: nothing new shows until it is asked for.

### Non-goals

- No replacement of Arrange. It stays the default and the way to hop about by hex number.
- No free placement. Blocks stay on song rows; there are no clips at arbitrary times and no audio clips.
- No new song format, no change to how a song without curves plays.
- No track reordering and no more than 32 tracks. The view must not make either harder.
- No step editing in the timeline. Opening a block goes to Phrase, as today.
- Not the start of a rewrite of `draw()`.

### A note on the decision history

"Automation lanes" was wanted on 30 Oct (`docs/HANDOVER-ARCHIVE.md:2360`) and is item 3 of the 9 Nov feature list (`HANDOVER.md:2691`). On 4 Dec the owner said MOD mostly replaces them and "the only thing that we miss that I'd like is different curves" (`HANDOVER.md:2125`: off the list unless he asks again). He has now asked again. Since then drawn LFO shapes were built (`normLfs`, 25347), so **curves placed in the song** are what is still missing. That supports doing the cheap lanes first and deciding on curves after using them.

### How it sits beside the other views

| View | Shows | Time runs | Edits |
|---|---|---|---|
| Arrange (the Song screen, or the side panel) | every block as a cell | down | blocks, by cell |
| Classic Song grid (a setting, 30618) | hex numbers | down | numbers |
| **Timeline** | every block as a bar with its notes, plus lanes | **right** | blocks and lanes |
| Pattern view | every track's phrase for one song row | down | steps |
| Phrase | one phrase | down | steps |

The timeline is a third **face of the Song screen**, not a ninth screen. `tv` stays `'song'` and the cursor stays `cs.song` (31226), which is how Arrange replaced the text grid (`asongOn`, 30624). So copy, paste, clone, mute, loop, hex typing, the command bar and right-click items work without being written again.

### Why the same data, not a second format

- The sequencer, the audio-thread core and the native engine all read `S.song[row][track]`, `S.chains`, `S.phrases` (`settle`, 25614; `native/core/src/song/song.cpp:170-187`). A second arrangement format would need converting both ways or a fourth sequencer.
- Arrange's rules (mutes, unique per track, no notes on a bus) are about cells. The same cells mean the same rules.
- Switching views mid-edit must never lose anything.

What the song data must gain: **nothing for the view, block editing and command lanes.** Curves (stage 4) add one optional field, `lanes`. Zoom, scroll, open lanes and the chosen face are per device, in local storage, as Arrange's zoom is (`AZK`, 38612).

---

## 2. Time: what a column is

This decides whether the view tells the truth, so it comes before layout.

### What the sequencer does

- Tracks **run on their own clocks**. Each keeps its own row, step and time (`fresh`, 25555). A track whose phrase is shorter than its neighbours' reaches the next song row early and runs ahead.
- A track that meets an empty cell waits, and joins again when the lead track (the lowest-numbered one playing) reaches a row where it has a block (`settle` 25614, `wake` 25683).
- When every track has stopped, the whole song wraps to the top of that run of filled rows (26138). **A song row with no block on any track therefore ends the section**: PLAY loops back and a render stops.
- `HOP`, `GTO`, `PUL`, `HLD`, `LPB`, `PDL`, `JMP` and `END` change how long things take or where the song goes. `TPO` changes seconds, not beats. Groove and swing move steps inside a row.

### The choice: columns are song rows, widths are beats

| Option | For | Against |
|---|---|---|
| A. True time: each block drawn where that track really plays it | exact | a song row is no longer a straight line; two blocks on one row sit at different x; "move to row 12" is ambiguous; needs a simulated pass after each edit |
| **B. One column per song row, as wide as its longest block** | a block's place is exactly its cell; edits are exact; layout is instant | a track that runs ahead is drawn where it is written, not where it sounds |

**Recommend B.** All editing is by cell, and in most songs every phrase on a row is the same length (the bundled ELECTRO project: 616 blocks, all 32 rows at LPB 8, so one row is exactly one bar). B shows drift instead of hiding it:

- a block shorter than its column is drawn short, and the rest of the column is left empty;
- the ruler marks a column whose blocks disagree with the `!` that Pattern view already uses (`pvBlock` and its warning, 43121 and 43326);
- while playing, each track's lit block follows that track's own position (`playhead()`, 35419), so running ahead is visible.

Widths come from a pure function, new but built on `pvBlock`:

```
rowSpans(S, nTracks) -> { beats[256], x[257], uneven[256], last }
  beats[y]  = the largest pvBlock(cell).beats on row y (tracks and master); 0 when the row is empty
  x[y]      = the sum of beats[0..y-1]
  uneven[y] = blocks on row y differ in length
  last      = the last row holding a block
```

One pass over 256 x 33 cells with `pvBlock` cached per sect, recomputed when `songVer` moves (20711; raised by every `saveS`, 25133).

**Time commands.** `rowSpans` ignores them. A phrase containing `HOP`, `GTO`, `PUL`, `HLD`, `LPB`, `PDL`, `JMP` or `END` puts a small flag on its column and the ruler shows `~` before later bar numbers ("about here"). Minutes and seconds come from the existing sliced simulation (`songLenTabAsync`, 33721), never from a new blocking pass: that pass cost about 280 to 330 ms on ELECTRO (33716).

**A bar is 4 beats**, as in the LFO rates (25341) and count-in (28114). The song has no time signature; this design does not add one.

**Empty rows.** A row with no blocks inside the song has no beats. It is drawn as a fixed narrow column with a double line, tooltip "the song ends its section here". Today that is easy to do by accident.

---

## 3. Layout

### Parts, top to bottom

1. **Song strip**, 10 px: the whole song squeezed to the width, with a frame showing the part in view and a line for the playhead. Tap or drag to go there. This is the main answer to paging.
2. **Section lane**, only when the song has sections: the names of `S.secs` (39902), in the same colours as Arrange's lane.
3. **Ruler:** bar numbers, plus the song row number in small type when a column is at least 40 px. Row colours (`S.rcol`, 39826) tint it. The loop region is a filled band (`loopArm`, 33184).
4. **Tracks,** one row each, in Arrange's order: mono, a gap, poly, a gap, master.
5. **Open lanes,** under their track.
6. The **info line** that already exists (`#tInfo`): what the cursor is on.

### A block

```
+------------------------+
|01A            x4     ~ |   01A phrase id (songShown, 25302); x4 = used four times
| .  - .    -   . -      |   notes: time across, pitch up
|    -        -          |
|..    .        .        |   commands: ticks along the bottom edge
+------------------------+
```

- **Colour** as in Arrange (39165 to 39184): the block's colour (`S.bcol`), else its bus group's, else its instrument's. Text ink from `tcInk` (24565).
- **Notes** scaled to the phrase's own lowest and highest note. One pitch only (drums): ticks on a middle line, like today's `phraseInfo` ticks (38846).
- **State** as Arrange draws it: hatched = muted block, striped = empty phrase, outlined = OFF-only, faded = the track is muted or not soloed.
- **Sects shown** (`sectsOn`, 30602): a block with several phrases has thin dividers and shows the sect number. The boundary is the block; a phrase inside it is reached through Sect or Phrase.
- **Detail drops as blocks get smaller:** under 60 px no `x4`; under 28 px no id; under 14 px colour and mute hatch only.

Phrases have no names in the song. This design does not add them: names would be new data and more clutter.

### Track headers

`01 KICK  M S  >`: number, name (`tName`, 24571), M and S as 20 px squares, and a fold arrow for lanes. Left edge: mono pink or poly green, or the bus colour. A click picks the track, Alt-click mutes, right-click solos, double-click names, exactly as Arrange's track numbers (39538). M and S boxes show on hover, on touch when the row is at least 28 px high, or when lit. On the folded phone the header is number and colour only; the pad's MUTE and SOLO act on the cursor's track.

### Zoom

| Level | A bar is | For |
|---|---|---|
| FIT | whatever shows the whole song (3 px or more) | the shape of the song; never pages |
| 32 BARS | view / 32 | sections |
| 16 BARS (default on a computer) | view / 16 | arranging |
| 8 BARS (default on phones) | view / 8 | reading blocks |
| 4 BARS | view / 4 | the notes |
| ROWS | at least 8 px a phrase row | lane editing |

The three buttons Arrange has (−, ○, +) step these; ○ is FIT. Ctrl/⌘+wheel and pinch zoom freely around the pointer. Track height is separate: 16, 22, 28 or 44 px, by Shift with the same buttons or a vertical pinch. Both are saved per device. A song of more than about 140 bars on a cover screen cannot FIT at 3 px a bar; FIT then goes down to 1 px and draws colour only.

### The four shapes

**Computer, 1280 x 800**

```
+--------------------------------------------------------------------------+
| SONG   BLOCKS | TIMELINE                        FOLLOW   -  o  +   LANES |
| [strip: ######===####|view|####======##########                        ] |
|          INTRO            | VERSE                    | DROP              |
|          1    2    3    4 | 5    6    7    8         | 9    10   11      |
| 01 KICK  [000 ][000 ][000 ][000 ][004 ][004 ][004 ][005 ][008 ][008 ]    |
| 02 HAT             [001 ][001 ][001 ][001 ][001 ][001 ][009 ][009 ]      |
|   v TVL            ______------^^^^^^\____________/^^^^^^^^^^            |
| 03 BASS                       [002 ][002 ][003 ][002 ][00A ][00A ]       |
| ...                                                                      |
| MST      [010 ]                                        [011 ]            |
| TRACK 02 HAT . BAR 5 . ROW 004 . 001 (x6)                                |
+--------------------------------------------------------------------------+
```

At the 22 px default, 16 tracks and the master take about 390 px, which leaves room for lanes. The dogs keep any room left below, as on the Song screen now.

**Unfolded, Flat grip, about 843 x 543** (three key columns each side; the middle is roughly 480 to 500 px, to be measured)

```
+------+--------------------------------------+------+
| keys | SONG  BLOCKS|TIMELINE      - o +     | keys |
|      | [strip                             ] |      |
|      |    1     2     3     4     5     6   |      |
| undo | 01 [000 ][000 ][000 ][000 ][004 ]    | MUTE |
| COPY | 02       [001 ][001 ][001 ][001 ]    | UNIQ |
| SHFT | 03             [002 ][002 ][003 ]    | GEN  |
| <v^> | ...                      14 tracks   | EDIT |
|      | TRACK 02 . BAR 3 . 001 (x6)          | PLAY |
+------+--------------------------------------+------+
```

The keys do not move. The compact Arrange dock (`HANDOVER.md:979`) is not shown on the Song screen today and is not added.

**Folded cover screen, about 475 x 694** (command bar and pad in the lower half)

```
+-------------------------------------+
| tabs                                |
| [strip                            ] |
|    1        2        3        4     |
| 01 [000    ][000    ][000    ]      |  header 26 px
| 02          [001    ][001    ]      |  rows 24 px or more
| 03                   [002    ]      |  about 8 tracks; the rest scroll
| ...                                 |
| TRACK 02 . BAR 2 . 001 (x6)         |
|  COPY CUT PST CLN MUTE UNIQ ...     |
|     ^        SHIFT  ALT             |
|   < v >      EDIT   PLAY            |
+-------------------------------------+
```

No section lane here: the section's name goes on the info line. At most one lane opens at a time, under the cursor's track, and the view scrolls to keep both in sight.

**Half open** (FLEX WITH ARRANGE, `HANDOVER.md:1181`; `flxActive`, 10003)

```
+------------------------------------------+
| [strip                                 ] |
|    1     2     3     4     5     6    7  |
| 01 [000 ][000 ][000 ][000 ][004 ][004 ]  |   upper half: the timeline, full width
| ...                                      |
+---------------- hinge -------------------+
| M/S row, one column a track              |   lower half: exactly as now
| command bar, pad                         |
+------------------------------------------+
```

This is the timeline's best phone shape: wide and short above, both thumbs below. The view ends at `--hinge-top`, as the tracker body does. On Phrase the half-open layout is unchanged.

### Skins and clutter

- Square boxes, 1 px lines, no rounded corners, no shadows, no gradients.
- Every colour is an existing skin variable or song colour. They are read once per skin change into a table, as `mwColors` (36612) and the track palette (24558) do, never per frame.
- Added to the screen at rest: one BLOCKS | TIMELINE switch on the Song title line, styled like PHRASE | PATTERN. The timeline's header reuses Arrange's zoom buttons and FOLLOW.
- One setting only: Settings > Screen > SONG OPENS AS (Blocks / Timeline).

### Paging and following

Arrange's trouble is that the page turns, and until it does the next phrase is out of sight.

1. **At FIT nothing ever pages.** The strip shows place and playhead at every zoom.
2. Zoomed in, a page turn uses the existing pure rule, `arrPageTop` (30877), in song rows, so it keeps its behaviour: turn early, keep the rows just played in sight, do not turn when the loop or the end is already visible, go straight to the last page.
3. The cursor moving off an edge scrolls by a quarter of the view, not a page, so your place stays on screen.
4. The follow rules are Arrange's own: no paging for 4 s after your hands are on it, a minute with FOLLOW OFF, the short hold when the playhead has jumped back (`arrFollowPage`, 30895). They go through one helper both views call. They were hard won, so they are reused, not redesigned.
5. No smooth scrolling under a fixed playhead: it redraws every frame, which the 14 Nov entry ruled out for the phone.

---

## 4. Editing

### Arrow keys

The cursor is still `cs.song` (`x` = track, `y` = row). On screen, right means later. So, **only while the timeline is showing and has the keys**, directions are turned a quarter before they reach the song code:

| Pressed | Means | Same as in Arrange |
|---|---|---|
| ▶ / ◀ | next / previous song row | ▼ / ▲ |
| ▼ / ▲ | next / previous track | ▶ / ◀ |

`svTurn(dir)` is applied in exactly these places: `dirPress`'s plain arrows (34176), `keysDown`'s plain arrows (41331) and Shift+arrow selection (`shiftSel`, 33506), `shiftAltArrow` (33981), `songGridDir` (34004), and the keypad's `mv:` (41436). PgUp / PgDn become 16 rows left or right. Home / End go to the first and last row.

**Not turned:** EDIT+arrows and Ctrl/⌘+arrows (they change a value: `bump`), SHIFT+arrows on the pad and Alt+◀▶ (they change screen: `nav`), and ALT+arrows on every other screen. On Phrase, down still means the next pattern, because phrase rows run down.

### Existing conventions it mirrors

| Action | Keys and mouse | Pad | Code | In the timeline |
|---|---|---|---|---|
| Go to a block | click | tap | `arrGo` 39316 | same |
| Open its phrase | double-click, Alt+▶ | tap twice, SHIFT+▶ | 39316, `sxOpen` 39816 | same |
| New phrase in an empty cell | double-click, Enter×2 | EDIT×2 | `newBlock` 32770, `editTap` 32656 | same |
| Mute a block | Alt-click, middle-click, M | hold, MUTE PAT | `toggleBlockMute` 33814 | same |
| Select | drag on empty, Shift-click, Shift+arrows | SHIFT+ALT or SEL, then arrows | `sxDown` 39578 | same |
| Pick single cells | Ctrl/⌘-click | none | `sxPicks` 39568 | same |
| Move | drag a block | CUT, PASTE | `sxApply` 39692 | same |
| Copy | Alt-drag or Ctrl/⌘-drag, Ctrl/⌘+C / V | COPY, PASTE | 39692, 33570, 33593 | same |
| Unique copy | Ctrl/⌘+Alt+C then paste | CLN, PASTE | `cloneHere` 32862 | same |
| Clone to the next row | Ctrl/⌘+Shift+C | CLN↓ | `cloneDown` 32991 | same; lands to the right |
| Duplicate whole rows | Ctrl/⌘+D | none | `dupPattern` 32930 | same |
| Insert rows | Ctrl/⌘+Shift+Enter, Ctrl/⌘+Alt+Enter | INS | 33029, 33039 | INSERT TIME, below |
| Remove rows | Ctrl/⌘+Shift+Backspace | REMOVE | `songRowRemove` 33056 | same: later rows move left |
| Delete | Del | ALT+EDIT, CLR | `songDelete` 33063 | same rule: the phrase goes too unless used elsewhere |
| Loop rows | drag the row numbers | LP.SEL | `sxLoopDown` 39996, `lpSelPlay` 33247 | drag along the ruler |
| Play from here | click a row number | none | 39496 | click the ruler (while the song plays, as now) |
| Undo | Ctrl/⌘+Z, Y | undo, redo | `undoStep` 25036 | same |

On touch, a drag that starts on a block scrolls the view; it does not move the block. Arrange's mouse editing already leaves touch out (39583) and fingers must be able to pan. Moving on the phone is SEL, arrows, CUT, PASTE.

### New here

- **Repeat by dragging the right edge** (mouse, 6 px handle). Dragging over N more columns writes the same block into those rows on that track, sharing the phrase, as repeating down a track does today. Alt while dragging makes each a unique copy. Dragging back in clears only the repeats that this drag made. It stops at a filled cell and never overwrites. **It never changes a phrase's length**, because that would change every other use of it; the block menu has "Phrase length…" which says how many places it affects.
- **INSERT TIME** (ruler or block menu): N bars from here. A fully empty row ends the section (section 2), so inserting plain empty rows breaks the song. The timeline's version inserts the rows and puts an **empty phrase** on the cursor's track in each: a numbered cell with nothing in it keeps time. Clearly labelled "Insert silence". "Insert a section break" is today's empty row. INS on the command bar keeps today's meaning.
- **Repeat to fill** (menu, on a selection): repeats the selected columns up to the next filled one.

### What "unique per track" means here

The setting (`SX.uniq`, 39557) says a block put on a track where another track already uses it gets its own copy; repeats along one track stay shared. The timeline calls the same writer (`songSet`, section 6), so the rule is identical.

**A gap found while reading:** dragging blocks in Arrange with the mouse writes `S.song` directly (`sxApply`, 39699 and 39700). It does not go through `setCell` (31318), so an **Alt-drag to another track leaves both tracks sharing the phrase** even with the setting on, while Ctrl/⌘+C and V to the same place makes a copy. The README describes the setting without that exception. Not run, only read. `songSet` would close it for both views; whether mouse copies should become unique is decision 8.6.

### Showing and editing reuse

- With the cursor on a block, every other block playing the same phrase gets a dotted outline, on every track, and the info line says "001, 6 places: bars 2 to 7". Counts come from `pvUses` (43128), cached on `songVer`.
- **MAKE UNIQUE** is today's UNIQ (`makeUnique`, 32851): the selected blocks take new phrases in place. On a repeat, a second menu item, "Make these repeats one new phrase", gives the selection one shared copy instead of N separate ones. That is usually what is meant when bars 5 to 8 should differ from 1 to 4.
- Editing a phrase from the timeline keeps the existing notice when another track shares it (`mstShareWarn`, 31308).

### Undo

The song already has one automatic undo path. `saveS()` calls `snap()` (25000), which compares the whole song after the event, and a drag is one step because snapshots wait for the pointer to lift (24990 to 24999). **The code-quality audit (D1) says undo pushes are hand-written at seven sites; the code shows those are the kit, pad and patch histories plus `snap` itself and two forced snapshots (25038, 29037).** Song edits get undo from `saveS()` alone. So `songEdit` needs no undo work: call `saveS()` once.

Rule for the timeline: write to the song only when the pointer lifts. A drag draws a ghost.

---

## 5. Automation lanes

### What exists already

| System | Stored | Resolution | After it | Limits |
|---|---|---|---|---|
| Effect commands (`TVL`, `TPN`, `CUT`, `RES`, `DEC`, `ATK`, `REL`, `KN1`-`KN8`, `TCH`, `FXS`+`FXV`, master `VOL`) | in phrases, three columns | one value a phrase row, 0 to 255 | the value holds until the next one, across patterns and wraps; STOP clears it | part of the phrase, so repeats repeat it |
| `SWP` | same | glides that row's `TVL`, `TPN`, `FXV` in ticks (25928 to 25932) | | one row at a time |
| MOD LFOs, 8 a track, stock or drawn shapes, loop or one-shot | `S.perf.lfo`, `S.lfs` | up to 4 points a row (25839); `cut`, `res`, `dec`, `tch` once a row | swings round a centre | not tied to a place in the song, except through `RLF`, `LDn`, `LSn` |
| Scenes, macros, locks (`XFD`, `MAC`, `LK1`-`LK4`) | `S.perf` | when the command plays | locks end at the next note | |

All of them end as the same few events with exact times (`tva`, `tvl`, `tpn`, `fxp`, `chc`, `eng`, `mout`) from `tgtEvs` (25471) and the command code. Levels and pans glide over about 4 ms (26558 to 26560). Effect parameters reach the effect as messages, so they step at audio-block boundaries.

### Option (a): lanes as an editor for existing commands

A lane is a drawing of one command on one track. Adding a point writes the command into the phrase under it.

- **Sequencer, core, native:** nothing.
- **Song file:** nothing. Any older build plays it exactly.
- **Resolution:** one value a phrase row (62 ms at 120 BPM, LPB 8). Fine for filter moves, level rides and switches; audible as steps on slow, resonant sweeps.
- **With other systems:** unchanged by definition.
- **Limits, stated plainly:**
  - Three command columns a row. When all are full the point is refused and the row is marked, never silently replaced.
  - `FXV` needs `FXS` to say which setting it moves. A track has one `FXS` at a time, so two effect lanes on one row need four cells and do not fit. Slots 1 to 8 and settings 1 to 15 only, and not pump settings.
  - A shared phrase carries the same lane everywhere it plays. That is right for "every bar opens the filter" and wrong for an eight-bar rise.
  - A straight line needs a command on every row.
- **Cost:** page work only.

### Option (b): song curves

Breakpoints stored in the song, in song time, on the MOD target ids (`tgtList`, 25444).

- **Resolution:** 4 points a row, the same as LFOs, so the same event load and the same audible smoothness.
- **Not tied to phrases:** the same phrase in bars 1 to 8 can have one long rise over it.
- **No "chase" needed.** The value is a function of position, so starting in the middle, looping, jumping and rendering all land on the right value.
- **Costs:** a sequencer change on web and native, a new song field, older builds lose it.

Where the evaluation happens decides the cost:

| Where | Verdict |
|---|---|
| b1. Inside `makeSeq`, beside the LFO code | **Recommended.** One place, generated into the core by `tools/make-core.mjs`; live play and renders agree; LFOs can swing round the curve |
| b2. The page sends values while playing | No. It runs late with the audio-thread core and on native, stops when the screen is off, and does not exist in renders |
| b3. A separate function after each `seq.step()`, in every host | Leaves `makeSeq` alone, but an LFO on the same target would fight it: the LFO's centre is internal to `makeSeq` (25846). It also has to be called in five hosts |

The audit says to leave `makeSeq` alone, and stages 1 to 3 do. b1 is the one exception and is a separate yes from the owner. It is additive: with no lanes in the song, not one event may change, and the existing goldens check that.

**What b1 adds to the sequencer:**

1. At PLAY and after an edit: the lanes sorted per track, and the `rowSpans` table. `rowSpans` is one pure function shared by the view, the core and native, so the drawn curve and the played one use the same scale.
2. Per track: `b0`, the beat at which its current song row began, set wherever `T.r0` is set (25694, 26135, 26145). Place on the curve = `x[row] + min(beat - b0, beats[row])`.
3. In `lfoEvs` (25841): the LFO's centre `c` comes from the curve at that moment instead of from the scene or the song's own value. A curve with no LFO sends its own points, and only when the rounded value changed, so flat stretches cost nothing.
4. The idle-track path that keeps LFOs running (26148) also runs curves, placed by the lead track's row.
5. `cut`, `res`, `dec` and `tch` once a row, as LFOs are.

A track running ahead of the columns (section 2) follows its own row, so its curve jumps at the row boundary by the amount it had not reached. The `!` mark already warns about that row.

**Data:**

```
S.lanes = [ { id:'fx:3:1:2',            // a MOD target id: track 3, slot 1, setting 2
              on:1,                      // 0 = bypassed
              p:[ [row, tick, val, k], ... ] } ]
row   0-255, the song row
tick  0 and up, 96 a beat, from the start of that row
val   0-255, as every target
k     the shape to the next point: 0 or missing = line, 1 = hold, 2 = slow start, 3 = slow end
```

- Points belong to a **row**, not an absolute beat, so changing a phrase's length moves the later ones with their blocks, and inserting or removing rows renumbers them the way sections and mutes already are (`songRowsInsert` 25239, `songRowsRemove` 25248).
- Limits: 64 lanes, 512 points each. Normalising drops malformed ids (`tgtOk`, 25346), sorts, removes duplicates and clamps.
- The first point's value holds back to the start and the last holds to the end. To automate one section only, bypass or hold; releasing a target part way through is decision 8.7.
- An 8-bit value is what every target takes today. Finer values would be a separate project across all targets.
- Every place that renumbers or clears tracks must include it: `perfRemap` (31020), `resetTrackData` (24595), `dupTrack` (32952).
- Moving or replacing an effect slot leaves a lane pointing at the wrong thing. LFOs have the same problem and show "no effect in this slot" (`tgtFxGone`, 25403). Lanes show the same text and stay silent; they are never deleted.

**Not in the first version of curves:** `atk`, `sus`, `rel` and `env` (they are offsets from the engine's own value, 25420, and need a middle line rather than a floor), tempo (it would change the time the curve is measured in), and on/off switches (command lanes do those better).

### Option (c): both, with a stated order

What wins today on one target is not uniform: an LFO's level overrides `TVL` because it is sent after it on every row it runs, while a `CUT` command beats a scene or an LFO on sampled pads (26037). With curves there would be one rule:

> **Own value, then scene or macro, then command, then curve. The last one present wins. A MOD LFO then swings round the winner.**

- A curve in force makes commands on the same target do nothing. The lane shows them hatched, with "3 commands under this curve", and offers "Turn these commands into points".
- Songs with no curve behave exactly as they do now, including the uneven cases above.
- The rule needs one condition per command branch for the targets that have commands: level, pan, cut, res, dec, tch, `KN`, and `FXV` on that slot and setting.
- Master `VOL` commands are the drive into the limiter (`mvol`), while the MOD target `vol` on the master is the OUT fader (`mout`, 25475). They are different targets and must be labelled as MOD labels them.

### Recommendation

**(c), in this order: command lanes, then stop and use them, then curves.**

- Command lanes are most of the value at about a third of the cost, touch no audio code, and cannot harm a song file.
- They settle the lane interface before any data format is fixed.
- They leave the wait that curves need anyway: the carry-unknown-fields build must be in users' hands first (section 8).
- After using them the owner may find MOD and command lanes are enough, as he half thought on 4 Dec. Curves then cost nothing.

Rejected: baking curves into commands on save. It loses the shape, fills the command columns and breaks shared phrases. A one-off "Write this curve as commands" export is worth having, for songs going to an older build.

### One existing gap that lanes will expose

Playing from the middle of a song replays the commands above the start row, but only the kinds in `CHASE_T` (28181): `fxc`, `chc`, `mvol`, `tvl`, `tpn`, `eng`. **`FXV` (`fxp`) is not in that set, on web or native** (`seq_chase_fx`, `native/core/src/seq/seq.cpp:1190`). An `FXV` value set in bar 1 is therefore missing when PLAY starts at bar 9 or a render uses RENDER FROM. The key would also need the slot and setting, not just `e.p`. An `FXV` lane draws a held line there, so the gap becomes a visible lie. Fix it on both engines before `FXV` lanes ship. It changes how some songs sound from the middle, and is found by reading, not by running. Until then, leave `FXV` out of the lane picker.

### Lane interface

- **Opening:** the arrow on a track header, or LANES. The track unfolds; the first row is `+ LANE`, which opens the target picker MOD uses (`tgtPicker`, 36918). Lanes that already hold something are listed first and marked. Nothing unfolds by itself.
- **Drawing:** 44 px high (66 on touch), 00 at the bottom, FF at the top, the song's own value as a dotted line. Commands are steps: a square point and a held line. Curves are lines with square points. The carried value from an earlier block is a thin line, so it is clear what is playing where nothing is written.
- **Points with a mouse:** click adds, drag moves (Shift keeps it level or upright), right-click or Alt-click deletes, double-click types a hex value. A drag on empty space with Alt draws freehand, one point a snap.
- **Keys and pad:** EDIT on a lane goes into it. ◀▶ move by the snap, ▲▼ step between points and lanes, EDIT+arrows change the value by 1 or 16 (`bump`), Del clears, hex types a value, Shift+arrows select a range, Ctrl/⌘+I fills a line between the two ends (as Phrase's INTERPOLATE, 40434), Esc leaves.
- **Snap:** a phrase row for commands (always). For curves: row, beat, bar or off, following the zoom.
- **Command lanes in a shared phrase:** all the other places light up while you edit and the lane header says "6 places". The header's UNIQ splits the block under the cursor. Editing never splits a phrase by itself.
- **Which column a command goes in:** the one holding that command already, else the first free of FX1 to FX3 that does not put it to the right of a `PRB`, `RND`, `RNL` or `REP`, since those act on the command to their left (25901 to 25913). Values changed at random, or under a condition, are drawn as hollow points: "varies".
- **With blocks:** copying, cloning or moving **whole columns** (every track) takes the curve points in those rows. For a single track's block the points of that track's lanes go along when LANES is lit, and stay when it is not. Pasting on another track keeps a lane only if the same effect is in the same slot; otherwise it is left out and the notice says so. Command lanes need no rule: they are inside the phrase. Inserting or removing a cell on one track only (`rowOp`, 33123) shifts that track's points too.
- **While stopped** the FX screen shows the song's own value. A control with a lane gets the dot modulated controls already have (`lfoMark`, 25384).
- **Recording knob moves** is a later stage: REC on, touch a fader or a setting, and points are written at the position being heard. They are thinned when you let go, and the take is one undo step (`recTake`, 24985).

---

## 6. What changes in the code first

From the audit's Stage 3, in this order. Where the code and the audit differ, the code is followed.

| Step | What | Where | Size |
|---|---|---|---|
| P0. Carry unknown fields | `normSong` keeps top-level keys it does not know (section 8) | 24750 | half a day |
| P1. `arrInvalidate()` | one function replacing the hand-written `arrSig = ''` (18 lines) and the resets that go with it (`arrCurY`, `gridHTML`, `gridLines`); the timeline's cache hooks in here | 24666, 31086, 39833, 39856 and others | half a day |
| P2. `songSet(y, t, v, o)` | `setCell('song', …)` (31318) under its own name, returning what it wrote; `o.move` replaces the global `uniqVac` (31273) | 31318 | 1 day |
| P3. `songEdit(fn)` | runs a batch, then one `saveS()`, one `arrInvalidate()`, one `draw()`; nested calls join the outer one | new | 1 day |
| P4. Move the direct writers | `sxApply` (39699), `newBlock`'s pre-clear (32779), `masterDrop` (32839), `rowOp` (33133), the generator write (34631). Not `ntrRemap` (31038) or `normSong`: they rebuild the song on purpose | listed | 1 to 2 days |
| P5. `walkSong(S, o, visit)` | one simulated pass with one time cap, sliced or not, in place of the loops at 20696, 27727, 30299, 33711, 33724 and 33747 | listed | 1 day |
| P6. Song view state | `songView = {face, blocks:{top, zoom}, line:{left, zoom, rowH, lanes}}`; `cs.song.top` and `cs.song.pg` move to `songView.blocks` | 31226, `arrKeepRow` 41510, `arrFollowPage` 30895, `arrAlign` 39288 | 2 days |

About 6 to 8 days, against the audit's 3 to 5 for its whole Stage 3. P6 is the risky one: `cs.song.top` is read in paging, undo and jump-and-back. If the owner wants the view sooner, the timeline can keep its own `left` and leave `top` alone, which defers P6 without blocking anything.

`songSet` exists so the rules live once: no notes on a bus (`busNo`), unique per track and the master's own blocks (`blockMixed` 31274, `mstUniq` 31287), and clearing the mute when a cell empties.

### What the view must not touch

- `makeSeq`, `core/`, any worklet and `native/`, until stage 4.
- `draw()`'s other screens. The view hangs off the branch at 35505 (`tv === 'song' && asongOn()`), before Arrange's.
- Phrase, Pattern view and the …chains / …waves editors.
- `playPatLoop`, `syncLoop` and LP.SEL. The ruler sets `loopArm` through `sxLoopRows` (39811) and nothing else.

### Where the code goes

A new file, `song-view.js`, not another block in `index.html`. It exports pure functions (`rowSpans`, `svLayout`, `svHit`, `svTurn`, `laneRead`, `laneWrite`) and `SongView(host)`. The host object is short and written down:

```
host = { S(), songVer(), cursor(), setCursor(x, y), sel(), setSel(r), loop(), setLoop(y0, y1),
         songSet, songEdit, open(), menu(x, y, ev), play(row), pos(), playhead(), colours(), info(text) }
```

It is not another bag of page globals: nothing in it reads the sequencer or the player. The cost of a new file is that it must be in every list that decides what ships (`sw.js`, the desktop copy script, `copy_web.cmake`, the Android `build.gradle`: audit C3). The one-manifest fix from Stage 0 should land first.

---

## 7. Drawing and speed

### Canvas or page elements

| | HTML, as Arrange now | Canvas |
|---|---|---|
| Blocks | about 100 KB of markup per rebuild (39140), a string compare of about 5 ms a press on a phone | about 150 to 400 rectangles in view |
| Notes inside blocks | an SVG in every block, thousands of nodes | copied from a picture kept per phrase |
| Lanes | awkward | natural |
| Zoom, pan | relayout | redraw the part in view |
| Skins | CSS does it | colours read once per skin |
| Text size, screen readers, tests | free | must be provided |

**Recommend canvas** for the tracks, ruler, strip and lanes, and ordinary elements for the header buttons, track headers, menus and info line. The app already draws many canvases (MOD scopes, meters, the FX bar, mastering), so this is not a new technique here.

To make up for the canvas: the info line says in words what the cursor is on, as Arrange's does; the canvas has a label and `role="application"`; tests drive `svLayout` and `svHit`, which are pure.

### Layers and caches

1. **Phrase pictures.** One small bitmap per phrase, width step, height and colour. The key includes a cheap hash of the phrase's rows up to its length. Only phrases in view are hashed, and only when `songVer` changes. Limit 300 pictures, oldest out first.
2. **Main canvas.** Grid, blocks, lanes for the part in view. Redrawn on an edit, scroll, zoom, skin or size change.
3. **Overlay canvas.** Cursor, selection, drag ghost, lit blocks, playhead. Cleared and redrawn alone.

`svLayout(S, view)` is cached on `songVer`, zoom, scroll and size.

### Rules while the song plays

- The playhead is a 1 px element moved with `transform`. It moves once per phrase row, when `tp.pos` changes, not every frame: that is the resolution the page has and the cost it has now.
- A row change redraws only the overlay, and only if a lit block changed.
- The main canvas is redrawn only by a page turn or an edit.
- It uses `playTick` and `playLite` (40308, 40315): at most 20 updates a second on touch (`PL_MIN`) and lower in low-power mode (40331). `playLite` refuses the Song screen today (40317), so it needs a timeline case, or every row would run a full `draw()`.
- A cursor move while playing draws the overlay once per frame, as Arrange's fast path does (33644).
- The canvas is sized at up to 2x pixel ratio, as `mwGeo` does (36608).
- Hidden or another screen open: nothing runs. No timer of its own.

### Budgets, to be measured in stage 1

| | Computer | Fold |
|---|---|---|
| Full redraw, 16 tracks, 16 bars | 4 ms | 10 ms |
| Overlay | 0.5 ms | 1.5 ms |
| `rowSpans` after an edit | 1 ms | 3 ms |
| Page time while playing, against Arrange on the same song | not higher | not higher |

If the Fold misses the redraw budget, drop note detail while scrolling and fill it in when the scroll stops.

---

## 8. Song files, older builds and native

### Fields

| Field | Stage | Default | Missing means |
|---|---|---|---|
| none | 1 to 3 | | |
| `lanes` | 4 | absent | no curves; absent rather than `[]`, so a song without curves saves the same bytes as before |

`v` stays 6. Raising it would change nothing useful: `normSong` only tests for older versions.

### What an older build does with `lanes`

`normSong` builds a fresh song and copies the fields it knows (24750 to 24885). An unknown field is **dropped as the file opens**, so the next save writes the song without it. Undo goes through `normSong` too (25067) and deletes keys that are not in the result (25070). The comment in SONG EXTRAS that older versions "just ignore" sections (39552) is true for playing and wrong after a save.

**So this cannot be guaranteed for builds that are already out. It can be guaranteed for every build from one release onward:**

1. **P0, as soon as possible, with no feature attached:** `normSong` keeps unknown top-level keys. After its own work, each key in the loaded object that is neither in `freshSong()` nor on a short list of known optional keys (`songX`, `smuteX`, `smuteM`, `nmono`, `hmono`, `irs`, `fxPre`, `rcol`, `bcol`, `lfsNx`, `flxOld`, `voices`, `sc2` and the like) is copied as it is, up to 2 MB in total. Saving, autosave, undo and project files all pass the song object through, so they need no change.
2. **A test** loads a song with an invented key through `normSong`, an undo step, `songOut` and a project save, and finds it unchanged. Another test fails when a field is added to the song without being on the known list, so real fields never fall into the carry path and skip their checks.
3. **Order of release:** P0 reaches the web app, the desktop app and the Android app **before** any build can write `lanes`. Suggested gap: one full release of each. The `native` branch carries its own copy of the page, so P0 must be synced there.
4. **For builds before P0** there are only warnings. Opening a newer project file already says "Saved by a newer Thunder Plus: some things may not play right" (29983). The timeline adds, the first time a song gets a curve: "Older versions of the app will remove curves if they save this song." "Write curves as commands" is the way out.

A carried field is kept, not updated. If an older build inserts a song row, its carried `lanes` still name the old rows, and curves will sit on the wrong bars when a newer build opens it. That is far better than losing them, but the newer build cannot detect it. To make it detectable, `lanes` is saved with a small check value over which rows hold blocks; if it differs on load, the notice says "This song was changed in an older version: check the curves".

### Native

- **Stages 1 to 3 need no native engine work.** The page sends the whole song as it is (`song.load`, `thunder-core-client.js:331`) and the engine's reader takes fields by name (`song.cpp:158-247`), so an unknown field is harmless. Position comes back as the same queue of rows the web engine gives (`HANDOVER.md:2290`), so the playhead works. The new page file must be packed into both apps (audit C3).
- Phone gestures come from the same page. The fold position already arrives through `tpSetFold`.
- **Stage 4 is real parity work.** `seq.cpp` is a hand port of `makeSeq` in the same order of arithmetic: `rowSpans`, `b0`, and the centre in `lfoEvs` (`seq.cpp:784`). Fixed storage, filled off the audio thread as the drawn shapes are. New goldens, a parity row and a capability in `hello` (for example `caps.lanes`).
- **An older native engine under a newer page** would play the song without its curves and say nothing. The page therefore refuses native for a song with a lane switched on when `caps.lanes` is missing, through the same `refusal` path that hands a PLAY to the old engine with a message (`thunder-core-client.js:98, 280`).
- The page's cores send whole changed fields (`coreDiff`, 28605). An array of more than 8 items is compared item by item, so editing one lane of many sends one lane.

---

## 9. Risks and open decisions

### Risks

| Risk | What we do |
|---|---|
| Two song views drift, as other pairs in this repo have | one writer, one selection, one menu, one follow rule; the timeline owns only layout, hit tests and drawing |
| Turned arrows confuse on the pad | only where the timeline is on screen with the keys; decide after a day with stage 1 |
| Tests pinned to source text break in P1 to P6 | the audit's shared test helper (T1) first, for the lines these steps touch |
| Canvas text blurry or slow on the Fold | measured in stage 1, before any editing is built on it |
| Command lanes fill the command columns | refuse and mark; never replace |
| The sequencer change in stage 4 alters old songs | the goldens must be byte-identical without lanes; its own review by the lead |
| It competes with stability work, which he wants first | every stage stands alone, and the app is releasable after each |

### Decisions for the owner

1. **Name and place.** TIMELINE as a switch on the Song screen, with Arrange still the default? *Recommend yes.*
2. **Arrow keys.** In the timeline, ▶ goes later and ▼ goes to the next track (what you see), rather than keeping Arrange's directions? *Recommend yes.*
3. **Columns are song rows, not exact time,** with a mark where a track runs ahead. *Recommend yes.*
4. **Automation path.** Command lanes first, then decide on curves after using them? *Recommend yes.*
5. **Insert time** puts in silent bars that keep the song going, with "section break" as a separate item. *Recommend yes.*
6. **Mouse-copying a block to another track** makes its own copy, as paste does (today it shares). *Recommend yes, in Arrange too.*
7. **Curves for part of a song.** First version: a curve holds its first and last value over the whole song. Allow a point that lets go? *Recommend leaving it until you miss it; `k` has room for it.*
8. **Playing from the middle restores `FXV`** on both engines. It changes how some songs sound from the middle and with RENDER FROM. *Recommend yes; it is a bug.*
9. **Release P0 now,** whatever happens to the rest. *Recommend yes: every week it waits is more installed copies that would strip new fields. It also protects the macros work's song fields, though not modules inside patches (audit B4).*

---

## 10. Staged build plan

Working days for one builder, tests included, lead review extra. Each stage can ship by itself and be switched off by leaving the Song screen on BLOCKS.

| Stage | What ships | Web | Native | Needs |
|---|---|---|---|---|
| **0. Groundwork** | P0 (release at once), then P1 to P5; P6 if wanted | 4 to 8 | sync the page | audit Stage 0 file manifest; the test helper |
| **1. Read-only timeline** | layout, blocks with notes, ruler, sections, strip, zoom, follow, all four shapes, cursor and arrows, open a block, play from the ruler | 5 to 6 | pack the file | 0 |
| **2. Block editing** | select, move, copy, clone, repeat by the edge, insert time, delete, mute, loop on the ruler, menu, reuse outlines | 4 to 5 | none | 1, decisions 2, 5, 6 |
| **3a. Command lanes** | `TVL`, `TPN`, `CUT`, `RES`, `DEC`, `ATK`, `REL`, `KN1`-`KN8`, `TCH`, master `VOL` | 4 to 5 | none | 2 |
| **3b. `FXV` lanes** | the chase fix, then effect settings | 2 | 1 | 3a, decision 8 |
| *Pause: the owner uses it and decides on curves* | | | | |
| **4. Song curves** | data, sequencer, core, renders, lane editing, copy with blocks, write as commands | 7 to 9 | 4 to 5 | P0 out on every app, decision 4 |
| **5. Record moves** | faders and settings into a lane while playing | 3 to 4 | 1 | 4 (or 3a, writing commands) |
| **6. Timeline strip beside Phrase** | a short timeline over the phrase on a computer, replacing the three-row song strip when folded | 2 to 3 | none | 2 |

Stages 0 to 3 come to about 19 to 26 days on the web and 1 on native. Stage 4 is another 11 to 14. Stage 4's sequencer and native parts are audio-thread work: the PR lists those paths and is marked for review under the rule in force at the time.

**The smallest useful thing:** P0 and stage 1. If the owner does not take to the view, stop there with little lost: P1 to P5 are wanted anyway.

---

## 11. Test plan

Behaviour tests on pure functions, not pins on source text (audit T1). Real-page checks use the existing browser sweep tools (`tests/sweep/`).

### Stage 0

- P0: an unknown key survives load, undo, redo, autosave and project save; one over the size limit is dropped with a log line; the new-field guard fails on an unlisted key.
- `songSet`: a table of bus refusal, unique per track, the master's own blocks, mutes cleared, a move within a track. Same results as `setCell` before.
- `songEdit`: one save, one redraw, one undo step for a batch; a throw inside leaves no half-saved state.
- `walkSong`: the same totals as each loop it replaces, on ELECTRO and on a song with `HOP`, `JMP`, `PDL` and uneven phrases.
- The existing Arrange tests pass unchanged in meaning.

### Stage 1

- `rowSpans`: equal rows; uneven phrases; different LPB; several phrases in a sect; empty numbered cells; empty rows; 256 rows; 32 tracks and the master.
- `svLayout` and `svHit` agree: for every cell in view, the point at its middle hits that cell, at every zoom and all four sizes.
- `svTurn` applies to the listed keys and to none of the "not turned" ones.
- Follow: `arrPageTop`'s cases run through the timeline; no paging within 4 s of a touch; none at FIT.
- Browser: 1280 x 800, 843 x 543 Flat grip, 475 x 694, 880 x 1000 half open; two skins, one dark; nothing overlaps, no rounded corners.
- Speed: the budgets in section 7 on ELECTRO. On the Fold, five minutes of playback with no more dropouts than Arrange.
- **Owner:** play a song folded, unfolded and half open. Pass: you can say which bar you are in and what comes next without touching anything.

### Stage 2

- Every row of the convention table is run in both views from the same start and the two songs compared: they must be identical.
- Repeat by the edge: shares the phrase; Alt makes copies; stops at a filled cell; dragging back clears only its own; one undo step.
- Insert silence: the song plays through it (simulated to the end); a section break stops it.
- A drag cancelled with Esc or by a lost pointer changes nothing.
- Edits while playing: the song keeps time, on the page, core and native engines.
- **Owner:** build an eight-bar change on the phone with the pad only, and with the mouse on the computer.

### Stage 3

- `laneRead(laneWrite(x))` gives `x` back for each command; other cells in the row are unchanged.
- Full columns refuse and mark; a command is never written to the right of `RND`, `RNL`, `REP` or `PRB`.
- The carried line equals the value the simulated sequencer has in force at that row.
- A song edited through lanes plays the same events as the same commands typed in Phrase.
- 3b: PLAY from row N has the `FXV` value that playing through leaves, on web and native, live and rendered.
- **Owner:** draw a filter opening on a repeated phrase, see the other places light up, split one.

### Stage 4

- **No lanes: every existing sequencer, live and render golden is byte-identical, on web and native.**
- With lanes: web and native events match for line, hold and curved shapes, over row changes, loops, `JMP`, tempo changes, uneven phrases, idle tracks and the master.
- Start in the middle equals playing through, at the same position, for every target.
- The order rule: a table of own value, scene, command, curve and LFO, in every combination.
- Rows inserted, removed and duplicated; tracks renumbered and reset; undo and redo: points stay with their music.
- A file with lanes opened and saved by the P0 build comes back unchanged; the changed-in-an-older-version notice appears when rows moved.
- No memory is allocated on the audio thread by lanes; the time per block is measured with 64 lanes.
- Renders: effect curves add stopping points to the offline render, but points at the same moment share one. Measure 16 bars with four effect curves against the 11 Nov figure for four LFOs (25837).
- **Owner:** one slow filter rise over 16 bars. Pass: smooth by ear, and the same in the exported file.

### Stages 5 and 6

- Record: moves land where they were heard, within one phrase row; thinning stays within 2 of 255; one undo step a take; STOP in the middle of a move ends it cleanly.
- Strip: the phrase keeps its text size and rows; switching it off restores the present song strip exactly.
