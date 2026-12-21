# …waves and …chains as a fuller modular system: gap audit

**Date:** 21 Dec 2026. **Asked by the owner:** "what would be needed to bring waves and chains up to a much more functional modular system", at the level of modules, macros and panels. The lowest level (building DSP sample by sample from primitives) is out of scope for now.
**This is an audit. Nothing was built.** The facts behind it, with file and line for every claim and the full module tables, are in `2026-12-modular-inventory.md` (read from `beta` build 857 and `native` 28a4561; two behaviours were run in Node, the rest was read).

---

## 1. Where it stands

**Strong already.** 148 module types in …chains and 133 in …waves, 123 shared, and the native engine has every one. Cables sum into an input, feedback cables work (one block late), Send / Receive pairs replace long cables, modules collapse to Compact and Mini views, groups collapse, there are comments, snap and tidy, a Play / Edit lock, maths, logic, clock, scope and expression modules, eight song-driven knobs per track (KN1 to KN8), MIDI learn, and a touch layer that is now usable.

**What makes it a fixed-rack patcher and not yet a build-your-own-instrument system.** Six things, in order of how much they hold back:

| # | Missing | What it means for the user |
|---|---|---|
| 1 | **Real nesting (macros)** | "Custom modules" are paste templates: pasting one drops ordinary modules with no link back, cables that crossed the edge are thrown away, and editing the template updates nothing. A group is a drawing aid, not a module with its own jacks and knobs. A big patch stays one flat sheet. |
| 2 | **Panels** | There is no face to build: no placing a knob, button, XY pad, display or label where you want it, and no performance view apart from the patch. The nearest things are the Play lock and the …chains bottom-panel row. |
| 3 | **A richer signal model** | Everything is one 128-sample mono buffer; "audio", "control" and "gate" are only labels. A slider's modulation jack is read once per block. There is no event signal (a note, a value at an exact sample, a message), so no chord, arpeggiator, note stack or MIDI CC modules can exist. …waves mixes two pitch scales (section 2, bug). |
| 4 | **Voices you control** | …waves has one fixed pool of 8 voices; whether a module is per voice is decided by its type and what feeds it, not by you. 100 of 133 types, the LFO and Random included, are always shared. …chains has no voices at all. |
| 5 | **Data inside a patch** | No sample player, no table or wavetable you can load or draw, no step sequencer longer than 8 steps, no envelope you can draw. A parameter is a number or one 200-character text. |
| 6 | **Reach from the song** | A track can automate 8 values per patch plus bypasses. One …waves patch per kit (pads pick one of its 8 outputs). No patch library or whole-patch preset browser. …waves has no audio input, so it cannot process a track. |

Under all six sits one structural fact: **the patch has no single owner** (code-quality review B1 to B4). The format, its edit rules and its graph rules are written in the editor (twice), the engine, the host page (about ten functions walk `modules` / `cables` directly) and the native core. Anything that changes the shape of a patch, and nesting changes it most, has to be done in all of them at once unless that is fixed first.

---

## 2. Faults found on the way (to fix whatever else is decided)

| | What | Evidence |
|---|---|---|
| M-a | **Two pitch scales in …waves.** Its own modules use semitones with 0 = C4; every shared module uses 0.5 = A4 and 0.125 per octave. Both are "control" cables, so Host In pitch into the Quantizer connects without complaint and the quantizer passes every whole semitone through unchanged: the scale does nothing. The same mismatch applies to the pitch follower, pitch tracker, resonator and the other shared pitch modules. | Run in Node. |
| M-b | **A shared modulator reaches a voice one block late** (an LFO into a voice's filter hears the LFO's previous 128 samples) although the cable is not a feedback cable. All voices run before all shared modules. | Run in Node. |
| M-c | **Opening a patch in the …chains editor deletes module types it does not know** and saves the result into the song. Today that only bites across builds; with macros it would strip them from a song opened in an older build. | Read. Code-quality F1. |
| M-d | **The patch's saved tempo overrides the song's** in …waves renders and after a full reload. | Run. Code-quality F4. |
| M-e | **Clock modules free-run from PLAY.** The song position is never sent (`ppq` stays 0), so starting mid-bar starts every clock, Euclid and step module at phase 0. | Read. |
| M-f | **Web …waves notes land on the 128-sample block; native is sample-exact.** A small timing difference between the two engines (up to 2.7 ms at 48 kHz). | Read. |
| M-g | In …chains, a module on two tracks' paths runs as two separate, unsynchronised copies (each track node runs its own subset of the one song patch). An LFO shared by two tracks is not one LFO. | Read. |

---

## 3. What each gap needs

Sizes are lead-plus-agents working days for web and native together, with tests; they are estimates from reading, not from a spike. "Sound-changing" means existing songs could render differently and need an opt-in or a migration.

### 3.1 Foundations (do first; nothing below is safe without them)

