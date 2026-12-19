// COMMAND BAR DIVIDER (5 Dec, owner: "make the line that separates the command bar from the arrange and tracker windows the
// same weight as the other lines"). The small command bar's top line is 1px in var(--line), like .ttabs / .dock / .screen.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const src = H.read('index.html');
test('the small command bar top line is 1px in the skin line colour, as the other dividers', () => {
  assert.match(src, /:root \.tcmd\.cmini, :root\[data-skinbase\] \.tcmd\.cmini:not\(#zz\)\{border-top:1px solid var\(--line\)\}/);
  assert.doesNotMatch(src, /\.tcmd\.cmini[^{\n]*\{border-top:1\.5px/);
  assert.match(src, /\.ttabs\{[^}]*border-bottom:1px solid var\(--line\)/);
  assert.match(src, /\.dock\{[^}]*border-top:1px solid var\(--line\)/);
});
