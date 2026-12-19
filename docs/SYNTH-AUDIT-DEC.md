# Synth page audit, 18-19 Dec 2026

Read-only audit (no app code changed). `index.html` line numbers are for branch `gen-clr-swap` (base `beta`). Measured in headless Chrome (Playwright, the repo's `tests/sweep/ui-lib.mjs` boot): folded 380x850 (passport, touch), Flat grip 960x720 (touch), desktop 1440x900. Scratch scripts and screenshots are in `/tmp/audit` (not in the repo).

Already fixed earlier (not repeated here): preset button width no longer shifts the header (build 823, `.vprestep` fixed 15em, HANDOVER ~1003); engine picker moved under the name row, folds for Pad / Sequence / Tuning, one picker style via `makePick` (Synth UX A/B, 13 Nov); Flat grip two-row header, SLOTS under THIS PAD, 40 px targets (build 842, `tests/synth-flatgrip.test.js`); header-lost scroll (`SYNTH-HEADER-NOTES.md`); touch engine pick scrolls the card into view (`engShowEditor`, 13916).

## 1. Summary

- The "menu jumps around" bug is real and is in the preset browser sheet, not the page: **after a category is tapped the sheet re-renders the whole list and then calls `scrollIntoView` on the *old, detached* header button, so the scroll never happens.** Because the open-by-default category (Kicks, 70 rows) collapses at the same moment, the list jumps by up to ~3000 px. Same code in the Engine sheet (13950).
- The Synth page has **three preset buttons with the same look and the same "…" label** (Pad presets…, Engine presets…, Layer presets…), plus an engine picker, a layer-type picker and (on some engines) Starter tables… . The label never says what is replaced. A *Pad preset* silently replaces the pad's name, engine, layers, Pad fold values, envelopes / LFOs / mod matrix and **effects chain** (tested: name "MY NAME" became "Saw bass", gate / len / tune reset).
- The Pad browser holds **1745 presets in 76 groups** (up to 79 header rows) in one accordion; ~60 of those groups are the same patches as the Engine presets, reached a different way.
- Folded phone: header + waveform + Level/Tune + Layers strip take 650 px before the layer card; the first layer slider is at y 1048 in a 665 px viewport (one 360 px scroll), and the waveform scrolls out of view after ~410 px, so you cannot see the shape while you shape it. The pad-wide Pad pitch/filter/amp/Envelopes/LFOs/Mod card is 2942 px tall (folded) / 2281 px (Flat grip) and on Flat grip Effects come after it (y 3437).
- Audition stays on and works; the preset flow is what breaks the listen-tweak loop (sheet closes on every pick, reopens on the wrong group).

## 2. Preset menu / picker inventory

| UI (label) | Element id | Built by | What it loads / overwrites | Label tells scope? |
|---|---|---|---|---|
| **Pad presets…** (◀ ▶ around it) | `#vPre`, ◀▶ group `.vprestep` | `presetSheet('voice')` 14051; list `presetEntries('voice')` 13995; apply `onVoicePreset` 13833 / `applyVoicePreset` 13822; step `vPreStep` 14026 | **The whole pad** (`kit.voices[cur] = v`): name, engine, layers, Pad fold (drive/gate/len), envelopes, LFOs, mod matrix, tune, level (factory: -6 dB, `PRESET_DB`), **effects**. Only `choke` is kept on synth pads. 1745 factory + "This song". | No ("Pad presets…"). After a pick it shows the preset's name and keeps it even after you edit (see 3.3) |
| **Engine presets…** (◀ ▶) | `#bassPre`/`#blipPre`/`#voxPre`/`#xPre` (hidden `<select>`) + button `#…PreBtn`, built in `presetInit` 14101 | `presetSheet('bass'/'blip'/'vox'/'x')`, `enginePresetEntries` 13984; apply `bassPreset` 11380 / `blipPreset` 11492 / `voxPreset` 11607 / `xPreset` 15347; step `preStep` | **One engine's parameter block** (`v.bass`, `v[engine]`) plus `v.drive`. Keeps name, tune, level, layers, effects. 12-48 presets per engine. The SoundFont engine also renames the pad. | Button says only "Engine presets…"; the sheet title names the engine ("Tone drum presets"). The card header is the only scope hint |
| **Layer presets…** | `#lPre` in the layer card header | `presetSheet('layer')` 14051 (refuses unless engine = Layers, 14053); `onLayerPreset` 13853 / `applyLayerPreset` 13845 | **The selected layer slot only** (`v.layers[v.sel] = L`): type, params, sample; retuned for the pad's tune. 83 presets in 15 groups ("Synth layers", "Drum layers", chip groups) | Says "Layer"; the tooltip is the only place that says "replace this layer" |
| Engine picker (‹ Engine ▾ ›) | `#vEngBtn`, `#vEngSeg` | `engineSheet` 13923 (accordion, same bug); step `engineStep` | Switches the pad's engine (`setEngine` 11339): keeps the old engine's data, sets Level to -6 dB the first time (`ENGINE_LEVEL`). Shortcut rows (FM OPL...) make a layer | "Engine" is clear; **overlaps** with Pad presets (a pad preset also switches engine) |
| Layer type | `#lType` (select) wrapped by `makePick` 10748 | `askSheet` list | Changes the type of the selected layer, keeps its params where they fit | Clear |
| Live chip | `#clChip` (select, ymfm live only) | `makePick` | One chip choice | Clear |
| Starter tables… | `#wtPick` (Table engine) 15609 | `makePick` | Loads a wavetable into the pad | Clear, but a 4th "preset-like" menu |
| + Add effect | `#fxAdd` 16043 | `makePick` | Appends an effect to the pad chain | Clear. (Pad effects have **no** preset menu on this page) |
| Save / Import | footer of the sheet | `onVoicePreset('save')`, `$('presetIn')` | Saves the pad / layer into `S.presets` (`{voices:[{name,v}], layers:[{name,l,vt}]}`). **Engine presets cannot be saved** ("save the pad as a preset") | Footer text says so only for engine sheets |
| Kit Save / Load | `#bSaveKit`, `#bLoadKit`, File menu 17336 | not on the Synth page | Whole kit (all pads) | n/a (no kit-scope preset on this page) |

Overlaps and gaps:
1. **Pad vs Engine presets overlap**: "Acid 47" in Pad presets vs 48 in the Acid engine presets, Swarm 34/35, Piano 24/25 ... the same patches, but the Pad one also renames, switches engine, resets level and wipes effects; the Engine one changes only the engine's parameters. Nothing on screen says which to use.
2. **Pad vs Layer presets overlap** ("Pads", "Leads", "Chords & keys" pad groups vs "Synth layers").
3. Three stepper clusters (◀ ▶) with identical glyphs: engine, pad presets, engine presets (plus FX ‹ › on effect cards). On the folded phone they are stacked as full-width 40 px rows.
4. No way to save an engine or effect preset; no "current preset" marker in the pad / layer / engine-preset lists (`.pit.cur` CSS exists, 971, but `presetSheet` never sets it; `engineSheet` does, 13935).

## 3. Why the menu jumps (root causes)

### 3.1 Accordion re-render + stale `scrollIntoView` (main cause)
`presetSheet` (14051) and `engineSheet` (13923) draw one accordion: a `.pcat` header button per group, rows only for the open group. A header tap runs (14088, 13950):

```
openCat = openCat === gi ? -1 : gi; render(); if (openCat === gi) c.scrollIntoView({block:'nearest'});
```

`render()` (14082 / 13943) starts with `list.replaceChildren()` and builds new buttons, so **`c` is the old button, already removed from the page: `scrollIntoView` on a detached node does nothing.** Meanwhile the previously open group collapses and the list keeps its old `scrollTop`.

Measured (380 px and 1440 px alike; the list is 6538 px tall at open because Kicks, 70 rows x 44 px, is the open group): list scrolled to 2955, tap "Claps & snaps" (header at y 403): after the render the header is at **y -2747**, `scrollTop` unchanged at 2955, so the view lands near the bottom of the list (Owls / FM OPL...) and the group you opened is ~3000 px above. Same with Cymbals (header 403 -> -1352). It only looks fine when the list is at `scrollTop` 0 (header stays at 208), which is why it feels random. The correct pattern already exists at 41893 (it re-queries `list.querySelector('.pcat.open')` after render).

### 3.2 Opening state is always "first group", never "where you were"
`openCat` starts at 14064: `This song` if it has items, else the next group (Recent if any, else **Kicks, 70 rows**). Every open of the sheet starts at the top again, and with 77-79 headers the target category (e.g. "Leads", "pump WOB") is 3300+ px below the open Kicks list; the user must scroll past 70 rows, tap, and then hits 3.1. No current-preset marker, no scroll to the current preset's group. After a pick the sheet closes (14073), so comparing two candidates = reopen, scroll, tap, again.

### 3.3 Smaller shifts
- A star toggle re-renders the whole list (14075-14076): a Favorites group appears at the top (+1 header, everything moves ~44 px) and `openCat` is patched by hand; the list keeps its old `scrollTop`.
- Deleting a song preset (14079) and typing in Search also rebuild from scratch.
- After an Engine pick on touch, `engShowEditor` (13916) smooth-scrolls the engine card to the top of the page (card at y 669 folded), which scrolls the name, Audition, presets and waveform out of view while the new sound is playing. Not a defect, but it is the second "the page jumps" moment.
- `#vPre` text comes from `preAt` (14032) and is **never cleared** (grep: no `preAt.delete`), so after you edit a sound the button still names the preset ("Tight clap"). Its width is fixed (build 823), so no layout shift remains from it.
- Checked and **not** a cause: the header does not change height across 11 engines (68/329 px folded, 62/171 desktop for every engine); picking a preset with the page scrolled leaves `main.scrollTop` and every section's position unchanged.

### 3.4 Proposed fix (S, ~30 lines)
In `presetSheet` and `engineSheet` (and the sheet at 36177 if it shares the pattern): make a `toggle(gi)` that records `const y0 = headerEl.getBoundingClientRect().top` before changing `openCat`, calls `render()`, finds the new header (`list.querySelectorAll('.pcat')[gi]`), then `list.scrollTop += newHeader.top - y0` (keeps the tapped header under the finger). When the opened group extends past the bottom, optionally scroll a bit more so its first rows show, capped so the header stays visible. Also: open with the current preset's group open and everything else collapsed (never "Kicks"), scrolled so that group is at the top, current row marked with `.pit.cur`; remember the last open group per kind for the session. Test: a Playwright DOM test like `tests/synth-preset-no-shift.test.js` that scrolls the list, taps a header and asserts the header's viewport `top` changes by <= 1 px.

## 4. Layout review

Numbers are `#main` y positions for a Layers pad (pad 02) unless stated; viewport and dock from the browser.

| | Folded 380x850 | Flat grip 960x720 | Desktop 1440x900 |
|---|---|---|---|
| Scroll area `#main` | 665 px visible, 4371 px tall (6.6 screens) | 500 visible, 3485 tall | 847 visible, 1140 tall (+ right column) |
| Fixed pad dock | 126 px (15%) | 161 px (22%) | left column 210 px |
| Header `.vbar` | 329 px: title+meter, name/Play/Audition, THIS PAD seg, Engine (+caption), Pad presets, Random/Init/Copy/Paste, SLOTS = **7 rows** | 106 px, 2 rows (good) | 171 px, 3 rows |
| Waveform | y 407, **64 px** | y 176, **30 px** | y 243, 84 px |
| Level / Tune + `Pad` fold | y 472-657 | y 207-249 | y 328-434 |
| Layers strip | y 657, 166 px | y 249, 104 px | y 433, 104 px |
| Layer card | y 823, 494 px (header 3 rows of buttons ~155 px, then Source/Pitch/Amp/Filter tabs) | y 353, 760 px (all sections stacked 2-col) | y 537, 656 px |
| First layer slider | y 1048 (one 360 px scroll; waveform gone) | y 451 (visible, 3 rows before the dock) | y 671 (visible) |
| Engine slider (Tone drum) | y 817 (130 px scroll); bass 951, SoundFont 1017 | ~y 357 (visible) | y 530 (visible) |
| Effects `#fxWrap` | y 1317 (after the layer card) | **y 3437** (after the 2281 px voice card) | right column top |
| Pad pitch / filter / amp / envelopes / LFOs / matrix / tuning (`#voiceWrap`) | y 1488, **2942 px**, all open | y 1113, **2281 px**, all open | right column under Effects |
| Targets | buttons / pickers / seg 40 px, slider rows 40 px (thumb ~18 px) | 40 px | 30 px (mouse) |

Findings:
1. **Folded header is 7 rows / 329 px** (half the visible area) before any sound control. The rarely used controls (Slots, Copy/Paste, Init, One-shot/Held) cost 3 of those rows. Flat grip already solved this with a 2-row grid (CSS "SYNTH TIDY", ~1717-1745); the folded layout did not get it.
2. **What you hear changing is not on screen while you edit**: the folded waveform (64 px) is gone after a ~410 px scroll; layer sliders need 360 px+. Flat grip: the waveform is a 30 px strip, too thin to judge. Only desktop shows waveform and controls together (plus a spectrogram `#sndWrap`, desktop only, non-Layers engines).
3. **Related controls are split**: layer sound (layer card) / pad-wide filter+amp+envelopes+LFOs (voice card, 2.3-2.9k px of its own) / Level+Tune (top) / effects (after or before, depending on layout). On Flat grip Effects are ~3400 px down.
4. The voice card is never collapsed (the `Pad` fold pattern, `makeFold` 10785, exists but is only used for Pad / Sequence / Tuning).
5. Layer card header on folded: 3 rows of buttons (type, On, Presets, Load, Record, Random, Copy, Paste, Clear). Load / Record matter only for sample layers.
6. The fixed dock takes 15-22% of the screen, so the last slider rows sit under the pads until you scroll; acceptable (pads are the instrument), but it is why 665 / 500 px is all there is.
7. Tap targets are fine (>= 40 px). The `early()` 350 ms guard on sheet rows (14070) can swallow a quick second tap right after the sheet opens.
8. Look and feel: skin variables, square boxes, 1-2 px frames throughout; nothing to fix there.

## 5. Sound-design flow (taps from "pick a pad" to "hear a timbre change")

- Folded, Tone drum pad: 1 tap (pad in dock; plays) -> 1 swipe (130 px) -> drag a slider (Audition plays after a 140 ms pause). **3 actions**, fine.
- Folded, Layers pad: pad tap -> swipe 360 px (waveform leaves) -> maybe Pitch/Amp/Filter tab (+1) -> slider. 4-5 actions; choosing another layer means scrolling back up 360 px to the Layers strip (y 657) and down again.
- Preset route: tap "Pad presets…" -> scroll (list starts on Kicks) -> tap group -> **jump (3.1)** -> tap row; the sheet closes and Audition plays. To try the neighbour: ◀ ▶ (1 tap, fine, but it walks all 1745 presets in group order, not "within this group"), or reopen the sheet (list resets). The row ▶ plays a throwaway render without changing the pad, so to hear a preset *in context* you must pick it.
- Modals: preset sheet, engine sheet and layer-type list are full-screen modals (`.pbs` fixed, 42% backdrop): while open you cannot touch a slider and the page behind is dimmed. Audition only fires after the sheet closes.
- Audition itself works as intended (`audition` / `audFire`, 10236: 140 ms pause, 420 ms max).

## 6. Prioritised proposals (most valuable first)

| # | Problem | Proposed change | Files / functions | Risk | Effort | Devices |
|---|---|---|---|---|---|---|
| 1 | Sheet jumps on group tap (3.1); resets to Kicks every open (3.2) | Keep tapped header at the same viewport y after render; open on the current preset's group; mark the current row; remember last group; star/delete keep scroll | `presetSheet` 14051, `engineSheet` 13923, one shared helper; test next to `synth-preset-no-shift` | Low | **S** | all |
| 2 | Three "…presets" buttons with no scope; a Pad preset wipes name + effects unannounced | One **Presets** button, one browser, scope selector (section 7). Interim (S): rename the buttons "Pad sound…", "Engine patch…", "Layer…" and put one line under the sheet title ("Replaces: name, engine, layers, effects") | `presetSheet`, `presetInit` 14101, `vPreLabel` 14032, HTML 3732 / 3829, `preLabels` | Low-Med | S interim, **M** full | all |
| 3 | Folded header 7 rows / 329 px; waveform out of sight while editing | Folded: 3 rows like Flat grip (name+Play+Audition / engine+presets / One-shot-Held); move Slots, Copy, Paste, Init, Random into one "Pad ⋯" menu (`sxMenu` 38929 exists). Make waveform + Play + Audition a **sticky strip** under the top bar (64 px) so it stays visible while scrolling to sliders | CSS `:root[data-layout="passport"]` block ~1751 ff., `.vbar`, `#vRows`, `#wave`; a folded test in the style of `tests/synth-flatgrip.test.js` | Med (many Flat grip / desktop rules key off `.vbar`) | **M** | folded |
| 4 | Voice card is 2.3-2.9k px, always open; Effects 3400 px down on Flat grip | Wrap Pad pitch / filter / amp, Envelopes, LFOs & mod, Tuning in `makeFold` folds (closed, one-line summary like `padSum`), state in `thunderplus-synfold-v1`; on Flat grip put Effects before the voice card. Add a sticky section chip row (Sound / Layers / Shape / Mod / FX) that scrolls to each | `#voiceCard` HTML 3862-3872, `makeFold` 10785, order CSS 1743 | Med (MIDI-learn rows must stay reachable when closed) | **M** | folded, Flat grip |
| 5 | Sheets block hearing | Make the browser a **half-height bottom sheet on touch** (top half stays visible: waveform, Audition, name) and a docked side panel on desktop; stay open after a pick (row highlight moves, Audition plays); Close or outside tap closes. Keep pick-and-close as an option | `presetSheet`, CSS `.pbs` 959-975 | Med (focus handling, `pbOpen` global key capture 17480) | **M** | all |
| 6 | Button label stays after edits; no "modified" cue | On `changed()` mark the `preAt` entry dirty: button shows "Tight clap ✎"; Init clears | `changed` 10460, `vPreLabel`, `preLabels` | Low | S | all |
| 7 | Layer header: 3 rows of buttons on folded | Keep Type / On / Presets; move Load, Record, Random, Copy, Paste, Clear into "⋯" (Load/Record only on sample layers) | layer card header HTML 3825-3842, CSS `.layercard>header` | Low-Med (ids used by tests) | S | folded |
| 8 | Flat grip waveform only 30 px | 48-56 px on Flat grip; tap to play stays | CSS `:root[data-unfold="flatgrip"]` wave rule | Low | S | Flat grip |
| 9 | Touch engine pick scrolls the header away (`engShowEditor`) | Scroll only until the card's first slider row is under the sticky strip, not to the card top | 13916 | Low | S | folded, Flat grip |
| 10 | Stepper confusion (3 clusters of ◀ ▶) | ◀ ▶ step **within the current group**; the group name in the button's title | `vPreStep` 14026, `preStep` | Low | S | all |
| 11 | Engine / effect presets cannot be saved; no kit scope | "Save as preset" at Engine scope (stores `{engine, params}` under a new optional `S.presets.engines`, ignored by old builds) | `normPresets` 13799, `onVoicePreset` | Low (optional key) | M | all |

## 7. Proposed single, streamlined preset flow

**One button** next to the pad name: `Presets` (◀ ▶ stay for stepping). It opens **one browser** with a **scope selector on top (segmented, existing `.seg` style): `Pad | Engine | Layer`**.

- A scope line under the selector states what a pick replaces, live: *Pad: replaces everything on this pad (name, engine, layers, effects).* / *Engine: replaces only the Tone drum settings; name, level and effects stay.* / *Layer: replaces layer 2 only.*
- Default scope = where you opened it from: pad header -> **Pad**; layer card -> **Layer**; engine card (non-Layers engine) -> **Engine**. The selector lets you switch without closing. Layer is greyed with the reason unless the pad is on the Layers engine; Engine is greyed on Layers.
- Content per scope uses the **same data sources as today**: Pad = `presetEntries('voice')` (This song + `fvp()`), Engine = `enginePresetEntries` for the pad's current engine, Layer = `presetEntries('layer')` (This song + `flp()`). Song files do not change (`S.presets.voices/layers` untouched; an optional new `engines` key only if proposal 11 is built).
- The 76 pad groups are **grouped by family** in a two-level tree (Drums, Bass & synths, Keys, Chip/FM, LXR, pump), then the group; search stays global and shows the group on each result. Default state: only the current group open, scrolled to the current preset. The Engine scope covers the overlap in section 2, so those groups can be hidden from Pad scope behind a "show per-engine groups" toggle.
- Rows: name, ▶ preview, ☆ favourite, current row highlighted. A pick **keeps the browser open** (half-height on touch, docked panel on desktop) while Audition plays the result; ◀ ▶ and Up/Down step inside the visible group.
- Pad scope gets two small toggles that make today's behaviour visible and optional: `Keep my pad name`, `Keep my effects`.
- Save: footer "Save as preset" saves at the active scope (Pad and Layer today; Engine later).
- File compatibility: unchanged (`normPresets` 13799, export/import 13885-13903, `presetIn`). Favourites keys (`p:voice`, `p:layer`, `p:<engine card>`) and recent keys (`PRK`) keep working because row ids stay the same.

## 8. Questions for the owner

1. **Is one browser with Pad / Engine / Layer scope what you want, or would you rather drop Engine presets and keep only Pad presets + Layer presets?**
2. When you pick a **Pad** preset, should it keep **your pad name** and **your effects**? (Today it replaces both; the effect wipe is the surprising part.) Default on or off?
3. After a pick, should the browser **stay open** (half-height on phone / side panel on desktop, Audition keeps playing, you tap the next) or **close** as now?
4. Folded phone: OK to hide Slots, Copy, Paste, Init and Random behind one "Pad ⋯" menu to take the header from 7 rows to ~3, and to pin the waveform + Play + Audition at the top while you scroll?
5. Should the pad-wide Envelopes / LFOs / Mod matrix / Tuning sections be **closed by default** (one-line summaries) on phones, or all open as now?
6. Do you want **Engine** and **Effect** presets you can save yourself (today only whole pads and layers can be saved), and a Kit-level preset on this page?

### Owner's answers (19 Dec 2026)

1. **One Presets button**, one browser with a Pad / Engine / Layer scope selector (section 7).
2. **A Pad preset replaces everything as now** (name, engine, layers, effects). No "keep" toggles; the scope line just states it.
3. **The browser stays open after a pick** (half-height bottom sheet on touch, docked side panel on desktop; Audition plays each pick).
4. **Folded header:** move Slots, Copy, Paste, Init and Random into one "Pad ⋯" menu. **No** pinned / sticky waveform strip.
5. **Pad-wide Envelopes / LFOs / Mod matrix / Tuning: closed on phones** (folded and Flat grip) with one-line summaries; desktop stays open.
6. **Saveable presets for everything:** Engine presets, Effect presets and Kit presets on the Synth page, as well as Pad and Layer (optional new keys in the song file, ignored by older builds).
