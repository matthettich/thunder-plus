// CHIP LABELS (build 853; owner, 17 Dec: label the OPL / OPN / OPM synths so live vs render and where each chip was used are clear).
// Every chip entry in the engine picker reads  <chip> <where used> · <backend> · <live|render>, the same words for the same chip in the Nuked entry,
// the ymfm entry and the CHIP LIVE chip switch; the pad's engine button uses a shorter form with the same chip, backend and live/render tag.
// Labels only: layer type ids and shortcut keys are unchanged. Node only, reads index.html, writes nothing.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');

const between = (a, b) => { const i = src.indexOf(a); assert.ok(i >= 0, a); const j = src.indexOf(b, i); assert.ok(j > i, b); return src.slice(i, j); };
const helpers = between('const CHIP_USE = ', 'const ENGINE_SHORTCUTS = {');
const shortcutsBlk = between('const ENGINE_SHORTCUTS = {', '\n};');
const clChipsBlk = between('const CL_CHIPS = [', ']];') + ']];';
const mk = new Function('YM_TYPES', helpers + '\nconst ENGINE_SHORTCUTS = {' + shortcutsBlk.slice('const ENGINE_SHORTCUTS = {'.length) + '\n};\nconst CL_CHIPS = ' + clChipsBlk.slice('const CL_CHIPS = '.length) + '\nreturn {CHIP_USE, ENGINE_SHORTCUTS, CL_CHIPS, chipUse};');
const { CHIP_USE, ENGINE_SHORTCUTS, CL_CHIPS } = mk(['ymopl', 'ymopll', 'ymopn', 'ymopm']);

const CHIP_KEYS = Object.keys(ENGINE_SHORTCUTS).filter(k => /^LL?:(nk|ym|opl$)/.test(k) || k === 'L:opl');
const WORDS = ['sound card', 'console', 'arcade', 'home computer', 'genesis', 'synth'];

test('the descriptor table: every chip has one, in the short generic words', () => {
  assert.deepEqual(Object.keys(CHIP_USE).sort(), ['OPL', 'OPL2', 'OPL3', 'OPLL', 'OPM', 'OPN', 'OPN2', 'OPN2C', 'OPNA', 'OPNB', 'OPZ']);
  for (const [c, d] of Object.entries(CHIP_USE)) assert.ok(WORDS.some(w => d.includes(w)), c + ': ' + d);
  assert.equal(CHIP_USE.OPN2, 'genesis'); assert.equal(CHIP_USE.OPNB, 'arcade'); assert.equal(CHIP_USE.OPZ, 'synth'); assert.equal(CHIP_USE.OPL3, 'sound card');
});

test('every chip picker entry (Nuked and ymfm, live and rendered) names its backend, live or render, and a descriptor', () => {
  assert.equal(CHIP_KEYS.length, 1 + 6 + 10 + 1, 'FM OPL, 3 Nuked x 2, 10 ymfm chips, the ymfm chip switch');
  for (const k of CHIP_KEYS) {
    const sc = ENGINE_SHORTCUTS[k], n = sc.name;
    assert.ok(n, k + ' has a name');
    assert.match(n, / · (live|render)$/, k + ': ' + n);
    assert.equal(/ · live$/.test(n), !!sc.live, k + ': the tag matches the shortcut being live');
    if (k !== 'LL:ym') assert.ok(WORDS.some(w => n.includes(w)), k + ' has a where-used word: ' + n);
    assert.match(n, k.includes('nk') ? / · Nuked · / : k === 'L:opl' ? / · built-in · / : / · ymfm · /, k + ' keeps the backend: ' + n);
    assert.ok(sc.short && / · (live|render)$/.test(sc.short) && sc.short.length <= 26, k + ' short form for the engine button: ' + sc.short);
    assert.equal(/ · live$/.test(sc.short), /· live$/.test(n));
  }
});

