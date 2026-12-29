// S5 (audit, 28 Dec): the beat clock (tempo-locked effects, LFO phase, MIDI clock) stays continuous across a TPO: each stretch of time counts at the tempo its step was timed with,
// not the one that step switched to. makeSeq from core/seq-core.js (generated).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), TPO = vm.runInContext(`FXC.indexOf('TPO')`, ctx);
// one 8-step phrase on track 0, LPB 4 (a step is a quarter of a beat); tpo: [[step, bpm]]; lfo: an LFO on the track's level
function play(tpo, lfo, nudge){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 8, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: lfo ? { 0: [lfo] } : {} } };
  const ph = Array.from({ length: 8 }, () => new Array(RW).fill(-1)); for (const [y, v] of tpo){ ph[y][FX0] = TPO; ph[y][FX0 + 1] = v; }
  S.phrases[0] = ph; S.plen[0] = 8; S.chains[0] = [[0, 0]]; S.song[0][0] = 0;
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', { row: 0, sim: true, once: true }), out = [];
  while (sq.alive()){ if (nudge) nudge(sq, out.length); const bpm = sq.bpm, r = sq.step(); out.push({ t: r.t, bpm, evs: JSON.parse(JSON.stringify(r.evs)) }); }
  return out;
}
const beats = out => out.map(r => r.evs.find(e => e.type === 'beat').b);
const near = (a, b, m) => { assert.equal(a.length, b.length, m); a.forEach((x, i) => assert.ok(Math.abs(x - b[i]) < 1e-9, m + ': ' + a + ' / ' + b)); };
const EIGHT = [0, 0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75];
test('TPO 120 -> 240 -> 60: the beat at each step is the sum of step time x that step\'s tempo, with no jump', () => {
  const out = play([[1, 240], [4, 60]]), b = beats(out);
  near(b, EIGHT, 'beats');
  let sum = 0; out.forEach((r, i) => { if (i){ sum += (r.t - out[i - 1].t) * out[i - 1].bpm / 60; } assert.ok(Math.abs(b[i] - sum) < 1e-9, 'step ' + i); });
});
test('a tempo nudge between two steps (clock in, Link) counts from the next step on', () => {
  near(beats(play([], null, (sq, i) => { if (i === 3) sq.bpm = 180; })), EIGHT, 'beats');
});
test('an LFO keeps its phase across a TPO: it moves by the same amount every step', () => {
  const lfo = { id: 'vol:0', sh: 2, rt: 3, dp: 128 }, level = out => out.map(r => r.evs.filter(e => e.type === 'tva' || e.type === 'tvl').map(e => e.v));
  const plain = level(play([], lfo)); assert.ok(plain.some(v => v.length), 'the LFO sends the level');
  assert.deepEqual(level(play([[1, 240], [4, 60]], lfo)), plain);
});
