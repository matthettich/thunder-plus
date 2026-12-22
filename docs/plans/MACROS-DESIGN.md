# Reusable macros for …chains and …waves: design

**Date:** 21 Dec 2026. **Status:** drafted by Opus, reviewed by the lead (Fable) the same day. Design only: nothing here is built, and **building waits for the owner's OK** (owner, 21 Dec: "Wait for my OK").
**Mockups:** https://claude.ai/artifact/VeBR9YyhefEDqTEsNCbtv6 (an instance on the sheet, and a macro opened). Described board by board in `MOCKUPS-2026-12.md`. Owner, 21 Dec, on seeing them: "I like the macros" (building still waits for his OK).

**Lead's review (21 Dec).**
- **Agreed: store the flat copy.** This document overrules the gap audit's 3.2 ("expand in the engine's compile"). The deciding fact is that builds already installed cannot be taught a new module type, while a flat patch plays in all of them and in the native apps unchanged. The audit should be read with this correction; its S-5 note ("needs real nested modules") is corrected by section 7 here.
- **The risk this buys is source / flat drift.** Sections 2.6 and 8.1 answer it (one writer, verify on load, the sound wins). The lead adds one rule: the expander and `verify` are written and reviewed by the lead, with the expansion goldens frozen before any editor work starts, because a wrong `verify` silently detaches people's macros.
- **Two costs to watch, not yet measured on a phone:** song size (undo keeps up to 60 whole copies of a patch: 54 KB of generated modules becomes about 3 MB of undo), and the web compile, which is quadratic and runs on the audio thread. M1 (`batch`, compile fixes) must show numbers on the Fold before M3.
- **Size:** the draft's 18 to 22 days for M1 to M5 replaces the audit's 8 to 12, which left out the editor's real cost.
- **Order:** code-quality Stage 2 first (the patch module without macros), as section 9 says.
**Read against:** `beta` at 1fa63bc and `origin/native` as fetched the same day.
**Builds on:** `docs/audits/2026-12-modular-gap.md` (sections 3.2 to 3.4), `2026-12-modular-inventory.md`, `2026-12-code-quality.md` (B1 to B4, F1), `docs/CHAINS-WAVES-TOUCH-AUDIT.md`.

File shorthand: `cw:` chains/chains-worklet.js, `ww:` waves/waves-worklet.js, `ce:` chains/index.html, `we:` waves/index.html, `ix:` index.html, `core:` core/seq-core.js, `n/` native/core/src/ on `origin/native`. Statements marked **run** were executed in Node on a desktop-class cloud machine against today's worklets, with no wasm effects loaded. Everything else was read, not run.

## 0. The design in one page

A macro is a small patch with a name, chosen jacks and chosen knobs. It is defined once and used many times.

**The main choice: flatten when the patch is edited, and store the flat result in the patch.** The gap audit recommends expanding instances inside each engine's compile step. This document keeps "flatten" and moves it earlier. One pure function on the page expands macros into ordinary modules and cables with prefixed ids. Those go into `modules` and `cables`, exactly where they are today. The definitions and instances (the source) sit beside them in a new key, `macro`.

| Consequence | Expand in the engine's compile (audit 3.2) | Expand on edit, store flat (this document) |
|---|---|---|
| Expander implementations | 3: two worklets and the C++ | 1 |
| Work on the audio thread | Expansion at each compile | None |
| The host's `modules` / `cables` readers, `core:`'s `busPlan`, native `bus_plan` | Each must learn macros | Unchanged: they see ordinary modules |
| An older build opens the song | The macro is an unknown type: silent in the engine (cw:6203), deleted by the editor (ce:3103) | It plays correctly, and each instance looks like a collapsed group |
| Song size | Small | Larger: 200 generated modules and 250 cables are about 54 KB (**run**) |
| New risk | Three expanders drift apart | Source and flat copy disagree. Section 2.6 has the check |

The third and fourth rows decide it. Builds already in the field cannot be fixed, so a new `macro` module type would lose data in them whatever we ship now.

Other choices:
- A macro knob with no cable sets inner parameters directly. A macro knob with a cable uses the existing `scale` module as a helper, so no new module type is needed (3.4).
- The engines need one new message, `batch`: many edits, one compile (3.6).
- Per-sample feedback does **not** need a macro to be a real nested module. A group tag on flat modules is enough (section 7).

---

## 1. Goals and non-goals

### 1.1 What the user can do when it ships

1. In …chains, select a filter, a drive, an LFO and a delay. Long press, **Make macro**.
2. A sheet lists what will show on the outside. Cables that crossed the selection are already jacks. Likely knobs are already ticked. Name it "Dub throw", press **Make**.
3. The four modules become one, wired as before. The song sounds the same.
4. Add a second "Dub throw" from the list on another track and set its knobs differently.
5. Tap **Open** on either one. The bar shows `Patch / Dub throw`. Add a high-pass. Both change. Tap `Patch` to go back.
6. Want one to differ? **Make unique**.
7. **Save to library**, open another song or …waves, and add it from the list.
8. Later: give it a panel, and play that panel from the bottom bar.

### 1.2 Goals

- Reuse with a live link: one definition, every instance follows.
- Works on the folded phone, the unfolded phone and the desktop, in both editors.
- KN1 to KN8 and the sidechain work inside and through a macro.
- Every song opens and plays on web and native, and in builds that never heard of macros.
- A patch with no macros is byte for byte what it is today.

### 1.3 Non-goals for the first version

- Per-instance changes to inner values that are not knobs. Use Make unique.
- Per-macro CPU figures or sleeping.
- A new signal type, new voices, or samples inside macros (gap audit S-6, V and D items).
- Track In, Chain Out and Resample inside a macro. The format allows for the first two; they arrive in stage M8 (3.8).

---

## 2. Data model

### 2.1 Where things live

| Thing | Place | Notes |
|---|---|---|
| Definition in use | `patch.macro.defs[]` | Travels with the patch, so a song never depends on a library |
| Instance | `patch.macro.inst[]` | One per macro on the root sheet |
| Cables touching an instance, as drawn | `patch.macro.cables[]` | All other drawn cables stay in `patch.cables` |
| Expanded modules and cables | `patch.modules`, `patch.cables` | Every generated id contains `/` |
| User library | This device, plus files | A copy. Never read at play time |

`patch` is `S.chainPatch` for …chains (one per song) and `kit.waves` for …waves (one per kit). There is no song-level store: a song holds one …chains patch, so the patch is the song's store. A kit file must work alone, so …waves keeps its own copies.

`custom[]` (paste templates, ce:4901-4967) stays and still pastes. "Turn into a macro" converts one.

### 2.2 The macro section

```json
{
  "format": "chains.patch",
  "version": 1,
  "modules": [ "ordinary modules, then generated ones" ],
  "cables":  [ "ordinary cables, then generated ones" ],
  "macro": {
    "v": 1,
    "xv": 1,
    "defs": [ { "…": "2.3" } ],
    "inst": [
      { "id": "xlx3k2ab9z", "ref": "d1", "pos": [684, 60], "collapsed": false,
        "label": "Throw L", "k": { "k1": 0.35, "k2": 4 }, "kn": { "k1": 3 },
        "byp": 0, "bn": { "c0": 4 } }
    ],
    "cables": [
      { "from": ["m1", "out"], "to": ["xlx3k2ab9z", "in"], "bend": 0 },
      { "from": ["m9", "out"], "to": ["xlx3k2ab9z", "p:k1"], "bend": 0 }
    ]
  }
}
```

Instance fields:

| Field | Meaning |
|---|---|
| `id` | `x` plus the usual `newId` body. Never contains `/` |
| `ref` | The definition's `id` in this patch |
| `k` | Knob values. A missing one uses the definition's default |
| `kn` | Knob driven by a track knob: `k1` follows KN3 (3.5) |
| `byp` | 1 bypasses the macro, when its definition allows it (3.7) |
| `bn` | Tracker `BYP` numbers of inner modules, kept from before capture (3.7) |
| `pos`, `collapsed`, `view`, `label` | As on a module today |

### 2.3 A definition

