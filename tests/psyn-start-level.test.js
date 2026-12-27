// A pad's first pick of a …pump synth starts 6 dB above the other engines' -6 dB (they render 8-11 dB quieter).
// GLOSS does not: it renders as loud as the other engines, and the +6 made its previews 6 dB louder than everything (owner, 27 Dec).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), H = require('./helpers');

test('source: setEngine starts a pump synth at ENGINE_LEVEL + 6 (not GLOSS), every other engine at ENGINE_LEVEL, on a first pick only', () => {
  assert.match(H.read('index.html'), /if \(engFirst\)\{ if \(!was\) v\.levelL = v\.level \|\| 0; v\.level = ENGINE_LEVEL \+ \(typeof PsynCore !== 'undefined' && PsynCore\.isKind\(x\) && x !== 'pgloss' && x !== 'pglossl' \? 6 : 0\); \}/);
});
