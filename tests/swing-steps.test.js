// S2 / S11 (audit, 28 Dec; owner: Song playback's swing is the right one, old songs need no flag). The song counted each step twice (16ths swung step by step, but 8ths, Triplet, Half
// and Wide-7 made the song slow), a phrase on its own swung two by two, and the rows a PUL / HLD added went on turning the swing round after the wrap. Now one rule everywhere:
// H by SWING NOTE (S.swingB 1..7): 8ths 2 (owner, 29 Dec: a true 8th-note swing, two steps long, two short; it was 1, the same as 16ths), 16ths 1, Triplet, Dotted-8th 2, Half, Wide-6 3, Wide-7 4. H steps of 2 x SWING, H steps of 2 x (1 - SWING), over and over from
// the top of the song row (or phrase); steps at its end that don't fill a pair of H's are straight. makeSeq from core/seq-core.js (generated from index.html).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), I = n => { const i = vm.runInContext(`FXC.indexOf('${n}')`, ctx); assert.ok(i >= 0, n); return i; };
const LINE = 0.125;   // 120 BPM, 4 lines a beat
// tracks: [{lens:[phrase lengths of its chain], cmds:{step:[name, value]} on its first phrase}], all on song row 0
function song(swing, swingB, tracks){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing, swingB, lpb: 4, dlen: 16, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  tracks.forEach((k, t) => { S.chains[t] = []; S.song[0][t] = t; k.lens.forEach((n, j) => { const i = S.phrases.length, ph = Array.from({ length: n }, () => { const r = new Array(RW).fill(-1); r[0] = 48; return r; });
    if (!j) for (const y in k.cmds || {}){ ph[y][FX0] = I(k.cmds[y][0]); ph[y][FX0 + 1] = k.cmds[y][1]; }
    S.phrases.push(ph); S.plen[i] = n; S.chains[t].push([i, 0]); }); });
  return S;
}
// n steps of track 0..: each one's length in lines, by track
function steps(S, mode, n, o){
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, mode, Object.assign({ row: 0, sim: true, live: true, track: 0, phrase: 0, sect: 0 }, o)), out = S.chains.map(() => []);
  while (sq.alive() && out[0].length < n) sq.step().pos.forEach((p, t) => { if (p && out[t]) out[t].push(Math.round(p.dur / LINE * 1e6) / 1e6); });
  return out;
}
const MODES = ['song', 'phrase', 'sect'], sum = a => Math.round(a.reduce((x, y) => x + y, 0) * 1e6) / 1e6;
const rep = (a, n) => Array.from({ length: n }, (_, i) => a[i % a.length]);
const HALF = [0, 2, 1, 2, 2, 3, 3, 4], LLSS = [1.32, 1.32, 0.68, 0.68];   // HALF[S.swingB]

