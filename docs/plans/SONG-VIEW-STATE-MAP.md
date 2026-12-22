# Song view: who owns the cursor and who owns the view

22 December 2026, build 867 (audit D2, second step). The map that the split was made from, and how it stands after it. Read with `SONG-VIEW-DESIGN.md` section 6 (P6). Functions are named, not line numbers.

Three kinds of state:

- **CURSOR**: where an edit goes. One for the song, shared by every view of it.
- **VIEW**: what one view shows (first row, zoom, which song row). Each view has its own.
- **DERIVED**: worked out again whenever it is needed; never the truth.

## 1. The objects

| Object | Kind | Holds |
|---|---|---|
| `cs.song` | CURSOR | `x` (track, or `MT` for the master column), `y` (song row) |
| `arrV` (new) | VIEW, Arrange and the plain Song grid | `top` (first song row shown), `pg` (the playhead turned this page) |
| `phShown` | VIEW, Phrase / Pattern view | `{x, y, p}`: track, song row and phrase being shown |
| `selA` / `apSel` | CURSOR (selection) | its moving end is `cs.song`. `apSel` holds Arrange's while Arrange has the keys beside another screen |
| `cTrack`, `cPhrase`, `cSect` | CURSOR of the phrase side | the open track, phrase and block |

`cs.song.top` and `cs.song.pg` still work: they are accessors onto `arrV`. They stay for three users that treat every screen alike: the stored cursor (`saveCur` writes all of `cs`), Alt+A's snapshot (`arrSnap` / `arrSnapPut`) and the redraw stamp (`plStamp`), and for generic `c = cs[tv]` code (`scrollRows`, `move`). New code reads `arrV`. A second song view keeps its own object beside `arrV` and never touches it.

## 2. Fields of `cs.song`

| Field | Kind | Written by, on user input | By playback | During a redraw |
|---|---|---|---|---|
| `x` | CURSOR | `move`, `songGridDir`, `padArrStep`, `otherPatStep`, `phraseGrid`, `shiftAltArrow`, `pvGo`, `arrGo`, `arrNewAt`, `apArrGo`, the drag and menu handlers (`sx…`), the song strip, meters (a tap), `phShownGo`, `apFocus` / `apBack` (off a hidden master column), `newPhraseRight`, `ntrRemap` (track count), `loadCur`, `resetCursors`, `arrSnapPut` | `pvFollow`; `curToPlay` at STOP | `arrHostSync`; `pvShowSync`; the clamp at the head of `draw()` |
| `y` | CURSOR | the same moves, plus `songJump`, `songEndKey`, `songToTop`, the wheel, a scroll that pushes the cursor (Song screen only), section and row-number taps, `cloneDown`, insert paste, typing's `down1` | `followPlay` (FOLLOW PATTERN), `pvFollow`; `curToPlay`, `arrCurToPlay` and the "stays" restore in `tStop` | `pvShowSync`; the clamp at the head of `draw()` |
| `top` | VIEW (`arrV`) | the ALT moves (`phraseGrid`, `shiftAltArrow`, `padArrStep`, `pvGo`), `followPhraseBlock`, `apTop`, `arrKeepRow`, `songEndKey`, `songToTop`, a scroll of the grid, `scrollRows`, `undoStep`, the paste and clone rows, section taps, `arrSnapPut`, `resetCursors` | `arrFollowPage`, `followPlay`'s `page` (plain Song grid), STOP as above | `viewSync` |
| `pg` | VIEW (`arrV`) | cleared by every move of the cursor | set by the two pagers above, cleared at STOP | cleared by `viewSync` when nothing plays |
| `left` | VIEW | | | `trackWin` (plain Song grid only: first track shown). Left in `cs.song`: see section 5 |

Readers of `top`: `arrRows` (how many rows fit from there), `arrAlign` (puts the real scroll there), `arrFollowPage`, `undoStep`, `sxLaneDraw`, `playPatLoop`'s "is it in sight" check, `drawArr0` (how many rows to build), the Song grid's lines, `fpHome` (the place FOLLOW started from).

## 3. Arrange's paging and focus state

