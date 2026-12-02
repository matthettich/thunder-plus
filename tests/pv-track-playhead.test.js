// PER-TRACK PLAYHEAD IN PATTERN VIEW (12 Nov, owner: "Hop command in pattern view cannot show playhead for that pattern").
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const fn = src.match(/var pvLay = null[^\n]*\nfunction pvPlayMark\(P\)\{[\s\S]*?\n\}\n/); assert.ok(fn, 'pvPlayMark not found');
function rig() {
  const mk = () => { const s = new Set(); return { classList: { add: c => s.add(c), remove: c => s.delete(c), has: c => s.has(c) } }; };
  const lines = Array.from({ length: 3 + 16 }, (_, i) => { const sp = { 0: [mk(), mk()], 1: [mk(), mk()], 2: [mk()] }; return { sp, querySelectorAll: sel => sp[+sel.replace('.pvt', '')] || [] }; });
  const c = { grid: { querySelectorAll: () => lines }, lines }; vm.createContext(c); vm.runInContext(fn[0] + '\nthis.pvPlayMark = pvPlayMark; this.set = l => { pvLay = l; }; this.size = () => pvLit.size;', c); return c;
}
const lit = (c, t, r) => c.lines[3 + r].sp[t].some(e => e.classList.has('pvpl'));
const lay = { top: 0, n: 16, cols: [{ t: 0, ph: 5, len: 16 }, { t: 1, ph: 6, len: 16 }] };
test('a track lights its own row when its column shows the phrase it plays, wherever the cursor is', () => {
  const c = rig(); c.set(lay); c.pvPlayMark([{ phrase: 5, step: 10 }, { phrase: 6, step: 2 }]);
  assert.ok(lit(c, 0, 10) && lit(c, 1, 2)); assert.ok(!lit(c, 0, 2) && !lit(c, 1, 10));
});
test('a track playing another phrase than the one its column shows is not marked; nor is a row outside the view or past the phrase end', () => {
  const c = rig(); c.set({ top: 4, n: 8, cols: [{ t: 0, ph: 5, len: 16 }, { t: 1, ph: 6, len: 6 }] }); c.pvPlayMark([{ phrase: 9, step: 6 }, { phrase: 6, step: 7 }]); assert.equal(c.size(), 0);
  c.pvPlayMark([{ phrase: 5, step: 2 }, null]); assert.equal(c.size(), 0);
});
test('a HOP moves the band with the track; STOP (P null) clears every band; an unchanged step touches nothing', () => {
  const c = rig(); c.set(lay); c.pvPlayMark([{ phrase: 5, step: 3 }]); assert.ok(lit(c, 0, 3));
  c.pvPlayMark([{ phrase: 5, step: 10 }]); assert.ok(!lit(c, 0, 3) && lit(c, 0, 10));
  const before = c.lines[3 + 10].sp[0][0]; let n = 0; const add = before.classList.add; before.classList.add = x => { n++; add(x); }; c.pvPlayMark([{ phrase: 5, step: 10 }]); assert.equal(n, 0);
  c.pvPlayMark(null); assert.ok(!lit(c, 0, 10)); assert.equal(c.size(), 0);
});
test('wiring: spans carry pvtN, draw marks in place after the grid is built (while playing and at the stopped spot), no rebuild or layout read', () => {
  assert.match(src, /const tint = ' pvt' \+ g\.t \+/);
  assert.match(src, /if \(tv === .phrase. && pvActive\(\)\) pvPlayMark\(P\); else if \(pvLit\.size\) pvPlayMark\(null\);/);   // 17 Nov: while playing, and stopped at RESUME spot (P)
  const body = fn[0]; assert.doesNotMatch(body, /innerHTML|offsetWidth|offsetHeight|getBoundingClientRect|clientHeight/);
});
test('look (17 Nov): the skin\'s own ink and screen colour only (Low power stays black and grey), no animation; the cursor cell keeps its colours, ringed', () => {
  const m = src.match(/\.tgrid\.pvon span\.pvpl:not\(\.cur\):not\(\.sel\):not\(#zz\)\{([^}]*)\}/); assert.ok(m);
  assert.match(m[1], /background:var\(--ts-ink\)/); assert.match(m[1], /color:var\(--ts-bg\)/); assert.doesNotMatch(m[1], /animation|transition|#[0-9a-f]{3,6}|blur/i);
  assert.match(src, /span\.pvpl\.cur:not\(#zz\)\{outline:2px solid var\(--ts-bg\)/);
});
test('GHOST (1 Dec): song playing, a track on the shown song row is bright; the same phrase played on another song row is dim (pvgh); stopped or phrase playback stays bright', () => {
  const gh = (c, t, r) => c.lines[3 + r].sp[t].some(e => e.classList.has('pvgh'));
  const c = rig(); c.tp = { on: true }; c.set({ y: 18, song: true, top: 0, n: 16, cols: [{ t: 0, ph: 5, len: 16 }, { t: 1, ph: 21, len: 16 }] });
  c.pvPlayMark([{ row: 18, phrase: 5, step: 4 }, { row: 18, phrase: 21, step: 4 }]); assert.ok(lit(c, 0, 4) && lit(c, 1, 4) && !gh(c, 1, 4));
  c.pvPlayMark([{ row: 19, phrase: 9, step: 0 }, { row: 19, phrase: 21, step: 0 }]);   // the song moved on: track 0 plays another phrase (nothing), track 1 the same phrase on row 19 (dim)
  assert.ok(!lit(c, 0, 0) && !lit(c, 0, 4) && !lit(c, 1, 4)); assert.ok(gh(c, 1, 0) && !lit(c, 1, 0));
  c.pvPlayMark([{ row: 18, phrase: 5, step: 0 }, { row: 18, phrase: 21, step: 0 }]); assert.ok(lit(c, 1, 0) && !gh(c, 1, 0), 'back on the shown row: bright again, the dim mark gone');
  c.tp = { on: false }; c.pvPlayMark([null, { row: 19, phrase: 21, step: 2 }]); assert.ok(lit(c, 1, 2) && !gh(c, 1, 2), 'stopped: the stopped spot stays bright');
  c.tp = { on: true }; c.set({ y: 18, song: false, top: 0, n: 16, cols: [{ t: 1, ph: 21, len: 16 }] }); c.pvPlayMark([null, { row: 0, phrase: 21, step: 3 }]); assert.ok(lit(c, 1, 3), 'phrase playback: bright');
  c.pvPlayMark(null); assert.equal(c.size(), 0);
  assert.match(src, /span\.pvgh:not\(\.pvpl\):not\(\.cur\):not\(\.sel\):not\(#zz\)\{background:color-mix\(in srgb, var\(--ts-ink\) 22%, transparent\)\}/);
});