| Item | Work | Size |
|---|---|---|
| F-1 Patch versioning | Read `version`; one `migrate()` shared by editor, engine and host; **unknown module types kept as inert placeholders** (fixes M-c). | 2 |
| F-2 One patch module | Edit ops, adjacency with Send / Receive resolved, reachability: one pure file used by the host page, both editors and the worklets. Removes the ten page walkers. | 3 to 5 |
| F-3 One module descriptor | Ports, parameters, scope, UI and text for a type declared once; the editor and the native generator read it. Today a parameter list is hand-typed three times. | 5 to 8 |
| F-4 One editor | `chains/index.html` and `waves/index.html` are about 88% the same by hand. Merge the identical 477 functions into the shared block, a group at a time. | 5 to 8 |
| F-5 One pitch scale | Pick the scale for control cables (keep the shared one), convert at every semitone endpoint (sources: Host In, the …waves sequencer; sinks: VCO, FM, Additive, String and the two macro-oscillator modules), migrate old patches by version. Fixes M-a. Sound-changing only for patches that relied on the fault. | 2 |

F-1 and F-2 are also stage 2 of the code-quality plan. F-3 and F-4 are its stage 4. They are listed here because the modular work multiplies their value: every item below touches module definitions or the editor.

### 3.2 Macros (nesting)

**Recommended design: a macro is a definition stored once in the patch, with instances that are expanded into the flat graph at compile time**, the way Send / Receive already is. The DSP, the scheduler and the native graph stay as they are; the editor shows an instance as one module and lets you open it.

- Definition: `{id, name, graph, ports[], knobs[]}` in the patch (`macros[]`), where a port names an inner jack and a knob maps to one or more inner parameters with a range. An instance is a module of type `macro` with `ref` and its own knob values.
- Engine: expand instances to prefixed ids beside `srResolve` before the sort; rewrite boundary cables; a knob fans out in `setParam` and in the modulation path. Nested addresses in `addModule / connect / setParam / setText`, telemetry and state keys (…waves already uses `#` in its keys, so the separator must be another character). Native: `readPatchDoc`, `addNode`, the diff, id length.
- Editor: capture keeps the boundary cables and names as ports; "open macro" edits the definition and every instance follows; a macro inside a macro is allowed by the expansion for free, with a cycle check.
- Host: `Track In`, `Chain Out` and sidechain modules inside a macro must stay visible to the bus plan. With F-2 that is one place; without it, about ten.
- Library: save and load a macro as a file (the existing custom-module export is the starting point), later a browser.

The alternative, a macro as a real module with its own inner graph and per-instance ports, needs per-instance port tables in the engine and in the native `WInfo` / `Slot`, and a loop crossing the macro's edge would gain a block of delay. It buys per-macro CPU figures and sleeping, which can be added to the flatten design later by tagging. **Not recommended as the first step.**

Size: 8 to 12 after F-1 and F-2 (about double without them). Not sound-changing: old patches have no macros. **This is the "reusable macros" design doc of Job 3; play panels and per-sample feedback inside a macro are 3.3 and 3.4.**

### 3.3 Panels