```json
{
  "id": "d1", "uid": "u-lx3k2ab9z-81", "rev": 7,
  "name": "Dub throw", "color": "#8a73c9", "w": 250, "byp": true, "next": 5,
  "modules": [
    { "id": "c0", "type": "filter", "scope": "mono", "pos": [0, 0],   "params": { "…": 0 } },
    { "id": "c1", "type": "dline",  "scope": "poly", "pos": [330, 0], "params": { "…": 0 } },
    { "id": "c4", "type": "macro",  "ref": "d2",     "pos": [660, 0], "k": { "k1": 0.5 } }
  ],
  "cables": [ { "from": ["c0", "out"], "to": ["c1", "in"], "bend": 0 } ],
  "groups": [], "notes": [], "view": { "x": 0, "y": 0, "zoom": 1, "ui": 2 },
  "ports": {
    "in":  [ { "id": "in",  "n": "In L",  "kind": "audio", "to": [["c0", "in"]] },
             { "id": "inR", "n": "In R",  "kind": "audio", "to": [["c0", "inR"]] },
             { "id": "p1",  "n": "Throw", "kind": "gate",  "to": [["c4", "p2"], ["c0", "p:mix"]] } ],
    "out": [ { "id": "out", "n": "Out L", "kind": "audio", "to": [["c1", "out"]] } ]
  },
  "knobs": [
    { "id": "k1", "n": "Tone", "r": [0, 1, 0.01], "dv": 0.5, "fk": "pct",
      "to": [ { "id": "c0", "p": "cutoff", "lo": 200, "hi": 8000, "c": 2 },
              { "id": "c1", "p": "damp", "lo": 0.6, "hi": 0.1, "c": 1 } ] },
    { "id": "k2", "n": "Mode", "r": [0, 3, 1], "dv": 0, "o": [[0, "LP"], [1, "HP"], [2, "BP"], [3, "Notch"]],
      "to": [ { "id": "c0", "p": "mode", "same": 1 } ] }
  ],
  "panel": null
}
```

Rules:

- **Local ids** are `c0`, `c1` and so on, and `next` counts up. **A local id is never reused.** `chnDiff` compares parameters, text and cables, but not a module's type (ix:24217). Reusing an id for another type would leave the old module running.
- Local ids starting with `_` are reserved for helpers.
- **Ports.** The main stereo pair uses the ids `in`, `inR`, `out` and `outR`, so the editor's naming rule for right-hand twins (`portName`, ce:3149) applies. Other ports are `p1`, `p2`; a right twin is `p1R`. Renaming changes `n`, never `id`.
- An input port may feed several inner jacks, including slider jacks (`p:name`). An output port may list several inner outputs, which add together.
- One inner input jack belongs to at most one port. Otherwise two drawn cables would mean one flat cable.
- **Knobs** reuse the bottom panel's description of a control (`deckDesc`, ce:2737): `r` is min, max and step, `dv` the default, `o` the choices, and `fk` or `ft` the value format. The host can then draw a knob with no editor open.
- **Mapping.** With `x = (v - min) / (max - min)`, a target gets `lo + (hi - lo) * x^c`, rounded to the target's step when that step is 1 or more. `lo` may be above `hi`. `c` runs from 0.1 to 10.
- A target with `same: 1` gets the knob's value untouched, with no arithmetic. This is what "show this control" makes, and it keeps results bit-exact.
- One inner parameter has at most one knob.
- `uid` names the macro across songs and `rev` counts edits. Both are used only by the library (5.8).

### 2.4 Generated modules

An instance `xA` of a definition holding `c0` gives the module `xA/c0`. A nested one gives `xA/c4/c0`.

Why `/`: `#` is taken by …waves state keys (`_key` ww:6013, `split('#')` ww:5960), `.` and `>` by cable keys (`chnDiff` ix:24217, `srResolve` cw:5828), `:` by parameter ports and by the host's node ids (ix:26913), and `|` by group ends (ce:4826). No code in the editors or the page splits a module id on `/`. Two patches that differ only in having `/` in their ids render identically (**run**).

Each instance also gets an entry in `groups[]` with `gen: 1`, the generated ids, `collapsed: true`, the macro's name and colour, and `bounds`, which the older drawing code needs. An older editor then draws the instance as one collapsed block with its crossing cables (`groupCross`, ce:4815). Newer editors skip `gen` groups.

Generated modules carry `collapsed: true` and a position offset from the instance, so a person who expands the group in an older build finds them laid out sensibly.

### 2.5 Nesting, cycles and limits

- A definition may contain instances of others. They live in the definition's `modules` with type `macro`. **That type never appears in `patch.modules`.**
- A definition that contains itself, directly or through others, is refused when it is made. The library greys out the ones that would close a cycle. On load the expander walks the definitions depth-first and gives an instance on a cycle no output.
- An instance whose `ref` is missing stays in the source, draws as an empty box marked "Missing macro", and generates nothing.

| Limit | Value | Why |
|---|---|---|
| Nesting depth | 4 | Id length, and it is enough |
| Generated id length | 47 bytes | Native live edits refuse longer ids (live.h:701-706). An instance id is about 11 characters, so depth 4 with three-digit local ids comes to about 31 |
| Ports per side | 16 | Fits a face on the phone |
| Knobs per macro | 16 | Matches the KN proposal (6.5) |
| Targets per knob | 8 | A drag must fit the native ring of 256 edits (`THUNDER_LIVE_CHAIN_RING`) |
| Modules after expansion | 512, warn at 256 | Native refuses above 1024 (`kMaxModules`, n/waves/waves.h). Memory is reached first on …chains (4.3) |

The editor enforces these with a plain sentence. The expander enforces them again and refuses the edit as a whole, never half of it.

### 2.6 Keeping source and flat copy in step

The source is the truth. The flat part is output. Three rules:

1. **One writer.** Only the patch module writes a module or cable whose id contains `/`.
2. **Both change together.** An edit that changes the source and its flat output is applied in one synchronous call, so an autosave between them cannot happen.
3. **Checked on load.** `verify(doc)` expands the source again and compares the result with the stored flat part.

The comparison covers module ids, types, text, cables, and the parameters the expander wrote. It ignores position, folding, labels and extra parameters that hold their type's default. That tolerance is needed: an editor adds missing parameters just by drawing a module (`buildNode`, ce:3605).

A mismatch means an older build or a hand edit changed the inside. Then:

- **The sound wins.** The affected instance is detached: its generated modules get fresh ordinary ids and stay in a group with the macro's name. A message says: "Dub throw was edited in an older version, so it is now ordinary modules."
- The definition stays, and other instances are untouched.
- The page never re-expands over an outside edit. That would change how a saved song sounds.

`xv` is the expander's version. **Output for a given source never changes within one `xv`.** If the algorithm must change, `xv` goes up and the old function is kept to verify older patches. Goldens hold it (section 10).

### 2.7 Versions and older builds

`version` is written as 1 and never read (code-quality B4). Leave it at 1 for macros: nothing about the flat part is new. Raise it to 2 with the first change an older build would play wrongly. Tight macros are the first candidate (7.6).

`migrate(doc)` runs these steps in order: today's one-off fixes (`st2`, `ti2`, `view.ui`, cable renames), then `macro.v` upgrades, then `verify`.

What an older build does with a patch that has macros:

| Older build | Result |
|---|---|
| Web engine | Plays it. Every type is known. The `macro` key is ignored |
| …chains or …waves editor | Shows each instance as a collapsed group. `normalize` (ce:3087, we:3015) edits the document in place and keeps keys it does not know, so `macro` survives the save |
| User edits inside a group there, then returns | `verify` finds it, and that instance is detached |
| User edits elsewhere | Macros are intact |
| Native app | Plays it: known types, `macro` unread |
| Bottom panel entries for macro knobs | Not drawn: the host skips an entry whose module id is unknown (ix:38488). They are kept |

**What must ship before macros:**

1. The patch module with `pack`, `unpack`, `migrate` and `verify`, used by both editors and the host. It is code-quality Stage 2, item B2.
2. `batch` in both worklets (3.6), in the same build as the first macro.
3. Unknown module types kept as inert placeholders (F1). Stored-flat macros do not depend on this. It should still ship first, because tight macros and every later module type do.

The gap audit and B4 say placeholders must land before macros or older builds will strip them. That holds for a `macro` module type. It cannot protect builds already shipped, which is the reason for storing the flat form.

---

## 3. Engine design, web

### 3.1 The patch module

A new file, `core/patch.js`: pure functions, no DOM and no audio. The page loads it as a script; the editors load it too. Its functions take the module table as an argument, because the page, …chains and …waves each have their own.

| Function | Does |
|---|---|
| `unpack(doc)` | Stored patch to source: ordinary modules plus instances, generated part removed |
| `pack(src)` | Source to stored patch |
| `expand(macro, table)` | The generated modules, cables and groups |
| `fan(src, inst, knob, v)` | The list `[[id, name, value]]` for one knob move |
| `diff(a, b)` | Engine edits from one stored patch to the next. It is today's `chnDiff`, with a type change turned into remove plus add |
| `apply(doc, op)` | One edit. It replaces `patchOp` (ix:21599) and the switch in `wvLiveMod` (ix:21528) |
| `migrate(doc)`, `verify(doc)` | Section 2 |
| `fbFix(cables)` | Moved from ce:4288 |