| State | Kind | Written by | Read by |
|---|---|---|---|
| `arrKeepOff` | VIEW, one redraw long | `undoStep` (1: keep the scroll, 2: use `top` as set) | `arrKeepRow` |
| `arrLastY`, `arrLookY` | VIEW | `arrKeepRow` (the row it last saw; the row a look-ahead turn was made for); a scroll clears `arrLookY` | `arrKeepRow` |
| `arrIgnore`, `arrUserT` | VIEW | `arrAlign` (its own scroll, to be ignored); the scroll handler (the user's) | the scroll handler, `arrAlign`, `arrKeepRow` |
| `arrHandT`, `arrActT`, `arrTouchT`, `workT`, `navT` | input clocks, shared | key, pointer, wheel, scroll and ALT-move handlers, `markHands` | `handsOn` in `followPlay` and `arrFollowPage` |
| `arrZoom`, `arrW`, `arrCurX` | VIEW | zoom and grip handlers; `arrFollowX` | `arrSize`, `arrFollowX` |
| `arrSig`, `arrFastKey`, `arrFastN`, `arrLit`, `arrMark` | DERIVED (what is drawn) | `drawArr0`, `arrInvalidate` | `drawArr0` |
| `arrCurY` | none: only ever set to -1 | `arrInvalidate(true)` | nobody |
| `arrHostSeen` | DERIVED | `arrHostSync` | `arrHostSync` |
| `apReady` | start-up flag | once, when the paging block has run | every hook that can run before it |
| `apF`, `apHost` | who has the keys, and beside which screen | `apFocus`, `apRun`, `apBack`, `go`, `nav`, `apAfterDraw` | about 75 lines |
| `apSong`, `apHold`, `apWent`, `apDirty`, `apIn` | inside one command run for Arrange | `apRun`, `draw()` (`apDirty`) | `apBack`, `draw()`, `move`, `nav`, `go` |
| `apPin` | VIEW, Phrase side | PIN | `apFollow` |
| `apLastKey` | DERIVED (the last cell followed) | `apFollow` and whoever wants it to run again | `apFollow` |
| `arrBack` | a snapshot of all of it | `arrKeyToggle` | `arrBackGo` |
| `followMode`, `followOn` | setting | `setFollow` | `followPlay`, `viewSync`, `draw()` |
| `fpHome`, `fpMem`, `songFollowFrom` | FOLLOW's own memory | `followPlay`, STOP | STOP, `followPlay`, `cloneDown` |

These are already outside the cursor. They stay plain variables until a second view needs one of its own; the clocks and the `ap…` flags are about hands and keys, not about a view, and should stay single.

## 4. The Pattern view's row, before and after

Before: `pvLines` drew the row `cs.song.y`. With Arrange holding the keys it saved `x`, `y` and `top`, called itself, let `pvAlign` / `followPhraseBlock` move the cursor to the open phrase's block, drew that, and put the cursor back in a `finally`.

After: `pvShowSync()` runs once before the lines are built and writes `phShown`. It looks for the open phrase's row from the cursor's. With the phrase side holding the keys the cursor goes there too (they are the same thing then, as before); with Arrange or the strip holding them only `phShown` changes. `pvLines` reads `phShown.y` and never writes the cursor. `pvAlign`, `pvPend`, `pvSectRow` and `followPhraseBlock` take the place or row to work on, the cursor by default.

## 5. Written while drawing

One place now, `viewSync(c, pv)`, called by `draw()` just before it builds the screen's lines (after the playhead's rows are read, which use the cursor as it was): Arrange's `top` / `pg`, the plain Song grid's `top` / `pg`, and the Pattern view's row.

Left where they are, because moving them would change a frame:

| Where | Writes | Why it stays |
|---|---|---|
| head of `draw()` | `phShown` on the plain phrase | before `arrHostSync` moves the cursor; `viewSync` would see it after |
| `arrHostSync` | `cs.song.x`, then `apFollow`: `cTrack`, `cPhrase`, `cSect`, `cFxT` | the FX target, the tab line and `c = cs[tv]` that follow in `draw()` read them |
| head of `draw()` | clamps the open screen's `x`, `y` to its size; drops a selection of another screen | every `cc()` and `selRect()` below reads them; belongs to D3's `normalizeState()` |
| `pvShowSync` | `cTrack` (all cases), `cs.song.x` / `y` (phrase side has the keys) | inside `viewSync`, but it is a cursor write: the open phrase was reached some other way (a list, an undo) and the cursor follows it |
| `trackWin` | `cs.song.left`, `cs.mixer.left`, `winTrk` | its result is the column range the header line is built from, and `cs.song.left` is in the stored cursor |
| the plain phrase, and `pvLines` | `cs.phrase.top`, `pg`, `x` | the phrase's own cursor and scroll, not the song's. The Pattern view's row count depends on the bar `pvBarDraw` has just filled |
| `apAfterDraw` | `apF`, `apSel`, `arrBack`; `apFollow` and one more `draw()` | reacts to what the redraw found; D3 |
| `drawArr0` through `arrAlign`, `arrFollowX` | the grid's real scroll, `arrIgnore`, `arrCurX` | needs the grid it has just built |

## 6. What is saved

| Where | What | Shape |
|---|---|---|
| `localStorage` `thunderplus-cursor-v1` | `saveCur`: `tv`, the open numbers and all of `cs`, so `cs.song` is `{x, y, top, pg}` (`left` when the plain grid was used) | unchanged. `loadCur` takes `x` and `y` only; the scroll is worked out by the first draw |
| the song file | no cursor or scroll. `V().sel`, a pad's selected layer, is view state kept in the kit: an old saved key, left as it is | unchanged |
