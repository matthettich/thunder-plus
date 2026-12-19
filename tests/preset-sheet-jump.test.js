// Preset sheets (owner, 18 Dec: "selecting things within them causes the menu to jump around"; docs/SYNTH-AUDIT-DEC.md 3.1, 3.2).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');

test('a group header tap keeps the NEW header where the old one was (no scrollIntoView on a removed button)', () => {
  assert.match(src, /function pcatToggle\(list, c, gi, flip, render\)\{/);
  assert.doesNotMatch(src, /render\(\); if \(openCat === gi\) c\.scrollIntoView/);
  assert.equal((src.match(/pcatToggle\(list, c, gi, \(\) => \{ openCat = openCat === gi \? -1 : gi; \}, render\)/g) || []).length, 2, 'engine sheet and preset sheet');
});
test('the pad preset sheet opens on the group of the pad\'s preset, that row marked', () => {
  assert.match(src, /const curPre = kind === 'voice' \? preAt\.get\(cur \+ '\|voice'\) : null, curKey = curPre && curPre\.key;/);
  assert.match(src, /el\('div', 'pit' \+ \(curKey != null && e\.key === curKey \? ' cur' : ''\)\)/);
  assert.match(src, /\.pbs \.pit\.cur \.pfav\{color:inherit; background:transparent\}/);
});
