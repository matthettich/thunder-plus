// S10 (audit, 28 Dec): MIDI clock out around a TPO. The sequencer books beats up to 250 ms ahead (1.2 s hidden); the ticks, booked 80 ms ahead, were worked back from the newest beat at
// the newest tempo, so those before the change came at the wrong times (a stall or a burst). moEv and moClock from index.html, the sequencer from core/seq-core.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const { run } = require('./helpers/extract');
const seqCtx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), seqCtx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', seqCtx);
const NT = 32, FX0 = vm.runInContext('FX0', seqCtx), RW = vm.runInContext('RW', seqCtx), TPO = vm.runInContext(`FXC.indexOf('TPO')`, seqCtx);
function seqWith(tpo){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 16, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  const ph = Array.from({ length: 16 }, () => new Array(RW).fill(-1)); for (const [y, v] of tpo){ ph[y][FX0] = TPO; ph[y][FX0 + 1] = v; }
  S.phrases[0] = ph; S.plen[0] = 16; S.chains[0] = [[0, 0]]; S.song[0][0] = 0;
  seqCtx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', seqCtx);
  return seqCtx.makeSeq(seqCtx.__S, 'song', { row: 0, sim: true, once: true });
}
for (const ahead of [0.25, 1.2]) test('clock ticks follow each step\'s own tempo across TPOs, booked ' + ahead + ' s ahead', () => {
  const ticks = [], mx = { beat: null, beats: [], t0: null, clk: { on: false, k: 0 }, spp: 0 }, audio = { currentTime: 0 };
  const P = run('index.html', ['moEv', 'moClock'], { mx, ctx: audio, clkWanted: () => true, mapUpd: () => {}, msendClk: (m, at) => { if (m[0] === 0xF8) ticks.push(at); } });
  const sq = seqWith([[2, 240], [9, 60]]), beats = [];
  for (let i = 0; i < 200; i++, audio.currentTime += 0.025){
    while (sq.alive() && sq.time < audio.currentTime + ahead) for (const e of sq.step().evs) if (e.type === 'beat'){ beats.push({ t: e.t, b: e.b }); P.moEv(e); }
    P.moClock(sq);
  }
  // where each tick belongs: between the two beats around it (the tempo is steady inside a step)
  const at = x => { let i = 0; while (i < beats.length - 2 && beats[i + 1].b <= x) i++; const p = beats[i], q = beats[i + 1]; return p.t + (x - p.b) * (q.t - p.t) / (q.b - p.b); };
  const n = Math.floor(beats[beats.length - 1].b * 24);
  assert.ok(ticks.length >= n, ticks.length + ' ticks of ' + n);
  for (let k = 0; k < n; k++) assert.ok(Math.abs(ticks[k] - at(k / 24)) < 1e-9, 'tick ' + k + ' at ' + ticks[k] + ', belongs at ' + at(k / 24));
});
