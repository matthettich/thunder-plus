// S1 (audit, 28 Dec): A SONG ROW WHOSE TRACKS ALL DIFFER FROM THE ROW BEFORE. Every track ran into an empty cell and waited, and wake() only follows a track that is
// still on, so the row was never played: the song went back to its top, a render ended and a LOOP stopped. Now, when every track waits, the song goes on from the row they
// stopped on. makeSeq from core/seq-core.js (generated from index.html).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), I = n => { const i = vm.runInContext(`FXC.indexOf('${n}')`, ctx); assert.ok(i >= 0, n); return i; };
// blocks: {t, y, len, cmds:[[name, value]]}: a phrase of len steps (4) with a note and the commands on step 0. 120 BPM, 4 lines a beat: 4 steps last 0.5 s
function song(blocks){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  blocks.forEach((b, i) => { const n = b.len || 4, ph = Array.from({ length: n }, () => new Array(RW).fill(-1)); if (b.t < MT) ph[0][0] = 48;
    (b.cmds || []).forEach((c, k) => { ph[0][FX0 + 2 * k] = I(c[0]); ph[0][FX0 + 2 * k + 1] = c[1]; });
    S.phrases[i] = ph; S.plen[i] = n; S.chains[i] = [[i, 0]]; S.song[b.y][b.t] = i; });
  return S;
}
function play(S, o, steps){
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', Object.assign({ row: 0, sim: true }, o)), evs = []; let n = 0;
  for (; n < steps && sq.alive(); n++) evs.push(...sq.step().evs);
  return { n, alive: sq.alive(), end: sq.time, hit: t => JSON.parse(JSON.stringify(evs)).filter(e => e.type === 'note' && e.track === t).map(e => Math.round(e.t * 1000) / 1000) };
}
const B = (t, y, x) => Object.assign({ t, y }, x), LIVE = { live: true }, REND = { once: true };

test('live: row 0 on track 0, row 1 on track 1: both play, and the song wraps to row 0', () => {
  const p = play(song([B(0, 0), B(1, 1)]), LIVE, 24);
  assert.deepEqual(p.hit(0), [0, 1, 2]); assert.deepEqual(p.hit(1), [0.5, 1.5, 2.5]);
});
test('live: a third track that ends in row 0 too, and a relay back to the first track', () => {
  const p = play(song([B(0, 0), B(2, 0), B(1, 1), B(0, 2)]), LIVE, 24);
  assert.deepEqual(p.hit(0), [0, 1, 1.5, 2.5]); assert.deepEqual(p.hit(2), [0, 1.5]); assert.deepEqual(p.hit(1), [0.5, 2]);
});
test('a render plays every row once and ends after the last', () => {
  const p = play(song([B(0, 0), B(2, 0), B(1, 1), B(3, 2)]), REND, 200);
  assert.deepEqual([p.hit(0), p.hit(2), p.hit(1), p.hit(3)], [[0], [0], [0.5], [1]]); assert.equal(p.alive, false); assert.equal(p.n, 12);
});
test('LOOP over both rows goes round and does not stop; over one of them only that row plays', () => {
  for (const o of [{}, LIVE]){
    const p = play(song([B(0, 0), B(1, 1), B(2, 2)]), Object.assign({ loop: { y0: 0, y1: 1 } }, o), 24);
    assert.equal(p.alive, true); assert.deepEqual(p.hit(0), [0, 1, 2]); assert.deepEqual(p.hit(1), [0.5, 1.5, 2.5]); assert.deepEqual(p.hit(2), []);
  }
  const q = play(song([B(0, 0), B(1, 1)]), { live: true, row: 1, loop: { y0: 1, y1: 1 } }, 12); assert.deepEqual(q.hit(0), []); assert.deepEqual(q.hit(1), [0, 0.5, 1]);
});
test('LOOP skips a row nobody has between two relay rows', () => {
  const p = play(song([B(0, 0), B(1, 2)]), { live: true, loop: { y0: 0, y1: 2 } }, 16); assert.deepEqual(p.hit(0), [0, 1]); assert.deepEqual(p.hit(1), [0.5, 1.5]);
});
test('a row lasts as long as its own blocks, and a track with nothing there is silent for it', () => {
  const p = play(song([B(0, 0), B(1, 1, { len: 8 }), B(0, 2)]), LIVE, 20); assert.deepEqual(p.hit(0), [0, 1.5, 2]); assert.deepEqual(p.hit(1), [0.5]);
});
test('an entirely empty row still ends the section: a render stops there, live play goes back to its top', () => {
  const S = song([B(0, 0), B(1, 1), B(2, 3)]);
  const r = play(S, REND, 200); assert.equal(r.n, 8); assert.deepEqual(r.hit(2), []);
  const l = play(S, LIVE, 20); assert.deepEqual(l.hit(0), [0, 1, 2]); assert.deepEqual(l.hit(2), []);
});
test('a track that ran ahead does not play its row again; the row it skipped past still plays for the others', () => {
  // track 0: 8 steps on row 0. track 1: 4 steps on rows 0 and 1, done as track 0 ends. track 2: row 1. track 3: row 2
  const p = play(song([B(0, 0, { len: 8 }), B(1, 0), B(1, 1), B(2, 1), B(3, 2)]), REND, 200);
  assert.deepEqual([p.hit(0), p.hit(1), p.hit(2), p.hit(3)], [[0], [0, 0.5], [1], [1.5]]);
});
test('END on a relay row ends the song; a block on the master column alone is a row of its own', () => {
  const e = play(song([B(0, 0), B(1, 1, { cmds: [['END', 0]] }), B(2, 2)]), LIVE, 100); assert.equal(e.alive, false); assert.deepEqual(e.hit(2), []);
  const m = play(song([B(0, 0), B(MT, 1), B(1, 2)]), REND, 100); assert.deepEqual(m.hit(1), [1]);
});
test('the last song row (FF) relays to nothing: a render ends, live play wraps', () => {
  const S = song([B(0, 254), B(1, 255)]);
  assert.equal(play(S, { once: true, row: 254 }, 100).n, 8); assert.deepEqual(play(S, { live: true, row: 254 }, 16).hit(0), [0, 1]);
});
