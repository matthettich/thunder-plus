# …chains and …waves on a touch screen: audit (20 Dec 2026, build 856, phase 1)

Owner (19–20 Dec): "work on …chains and …waves usability on touchscreen. It's still a bit awkward to use, which may never change, but it seems worth a try."
This is phase 1: measure and list. **No editor code was changed** (nothing found was a clear bug; one possible bug is listed as P1 below and needs a device check). Proposals wait for the owner's answers (last section).

## How it was measured

- Both editors driven in headless Chrome (Playwright), **real touch events through CDP `Input.dispatchTouchEvent`** (one pointer per finger), `isMobile` + `hasTouch`, dpr 2.625. Mouse run on desktop for comparison.
- Sizes: Fold 8 folded (380 x 850, the editor's workspace 342 x 783 standalone, **342 x 724 inside the host**); Flat grip 843 x 543 (workspace 805 x 420 standalone, **805 x 361 inside the host**) and 960 x 720 (workspace 922 x 597; 922 x 588 in the host); desktop 1440 x 900 with a mouse.
- Patches: the ELECTRO demo's chains patch (Track In / Smixer / Chain Out, 10 cables) plus a Tape delay, Reverb and EQ added at the top (9 modules, cables, long modules); for waves a VCO → VCF → VCA → Out voice with an ADSR and an LFO. Plus small two- and three-module patches for the cabling and gesture probes.
- Scripts were scratch (not committed); screenshots are in `/tmp/chaudit/` (not in the repo): `chains-fold-01-open.png`, `chains-flat-01-open.png`, `chains-fold-06-slider.png`, `chains-fold-12-module-menu.png`, `host-chains-unfold-843.png`, and the same set for waves and the other sizes.
- Limits: headless emulation has no real finger size, hover, OS back-gesture or palm; "tap" here is a 40 ms touch. The standalone pages were used for the gesture tests; the host iframe was only measured for size (it is smaller than the standalone page because of the host's bar). Not tested: waves on-screen keys, groups, MIDI learn, drag-from-picker-onto-patch, the native Android app itself (same web UI).
- Code references are to `chains/index.html` (`c:`); the same code is in `waves/index.html` (shared or hand-duplicated; the line numbers differ).

## Summary

The Nov passes (585–588, 764, 774) fixed most of what was impossible on a phone: the patch opens at a readable 80%, header buttons are 36–40 px, long press opens menus, sliders drag relatively, a tap on the readout types, Play/Edit, Select, collapsible modules and long-module sections, delete asks first. Everything below was tried by touch and works: module drag from the title bar (8 px threshold, a tap does not nudge), chevron collapse/expand, tap-tap and drag cabling, double-tap removing a cable, long-press cable and module menus, delete with confirm and undo, pinch zoom and two-finger pan, the module list (scroll, category, tap to add, closes on the Fold).

What is still awkward, most important first:

1. **Sliders are 70 px wide.** A 250 px module gives the track 70 px (70 label / 70 track / 64 readout, c:310). A full range is about 57 px of finger travel; the "fine" mode needs a vertical slide-away. This is the biggest day-to-day problem on every touch size.
2. **Tap-tap cabling is dropped by any pan or zoom.** One tap arms the cable (all targets light), but a one- or two-finger pan, or any tap on empty space, drops it (c:4318–4345). At 100% on the Fold only one module column is on screen, so the second jack is usually off screen: you must zoom out to ~50% first, where jacks are 10 px.
3. **Ports shrink with zoom, and Fit goes far below readable.** Hit area is a fixed 38 px *in patch units* (c:407), so it is 38 px at 100%, 30 px at the 80% opening zoom, 20 px at 50%, 9 px at the 25% floor. Fit may go to 10% (`FIT_MIN`, c:4449): on the ELECTRO patch + effects Fit is 25% on the Fold (jack 5 px), 16% on Flat (3 px), 24% on the larger Flat (5 px) and 34% on desktop.
4. **A one-finger drag that starts on a module or a cable pans nothing and moves nothing.** Only the title bar moves a module; only bare background pans (a module's `pointerdown` stops propagation, c:3619; the background handler skips `.node` and `.hit`, c:4574). At 100% on the Fold 47% of a two-module screen is background; in a real patch far less. A cable's 26 px band swallows a drag too (it only toasts "Double-tap a cable to remove it").
5. **The Flat grip loses a third of its height to bars.** Host bar 59 px + the editor's bar 113 px (two wrapped rows; the one-row bar only applies at ≤ 640 px, c:462) leaves 361 of 543 px for the patch. The module list (300 px) stays open after an add and covers 37% of the width (`narrowWs` is < 760, c:3949).
6. Smaller: menu rows are 34 px (40 is the goal); the Tips pill (bottom left) sits on a jack of the first module (chains, Fold); the cable hover readout stays on screen after a touch (seen in the host on Flat); at Fit the title bar is 7–14 px tall, so a module can't be grabbed.
7. **Possible bug (needs a device check):** in emulation, one tap on a slider's value opens the type box *and* the slider's long-press menu. Events: the touch ends, the type box replaces the readout, the compatibility `mousedown` lands on the new box, and a `contextmenu` follows 1 ms later; the ws `contextmenu` handler (c:4859) then opens the menu. A real Android device may not send that `contextmenu`; the owner's test item for build 586 ("Type a value") is still unticked in the punch list.

## What changed since the Nov audit (`docs/audits/2026-11-13-waves-chains-ux.md`)

| Nov finding | State now (measured) |
|---|---|
| T1 opens at 25% | Done: opens at the zoom that fits if ≥ 80%, else 80% (`READ_ZOOM`, c:4528). Still, Fit itself can go down to 10%. |
| T2 Fit hidden | Done: Fit is in the bar at every width. |
| T3 list covers the patch | Done on the Fold (closes after add). Not on Flat: stays open (drawer 300 px of 805). |
| T4 pan only from background | Partly: two fingers pan/zoom from anywhere (tested). One finger still only from background (finding 4). |
| T5 header buttons | Done: chevron 40 x 40, help 36 x 40, close 36 x 40, bypass 48 x 40; Delete asks first on touch. |
| T6 long press | Done: 500 ms on module, cable, slider, background (c:2151–2178); cable and module menus open; ports are skipped on purpose. |
| T7 touch sliders | Done: relative drag, vertical hand-off pans the view, fine mode by sliding away. The track is still 70 px (finding 1). |
| T8 select / multi | Done (Select button; on Flat in the bar, on the Fold in the ⋯ menu). |
| T9 type a value | Done: readout is 64 x 38; see the possible double-open above. |
| T10 8 px move threshold | Done: tap does not nudge or select-and-move. |
| T11 tip box | Done: a 57 x 40 Tips pill. |
| T12 one-row bar | Done at ≤ 640 px (Fold: 57 px, one row). Not on the Flat grip (113 px, two rows). |
| T14 long modules | Done: collapsible sections. |
| Builds 764 / 774 | Cable taps no longer open the menu; a cable in the hand keeps the layout, so the second tap lands. Re-checked: two quick taps work. |

## Measured touch targets (screen px; Fold folded, 100% zoom; the editor puts everything at 80% on open, so multiply the "world" rows by 0.8)

Goal 32–44 px. "Hit" is measured with `elementsFromPoint` sweeps, so it includes the invisible padding.

| Target | Drawn | Hit area | vs 32–44 goal | Note |
|---|---|---|---|---|
| Audio jack (chains and waves) | 20 x 20 | 38 x 38 (33 wide where neighbours touch) | OK at 100%; 30 at 80%, 19 at 50%, 9 at 25% | `.jack::before{inset:-9px}` (c:407); scales with zoom |
| Gate jack (waves) | 21 x 21 (diamond) | ~42 | OK at 100% | inset -11 |
| Modulation jack (per slider) | 16 x 16 | 34 x 34 | OK at 100%; hangs off the module's left edge | |
| Port row (drop target) | 62–73 x 32 | whole row | OK | a drop anywhere on the row connects (tested: 28 px below the jack still lands) |
| Cable | 2 px line | **26 px band** (mouse 14) | OK, and constant in screen px at any zoom | swallows drags; double tap within 450 ms / 30 px removes (350 ms ok, 450 ms not) |
| Slider track | 70 x 34 | 70 x 34 | **70 px wide is the problem**; 56 at 80% | c:310 grid `70px 1fr 64px` |
| Slider readout (type a value) | 64 x 38 | 64 x 38 | OK | |
| Select (dropdown) | 142 x 36 | same | OK | |
| Module title bar | 244 x 48 | whole bar | OK at 100%; 12 px tall at 25% | drag moves after 8 px |
| Chevron (fold) | 20 x 40 | 40 x 40 | OK | hold = Mini |
| Help ? | 36 x 40 | same | OK | |
| Close x | 36 x 40 | same | OK | asks first; sits next to ? (no gap) |
| BYP (chains) | 47 x 40 | 48 x 40 | OK | |
| Collapsed module | 250 x 104 (Mini 58) | | OK | summary text 12.5 px x zoom (10 px at 80%) ; its jacks are 17 px (hit ~35) |
| Top bar buttons (Fold) | 36–42 x 42 | same | OK | Play/Edit 42 x 42 |
| Top bar buttons (Flat) | 34–59 x 42 | same | OK | but two rows, 113 px |
| Modules tab (drawer toggle) | 37 x 782 | 37 x 782 | OK | |
| Picker rows | 136–277 x 40–46 | same | OK | group header 40, search 38, item 46 |
| Tips pill | 57 x 40 | same | OK | overlaps a jack on the Fold (chains) |
| Context-menu rows | 34 | 34 | **slightly low** | `.ctxitem{padding:7px 12px}` (c:90) |
| Dialog buttons (Remove / Cancel) | 42 | 42 | OK | |
| Desktop mouse for reference | jack 20, chevron 20 x 22, x 26 x 26, slider 70 x 16 | | n/a | |

## Gesture log (what was tried, per size)

Same on Fold, Flat 843, Flat 960 unless noted. Both editors behave alike.

| Action | Taps / result |
|---|---|
| Open a patch | Opens at 100% with the saved view; a new patch opens at 80%. Tips pill, no tip box. |
| Open the module list | 1 tap on the left tab or "+" in the bar. 301 / 271 items in 11 groups, collapsed; momentum scroll works (`touch-action:pan-y`); a tap during a fling only stops it. |
| Add a module | Open list, tap a group (40 px), tap the module: **3 taps**. Fold: list closes, view pans so the module is in. Flat: list stays open (covers 300 px). Quick-access stars and the search box (38 px) cut this to 2. |
| Move a module | Drag the title bar: works from 8 px. Drag from the body or ports: nothing. Tap on the title: selects, no nudge. |
| Patch a cable, drag | Works at any zoom ≥ 25%; port rows are generous drop targets. Needs both jacks on screen. |
| Patch a cable, tap-tap | Works; after tap 1 every legal target lights. Any pan (1 or 2 fingers) or tap elsewhere cancels it. |
| Remove a cable | Double tap on the line (≤ 350 ms, ≤ 30 px apart). No confirmation, a "Cable removed" toast. Long press: Add a bend / Square up / Remove cable (rows 34 px). |
| Select / collapse / expand | Chevron tap (1 tap each way); hold 0.5 s = Mini. Tap title = select (outline). |
| Change a slider | Drag sideways: relative, 28 px moved 0.37 → 0.87. Drag up/down 8+ px: pans the view instead. A slow 900 ms drag works and opens no menu. Press and hold 650 ms opens the slider menu. Tap on the track: no jump (good). |
| Type a value | 1 tap on the readout (see possible double-open). |
| Pan / zoom | One finger on background; two fingers anywhere (also over sliders: not retested). Pinch 1 → 2.5 worked, 120 px spread. Fit button 1 tap. |
| Delete + undo | x or menu → dialog (Cancel / Remove 42 px) → Remove: 3 taps; Undo in the bar (36 x 42) or File menu: 1 tap. Works. |
| Scroll a tall module | Page pans with a vertical drag that starts on a slider's row; pump GATE sections fold. |

## Friction list, with causes

| # | Friction | Cause (chains/index.html; waves the same) |
|---|---|---|
| F1 | Slider track 70 px: coarse control, fine mode awkward | `.row{grid-template-columns:70px minmax(0,1fr) minmax(64px,max-content)}` (c:310); `.node{width:250px}` (c:192); coarse block only raises height (c:406–414) |
| F2 | Armed cable lost on pan/zoom | `onJackDown` → `up` drops the cable on any pointerup that is not on a jack (c:4318–4345); a pan is a pointerup on the background; two-finger pan too |
| F3 | Port hit shrinks with zoom | `.jack::before{inset:-9px}` is in patch units (c:407) |
| F4 | Fit and pinch go to unusable zoom | `ZMIN 0.25`, `FIT_MIN 0.1` (c:4449), `fitAll` (c:4509) |
| F5 | One-finger drag on module / cable does nothing | `n.el` pointerdown `stopPropagation` (c:3619–3621); ws pointerdown returns for `.node, .hit` (c:4574); cable `pointerdown` stops and toasts (c:4053–4066) |
| F6 | Two bars on Flat; list stays open | `@media (max-width:640px)` for one-row bar (c:462); `narrowWs()` < 760 (c:3949) |
| F7 | Tips pill over a jack | `.hint{bottom:10px; left:10px}` on coarse (c:381–387), no collision check |
| F8 | Hover readout stuck after touch | cable readout is driven by hover/`pointermove` (c:~4070); no touch end clears it |
| F9 | Menu rows 34 px, 13 rows on a module | `.ctxitem{padding:7px 12px; font-size:14px}` (c:90) |
| F10 | Title bar 7–14 px at Fit | header is in the world, scales with zoom (c:205) |
| F11 | Value tap also opens the menu (emulation) | ws `contextmenu` handler has no guard for the type box (c:4859–4863) |

## Proposals, most valuable first

| # | Problem → change | Files / functions | Risk | Effort | Devices |
|---|---|---|---|---|---|
| 1 | **F1** Slider rows are cramped → on coarse pointers stack the row: label left and readout right on one line, track full width (≈196 px) underneath; keep 40 px rows plus ~20 px. Alternative: modules 300 px wide on touch. | `.row` CSS in the coarse block; row builder (`slRow`, c:3240–3320, same in waves); `compactFit` widths | Low-medium: modules get taller (long modules already fold in sections) | M | all touch |
| 2 | **F2** Patching needs both jacks on screen → keep the cable armed through pan/zoom (pointer travel > 8 px or two fingers = view gesture, not a drop); show a chip "Patching from Delay Out L · Cancel"; a tap on empty space or Cancel drops it | `onJackDown` / `up` (c:4278–4345), `startPan`, pinch handler (c:4550); toast → chip | Medium: touches the cable state machine tested by builds 764/774; re-run `chains-cable-tap*.test.js` | M | all touch |
| 3 | **F5** Drags do nothing on bodies/cables → in Edit on touch, a one-finger drag that starts on a module body or a cable pans the view (a selected module still moves by its title bar); tap on a cable still selects | `n.el` pointerdown (c:3619), ws pointerdown (c:4574), cable `pointerdown` (c:4053) | Low-medium: a drag on a slider row already hands over to pan, so the pattern exists | S–M | all touch |
| 4 | **F3, F4, F10** Targets collapse when zoomed out → hit areas that keep ≥ 32 px on screen (`inset:calc(-9px * var(--iz))`, capped by row pitch), nearest-jack snap within ~20 px on drop; Fit on touch stops at 50% and lists "sections" (Fit again steps column by column), or a mini-map; title bar min height in screen px | `.jack::before`, `findTarget` (c:4284), `fitAll`, `FIT_MIN`, `.node > header` | Medium: snap radius must not choose the wrong jack on dense Fit views | M | Fold, Flat |
| 5 | **F6** Flat grip chrome: use the one-row bar (name, Play/Edit, +, undo, Fit, ⋯) up to ~1000 px on coarse pointers; close the module list after an add at all widths on touch (or auto-hide it when the first module is placed) | `@media (max-width:640px)` block (c:462–470), `narrowWs` (c:3949), `afterAdd` | Low: the overflow menu already exists | S | Flat grip |
| 6 | Long press on a port → port menu: "Disconnect all", "Show what's patched", "Connect to…" list of legal inputs (no drag, no panning) | `ctxMenu`, `lpState` skips `.jack, .port` today (c:2159) | Medium | M | all touch |
| 7 | **F9** Menu rows ≥ 40 px on coarse; module menu split into "Module / Arrange / Collapse" with the destructive row last | `.ctxitem`, `ctxMenu` module branch | Low | S | all touch |
| 8 | **F7, F8** Tips pill and cable readout: move the pill above the first module row or hide it after the first tap; clear the cable readout on `pointerup` of a finger | `.hint` coarse CSS, readout handlers | Low | S | all touch |
| 9 | **F11** Guard the `contextmenu` handler for `.valedit` / inputs so the type box and the slider menu never open together (and the native paste menu works) | ws `contextmenu` handler (c:4859) | Low (but re-verify on the Fold first) | S | Fold, Flat |
| 10 | Larger collapsed summaries: 14 px text and larger summary rows on coarse; Mini jacks at least 20 px | `.node.collapsed` CSS, `compactFit` | Low | S | Fold |
| 11 | Move handle: when zoom < 60% a drag on a selected module's body moves it (title bar is too thin to grab) | node pointerdown (c:3619) | Medium (clashes with proposal 3: only for the selected module) | M | Fold, Flat |
| 12 | Picker: auto-focus off by default on touch (keyboard pops up), recent modules on top, "Add" sheet height to fit the screen | `plist`, `psearch` (c:5090+) | Low | S | all touch |

## Questions for the owner

1. Sliders on touch: stack each row (label and value on top, a full-width track under, modules a bit taller), or keep the layout and make modules wider (about 300 px)?
2. Tap-tap cabling: should the armed cable stay armed while you pan and zoom to the second jack (with a Cancel chip), instead of dropping on any other touch?
3. In Edit, should a one-finger drag that starts on a module body or a cable pan the view? Today it does nothing; the title bar would still be the only way to move a module.
4. On the Flat grip (unfolded landscape), do you want the bar cut to one row with a ⋯ menu, so the patch gets about 60 px more height, even though File, Help and MIDI learn move behind it?
5. Fit makes jacks 3–5 px on a big patch. Is it OK for Fit on touch to stop around 50% and step through the patch in sections?
6. Does tapping a slider's value readout on the Fold ever also pop the slider menu (Reset / Type a value / MIDI learn) for you? And should removing a cable by double tap stay as it is (no question, Undo brings it back)?