The worklets do not load it. They receive flat patches, as now.

### 3.2 Expansion, step by step

`expand` runs when a patch is packed. Order matters: the engines break ties in the run order by document order (`Graph.compile`, cw:6133) and add cables in list order, and both can change the last bits of a sum.

1. **Validate.** Resolve references, find cycles, check limits.
2. **Modules.** For each instance in order, for each inner module in order, emit `prefix/local` with the definition's parameters, then the knob-driven ones. A nested instance expands in place.
3. **Labels.** Make inner Send and Receive labels private (3.8).
4. **Inner cables.** Emit each definition's cables with prefixed ends, in the same instance order.
5. **Boundary cables.** Resolve each entry of `macro.cables` through the port maps. One drawn cable becomes one flat cable per pair of source jack and target jack. A nested port resolves recursively.
6. **Helpers.** Modulated knobs (3.4), track knobs (3.5) and bypass (3.7).
7. **Feedback marks.** Run `fbFix` over the whole flat list.
8. **Duplicates.** Drop exact repeats, as `Graph.connect` does (cw:6128).

Generated modules follow all ordinary ones, and generated cables follow all ordinary cables.

### 3.3 Feedback at the boundary

Marks must be worked out on the flat list, not on the drawn sheet. A cable from a macro's output back to its input looks like a loop when the macro is one box. If that input and output do not connect inside, it is not a loop, and marking it would add 128 samples of delay for nothing.

So the editor's loop test (`reaches`, used by `connect` at ce:4309) asks the flat graph. A drawn cable shows the feedback mark if any flat cable it stands for has one. Closing a loop inside a definition may be fine for one instance and a loop for another. Each instance gets its own marks, and the definition's sheet shows those of the instance it was opened from.

### 3.4 Knobs

**No cable on the knob.** `fan` lists every inner parameter it drives and the host sends one `params` message (`setParams`, cw:6265). The engine applies it before one block, so all targets move together. The source, the flat copy and each node's `_sent` record are updated in the same call. Nothing is recompiled.

**A cable on the knob's jack.** Three cases:

1. *One target, `same: 1`, and the knob has the parameter's own full range.* The cable goes straight to `prefix/c0`'s `p:name`. This is identical to patching the inner slider by hand.
2. *A straight mapping (`c` is 1).* For each target the expander adds one `scale` module, `prefix/_k1_0`. The modulating cables go to its `in`, and its `out` goes to the target's `p:name`. The target's own value is set to its minimum.
   - With `x0` the knob's position (0 to 1): `ilo = -x0`, `ihi = 1 - x0`, `clip = 1`.
   - `olo` and `ohi` are `lo` and `hi` as fractions of the target's range.
   - The target then receives the mapped value of `clamp(x0 + modulation, 0, 1)`: the knob is clamped, then mapped, as the user expects. A knob turn updates `ilo` and `ihi`.
3. *A curved mapping.* The same, with an `expr` module holding, for example, `0.02 + 0.4 * clip(a + k1, 0, 1) ^ 2`, where `k1` is `x0`. Turning the knob moves `k1` only, so the text is never recompiled while playing.

`scale` and `expr` exist in both products and natively, and all these values fit their ranges (`ScaleMap` cw:1892, `Expression` cw:1852). A direct cable and the `scale` route gave the same output, sample for sample, on an LFO into a filter frequency (**run**). Other values may differ by float rounding, so the tests allow 1e-6 of the range here.

The base value sits in the helper, not in a separate constant module. In …waves, shared modules run after the voices (gap audit M-b). A shared constant would reach a voice one block late, and the first block of a patch would play at the parameter's minimum.

A slider jack is still read once per block (`_gather`, cw:6329). Macros do not change that, except in tight ones (section 7).

### 3.5 Track knobs KN1 to KN8

