The page's `core/seq-core.js` (generated from index.html) as of build 743 (branch `beta-mod-b3`: MOD build 3, drawn LFO shapes, on top of build 736): the
JS side of the `x-lfo8-*`, `x-lfob2-*` and `x-lfob3-*` cases of `tools/seq-extra.mjs` (ctest `seq_extra`). Those cases need the page's `lfoBpc` (RATE LINES, build 734) and
`lfoVal` / `lfNote` / `lfCmd` (MODE, TRIGGER, PHASE and the LFO commands, build 735) `o.freeBt` (PHASE FREE, build 736) and `lfoDraw` / `lfShape` and the `dr` argument of `lfoVal` (drawn shapes, build 743), which the older beta pin in `tests/web-ref` does not have. Verbatim copy: do
not edit. When the pin in `tests/web-ref` is moved to a beta that has build 735, delete this folder and the `ref: 'lfo'` flags in seq-extra.mjs.
