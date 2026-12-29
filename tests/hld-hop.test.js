// S8 (audit, 28 Dec): HOP and GTO on a row with HLD were ignored (the row is read once; when the hold ended nothing was read). The hold runs, then the jump. makeSeq from core/seq-core.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), I = n => { const i = vm.runInContext(`FXC.indexOf('${n}')`, ctx); assert.ok(i >= 0, n); return i; };
// track 0: two song rows, 4-step phrases; cmds on step 1 of row 0. -> the "row.step" of each step
function steps(cmds, n = 10){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  [0, 1].forEach(i => { const ph = Array.from({ length: 4 }, () => new Array(RW).fill(-1)); S.phrases[i] = ph; S.plen[i] = 4; S.chains[i] = [[i, 0]]; S.song[i][0] = i; });
  cmds.forEach(([c, v], k) => { S.phrases[0][1][FX0 + 2 * k] = I(c); S.phrases[0][1][FX0 + 2 * k + 1] = v; });
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', { row: 0, sim: true, live: true }), out = [];
  for (let i = 0; i < n; i++){ const p = sq.step().pos[0]; out.push(p.row + '.' + p.step); }
  return out.join(' ');
}
test('HOP with HLD: the row is held, then the next phrase starts at the HOP row, as with PUL', () => {
  const want = '0.0 0.1 0.1 0.1 1.2 1.3';
  assert.equal(steps([['HOP', 2], ['PUL', 3]], 6), want);
  assert.equal(steps([['HOP', 2], ['HLD', 3]], 6), want);
  assert.equal(steps([['HLD', 3], ['HOP', 2]], 6), want);
});
test('GTO with HLD: the row is held, then the track goes on from the GTO row', () => {
  const want = '0.0 0.1 0.1 0.3';
  assert.equal(steps([['GTO', 3], ['PUL', 2]], 4), want);
  assert.equal(steps([['GTO', 3], ['HLD', 2]], 4), want);
});
test('the jump is not left over for later passes: HOP + HLD with PRB 00 on the HOP, and a plain HLD', () => {
  assert.equal(steps([['HOP', 2], ['PRB', 0], ['HLD', 2]], 6), '0.0 0.1 0.1 0.2 0.3 1.0');
  assert.equal(steps([['HLD', 2]], 6), '0.0 0.1 0.1 0.2 0.3 1.0');
});
