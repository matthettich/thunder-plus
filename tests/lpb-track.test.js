// S6 (audit, 28 Dec): LPB IN A TRACK COLUMN. The command changed the lines per beat in the middle of the step, so the tracks after it already sized that row with the new value and
// those before it with the old one: they ran apart until the song wrapped. It counts from the end of the step for every track, as TPO does. makeSeq from core/seq-core.js (generated).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), LPB = vm.runInContext(`FXC.indexOf('LPB')`, ctx);
// tracks 0-3 (and the master column) with one 8-step phrase each, a note on every step; at: {track: [step, value]} the LPB commands. 120 BPM, LPB 4: a line is 0.125 s, LPB 8: 0.0625 s
function times(at){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 8, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  [0, 1, 2, 3, MT].forEach((t, i) => { const ph = Array.from({ length: 8 }, () => { const r = new Array(RW).fill(-1); if (t < MT) r[0] = 48; return r; });
    for (const [y, v] of at[t] || []){ ph[y][FX0] = LPB; ph[y][FX0 + 1] = v; } S.phrases[i] = ph; S.plen[i] = 8; S.chains[i] = [[i, 0]]; S.song[0][t] = i; });
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', { row: 0, sim: true, once: true }), out = [[], [], [], []];
  while (sq.alive()) for (const e of sq.step().evs) if (e.type === 'note') out[e.track].push(Math.round(e.t * 1e5) / 1e5);
  return out;
}
const WANT = [0, 0.125, 0.25, 0.375, 0.4375, 0.5, 0.5625, 0.625];   // LPB 08 on step 2: that step keeps its length, the ones after it are half
for (const t of [0, 1, 3, MT]) test('LPB 08 on step 2 of ' + (t === MT ? 'the master column' : 'track ' + t) + ': every track changes together, from step 3', () => {
  times({ [t]: [[2, 8]] }).forEach((n, u) => assert.deepEqual(n, WANT, 'track ' + u));
});
test('LPB 00 later on another track gives every track its own lines back together', () => {
  times({ 1: [[2, 8]], 2: [[5, 0]] }).forEach((n, u) => assert.deepEqual(n, [0, 0.125, 0.25, 0.375, 0.4375, 0.5, 0.5625, 0.6875], 'track ' + u));
});
test('two LPB commands on one step: the last track\'s counts, for all', () => {
  times({ 0: [[2, 16]], 2: [[2, 8]] }).forEach((n, u) => assert.deepEqual(n, WANT, 'track ' + u));
});