test('old → new: the exact labels', () => {
  const N = k => ENGINE_SHORTCUTS[k].name;
  assert.equal(N('L:nkopl'), 'OPL3 sound card · Nuked · render'); assert.equal(N('LL:nkopl'), 'OPL3 sound card · Nuked · live');
  assert.equal(N('L:nkopn2'), 'OPN2 genesis · Nuked · render'); assert.equal(N('LL:nkopn2'), 'OPN2 genesis · Nuked · live');
  assert.equal(N('L:nkopm'), 'OPM arcade · Nuked · render'); assert.equal(N('LL:nkopm'), 'OPM arcade · Nuked · live');
  assert.equal(N('L:ym-opl'), 'OPL sound card · ymfm · render'); assert.equal(N('L:ym-opll'), 'OPLL console / home computer · ymfm · render');
  assert.equal(N('L:ym-opn'), 'OPN home computer / arcade · ymfm · render'); assert.equal(N('L:ym-opna'), 'OPNA home computer · ymfm · render');
  assert.equal(N('L:ym-opnb'), 'OPNB arcade · ymfm · render'); assert.equal(N('L:ym-opn2'), 'OPN2 genesis · ymfm · render');
  assert.equal(N('L:ym-opm'), 'OPM arcade · ymfm · render'); assert.equal(N('L:ym-opz'), 'OPZ synth · ymfm · render');
  assert.equal(N('LL:ym'), 'Chip switch · any chip · ymfm · live');
});

test('the same chip has the same descriptor in the Nuked entry, the ymfm entry and the CHIP LIVE chip switch', () => {
  for (const [chip, keys] of Object.entries({ OPL3: ['L:nkopl', 'LL:nkopl', 'L:ym-opl3'], OPN2: ['L:nkopn2', 'LL:nkopn2', 'L:ym-opn2'], OPM: ['L:nkopm', 'LL:nkopm', 'L:ym-opm'] }))
    for (const k of keys) assert.ok(ENGINE_SHORTCUTS[k].name.startsWith(chip + ' ' + CHIP_USE[chip] + ' · '), k);
  assert.equal(CL_CHIPS.length, 11);
  for (const [label, , ] of CL_CHIPS) { const chip = label.split(' ')[0]; assert.ok(CHIP_USE[chip] && label.startsWith(chip + ' ' + CHIP_USE[chip] + ' ('), label); }
  assert.deepEqual(CL_CHIPS.map(c => c[0].split(' ')[0]), ['OPL', 'OPL2', 'OPL3', 'OPLL', 'OPN', 'OPNA', 'OPNB', 'OPN2', 'OPN2C', 'OPM', 'OPZ']);
});

test('labels only: shortcut keys and layer types are unchanged, the engine button uses the short form, search sees the words', () => {
  const types = { 'L:nkopl': 'nkopl', 'LL:nkopl': 'nkopl', 'L:nkopn2': 'nkopn2', 'LL:nkopn2': 'nkopn2', 'L:nkopm': 'nkopm', 'LL:nkopm': 'nkopm', 'L:ym-opl': 'ymopl', 'L:ym-opl2': 'ymopl', 'L:ym-opl3': 'ymopl', 'L:ym-opll': 'ymopll',
    'L:ym-opn': 'ymopn', 'L:ym-opna': 'ymopn', 'L:ym-opnb': 'ymopn', 'L:ym-opn2': 'ymopn', 'L:ym-opm': 'ymopm', 'L:ym-opz': 'ymopm', 'LL:ym': 'ymopl' };
  for (const [k, t] of Object.entries(types)) assert.equal(ENGINE_SHORTCUTS[k].type, t, k);
  assert.match(src, /const engineBtnName = k => /); assert.match(src, /b\.textContent = engineBtnName\(engineKeyOf\(V\(\)\)\) \+ ' ▾'/); assert.match(src, /b\.textContent = engineBtnName\(e\[0\]\) \+ ' ▾'; w = Math\.max/);
  assert.match(src, /\(e\[1\] \+ ' ' \+ e\[2\]\)\.toLowerCase\(\)\.includes\(f\)/, 'the picker search matches name + about');
  assert.match(src, /new Option\(n, String\(i\)\)/);
});