test('SWING 50: every step is one line, whatever SWING NOTE says', () => {
  for (let b = 1; b <= 7; b++) for (const m of MODES) assert.deepEqual(steps(song(50, b, [{ lens: [16] }]), m, 16)[0], rep([1], 16), m + ' ' + b);
});
test('SWING 66, 16ths: long, short, long, short (1.32 and 0.68 of a line) in a song, a phrase and a chain', () => {
  for (const m of MODES) assert.deepEqual(steps(song(66, 2, [{ lens: [16] }]), m, 32)[0], rep([1.32, 0.68], 32), m);
});
test('SWING 66, 8ths: two steps long, two short, over and over, in a song, a phrase and a chain', () => {
  for (const m of MODES) assert.deepEqual(steps(song(66, 1, [{ lens: [16] }]), m, 32)[0], rep(LLSS, 32), m);
});
test('8ths: a 2-row chain swings like one long phrase, and so do phrases that end inside a group of four', () => {
  for (const [lens, n] of [[[16, 16], 32], [[8, 8], 16], [[6, 10], 16], [[5, 7, 4], 16]]) for (const m of ['song', 'sect'])
    assert.deepEqual(steps(song(66, 1, [{ lens }]), m, n)[0], steps(song(66, 1, [{ lens: [n] }]), 'phrase', n)[0], m + ' ' + lens);
});
test('8ths: steps left over at the end that do not fill a group of four are straight', () => {
  for (const [n, tail] of [[1, 1], [2, 2], [3, 3], [5, 1], [6, 2], [7, 3], [15, 3]]) for (const m of MODES)
    assert.deepEqual(steps(song(66, 1, [{ lens: [n] }]), m, 2 * n)[0], rep(rep(LLSS, n - tail).concat(rep([1], tail)), 2 * n), m + ' ' + n);
});
test('8ths: a LOOP keeps the long and short steps the phrase has there; DIR and GTO swing by the steps played', () => {
  const p = (y0, y1, n) => steps(song(66, 1, [{ lens: [16] }]), 'phrase', n, { loop: { y0, y1 } })[0];
  assert.deepEqual(p(4, 7, 8), rep(LLSS, 8)); assert.deepEqual(p(6, 9, 8), rep([0.68, 0.68, 1.32, 1.32], 8), 'from a short pair'); assert.deepEqual(p(4, 9, 12), rep([...LLSS, 1, 1], 12), 'six steps: the last two straight');
  for (const m of MODES) for (const cmds of [{ 0: ['DIR', 1] }, { 2: ['GTO', 5] }]) assert.deepEqual(steps(song(66, 1, [{ lens: [8], cmds }]), m, 24)[0], rep(LLSS, 24), m + JSON.stringify(cmds));
});
// Taken from the core as it was before 8ths changed (CORE_REV s4fmk5): 16 steps at SWING 66, L long, S short, - straight. The song, chain and phrase agreed.
test('every other SWING NOTE setting plays as it did before 8ths changed', () => {
  const OLD = { 2: 'LSLSLSLSLSLSLSLS', 3: 'LLSSLLSSLLSSLLSS', 4: 'LLSSLLSSLLSSLLSS', 5: 'LLLSSSLLLSSS----', 6: 'LLLSSSLLLSSS----', 7: 'LLLLSSSSLLLLSSSS' };
  for (const b in OLD) for (const m of MODES) assert.equal(steps(song(66, +b, [{ lens: [16] }]), m, 16)[0].map(v => v === 1.32 ? 'L' : v === 0.68 ? 'S' : v === 1 ? '-' : '?').join(''), OLD[b], m + ' ' + b);
});
test('every SWING NOTE: song, phrase and chain play the same steps, H long then H short, and a 16-step bar keeps its length', () => {
  for (let b = 1; b <= 7; b++){ const h = HALF[b], full = 16 - 16 % (2 * h), want = Array.from({ length: 16 }, (_, i) => i >= full ? 1 : i % (2 * h) < h ? 1.32 : 0.68);
    for (const m of MODES){ const a = steps(song(66, b, [{ lens: [16] }]), m, 32)[0]; assert.deepEqual(a, want.concat(want), m + ' ' + b); assert.equal(sum(a), 32, m + ' ' + b); } }
});
test('any phrase length, and chains of phrases: the row lasts as long as without swing', () => {
  for (let b = 1; b <= 7; b++) for (const lens of [[1], [3], [5], [12], [15], [32], [2, 2], [5, 5], [3, 16, 1]]){ const n = lens.reduce((x, y) => x + y, 0);
    for (const m of ['song', 'sect']) assert.equal(sum(steps(song(75, b, [{ lens }]), m, n)[0]), n, m + ' ' + b + ' ' + lens);
    if (lens.length === 1) assert.equal(sum(steps(song(75, b, [{ lens }]), 'phrase', n)[0]), n, 'phrase ' + b + ' ' + lens); }
  assert.deepEqual(steps(song(66, 2, [{ lens: [5, 5] }]), 'song', 10)[0], rep([1.32, 0.68], 10), 'the pairs run on through the chain');
});
test('a LOOP inside a phrase or a chain: its steps swing as they do without it, and each pass lasts its number of steps', () => {
  const p = (b, y0, y1, n) => steps(song(66, b, [{ lens: [16] }]), 'phrase', n, { loop: { y0, y1 } })[0];
  assert.deepEqual(p(2, 4, 7, 8), rep([1.32, 0.68], 8)); assert.deepEqual(p(2, 5, 8, 8), rep([0.68, 1.32], 8), 'from an odd step: a short one first, as in the phrase');
  assert.deepEqual(p(2, 4, 6, 6), rep([1.32, 0.68, 1], 6), 'three steps: the odd one is straight');
  for (let b = 1; b <= 7; b++) for (let y0 = 0; y0 < 4; y0++) for (let n = 1; n <= 12; n++) assert.equal(sum(p(b, y0, y0 + n - 1, 2 * n)), 2 * n, [b, y0, n].join());
  for (let b = 1; b <= 7; b++) assert.equal(sum(steps(song(66, b, [{ lens: [5, 3, 8, 4] }]), 'sect', 22, { loop: { y0: 1, y1: 2 } })[0]), 22, 'chain ' + b);
});
test('DIR 01 (backwards) and GTO swing by the steps played, as a forward pass does', () => {
  for (const m of MODES){ assert.deepEqual(steps(song(66, 2, [{ lens: [8], cmds: { 0: ['DIR', 1] } }]), m, 24)[0], rep([1.32, 0.68], 24), m + ' DIR');
    assert.deepEqual(steps(song(66, 2, [{ lens: [8], cmds: { 2: ['GTO', 5] } }]), m, 24)[0], rep([1.32, 0.68], 24), m + ' GTO'); }
});
test('S11: HLD adds a row to the pass; after the wrap the swing starts again with a long step, with the other tracks', () => {
  const cmds = { 2: ['HLD', 2] }, S = song(66, 2, [{ lens: [8], cmds }, { lens: [8] }]), [a, b] = steps(S, 'song', 18);
  assert.equal(a.length, 18); const pass = rep([1.32, 0.68], 9);
  assert.deepEqual(a, pass.concat(pass), 'the held track: 9 steps a pass, each pass from a long one'); assert.deepEqual(b.slice(0, 16), rep([1.32, 0.68], 16));
  for (const m of ['phrase', 'sect']) assert.deepEqual(steps(song(66, 2, [{ lens: [8], cmds }]), m, 18)[0], pass.concat(pass), m);
});
test('inside a pass the held track stays in step with the others: its next phrase swings on their long and short steps', () => {
  const [a] = steps(song(66, 2, [{ lens: [8, 8], cmds: { 2: ['HLD', 2] } }, { lens: [8, 8] }]), 'song', 16); assert.deepEqual(a, rep([1.32, 0.68], 16));
});