Two ways:
- **Inside.** A Knob module in the definition reads the track's KN like any other. All instances on that track follow the same number.
- **Per instance.** "Follow KN" on a macro knob sets `kn: {k1: 3}`. The expander adds one `knob` module (`n` 3, `value` the knob's position, range 0 to 1) into the helpers of 3.4, with `ilo` 0 and `ihi` 1. The `knob` module already falls back to its own value when the song has not set KN3 (cw:1964).

MOD targets, scenes and macros of the tracker need nothing new: they address `kn:<track>:<k>` (ix:25346).

### 3.6 Edits while sounding: `batch`

Each `add`, `remove`, `connect` and `disconnect` compiles the whole graph on the audio thread, in every …chains node, one per track. Measured (**run**; the edit adds a 25-module macro, 57 edits in all):

| Patch size | One by one | Held, one compile |
|---|---|---|
| 50 modules | 3.8 ms | 0.26 ms |
| 200 modules | 12.1 ms | 0.73 ms |

A block is 2.7 ms at 48 kHz. With eight tracks on …chains, one by one is close to 100 ms of stopped audio on that machine, and a phone is slower. So:

- **`{op: 'batch', list: [...]}`** in `handleMessage` (cw:6458 and ww's twin): set `graph.hold`, apply the edits with `_sync` suspended, release, compile once, `_sync` once. `hold` already exists for `loadPatch` (cw:6283).
- The handler runs between blocks, so a batch is heard as one change. Sent as separate messages, edits can straddle a block, and a modulated knob's target could play one block at its minimum.
- **Compile fixes, same stage:** `order.includes` (cw:6145, ww:5901) becomes a set. The duplicate search in `connect` (cw:6128) becomes a key set while `hold` is on.
- **Host:** `thunderChains.mod` and `wvLiveMod` accept `batch`, apply it, save once, and forward one message. On native …waves the page already sends the whole patch with a structural edit (`ncWavesEdit`, ix:21553), so `batch` goes as one structural edit.

**`{op: 'rename', from, to}`** inside a batch moves a module's state to a new id. Make macro turns `m5` into `xA/c0`. Without `rename` the engine would drop that module's state, and a reverb tail would stop. With it, Make macro and Detach are silent on the web. One limit: moving modules to the end of the document can change the order in which several cables are added, so the last bits of a sum may differ.

What a definition edit does to the sound: `diff` compares the two flat patches, so only modules that changed are touched, in every instance. All others keep their state (`_sync`, cw:6268). Adding a module mid-path switches at a block boundary with no fade, as today.

Make unique copies the definition with the same local ids, so the flat patch does not change and nothing is sent.

### 3.7 Bypass

**The macro's own bypass.** A definition with `byp: true` and a main in and out gets two `switch` modules, `_bL` and `_bR`. Input `a` is the macro's output, `b` is whatever feeds its `in` or `inR`, and `pick` is `byp`. `switch` fades over 5 ms and copies `a` exactly when settled (cw:1918). This also gives …waves macros a bypass, which …waves modules lack. The inner modules keep running and hearing their input, so a delay tail is still there on return. Today's module bypass feeds silence instead, so the help text must say so.

**Tracker `BYP` numbers.** Modules without an explicit number take the lowest free one in document order (`_bnMap`, cw:6221). Capture moves modules to the end, which could renumber others and change what a song's `BYP` commands do. So capture writes the current number into `_bn` on every remaining bypassable module and into the instance's `bn` for the captured ones. Later instances get no numbers from the editor. `BYP` for a whole macro is not in the first version.

### 3.8 Send, Receive, sidechain and track modules inside a macro

**Send and Receive.** Two instances holding the same label would hear each other: the engine adds all Sends with one label (`srResolve`, cw:5828; confirmed, **run**). So labels inside a macro are private by default. The expander writes `lab: 0` and the text `xA/a`. A Send or Receive marked `"open": 1` in the definition keeps its label and reaches the patch. The editor calls this "Shared with the patch".

**Sidechain In, Sidechain Comp and every module with a Source.** They work as they are. The host finds Sources by reading `modules` (`sckUses`, ix:24060; `patchScks`), which contains the generated ones. **A captured module's Source is ticked as a knob by default**, because the owner nearly always uses sidechain and each instance usually needs its own.

**Sidechain Out.** Allowed. Two instances on the same Send add together. The engine runs a Sidechain Out in one node only, found through its cables (`_active`, cw:6242), and generated cables count.

**Track In and Chain Out (stage M8).** A channel strip as a macro is worth having. The bus plan needs no change on any of its three implementations (ix:24116, core:139, n/mix/mix.cpp), because it reads the flat patch. The work is elsewhere:
- The track number becomes a per-instance setting, `io: {c0: {track: 5}}`. A new instance takes a free track, as pasting does (`pasteTracks`, ce:4916).
- Editor functions that find track modules by their boxes on screen (`chainTrackLists`, ce:3185) must read the document.
- `unBus` and `ensureChainPair` (ix:27924, ix:27879) write to the patch. They must refuse, or go through the patch module, when the module is generated.

Until M8, Make macro leaves these two outside and turns their cables into ports.

**Resample** stays out. The page writes its Record switch back to Off by module id (`resampleApply`, ix:24303), which would break the one-writer rule.

### 3.9 Voices in …waves

Nothing new is needed. Whether a module runs per voice is decided after expansion, from its type and what feeds it (ww:5904-5907). A macro may hold per-voice and shared modules together. Two things to tell the user:

- The same macro can run per voice in one place and shared in another, as a single module can today. Its face shows a small "8v" badge when any inner module is per voice, with a tip saying which part.
- A shared LFO inside a macro is one LFO for all voices, but separate per instance.

### 3.10 Telemetry and meters

The engine reports flat ids in `mods`, `shows`, `jacks` and `byp` (`telemetry`, cw:6427). The editor maps them:

- **Root sheet:** `xA/...` belongs to instance `xA`. A port's level is that of the inner jack it stands for. A modulated knob shows its live position by inverting its first target's mapping.
- **Open definition:** ids starting with the opened instance's prefix lose it and paint the inner boxes. Other instances are ignored.
- **Bottom panel rail** (`chainOrder`, ix:38375): group by the part before the first `/`, so a macro is one block. Tapping it calls `reveal` with the instance id.

### 3.11 Song sync to the audio-thread core

The core receives the whole `chainPatch` whenever it differs (`coreDiff`, ix:28605), which a knob drag causes. The core uses it only for `busPlan` and `chainsTracks`. Larger patches make that copy larger, and unpacking it costs the audio thread. In M1, send the core only what the plan reads: track modules, Sends and Receives, the ids of the others, and cables. A knob drag then sends nothing. This is useful without macros too.

---

## 4. Engine design, native

### 4.1 What changes: almost nothing

The native engines receive the song the page publishes (`publish`, thunder-core-client.js:323), with the flat patch inside it.

| Part | Change |
|---|---|
| `readPatchDoc` (n/waves/engine.cpp:156), `addNode`, `srResolve`, `compile` (n/waves/graph.h) | None. `/` is an ordinary character in an id |
| `chains_diff` (n/chains/cdiff.cpp) | None. A knob move is a `Params` change. An edited definition is `Structural` |
| `bus_plan` (n/mix/mix.cpp) | None |
| Module tables, goldens for DSP | None: no new types |
| Song check (`songfit.cpp`) | None: every type is known |

This is the main saving over the audit's plan, which lists `readPatchDoc`, `addNode`, the diff and id lengths as work.

### 4.2 Edits while sounding

- **Knob move:** `chain.edit`, with one record per target. At most 8 per move, all or nothing. If the ring is full the call is refused, and the song published after the edit still carries the values.
- **`waves.edit`:** the `params` form already takes a list.
- **Structural edit:** …chains swaps the whole patch and resets its state, with an accepted click. …waves crossfades over 5 ms and restarts held notes (live.h, sections on chain and waves edits). Editing a macro behaves like any structural edit there today. **So "no click where nothing changed" is true on the web and not on native.** Fixing it means keeping modules across a swap by id. That is the gap audit's engine-health item (3.8) and is not part of macros. It becomes more noticeable with them.

### 4.3 Limits and memory

- **Every …chains node holds the whole patch.** Native builds every module's object up front and refuses a plan over budget: 1 GiB per patch, 1.5 GiB per host by default (n/chains/chains.h:55, chost.h). The web makes state only for modules that run. A 66 MB Convolution inside a macro used four times, with eight tracks on …chains, needs about 2.1 GB and is refused: the song then plays with the chains it had before.
- Therefore the editor shows a memory estimate from the published figures (n/chains/cmem.inc) and warns before the limit. The figures need exporting to the web side.
- The real fix is a node that builds only the modules leading to its own Chain Out, as the web's `_active` does. It is a separate item of 2 to 3 days in n/chains/chost.cpp and is **recommended in M5**, because macros make large patches normal.
- …waves: 4096 instances and 4096 weight units (n/waves/waves.h). Sixteen per-voice helpers cost 128 instances at 8 voices, which is fine.

### 4.4 Parity work

Even with no engine change, tests must show that native plays macro patches as the web does. Add macro cases to `native/tools/chains-dump.mjs` and `waves-dump.mjs`, song cases with a bus and a sidechain through macros, and an id-length case at 47 bytes. Tight macros do need native engine work (section 7).

---

## 5. Editor design

### 5.1 How the editor holds a patch

The editor works on the **source**, not the stored form. `unpack` runs on load and `pack` on hand-off (`PatchStore.save`, ce:2875). On the root sheet an instance is an entry in `doc.modules` with type `macro`, in memory only.

Two mechanical changes carry most of the work:

- `MODULES[m.type]` becomes `defOf(m)`, which builds a module description from a macro's ports and knobs. There are 47 uses of `MODULES[` in …chains and 32 in …waves; not all need it.
- About 20 places in …chains send edits to the engine or the host directly (`bridge.*`, `TW.*`). They go through one `commit(change)`: change the source, pack, diff, send one `batch`. A slider drag keeps a fast path through `fan`.

Everything drawn from `ports`, `params` and `ui` then works for a macro: jacks, sliders, summaries, MIDI learn, presets.

### 5.2 Make macro (capture)

Entry points: the context menu, the long-press menu, and the Select mode bar. It works on two or more modules, or one.

The sheet, top to bottom:
1. **Name.**
2. **Jacks.** One row per crossing, with a tick, a name and a handle to reorder.
   - Cables into the same inner jack make one port. An inner output feeding several places makes one port.
   - The first stereo or mono audio pair in becomes `in` / `inR`; the same for out.
   - Names come from the module and port: "Filter In L". Order follows height on the sheet.
   - A cable from outside into an inner slider becomes a knob with that cable on its jack, not a port.
   - A ticked row that carries a cable cannot be unticked, because that would drop the cable.
3. **Knobs.** Ticked in advance: controls already in the bottom panel, controls with a cable from outside, controls with MIDI learn, any Source, and each module's summary controls (`summaryKeys`, ce:2129), up to 8.
4. **Make.**

One undo step. In one batch: rename the modules, move the cables, re-point bottom-panel entries and MIDI-learn maps to the new knobs, pin `BYP` numbers. A bottom-panel control that was not made a knob leaves the panel, and the sheet says so before the user confirms.

Fixes to today's capture that this needs: it drops crossing cables, cable bends, module labels and presets (ce:4901-4913).

### 5.3 How an instance looks

- A square box like any module, with a double top edge in the macro's colour. No rounded corners. Colours come from the skin's variables, and the macro colour is used only as an edge, so it reads on light and dark skins.
- Title: its label, else the macro's name. A small count when used more than once: "x3".
- Title-bar buttons: fold, **Open**, `?`, remove, and `BYP` when allowed. On touch each is at least 36 px, as on modules now.
- Body: ports, then knobs, using the existing slider and select rows (`slider` ce:3251, `choice` ce:3360). With a panel, the body shows the panel (section 6).
- **Compact:** patched ports and up to three knobs. The definition can choose which three.
- **Mini:** title bar and patched jacks.
- Width: `w` in the definition, 150 to 600, default 250 (300 on touch), as `widthOf` allows.

### 5.4 Opening a macro

- **In:** the Open button, or double-click or double-tap on the body. Double-tap on the title bar stays "fold".
- The bar shows a breadcrumb: `Patch / Dub throw / Filter pair`. Each part is a button.
- **Folded phone:** the bar shows only a back arrow and the current name, for example `< Dub throw`. A tap on the name opens the full path as a menu. This uses the one-row bar and costs no height.
- **Back** also answers Esc on the desktop, and the Android back gesture when the host passes it on.
- The root sheet and each definition keep their own position and zoom.
- An open definition has two edge strips: **In** on the left and **Out** on the right, holding its ports. Drag an inner jack to a strip to make a port. This is how ports are added later. On the phone the strips fold to 24 px tabs and open while a cable is armed, using the armed cable that already survives a pan.
- "Show as knob" is in every slider's menu. A driven slider is dimmed, shows its live value and says "Set by Tone". Tapping it opens that knob's mapping: targets, low, high, curve.
- A line under the bar says "Editing Dub throw: 3 places" while more than one instance exists.

### 5.5 Editing one or all

- Edits inside always change the definition, so every instance follows.
- **Make unique** gives this instance its own copy, named "Dub throw 2".
- **Detach** turns an instance back into ordinary modules in a group.
- **Swap** changes an instance to another macro. Cables and knob values are kept where port or knob ids match, then by name. The rest are listed before the change is made.

### 5.6 Undo

Undo stays whole-document snapshots of the source (60 steps, ce:2867), or the song's undo when embedded. The source is smaller than the stored form, so standalone undo costs no more memory. The song's undo holds stored patches; at 54 KB for a heavy patch and 60 steps that is about 3 MB.

Undo never moves the user to another sheet without saying so. If the undone change is on a different sheet, the editor stays and shows "Undone in Dub throw" with a button to go there. If the open definition disappears, the editor returns to the nearest sheet that exists.

The host's `patchKey` compares everything but the view (ix:21489), so a changed macro name counts as an edit. The audio comparison for …waves reads only modules, cables, transport and voice (`wvAudioKey`, ix:21521), so renaming never reloads the sound.

### 5.7 Copy, paste, delete

- Copying an instance copies a link. Pasting in the same patch adds another instance of the same definition.
- Pasting into another patch brings the definition, and any it contains. If that patch has the same `uid` and `rev`, it is reused. With the same `uid` and a different `rev`, the user is asked: use the one here, or keep both.
- …chains and …waves share one clipboard for macros, through the host page. A definition containing types the other editor lacks is refused by name: 25 types exist only in …chains and 10 only in …waves. `vcf` and `vca` have different ports in the two products, so a macro using them gets a warning listing the cables that would drop.
- Deleting an instance leaves the definition. Unused definitions stay under "In this patch" and can be removed there. Deleting a used one offers Detach all, and never deletes silently.

### 5.8 Library

**First version:**
- The module list gets a **Macros** group with two parts: *In this patch* and *Library*.
- Saving to the library stores it on this device under the app's storage prefix. "Export" writes a `.macro.json` file: `{format: 'thunder.macro', v: 1, for: 'chains' | 'waves' | 'both', defs: [...]}` with the macro first and everything it needs after it.
- Import accepts that file, and today's custom-module files as macros with no ports.
- **A library edit never changes a song.** An instance whose library copy has a higher `rev` shows "Update available" in its menu. The user decides.

**Later:** search, tags, factory macros, and the project folder on desktop.

### 5.9 Touch checklist

- Every new target is at least 36 px and works from the long-press menu. Drag is never the only way.
- The Make macro sheet is full height on the folded phone and scrolls with one finger. Reordering has up and down buttons as well as the handle.
- Adding a macro takes the same three taps as adding a module.
- In Play mode, Open is allowed but editing is not. The sheet is then for looking.

---

## 6. Play panels

### 6.1 Data

A panel belongs to a definition (`def.panel`) or to the patch (`doc.panel`, a new top-level key that older builds keep and ignore).

```json
{ "v": 1, "pages": [ { "n": "Main", "rows": 8, "el": [
  { "id": "e1", "k": "rotary", "x": 0, "y": 0, "w": 2, "h": 2, "b": ["k", "k1"] },
  { "id": "e2", "k": "select", "x": 2, "y": 0, "w": 4, "h": 1, "b": ["k", "k2"] },
  { "id": "e3", "k": "meter",  "x": 5, "y": 1, "w": 1, "h": 3, "b": ["out", "c1", "out"] },
  { "id": "e4", "k": "label",  "x": 0, "y": 3, "w": 6, "h": 1, "t": "THROW" } ] } ] }
```

| Binding `b` | Means | Allowed on |
|---|---|---|
| `["k", "k1"]` | This macro's knob | Macro panel |
| `["k", "xA", "k1"]` | An instance's knob | Patch panel |
| `["p", "c0", "cutoff"]` | A module's parameter | Both |
| `["out", "c1", "out"]` | The level at a jack | Both: meter, value, scope |
| `["show", "c3"]` | A module's own display, such as gain reduction | Both |
| `["kn", 3]` | The track's KN3 | Patch panel |

On a macro panel, `["p", ...]` changes the definition, so every instance moves. The panel editor therefore offers "Make it a knob" first, and labels the direct form "Same for all copies".

Elements in the first version: slider, rotary, button (momentary or toggle), select, label, meter, scope, value. There is no rotary in the editor today, so it is new: square-cornered body, a line pointer, relative vertical drag, and the same fine mode as sliders. XY pad, envelope, step grid and keyboard come later.

### 6.2 Grid

**Six columns, square cells, as many rows as needed, in pages.** On the folded phone the patch area is 342 px wide, so a cell is about 54 px: large enough for one control. The smallest slider is 3 by 1, about 160 px, more than twice the 70 px track the touch audit measured in December.

On wider screens the panel keeps its cell size and shows pages side by side. One layout therefore serves the phone and the desktop, with no second one to maintain. The bottom bar is short, so it shows rows from the top and scrolls.

### 6.3 Panel editor

A **Panel** switch in the bar next to Play and Edit. In Edit:
- "Add" lists the macro's knobs not yet placed, then displays, then a label.
- Tap an element to select it, drag to move by whole cells, and use a corner handle or the − and + buttons to resize.
- **Auto panel** places all knobs in order. A new macro with no panel uses this layout, so there is always a face.
- Elements never overlap: a dropped element pushes others down.

### 6.4 Where panels appear

| Place | Shows | Today |
|---|---|---|
| Instance on a sheet | The macro's panel in the box's body | Slider rows |
| …chains and …waves in Play | "Panel" shows the patch panel full screen | The locked sheet |
| Arrange bottom bar and FX bar, …CHAINS section | Panels of macros in the track's chain, then the loose controls | `doc.deck` rows (`deckChains`, ix:38483) |
| The same bar on a …waves track | The …waves patch panel | Nothing |
| Synth page, …waves pad | The …waves patch panel under the pad's settings | Bus, level and similar settings |

`doc.deck` stays and keeps working. "Add to the bottom panel" on a macro knob writes an entry with the instance id and knob id. `dkcSet` (ix:38338) then calls the patch module instead of writing one parameter. The renderer is one shared file used by the page and both editors, so a panel looks the same everywhere.

The bar already picks the controls whose modules lead to the track shown (`chainMods`, ix:38294). An instance counts when any of its generated modules does.

### 6.5 KN knobs, and more than eight

KN stays the song's way to automate a patch, and a panel is the hand's way. "Follow KN" links them, and the element shows a small "KN3" tag. When the song moves KN3, the element shows the moving value. When the user moves it, the knob's own value changes, and the song's KN wins until STOP, as for a Knob module now.

**Proposal: 16 knobs.** New commands `KN9`, then `KNA` to `KNG` for 10 to 16, at the end of `FXC` as that list requires (ix:21810). Places to change:
- the command list, help and picker (ix:21908, 32486, 32504); events (ix:25808); targets (`tgtOk` ix:25346, `tgtEvs` ix:25477, the target list ix:25448); STOP (`CHN_RESET` ix:28180);
- generated `core/seq-core.js`, and `core/core-processor.js:639`;
- node parameters and arrays in both worklets; the `knob` module's `n` range in the worklets and editors;
- native `kKnobs` (n/chains/chains.h:42) and the …waves live side.

An older build drops commands it does not know when it opens a song (ix:24776). A song using KN9 and up would lose those commands there if saved. That is true of every new command.

### 6.6 Read-outs the engine must supply

- **`{op: 'watch', list: [[slot, 'out', id, port], [slot, 'param', id, name], ...]}`**: up to 64 slots. The engine keeps a peak or value per slot and sends one `Float32Array` with the meter message. It costs nothing when the list is empty.
- **…waves live nodes send only a load figure today** (ww:6394). They need `watch`, plus a rule for which node answers: the track in focus and its last-played pad.
- **Scope:** per-sample display data exists only for the Scope module. A scope element binds to a Scope module's `show`. A free-standing one on any jack comes later.
- **Rate:** about 31 times a second while visible, and off when hidden, for battery.
- **Native:** the …chains telemetry frames carry values, displays and jacks for watched nodes, so the shell maps the slots. …waves has no native telemetry yet, so its panels first ship there with controls and no meters.

---

## 7. Per-sample feedback inside a macro

### 7.1 The problem

A feedback cable delays by one block, 128 samples or 2.7 ms at 48 kHz (`fbAdd`, cw:6111). A tuned string, a self-made filter or an FM loop needs one sample. Today that exists only inside modules: `dline`'s own feedback, and `y` in an Expression.

### 7.2 Options

| | A. Tight macro: a tagged group, run sample by sample | B. Run the sub-graph with block size 1 through today's renderer | C. A one-sample feedback pair module |
|---|---|---|---|
| How | The inner modules form one unit in the schedule. The engine loops over samples, and over modules inside | Call the existing `_render` path 128 times | A "Loop in / Loop out" pair |
| Feedback delay | 1 sample | 1 sample | Still 128, unless everything between runs per sample |
| Cost | About 1.5 to 5 times normal for most suitable modules | About 38 times (984 against 26 µs for 12 modules, **run**), because `_gather` clears and sums 128 samples each time | None, but it does not solve the problem |
| Work | Medium | Small, unusable | Becomes A |

### 7.3 What the measurements say

I ran each module type at a block of 128 and at a block of 1 with the same input, default settings, no wasm:

- **Identical output:** most of the JavaScript modules, including `filter`, `onepole`, `allpass`, `dcblock`, `dline`, `expr`, `osc`, `vcf`, `vca`, `xfade`, `switch`, `scale`, `math`, `slew`, `lfo`, `adsr`, `mixer`, and …waves's `vco`, `fm`, `noise` and `string`.
- **Different output:** `pitchfol`, `pitchtrk`, `autotune`, `blipdrum`, `reson`, `flex`, `sgate`, `convolve`, `vowel`, `rotary`, `tides`, `buscomp`, and `additive` in …waves. `glue` and `compressor` differ very slightly.
- **Could not be compared:** `snh`, `random`, `chaos`, `marbles`, `wnoise`, `bbd` and `spring` do not repeat between two equal runs in this test.
- **Not tested:** the 33 track-effect wrappers and the 13 pump modules, because the wasm was not loaded.

Cost of twelve one-pole filters in a loop, one sample at a time, with a one-sample gather: 41 µs per 128 samples (**run**). Single modules went from a few µs to between 5 and 90 µs. A block lasts 2,667 µs. So a tight macro of about ten simple modules is affordable on the web, which is milder than the audit's "CPU-heavy". In …waves the cost is per voice, so times 8.

These are single runs on one machine. A phone needs its own measurement before limits are set.

### 7.4 Which modules may be in a tight macro

An allow list, held as a flag on the module (`tick: true`) and covered by a test at block 1 with several settings, not only the defaults.

- **First list (24):** `onepole`, `allpass`, `dcblock`, `midside`, `dline`, `expr`, `vcf`, `vca`, `mixer`, `xfade`, `switch`, `scale`, `math`, `rect`, `atten`, `const`, `knob`, `slew`, `compare`, `logic`, `osc`, `lfo`, `adsr`, `filter`; and in …waves `vco`, `fm` and `noise`.
- **Never:** wasm wrappers and pump modules (a call into wasm per sample, and libraries built around blocks), FFT modules (`spectral`, `stretch`, `convolve`, `morph`, `vocoder`), pitch trackers, displays, Send, Receive and track modules.

The editor greys out disallowed modules inside a tight macro and names the ones in the way when the user turns Tight on.

### 7.5 How it fits the flat design

The audit says this needs the real-module macro design. It does not. The engine needs to know which modules run together, not what a macro is.

- **Tag.** With `def.tight: 1`, the expander writes `tg: "xA"` on each generated module. A tight macro inside another takes the outer one's tag, so there is one loop.
- **Compile.** Contract each tag to a single node before the sort. Inside it, sort again, leaving out cables marked fb. Those become one-sample cables.
- **Run.** Gather the group's outside inputs for the whole block. Then for each sample, for each inner module in order: add up one sample per input, compute its parameters, and call `process` with a block of 1. Copy the result into the module's 128-sample output so that outside modules and meters read it as usual.
- **Feedback inside** reads the source's previous sample. For sample 0 that is the last sample of the previous block. The level guard in `fbAdd` applies per sample.
- **Parameter jacks** are read every sample inside a tight macro. That is a useful side effect: audio-rate modulation of a cutoff.
- **Loops through the outside.** Group to outside module and back to the group is a cycle once contracted, though the flat graph may have none. `fbFix` must run on the contracted graph, so such a cable gets the 128-sample delay. The editor says "This loop leaves the tight macro, so it is one block late".
- **Safety.** In …chains the NaN guard works on the group: one bad module resets the group. …waves has no per-module guard today (gap audit 3.8) and must get one first. A one-sample loop can blow up within a block.
- **Bypass and helpers.** `_bL` and `_bR` stay outside the group. Knob helpers go inside.

**Native.** `PatchImpl::compile` gets the same contraction. `Module::run` accepts any block up to 128 (n/modfx/modfx.h), and `IO` holds pointers, so the loop can move the pointers by a sample and copy nothing. Each module costs a virtual call per sample. The gather for a group is new code and audio-thread work for the lead. Goldens come from the web engine, as for everything else.

### 7.6 Recommendation

Build option A last, as its own stage. Until then point users at `expr` and `dline`, which already loop at one sample.

An older build plays a tight macro as an ordinary one with 128-sample feedback. The song opens, but that macro sounds different. This is the first change that should raise the patch `version` to 2, with a message in builds that read it.

Staged path: (1) the block-1 test and the flag; (2) the web engine, …chains then …waves; (3) native; (4) the editor switch, shown only when both engines have it.

---

## 8. Risks and decisions

### 8.1 Risks

| Risk | Answer |
|---|---|
| Source and flat copy drift through a code path nobody remembered | One writer. A test build asserts on any other write to an id with `/`. `verify` on load. The sound always wins |
| The expander changes and old songs look "edited" | `xv`, frozen goldens, old versions kept |
| Large patches: memory in native nodes, compile time on phones | Memory estimate, node pruning in M5, `batch` in M1, limits |
| The editor exists twice (88% the same) | New editor code goes into one shared file, `chains/macro-ui.js`, loaded by both. Only the `defOf` and `commit` changes are made twice |
| Native clicks on every structural edit | Known and documented. Separate engine item |
| The user edits a macro and forgets it is used elsewhere | "Editing Dub throw: 3 places", and Make unique one tap away |

### 8.2 Decisions for the owner

1. **Store the expanded copy in the patch?** Songs with macros get larger, and in return they play in every older version. *Recommended: yes.*
2. **If an older version changed the inside of a macro, turn it into ordinary modules?** The other choice is to restore the macro and lose that change. *Recommended: ordinary modules, so the sound is kept.*
3. **Library updates:** should a song's macros follow the library by themselves? *Recommended: no. Show "Update available" and let you choose.*
4. **Send and Receive labels inside a macro:** private to each copy unless you mark them shared? *Recommended: yes.*
5. **Sixteen track knobs instead of eight?** It adds eight tracker commands. *Recommended: yes, with the panels.*
6. **One six-column panel layout for phone and desktop?** The other choice is a separate layout for each. *Recommended: one layout.*
7. **Track In and Chain Out inside macros (whole channel strips):** in the first version or later? *Recommended: later (M8). It is about two extra days and is not needed to prove the rest.*
8. **Per-sample feedback:** build it after panels, or skip it for now? *Recommended: after panels.*

---

## 9. Build plan

> **Status, 22 Dec 2026: M1 is built on the web (build after 868).** What differs from the text above, which was written before builds 859 to 868:
> - There is no `core/patch.js`. Build 863 put the shared patch functions in `index.html` between `===PATCH CORE START===` and `END` (`patchApply`, `srEdges`, …). M1 added `rename` and `batch` to `patchApply`, plus `patchBatch` and `corePatch`, in that block. M2's `expand`, `pack` and the rest belong there too.
> - `batch` and `rename` are in both worklets (`ChainsEngine.batch` / `rename`, `WavesEngine.batch` / `rename`, `Graph.rename`). A rename keeps the module's place in the patch, so run order and cable order do not change at all and the sound is bit-identical; the limit in 3.6 about the last bits of a sum applies only if M2's `diff` moves modules, not to `rename` itself.
> - A batch runs only patch edits (`add remove connect disconnect param params text rename`). A bad entry is skipped and the rest apply; the first error is thrown after the single compile.
> - The core gets `corePatch(S.chainPatch)` (3.11). `core/seq-core.js` did not change, so `CORE_REV` did not either, and a cached older core reads the smaller patch correctly.
> - Measured again (Node, shared machine, median of 15, 57 edits): into 50 modules 4 to 6 ms one by one, 0.11 to 0.15 ms as a batch; into 200 modules 13 to 18 ms one by one, 0.3 ms as a batch.
> - **Native half of M1 is not built.** `waves.edit` refuses `batch` and `rename` (`E_ARG`) until `LiveHost::wavesEdit` and `kitWithWavesEdit` know them. Until then a macro knob move must go as `params`, never as a batch.

> **Status, 22 Dec 2026: M2 (the expander) is built on the web. No UI.** The owner said go on macros on 22 Dec with the recommended answers of 8.2. The code is `core/patch-macro.js` (global `ThunderMacro`), the tests `tests/macros-m2-expand.test.js` (10 A), `-roundtrip` (10 B, verify, detach, knob, diff) and `-old-builds` (10 C). Where the build differs from the text above, **the build is what holds**; each point was the safer reading:
> - **Where the code lives.** Not in `index.html`'s PATCH CORE block, as the M1 note said: the two editors are separate pages and cannot call the app page's functions, and a copy per page would be three expanders again. It is one plain script, `core/patch-macro.js`, loaded by `index.html`, `chains/index.html` and `waves/index.html` with the same `?v=`, precached in `sw.js`. The worklets and `core/seq-core.js` do not load it. `core/` is already bundled whole by the desktop, Android and Electron builds.
> - **`expand` takes no module table (3.1, 2.3).** It is a pure function of the source. The app page has no …chains module table, and a table is not stable: a slider whose range changes in a later build would change the expansion and make every saved macro look edited. So a knob target carries what the mapping needs of its slider: `"t": [min, max, step]`, written by the editor when the mapping is made (M3 / M4). A target without `t` still gets its plain value; it cannot be modulated (reported as `range`).
> - **`verify` without a table (2.6).** "Extra parameters that hold their type's default" needs the table. The app page has none for …chains, so there an instance with extra values is `unsure`: it is **not** detached and nothing is changed. Rule for M3: nothing is ever expanded again without a table (`pack` runs only in the editors), and the editor runs `migrate(doc, MODULES)` when it opens a patch, before its first `pack`.
> - **What `verify` compares.** Per instance: the generated ids as a set, type, text, every parameter the expander wrote, and the cables touching the instance as a set. Not order, position, folding, groups, or feedback marks. Three cases the text did not have:
>   - *A drawn cable with no trace in the flat copy* was pulled out in an older build, or went with an ordinary module deleted there (test C3 would otherwise detach the macro). It leaves the source (`macro.cables`); nobody is detached. If it carried a knob's modulation the helpers no longer match and the instance is detached as usual.
>   - *A cable gone between two instances*: one instance is detached, not both (the one edited anyway, else the one the cable came out of), then everything is verified again; the neighbour goes only if it still does not add up.
>   - *Generated modules that belong to no instance* (the source lost it) become ordinary modules.
> - **Detach changes only ids** (`xA/c0` becomes `xA_c0`). Order is left as stored, because BYP numbers depend on it. `pack` later puts ordinary modules first; when they were not first, it writes their BYP numbers down (`_bn`) before moving them, and for that it needs the table (refused without).
> - **Feedback marks (3.2 step 7) are state of the flat list, not output of the expander.** `pack(src, prev)` carries a generated cable's mark over from `prev`, then runs the editors' `fbFix`. That function is not its own fixed point (a mark set early can lose its loop to one set later, and the next load takes it off: test "feedback marks"), so `pack` runs it until nothing moves; otherwise every older editor would change a mark just by opening the patch. `verify` does not compare marks. `fbFix` is copied into the file and held to both editors' answers; the editors keep theirs until M3.
> - **Refusals (2.5, test A5).** `pack` refuses whole on a cycle, a missing definition, nesting over 4, an id over 47 bytes, over 512 modules, and the limits on ports, knobs and targets. On **load** nothing is refused: an instance that cannot be expanded gives no modules (the whole instance, not only its nested part), and `verify` then detaches whatever flat modules it had. `pack(..., {lenient: true})` does the same for the editor, so a patch holding a "Missing macro" can still be edited.
> - **A later build's macros.** `macro.v` or `macro.xv` above this build's: the patch plays from its flat copy and is never verified, detached or packed here (`status` is `newer`, `pack` refuses with `xv`). This is the room tight macros (7.5) need: `def.tight` is kept in the source and ignored by `xv` 1, and the build that writes `tg` raises `xv`. Helper ids start with `_` (`_k1_0` a knob's helper per target, `_k1_n` the Knob module of Follow KN, `_bL` / `_bR`).
> - **Private labels (3.8).** A lettered label becomes the text `xA/a`; a typed label becomes `xA/~text`, so a typed "a" and the letter A stay apart; an empty one stays empty. Instance and local ids must differ in more than case, because labels are not case sensitive.
> - **Bypass in …waves (3.7) is wrong as written for one case.** With a shared (mono) module inside and a per-voice input, the Switch runs per voice and gets the shared module's sound a block late and split between the voices: a macro that is merely *able* to bypass then already sounds different (run; test A2 uses a per-voice inside in …waves, which is exact). **M4 must not offer Bypass on a …waves macro unless its inside is per voice or its input is shared**, or …waves needs a shared Switch first. …chains is exact.
> - **`diff`** is `ThunderMacro.diff`, the same list as the page's `chnDiff` whenever no type changes (held by a test). `chnDiff` itself is unchanged and still drives the engines. `apply` stays `patchApply` in the page. `migrate` here is the macro part only (`macro.v` upgrades, of which there are none, then `verify` and detach); the one-off fixes stay in the editors' `normalize`.
> - **`fan`** is the difference between two expansions, so it cannot disagree with `pack`. `knob(doc, inst, k, v)` and `bypass(doc, inst, on)` change source and flat copy in one call and return the list for one `params` edit.
> - **2.7 is out of date on one point:** `version` has been 2 since build 861 (placeholders). Macros do not raise it.
> - **Kept through the page:** a song (`normSong`, save, undo), a kit's …waves patch (`kitFromJSON`) and a patch file (`importChainsFile`) pass through `macroLoad`, which runs `migrate` and shows the sentence of 2.6. Both editors keep `macro` through open, edit, undo and save untouched (tested), so until M3 this build behaves toward macros exactly like an older one.
> - **Build 857 fixture:** recorded answers of the real 857 code taken from git (`tests/fixtures/make-macros-857.js`, commit 9d823b5d), not the 1.4 MB of worklets. Its worklets play all 33 frozen patches bit for bit like today's.
> - **Native (read with `git grep` on `origin/native`, not run):** the engines read a patch's `modules` and `cables` by name (`chains/cdiff.cpp`, `chost.cpp`, `mix/mix.cpp`, `waves/engine.cpp:160`); nothing reads `macro` or `groups`, and no id is split on `/`. The song is saved by the page, so `macro` is kept. Ids live in `char id[48]` (`chost.h`, `live_host.h`), which is the 47-byte limit `pack` enforces.

> **Status, 22 Dec 2026: M3, first part, is built for …chains, behind a setting that is off by default.** Not built yet: …waves, copy and paste between songs, the library and files, updates, the mapping box (low, high, curve), Follow KN, Bypass, Swap, panels. The code is `chains/macro-ui.js` (`ThunderMacroUI.make(ed)`; `ed` holds every seam an editor fills in), the tests `tests/macros-m3a.test.js` (the real editor, host and engine) and `tests/macros-m3a-browser.test.js` (Chrome, opt-in). Where it differs from the text above, **the build is what holds**:
> - **`MODULES[…]` did not become `defOf(m)` (5.1).** An instance in memory has the type `macro:<definition id>`, and its description is registered in `MODULES` under that type, so the code that looks up a type needs no change. The type is never stored.
> - **One `doc` object.** Opening a macro swaps `modules`, `cables`, `groups`, `notes` and `view` for the definition's. The strips are the pseudo ends `@in` and `@out` in `doc.cables`, turned into the ports' `to` lists when the source is read. Bends on a cable to a strip are not kept.
> - **Undo keeps the stored patch**, not the source (5.6): it is exact, feedback marks included, and it is what the song's undo keeps.
> - **The host.** `thunderChains.mod(op, after)`: `after` is the whole patch after the edit, taken in the same call, so source and flat copy are never saved apart. `thunderChains.params(list, macro)` is new: one `params` message to each engine. `param()` on an instance's id moves its knob (the bottom panel).
> - **The setting** shows Make macro only. A patch that already has macros is always drawn as macros: drawing its flat copy would invite edits that detach it.
> - **Knobs here drive one control over its full range (`same`)**, so the slider's jack on the box works: it is case 1 of 3.4. Capture needs that for a cable that already went into an inner slider.
> - **A Send whose Receive stays outside** (or the other way round) is captured as shared with the patch, because a private label would silence it. Inside another macro, parting a pair is refused.
> - **BYP numbers** are written down whenever modules change their place, and whenever an edit would move one.
> - **MIDI maps** live on the device, so Undo cannot take them back: a moved map remembers where it was and uses the place that exists.
> - **Detach** opens every level inside: a macro nested in the detached one becomes ordinary modules too.

> **Status, 22 Dec 2026: M3, second part, is built for …waves**, with the same file and one switch for both editors (still off by default). Tests: `tests/macros-m3b.test.js` and `tests/macros-m3b-browser.test.js`. Where it differs from the text above, **the build is what holds**:
> - **Notes In and Out stay outside a …waves macro.** Notes In is where the pad's note arrives; outside, its Pitch and Gate become jacks, so a Sequencer can play the same macro. Out's Bus is what a pad picks to play, so it belongs to the patch: two copies would add on one bus.
> - **The badge says `poly`, not `8v` (3.9):** the number of voices differs between the editor, a live pad and a render. Its tip names what runs per voice and what is shared; the line at the bottom of the box says how many.
> - **The flat lists keep their order in …waves** (`keepOrder`, `packDoc` in `chains/macro-ui.js`). `pack` puts generated modules last. A pad's render starts its fixed random sequence anew each time and the modules draw from it in patch order, so a macro holding a Noise rendered other noise than before. …chains cannot do the same: its BYP numbers follow the order `pack` gives.
> - **No BYP numbers are written in …waves:** its modules have no bypass.
> - **Two engines get each edit:** the editor's own and the pads' live nodes (`thunderWaves.mod`). A knob is one `params` a frame. The kit gets source and flat copy together, in the usual hand-off (`thunderWaves.save`), so the host needed no change.

Days are working days for the lead plus agents, for web and native, with tests. They are estimates from reading the code. Each stage can ship alone.

**First, from the code-quality plan:** the Stage 1 test helper for the files touched, and Stage 2 items B4 and B2 (3 to 5 days, already counted there). B2 delivers `core/patch.js` without macros. F4 (the patch's tempo overriding the song's) is already approved and independent. Stage 4 (one descriptor, one editor) is not needed first.

| Stage | Contents | Tested by | Days |
|---|---|---|---|
| **M1. Engine edits** | `batch`, `rename`, compile fixes, the smaller patch for the core (3.6, 3.11). No visible change except smoother edits | Batch equals one by one; state kept; timing; native `waves.edit` with a batch | 2 |
| **M2. The expander** | `expand`, `pack`, `unpack`, `verify`, `fan`, `diff` with macros. No UI | Section 10 A to C | 3 |
| **M3. Macros in the editors** | Make macro, instance box, Open, breadcrumb, ports, knobs, Make unique, Detach, copy and paste, undo. Both editors | Section 10 D, touch at three sizes, the owner's punch list | 7 to 9 |
| **M4. Library and mapping** | File export and import, device library, updates, sharing between …chains and …waves, modulated knobs, Follow KN, bypass | Section 10 B, D | 3 to 4 |
| **M5. Native proof** | Goldens, song cases, limits, memory estimate, node pruning in the …chains host | Section 10 E | 3 to 4 |
| **M6. Panels** | Data, renderer, auto panel, panel editor, bottom bar and Synth page, `watch` | Section 10 F | 7 to 10 |
| **M7. KN 9 to 16** | 6.5 | Song round trip, STOP reset, native events | 2 to 3 |
| **M8. Track modules inside macros** | 3.8 | Bus plan on page, core and native against the hand-built patch | 2 |
| **M9. Tight macros** | Section 7; …waves NaN guard first | Section 10 G | 6 to 9 |

M1 to M5: 18 to 22 days. The gap audit gives 8 to 12 for macros after F-1 and F-2. Its figure does not include modulated knobs, node pruning or a memory check, and I think it is low for the editor. All stages: 35 to 46 days.

**Release rule.** M3 stays behind a setting until M5 is done, so the owner does not build songs on something native has not been shown to play. `beta` may carry it earlier, because the flat copy keeps those songs playable.

**Who.** The lead: M1, the M2 expander, M5 pruning, M9. Agents with review: M3, M4, M6, M7, M8.

---

## 10. Test plan

Tests call functions and compare results. None pins source text (code-quality T1).

**A. Expansion**
1. For about 12 definitions, `expand` equals a hand-written flat patch exactly, as data.
2. Both engines render that flat patch and the packed one **bit for bit** the same: plain, stereo, nested to depth 4, a fan-out port, a summing port, feedback inside, feedback across the boundary, Send and Receive.
3. A modulated knob equals a direct cable exactly in case 1 of 3.4, and within 1e-6 of the range in cases 2 and 3.
4. Two instances with the same inner label do not hear each other. With `open`, they do.
5. Cycles, missing references, over-long ids and over-limit patches are refused whole, and the patch is unchanged.
6. Frozen goldens for `xv` 1.

**B. Round trip**
1. `pack(unpack(d))` equals `d` for every patch in the test songs and for random macro patches.
2. A patch without macros goes through load, edit and save with no new key.
3. Export, import into a new song, render: the same samples.
4. `verify` accepts a packed patch after a default parameter is added to a module type.

**C. Older builds**
1. Run the **real build 857** worklets and `normalize` (kept as a fixture) on macro patches. The sound is the same as in the new build, and `macro` survives open and save.
2. In that fixture, change a value inside a group, save, and open in the new build. That instance is detached, the sound keeps the change, and the others are still linked.
3. The same with an ordinary module added or removed: all macros stay.
4. The 857 host's bottom panel ignores knob entries and keeps them.

**D. Editing while sounding (web)**
1. `batch` equals the same edits one by one, in graph and in samples after the edit.
2. Make macro on a ringing reverb: output equals the untouched patch, within float rounding where three or more cables add. The same for Detach and Make unique.
3. Editing one module in a definition leaves the state objects of all other modules in place, in every instance.
4. A knob with 8 targets moves all of them in the same block.
5. A song with `BYP` commands bypasses the same modules before and after Make macro.
6. Undo and redo across sheets return the exact previous source.
7. Time for a 25-module insert into 200 modules, with a ceiling loose enough for CI.

**E. Native parity**
1. Web and native render the macro cases to the existing tolerance for each module type.
2. `bus_plan` on native and `busPlan` on the page and in the core agree for buses and sends that pass through macros.
3. A knob move during play is classed `Params` by `chains_diff`, and fits the ring at the maximum of 8 targets.
4. An id of 47 bytes edits live. One of 48 is never produced.
5. A song over the memory budget reports it. Node pruning leaves samples unchanged.
6. No allocation on the audio thread with the new cases in the existing harness.

**F. Panels**
1. A panel round-trips, and a binding to a deleted module shows as empty and does not throw.
2. Auto layout never overlaps for 1 to 16 knobs.
3. A panel control, the bottom bar and the instance's own slider always show one value.
4. `watch` sends nothing when hidden and makes no garbage per block.
5. Screens at 342, 805 and 1440 px in a light and a dark skin.

**G. Tight macros**
1. Every allowed module gives the same output at block 1 and 128, over several settings.
2. A one-pole filter built from `math` and a one-sample loop matches the formula.
3. A loop with gain above 1 stays bounded, and a NaN resets only its group.
4. A loop through an outside module is marked and late by one block.
5. Native against web goldens, and time per block on the owner's phone.

**For the owner's punch list, when M3 lands:** make a macro on the folded phone; use it on two tracks; edit it while the song plays; open the song on the native app; save a macro and add it to another song. Each needs a stated pass result.

---

## 11. Where this differs from the audits

| Audit statement | What I found |
|---|---|
| Expand "beside `srResolve` before the sort" in the engine (gap audit 3.2) | It works, but costs three expanders, audio-thread work, and changes to about ten page functions, the core's bus plan and native. Expanding on edit avoids all of that |
| Placeholders must land before macros, or older builds strip them (B4) | True for a new module type, and not fixable for shipped builds. Stored-flat macros avoid it. Placeholders are still wanted |
| One-sample feedback "needs the real-module macro design" (S-5) | A tag on flat modules is enough, because the engine only needs to know which modules run together |
| About ten page functions walk the patch | The audio-thread core has its own generated copy of `busPlan` and `srEdges` (core:124-197), so there is one more consumer than the page list shows |

## 12. Not checked

- No listening. No measurement on a phone. All timings are single runs in Node.
- The block-1 comparison used default settings and constant parameters.
- The older-build claims are read from today's `normalize`, engine and host code. Tests C1 to C4 must prove them on the real older build before M3 ships.
- Native behaviour was read, not run.
