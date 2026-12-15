// LOOP SELECTION AND A SPARSE TRACK (owner, 14 Dec, Windows desktop, native engine; build 814). A track with a phrase only every 3rd song row played that phrase on EVERY pass of a
// loop selection, because each track searched for ITS OWN next block (settle's loop branch). Under a loop every track follows the same song rows: a row where this track has no block
// is silent for it (it waits, wake() brings it back), and nothing per-track loops on its own. makeSeq from core/seq-core.js (generated from index.html).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), NCOL = vm.runInContext('NCOL', ctx);
const I = n => { const i = vm.runInContext(`FXC.indexOf('${n}')`, ctx); assert.ok(i >= 0, n); return i; };
const LEN = 16;
// blocks: {t, y, rows:{step:[[name, value], ...]}, all:[[name, value]] (on every step), chord:true (four notes), notes:false (no notes)}
function song(blocks, lfo = {}){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: LEN, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo } };
  blocks.forEach((b, i) => { const ph = Array.from({ length: LEN }, () => new Array(RW).fill(-1));
    for (let y = 0; y < LEN; y++){ if (b.notes !== false && b.t < MT){ ph[y][0] = 48; if (b.chord) for (let c = 1; c < NCOL; c++) ph[y][c] = 48 + 3 * c; }
      const cm = (b.all || []).concat((b.rows && b.rows[y]) || []); cm.forEach((c, k) => { ph[y][FX0 + 2 * k] = I(c[0]); ph[y][FX0 + 2 * k + 1] = c[1]; }); }
    S.phrases[i] = ph; S.plen[i] = LEN; S.chains[i] = [[i, 0]]; S.song[b.y][b.t] = i; });
  return S;
}
function play(S, o, steps){
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', Object.assign({ row: 0, sim: true, live: true }, o)), evs = [];
  for (let i = 0; i < (steps || 4000) && sq.alive(); i++) evs.push(...sq.step().evs);
  return JSON.parse(JSON.stringify(evs));
}
const STEP = 0.125;   // 120 BPM, 4 lines a beat
const hits = (evs, t) => [...new Set(evs.filter(e => e.type === 'note' && e.track === t).map(e => Math.round(e.t / STEP)))];   // the steps that sounded (a chord counts once)
const row = (t, n, extra = {}) => Array.from({ length: n }, (_, y) => Object.assign({ t, y }, extra));

const LINE = 0.125, ROWT = LEN * LINE;   // 120 BPM, 4 lines a beat: one row (one 16-line phrase) is 2 s
const rowsOf = (evs, t, y0) => { const m = new Map(); for (const e of evs) if (e.type === 'note' && e.track === t) { const r = Math.floor(e.t / ROWT + 1e-6); m.set(r, (m.get(r) || 0) + 1); } return [...m.keys()].sort((a, b) => a - b); };
// track 0: a block on every row 0..8; track 1: a block on rows 0, 3 and 6 only
const sparse = () => song([...row(0, 9).map(b => b), ...[0, 3, 6].map(y => ({ t: 1, y }))].map((b, i) => b));
test('a loop over rows 0-8: the sparse track sounds only on its own rows 0, 3, 6 of every pass, the full track on every row', () => {
  const evs = play(sparse(), { loop: { y0: 0, y1: 8 } }, 9 * LEN * 3);   // three passes
  assert.deepEqual(rowsOf(evs, 0), Array.from({ length: 27 }, (_, i) => i), 'track 0: every row of every pass');
  const r1 = rowsOf(evs, 1); assert.deepEqual(r1.map(r => r % 9), [0, 3, 6, 0, 3, 6, 0, 3, 6], 'track 1: only where its blocks sit, on each pass: ' + r1.join(','));
});
test('a loop over rows 1-2 that holds none of the sparse track\'s blocks: it stays silent, the full track loops those rows', () => {
  const evs = play(sparse(), { loop: { y0: 1, y1: 2 }, row: 1 }, 2 * LEN * 3);
  assert.equal(rowsOf(evs, 1).length, 0, 'track 1 has nothing on rows 1-2');
  assert.ok(rowsOf(evs, 0).length >= 4, 'track 0 loops rows 1-2');
});
test('a loop over rows 2-4: the sparse track comes in on row 3 and only there', () => {
  const evs = play(sparse(), { loop: { y0: 2, y1: 4 }, row: 2 }, 3 * LEN * 3);
  const r1 = rowsOf(evs, 1); assert.ok(r1.length >= 2, 'it plays'); assert.ok(r1.every(r => r % 3 === 1), 'always the middle row of the 3-row loop (row 3): ' + r1.join(','));
});
test('a loop where no track has a block on its first row still plays (rows nobody has are skipped, the loop does not stall)', () => {
  const S = song([...[2, 3].map(y => ({ t: 0, y }))]);
  const evs = play(S, { loop: { y0: 0, y1: 3 }, row: 2 }, 3 * LEN * 3);
  assert.ok(rowsOf(evs, 0).length >= 4);
});
