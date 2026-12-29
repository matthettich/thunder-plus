// F4 (audit, 29 Dec): TIC was read inside the track loop, so under a groove (counted in ticks) the tracks read before it sized their row with the old ticks and ran offset
// from the rest until the song wrapped. makeSeq from core/seq-core.js (generated).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), I = n => vm.runInContext(`FXC.indexOf('${n}')`, ctx);
// tracks 0-3 (and the master column) with one 8-step phrase each, a note on every step. 120 BPM, LPB 4, 6 ticks: a tick is 1/48 s. cmds: [[track, step, name, value]]
function times(cmds){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 8, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  [0, 1, 2, 3, MT].forEach((t, i) => { const ph = Array.from({ length: 8 }, () => { const r = new Array(RW).fill(-1); if (t < MT) r[0] = 48; return r; });
    for (const [u, y, c, v] of cmds) if (u === t){ let k = FX0; while (ph[y][k] >= 0) k += 2; ph[y][k] = I(c); ph[y][k + 1] = v; } S.phrases[i] = ph; S.plen[i] = 8; S.chains[i] = [[i, 0]]; S.song[0][t] = i; });
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', { row: 0, sim: true, once: true }), out = [[], [], [], []];
  while (sq.alive()) for (const e of sq.step().evs) if (e.type === 'note') out[e.track].push(Math.round(e.t * 1e5) / 1e5);
  return out;
}
const at = durs => durs.reduce((a, d) => (a.push(a[a.length - 1] + d), a), [0]).map(t => Math.round(t / 48 * 1e5) / 1e5);   // step lengths in ticks of 1/48 s -> times
for (const t of [0, 3, MT]) test('TIC 0C on step 2 of ' + (t === MT ? 'the master column' : 'track ' + t) + ' under a groove: every track has the same step times', () => {
  const out = times([[0, 0, 'GGR', 0x84], [t, 2, 'TIC', 12]]);
  // groove 8 / 4 ticks of 6 a line; from step 2 a line holds 12 ticks, so the same ticks last half as long
  const want = at([8, 4, 4, 2, 4, 2, 4]);
  out.forEach((n, u) => assert.deepEqual(n, want, 'track ' + u));
});
test('a GGR with a 0 nibble on the TIC\'s own step takes the new ticks, on every track', () => {
  const out = times([[0, 2, 'GGR', 0x80], [3, 2, 'TIC', 12]]);
  const want = at([6, 6, 4, 6, 4, 6, 4]);   // steps 0-1 straight; then 8 and 12 (the new ticks) of 12 a line
  out.forEach((n, u) => assert.deepEqual(n, want, 'track ' + u));
});
