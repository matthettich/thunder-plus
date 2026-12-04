The page's `core/seq-core.js` (generated from index.html) as of build 734 (PR "Build 734: MOD 8 LFOs a track, RATE SYNC | LINES", branch
`beta-mod-8lfo`): the JS side of the `x-lfo8-*` cases of `tools/seq-extra.mjs` (ctest `seq_extra`). Those cases need the page's `lfoBpc` (RATE LINES: a
cycle every `ln` lines = `ln / lpb` beats), which the older beta pin in `tests/web-ref` does not have. Verbatim copy: do not edit. When the pin in
`tests/web-ref` is moved to a beta that has build 734, delete this folder and the `ref: 'lfo'` flags in seq-extra.mjs.
