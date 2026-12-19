// SETTINGS SEARCH (3 Dec, owner; docs/SETTINGS-AUDIT.md A4): the search box at the top of the Settings menu. The pure matching
// (gsHit, gsRows, gsHands) is cut out of the page and run here; the wiring is checked on the source.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i > 0 && j > i, 'found ' + a); return src.slice(i, j); };
const code = [
  cut('const SET_SHEETS = true;', 'const rowKey = r =>'),
  'const rowKey = r => r.l.replace(/\\s+\\d+$/, "");',
  'const sheetOwner = k => Object.keys(SHEETS).find(n => SHEETS[n].groups.some(([, ks]) => Array.isArray(ks) && ks.includes(k)));',
  cut('const tsetLabel0 = l =>', 'function tsetSet('),
  cut('/*GS-BEGIN*/', '/*GS-END*/'),
].join('\n');
const G = (() => { const ctx = {}; vm.createContext(ctx); vm.runInContext(code + '\nthis.G = {gsHit, gsRows, gsHands, MENU_SKIP, SHEETS};', ctx); return ctx.G; })();
// a few rows in the shape projRows() has
const rows = [
  {l:'› SAVE', sec:'Project file', act() {}, info:'Saves the project'},
  {l:'NAME', sec:'Song', show() { return 'x'; }, info:'EDIT renames the song'},
  {l:'LPB', min:1, max:16, get() { return 4; }, info:'Lines per beat. How many rows make a beat'},
  {l:'TEMPO', min:20, max:300, get() { return 120; }, info:'Beats per minute'},
  {l:'PANEL', sec:'Screen', ck:'Show the panel', get() { return 1; }, info:''},
  {l:'BOTTOM', min:0, max:3, get() { return 0; }, info:'What is under the screen'},
  {l:'LOW POWER DISPLAY', sec:'Battery', get() { return 0; }, min:0, max:1, info:'Saves the battery'},
  {l:'KEEP SCREEN ON', sec:'App', get() { return 0; }, min:0, max:1, info:'Keep the screen awake'},
  {l:'RENDER FROM', sec:'Render & export', get() { return 0; }, min:0, max:1, info:'Where a render starts'},
  {l:'MASTER', sec:'Mixer', get() { return 0; }, min:0, max:1, info:'Master level'},
];
const A = x => JSON.parse(JSON.stringify(x));   // (arrays made inside the vm are not this realm's)
const names = f => A(G.gsRows(rows, f).map(([n]) => n));
const labels = f => A(G.gsRows(rows, f).flatMap(([, rs]) => rs.map(r => r.l)));

test('"lines" and "lpb" both find LPB (menu name and tracker name); case is ignored by the caller lowercasing', () => {
  assert.deepEqual(labels('lines'), ['LPB']); assert.deepEqual(labels('lpb'), ['LPB']); assert.deepEqual(labels('how many rows'), ['LPB']);
  assert.deepEqual(names('lines'), ['Song › Song']);
});
test('rows are grouped by the menu and group they live in, in menu order', () => {
  const g = names('screen');
  assert.ok(g.every(n => /^(Song|Editing|Screen|App) › /.test(n)), g.join());
  assert.deepEqual(labels('battery'), ['LOW POWER DISPLAY']); assert.deepEqual(names('battery'), ['App › Battery']);
  assert.deepEqual(names('render'), ['Song › Render & export']);
});
test('MENU_SKIP rows (File commands, KEEP SCREEN ON, MASTER…) never appear, however they match', () => {
  assert.deepEqual(labels('saves the project'), []); assert.deepEqual(labels('keep screen'), []); assert.deepEqual(labels('master'), []);
  for (const k of G.MENU_SKIP) assert.deepEqual(A(G.gsRows([{l:k, sec:'Song', info:'zzz'}], 'zzz')), [], k);
});
test('a row in a sheet is grouped under the sheet and group name (Screen › Panels)', () => {
  const r = [{l:'BOTTOM', sec:'Screen', info:'x'}]; assert.deepEqual(A(G.gsRows(r, 'bottom').map(([n]) => n)), ['Screen › Panels']);
});
test('nothing matches: no groups', () => { assert.deepEqual(A(G.gsRows(rows, 'zzzz')), []); });
test('the hand-written rows are found by label or tooltip: "sample rate" among the Sound labels', () => {
  const items = [{text:'Output', title:'Where everything plays'}, {text:'Sample rate', title:'Device uses the output’s own rate'}, {text:'Buffer', title:'Lowest answers the pads fastest'}, {text:'Keep screen awake while playing', title:''}];
  assert.deepEqual(G.gsHands(items, 'sample rate').map(i => i.text), ['Sample rate']);
  assert.deepEqual(G.gsHands(items, 'pads').map(i => i.text), ['Buffer']);
  assert.deepEqual(G.gsHands(items, 'awake').map(i => i.text), ['Keep screen awake while playing']);
  assert.deepEqual(A(G.gsHands(items, 'qq')), []);
});
test('the sheets and the menu share the matching (setSheet uses gsHit)', () => {
  assert.match(src, /filter\(r => r && gsHit\(r, f\)\)/);
});
test('wiring: box in the header, cleared on open, never focused, Escape clears first, keys stay out of the tracker', () => {
  assert.match(src, /<input type="search" id="gsetQ" placeholder="Search settings…"/);
  assert.match(src, /if \(open\) gsClear\(\);/);
  assert.doesNotMatch(src, /gsetQ'\)\.focus|gsetQ\.focus/);
  assert.match(src, /e\.key === 'Escape' && e\.target === \$\('gsetQ'\) && \$\('gsetQ'\)\.value\)\{ e\.preventDefault\(\); gsClear\(\); return; \}/);
  assert.match(src, /Nothing matches “/);
});
test('names first: help text is searched only when no row name matches', () => {
  const r = [{l:'LPB', sec:'Song', info:'lines per beat'}, {l:'TEXT SIZE', sec:'Screen', info:'more lines on screen'}];
  assert.deepEqual(A(G.gsRows(r, 'lines').flatMap(([, rs]) => rs.map(x => x.l))), ['LPB']);
  assert.deepEqual(A(G.gsRows(r, 'on screen').flatMap(([, rs]) => rs.map(x => x.l))), ['TEXT SIZE']);
  assert.deepEqual(A(G.gsHands([{text:'Sample rate', title:'x'}, {text:'Volume', title:'sample level'}], 'sample').map(i => i.text)), ['Sample rate']);
});
