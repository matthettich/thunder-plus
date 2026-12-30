// S2 / S11 (audit, 28 Dec; owner: Song playback's swing is the right one, old songs need no flag). The song counted each step twice (16ths swung step by step, but 8ths, Triplet, Half
// and Wide-7 made the song slow), a phrase on its own swung two by two, and the rows a PUL / HLD added went on turning the swing round after the wrap. Now one rule everywhere:
// H by SWING NOTE (S.swingB 1..7): 8ths 2 (owner, 29 Dec: a true 8th-note swing, two steps long, two short; it was 1, the same as 16ths), 16ths 1, Triplet, Dotted-8th 2, Half, Wide-6 3, Wide-7 4. H steps of 2 x SWING, H steps of 2 x (1 - SWING), over and over from
// the top of the song row (or phrase); steps at its end that don't fill a pair of H's are straight. 8ths follow the LPB (owner, 29 Dec, 21:31): half a beat long, half a beat short,
// so two and two only at LPB 4 (the default here); see the LPB cases at the end. makeSeq from core/seq-core.js (generated from index.html).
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

// 8THS FOLLOW THE LPB (owner, 29 Dec, 21:31: "Follow LPB"). Durations in beats here, as the lines have different lengths.
// lpb: the song's; plpb: each phrase's own (0: the song's); tracks as in song()
function beats(swing, swingB, lpb, tracks, mode, n, o, plpb){
  const S = song(swing, swingB, tracks); S.lpb = lpb; S.plpb = plpb || []; ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, mode, Object.assign({ row: 0, sim: true, live: true, track: 0, phrase: 0, sect: 0 }, o)), out = S.chains.map(() => []);
  while (sq.alive() && out[0].length < n) sq.step().pos.forEach((p, t) => { if (p && out[t]) out[t].push(p.dur * 2); });   // 120 BPM: 2 beats a second
  return out;
}
const near = (a, b, m) => { assert.equal(a.length, b.length, m); a.forEach((v, i) => assert.ok(Math.abs(v - b[i]) < 1e-6, m + ' step ' + i + ': ' + v + ', not ' + b[i])); }, tot = a => a.reduce((x, y) => x + y, 0);
const PAT = { 1: '-', 2: 'LS', 3: 'L-S', 4: 'LLSS', 5: 'LL-SS', 6: 'LLLSSS', 7: 'LLL-SSS', 8: 'LLLLSSSS', 12: 'LLLLLLSSSSSS', 16: 'LLLLLLLLSSSSSSSS' };
const wOf = (c, sw) => c === 'L' ? 2 * sw : c === 'S' ? 2 * (1 - sw) : 1;
test('8ths at every LPB: the first half of each beat long, the second short, the middle step of an odd LPB straight; the off-beat 8th lands at SWING of the beat', () => {
  for (const l in PAT) for (const m of MODES){ const n = 2 * l, a = beats(66, 1, +l, [{ lens: [n] }], m, 2 * n)[0]; near(a, rep([...PAT[l]].map(c => wOf(c, 0.66) / l), 2 * n), m + ' LPB ' + l);
    for (let k = 0; k <= 4; k++) assert.ok(Math.abs(tot(a.slice(0, k * l)) - k) < 1e-6, 'beat ' + k); if (l % 2 === 0) assert.ok(Math.abs(tot(a.slice(0, l / 2)) - 0.66) < 1e-6, 'off-beat, LPB ' + l); }
});
test("8ths at every LPB: a phrase's own LPB counts, not the song's; an LPB command too", () => {
  for (const l in PAT) for (const m of MODES){ const n = 2 * l; near(beats(66, 1, 4, [{ lens: [n] }], m, n, {}, [+l])[0], rep([...PAT[l]].map(c => wOf(c, 0.66) / l), n), m + ' phrase LPB ' + l); }
  for (const l of [1, 2, 4, 8]) near(beats(66, 1, 4, [{ lens: [32], cmds: { 7: ['LPB', l] } }], 'phrase', 32)[0].slice(8), rep([...PAT[l]].map(c => wOf(c, 0.66) / l), 24), 'LPB ' + l + ' from row 8, on a beat');
});
test('8ths: steps left at the end that do not fill a beat are straight, at every LPB', () => {
  for (const l in PAT) for (const m of MODES) for (let left = 1; left < l; left++){ const n = +l + left;
    near(beats(66, 1, +l, [{ lens: [n] }], m, 2 * n)[0], rep([...PAT[l]].map(c => wOf(c, 0.66) / l).concat(rep([1 / l], left)), 2 * n), m + ' LPB ' + l + ' + ' + left); }
});
test('8ths: the row lasts as long as without swing at every LPB, for any phrase length, chain, phrase LPBs and LOOP', () => {
  for (let l = 1; l <= 16; l++) for (const lens of [[1], [5], [12], [16], [32], [3, 16, 1], [5, 7]]) for (const pl of [[], [3, 8, 5], [0, 16, 7]]){ const n = tot(lens);
    for (const m of ['song', 'sect']) assert.ok(Math.abs(tot(beats(75, 1, l, [{ lens }], m, n, {}, pl)[0]) - tot(beats(50, 1, l, [{ lens }], m, n, {}, pl)[0])) < 1e-6, [m, l, lens, pl].join(' ')); }
  for (let l = 1; l <= 16; l++) for (let y0 = 0; y0 < 6; y0++) for (const n of [1, 3, 4, 7, 10]) assert.ok(Math.abs(tot(beats(75, 1, l, [{ lens: [16] }], 'phrase', 2 * n, { loop: { y0, y1: y0 + n - 1 } })[0]) - 2 * n / l) < 1e-6, 'loop ' + [l, y0, n]);
});
test('8ths: phrases with their own LPB in one chain swing on the same beats', () => {
  near(beats(66, 1, 4, [{ lens: [8, 16, 6] }], 'song', 30, {}, [4, 8, 3])[0], [...rep(LLSS, 8).map(v => v / 4), ...rep([...PAT[8]].map(c => wOf(c, 0.66) / 8), 16), ...rep([...PAT[3]].map(c => wOf(c, 0.66) / 3), 6)], '4, 8, 3');
});
test('8ths: an LPB command inside a beat: the long part already played is given back, no step is longer than a long one or shorter than a short one, and the row keeps its length', () => {
  // LPB 08 on row 00: row 00 is a long step at LPB 4, a quarter of a beat; row 01 pays back what it had too much (straight), then rows 02, 03 long, 04 to 07 short
  near(beats(66, 1, 4, [{ lens: [16], cmds: { 0: ['LPB', 8] } }], 'phrase', 16)[0], [1.32 / 4, ...[1, 1.32, 1.32, 0.68, 0.68, 0.68, 0.68, ...[...PAT[8]].map(c => wOf(c, 0.66))].map(v => v / 8)], 'LPB 8 on row 0');
  for (const from of [1, 2, 3, 4, 5, 6, 8, 12, 16]) for (const to of [1, 2, 3, 4, 5, 6, 8, 12, 16]) for (let y = 0; y < 8; y++) for (const m of MODES){ const k = [{ lens: [32], cmds: { [y]: ['LPB', to] } }], a = beats(75, 1, from, k, m, 32)[0], b = beats(50, 1, from, k, m, 32)[0], id = [m, from, to, y].join(' ');
    assert.ok(Math.abs(tot(a) - tot(b)) < 1e-6, id + ': ' + tot(a) + ', not ' + tot(b)); a.forEach((v, i) => assert.ok(v >= 0.5 * b[i] - 1e-9 && v <= 1.5 * b[i] + 1e-9, id + ' step ' + i)); }
});
test('8ths: an LPB command too near the end to give it all back: the next pass does, and nothing drifts', () => {
  for (const [from, to, y] of [[4, 16, 13], [2, 16, 14], [4, 12, 14], [3, 16, 14]]){ const k = [{ lens: [16], cmds: { 0: ['LPB', from], [y]: ['LPB', to] } }], a = beats(75, 1, from, k, 'phrase', 16 * 20)[0], b = beats(50, 1, from, k, 'phrase', 16 * 20)[0];
    for (let p = 1; p <= 20; p++) assert.ok(Math.abs(tot(a.slice(0, p * 16)) - tot(b.slice(0, p * 16))) <= 0.25 + 1e-6, [from, to, y, 'pass ' + p].join(' ')); }
});
test('8ths: an LPB command on one track: a track with another phrase length stays on the same beats', () => {
  const run = sw => beats(sw, 1, 4, [{ lens: [32], cmds: { 1: ['LPB', 8] } }, { lens: [8, 24] }], 'song', 32), a = run(75), b = run(50); for (const t of [0, 1]) assert.ok(Math.abs(tot(a[t]) - tot(b[t])) < 1e-6, 'track ' + t); near(a[0], a[1], 'the two tracks');
});
