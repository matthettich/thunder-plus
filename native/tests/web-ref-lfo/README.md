The page's `core/seq-core.js` (generated from index.html) as of build 736 (branch `beta-mod-free`: MOD PHASE FREE, on top of build 735): the
JS side of the `x-lfo8-*` and `x-lfob2-*` cases of `tools/seq-extra.mjs` (ctest `seq_extra`). Those cases need the page's `lfoBpc` (RATE LINES, build 734) and
`lfoVal` / `lfNote` / `lfCmd` (MODE, TRIGGER, PHASE and the LFO commands, build 735) and `o.freeBt` (PHASE FREE, build 736), which the older beta pin in `tests/web-ref` does not have. Verbatim copy: do
not edit. When the pin in `tests/web-ref` is moved to a beta that has build 735, delete this folder and the `ref: 'lfo'` flags in seq-extra.mjs.
