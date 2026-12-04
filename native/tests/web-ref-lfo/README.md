The page's `core/seq-core.js` (generated from index.html) as of build 735 (branch `beta-mod-b2`, "Build 735: MOD MODE, TRIGGER, PHASE, RLF and LD1-LD8"): the
JS side of the `x-lfo8-*` and `x-lfob2-*` cases of `tools/seq-extra.mjs` (ctest `seq_extra`). Those cases need the page's `lfoBpc` (RATE LINES, build 734) and
`lfoVal` / `lfNote` / `lfCmd` (MODE, TRIGGER, PHASE and the LFO commands, build 735), which the older beta pin in `tests/web-ref` does not have. Verbatim copy: do
not edit. When the pin in `tests/web-ref` is moved to a beta that has build 735, delete this folder and the `ref: 'lfo'` flags in seq-extra.mjs.