- Data: a `panel` section per patch and per macro: elements `{kind, x, y, w, h, bind}` bound to a module parameter or a macro knob. Kinds to start: slider, rotary, button / toggle, select, label, meter, scope, value read-out. Later: XY pad, envelope display, step grid, keyboard.
- Drawing: a renderer independent of the module drawing code, reusing the existing slider, select, meter and scope builders. A panel view of the patch and "show panel" on a collapsed macro.
- Host: the Arrange dock and FX bar show a patch's panel in place of today's fixed …chains row; the same in …waves.
- Engine: read-outs per element (today telemetry reports per module type and only while watched; per-sample display data exists only for the scope). Native telemetry covers …chains only and needs the …waves side.
- Song control: more than 8 values per track means widening KN (the tracker command, MOD targets, the worklet's parameter list, the native knob count). Suggest 16 first.

Size: 8 to 12, mostly editor work that cheaper agents can do once the data format is fixed. Depends on 3.2 only for macro panels.

### 3.4 Signal model

In rising cost:

| Item | Work | Size | Sound-changing |
|---|---|---|---|
| S-1 Song position to patches | Send beat position with the transport; clocks, Euclid and step modules lock to the bar. Fixes M-e. | 1 to 2 | Only mid-bar starts. |
| S-2 Sample-exact notes on the web | Cut the block at a note in the …waves live processor, as native does. Fixes M-f. | 2 | Timing only, toward native. |
| S-3 Shared-to-voice order | Run shared modulators before the voices where the graph allows. Fixes M-b. | 2 to 3 | Yes, by one block of modulation. Opt-in by patch version. |
| S-4 Audio-rate parameter jacks | Read the whole modulation buffer for parameters that declare it (cutoff, level, time), not sample 0. Per-parameter flag, so cost is paid only where useful. | 4 to 6 | Yes for those parameters. Opt-in by version. |
| S-5 One-sample feedback inside a macro | A macro marked "tight" runs its inner graph one sample at a time. This is the "per-sample feedback inside a macro" asked for in Job 3. It is the one piece that needs the real-module macro design for that macro, and it is CPU-heavy on the web engine. | 6 to 10 | No (new). |
| S-6 An event signal | A new port kind carrying (sample offset, value) lists beside the buffers; merge by time; fixed-size queues natively; cable type checks in the editors. Then the modules it unlocks: note in / out, chord, arpeggiator, note stack, MIDI CC, event maths, a longer sequencer. | 12 to 20 | No (new). |

S-6 is the largest single item in this audit and the one that most separates a fixed rack from a general system. It should follow macros and panels, not precede them.

### 3.5 Voices

- V-1 Honour the patch's voice settings (count, mono / legato, steal, glide): they are written by the editor and ignored today; live is fixed at 8, renders at 4. Size 2 to 3. Sound-changing for renders (opt-in).
- V-2 A per-module "per voice / shared" switch for the modulators that are always shared (LFO, Random, sample-and-hold, slew, envelope follower, most filters). Size 4 to 6. Old patches keep "shared".
- V-3 More than one voice domain per patch, or voices in …chains: a large engine change (the renderer has exactly two passes: all voices, then all shared). Size 10+. **Not recommended now.**

### 3.6 Data in patches

- D-1 A sample player module reading a **pad's sample by reference** (never audio inside the patch: undo keeps 60 whole copies of the patch). Size 4 to 6. Native has the pad sample store already.
- D-2 Tables: a drawable / loadable table type used by a wavetable oscillator, a lookup shaper and a function generator; the app's wavetable set is the first source. Size 5 to 8.
- D-3 A 16 to 64 step sequencer and a drawable envelope: on the existing signal model 3 to 4; better after events (S-6).
- D-4 An audio input for …waves (a Track In equivalent), so a patch can process a track. Size 2 to 3.

### 3.7 Library and song reach

- L-1 More than one …waves patch per kit (a patch per pad, chosen from a kit-level list). Size 4 to 6; touches kit save / load and the native kit: songs must keep opening.
- L-2 A patch and macro browser with factory content. Size 3 to 5 after 3.2.
- L-3 One clipboard between …waves and …chains. Size 1 after F-4.

### 3.8 Engine health (grows in importance with patch size)

- Per-module CPU figures (today one number per engine) and a CPU view in the editor. Size 2 to 3.
- The per-module NaN scrub and rest in …waves (…chains has it). Size 1 to 2.
- Compile cost: the web compile is quadratic in module count and runs on the audio thread; native restarts the whole patch on a structural edit (…chains can click). Size 3 to 5. Matters once macros make 200-module patches normal.

---

## 4. Suggested order

| Phase | Contents | Days | Result |
|---|---|---|---|
| **A. Foundations** | F-1, F-2, F-5, faults M-c and M-d, S-1 | 8 to 11 | Patches are safe to extend; pitch and clocks behave. |
| **B. Macros** | 3.2, with file save / load | 8 to 12 | Build a thing once, use it many times, edit it in one place. |
| **C. Panels** | 3.3, KN widened to 16 | 8 to 12 | A macro or patch has a face; play it from the dock. |
| **D. One editor, one descriptor** | F-4, F-3, L-3 | 10 to 16 | Every later module and UX change is made once. |
| **E. Timing and modulation** | S-2, S-3, S-4, V-1, V-2 | 14 to 20 | Tighter, more expressive, closer to native. |
| **F. Data** | D-1, D-2, D-4, D-3 | 14 to 21 | Samples, tables, longer sequences in patches. |
| **G. Events** | S-6 and its modules, S-5 | 18 to 30 | Notes and messages as first-class signals. |
| **H. Library** | L-1, L-2, engine health | 10 to 15 | Many patches per kit, a browser, per-module CPU. |

About 90 to 135 working days in all, web and native together. A to C (about 5 weeks) is the point where it stops feeling like a fixed rack. D can be moved ahead of B if the owner prefers less rework over an earlier result; the lead's view is that B before D is right, because macros are the feature and the flatten design touches the editor less than it seems.

**Rules that hold throughout.** Songs keep opening on web and native: every sound-changing item is gated by patch version, and old patches play as they did. Every module still exists on both engines before it ships. Nothing here needs code under a licence the app does not already carry.

---

## 5. Decisions for the owner

1. **Go or no-go on phase A** (it is also stage 2 of the code-quality plan, so it is wanted either way).
2. **Macros: flatten at compile (recommended) or real inner graphs?** The second is only needed for per-sample feedback (S-5), which can come later for marked macros.
3. **One pitch scale (F-5):** keep the shared scale and convert at the …waves edges, migrating old patches? This changes patches that leaned on the fault.
4. **Events (phase G):** wanted at all? It is the most expensive item; chord, arpeggio and note logic can otherwise stay in the tracker.
5. **Panels on the phone:** a panel per patch in the Arrange dock, or only on the …chains / …waves screens?
6. **More than one …waves patch per kit (L-1):** it changes kit files; is it worth doing early?
