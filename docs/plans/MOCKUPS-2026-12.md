# Mockups: song view and macros (21 Dec 2026)

**What these are.** Four static pictures made to react to, drawn from the two design drafts beside this file (`SONG-VIEW-DESIGN.md`, `MACROS-DESIGN.md`). Nothing in them is built, and nothing here is a decision. Where a mockup and its design document disagree, the document is right and the mockup needs redrawing.

**Where to see them.** The canvas: https://claude.ai/artifact/VeBR9YyhefEDqTEsNCbtv6 (private to the owner; comments can be left on it). The source of each board is kept in `docs/plans/mockups/` (`*.dc.html` plus `canvas.json`): they are canvas files, not pages of the app, and are not shipped or loaded by anything. The repo copies leave out the canvas's web-font line, so opened on their own they fall back to the system monospace.

**Owner's reaction so far (21 Dec):** "I like the macros." Building macros still waits for his OK on the design document. No reaction yet on the song view.

**Skin.** IDM pink & green: ground `#e9e8e3`, panels `#f2f1ec`, ink `#141414`, pink `#ff2d8a` (mono tracks, macros), green `#1f9e5a` (poly tracks, control cables), orange `#ff4d00` (play, playhead), blue `#2a6cff` (edit, buses, loop region). Square boxes, no rounded corners, the app's monospace type.

---

## 1. Song view on a computer (`Main.dc.html`, 1280 x 800)

Shows the timeline at the "16 bars" zoom. Top to bottom:

| Part | What it shows | Design section |
|---|---|---|
| Tab bar | SONG selected; tempo, LPB and time left at the right; PLAY in orange | existing app |
| View bar | BLOCKS / TIMELINE switch (TIMELINE on), FOLLOW, the three zoom buttons (−, ○ = fit, +), the zoom name, LANES | 3, "Zoom"; decision 1 |
| Whole-song strip | The entire song squeezed to the width, coloured by section, a black frame for the part in view, an orange line for the playhead. Tap or drag to go there | 3, part 1: the main answer to paging |
| Section lane | INTRO, VERSE, DROP over their bars | 3, part 2 |
| Ruler | Bar numbers 1 to 16, tinted by section | 3, part 3 |
| Track rows | One row per track: number, name, M and S boxes, a fold arrow. Pink left edge = mono, green = poly, blue = bus, black = master | 3, "Track headers" |
| Blocks | One per song cell: phrase id, "x4" when the phrase is used four times, small ticks standing for its notes. The selected block is black with an orange outline. A muted track's blocks are hatched grey | 3, "A block" |
| Automation lane | Open under track 02 (HAT): a green line with square points for CUTOFF | 5, "Lane interface" |
| Loop region | A blue band over bars 7 to 10 | 3, part 3 |
| Playhead | An orange line down all rows | 3, "Paging and following" |
| Info line | "TRACK 02 HAT · BAR 7 · PHRASE 001 (used 6 times)", the loop, key hints | 3, part 6 |

**Simplified or invented for the picture:** track names, phrase ids and the song itself; the note ticks are random marks, not real phrase contents; the lane shows a smooth curve, which is the LATER step (song curves): the first step, command lanes, would draw held steps at row resolution; only 11 of the song's tracks are shown; the dancing dogs are left out.

## 2. Song view on the folded phone (`SongFolded.dc.html`, 475 x 694)

The same view at the "8 bars" zoom, in the top half of the cover screen. Track headers shrink to number and colour edge; blocks show the phrase id only; the info line sits under the rows; then the command bar (M.PAT, LP.SEL, CLN→, INS, UNIQ, LANES) and the pad.

**Simplified or invented:** the pad's key labels and positions are placeholders, NOT the real pad (the design keeps the real pad exactly as it is); the command bar's contents are a guess at what would be useful there; CLN→ assumes clone goes rightward in this view; no lane is shown on the phone.

## 3. A macro on the …chains sheet (`Macro.dc.html`, 1280 x 800)

| Part | What it shows | Design section |
|---|---|---|
| Bar | EDIT / PLAY / PANEL switch; a MAKE MACRO button (shown as if modules were selected) | 5.2, 6.3 |
| The instance "DUB THROW x2" | A square box with a double pink top edge. Title bar: name, "x2" (used twice), fold, OPEN, ?, BYP, remove. Jacks: in, duck (green = control), out, wet. Its body is its play panel on a six-column grid: four sliders (THROW, TIME, TONE, FEEDBACK) with values, a FREEZE toggle, a PING button, a small two-bar meter | 5.3, 6.1, 6.2 |
| The second copy | Folded to its compact form: three values in one line | 5.3 "Compact" |
| Ordinary modules | TRACK IN 03 and 09, COMPRESSOR (with a green sidechain jack), MIXER 4, CHAIN OUT 03, joined by right-angle cables; the dashed green cable is a control signal | existing app |
| Status line | "DUB THROW · macro · used in 2 places" and two hints: double-click the body to open; right-click a knob to show it on the track's bottom panel | 5.4, 6.4 |

**Simplified or invented:** the patch itself; module contents are cut down to a jack row and one or two sliders; the meter element's look; cable routing is drawn by hand.

## 4. A macro opened for editing (`MacroOpen.dc.html`, 1280 x 800)

| Part | What it shows | Design section |
|---|---|---|
| Breadcrumb | "‹ Patch / Dub throw": each part is a button; Esc goes back | 5.4 |
| Notice line | "Editing Dub throw: 2 places, changes reach both copies", with MAKE THIS ONE UNIQUE and SAVE TO LIBRARY | 5.5, 5.8 |
| In and Out strips | Pink strips at the left and right edges holding the macro's jacks (in, duck; out, wet). Dragging an inner jack onto a strip adds a port | 5.4 |
| Inner modules | SEND LEVEL, TAPE DELAY, FILTER, MIX 2, ENV FOLLOW. A slider that a macro knob drives is dimmed and says "Set by THROW / TIME / TONE" | 5.4, 3.4 |
| Feedback cable | Dashed pink, from the filter back into the delay: one block late today; a "tight" macro would run it sample by sample | 7 |
| Knob mapping box | "KNOB: TONE": what it drives (FILTER cutoff, TAPE DELAY tone), low, high, curve, and that it has a jack | 3.4, 5.4 |
| Status line | "Dub throw · 7 modules · 2 in, 2 out · 4 knobs"; on the folded phone the bar shows "‹ Dub throw" only | 5.4 |

**Simplified or invented:** which modules a dub throw would really contain (five of the stated seven are drawn); the mapping box's exact layout.

---

## Not drawn yet

- The panel editor (placing knobs on the grid) and a panel shown in the Arrange dock or FX bar.
- A macro on the folded phone, and the library browser.
- Song view: the unfolded and half-open phone layouts, command lanes as held steps, block editing in progress (drag, repeat by the edge, insert time), the uneven-column mark.
