// TPO ON A NORMAL TRACK (build 835, the web engine's half): see below. (helpers copied from loop-sparse-track.test.js)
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

// TPO (FXC 19) 0xF0 = 240 BPM on row 4 of a normal track: the row itself keeps its old line (the tempo is taken at the end of the step), every row after it is half as long.
const noteTimes = (evs, t) => evs.filter(e => e.type === 'note' && e.track === t).map(e => e.t);
function gaps(track, val) {
  const S = song([{ t: track, y: 0, rows: { 4: [['TPO', val]] } }, { t: track === 0 ? 1 : 0, y: 0 }]);   // (a second track plays plain notes alongside)
  const evs = play(S, { }, 40), ts = noteTimes(evs, track).slice(0, 12);
  return ts.slice(1).map((x, i) => +(x - ts[i]).toFixed(4));
}
test('web engine: TPO F0 on a normal track halves the line from the next row on (track 0 and track 2)', () => {
  for (const tr of [0, 2]) {
    const g = gaps(tr, 0xF0);
    assert.deepEqual(g.slice(0, 5), [0.125, 0.125, 0.125, 0.125, 0.125], 'rows 0-5 (the TPO row keeps its line) at 120 BPM: ' + g.join(','));
    assert.deepEqual(g.slice(5, 9), [0.0625, 0.0625, 0.0625, 0.0625], 'rows 6+ at 240 BPM: ' + g.join(','));
  }
});
test('web engine: a TPO below 28 hex (40 BPM) does nothing, a TPO of 78 hex is 120 BPM', () => {
  assert.ok(gaps(0, 0x12).every(x => x === 0.125), 'TPO 12 hex = 18 is ignored');
  assert.ok(gaps(0, 0x78).every(x => x === 0.125), 'TPO 78 hex = 120 BPM: the same tempo');
  assert.ok(gaps(0, 0x3C).slice(5).every(x => x === 0.25), 'TPO 3C hex = 60 BPM: twice as long');
});
test('the TPO hint names the decimal BPM, and a value under 28 hex says why nothing happens', () => {
  const html = H.read('index.html');
  assert.match(html, /TPO:v => v >= 40 \? `Set tempo to \$\{v\} BPM/);
  assert.ok(/TPO:v => [^\n]*under 40 BPM: ignored/.test(html), 'a small value is explained');
});
test('build 835: the header BPM shows the live tempo while a song plays (display only), the song BPM when stopped', () => {
  const html = H.read('index.html');
  const fn = html.match(/const bpmTxt = [^\n]*/)[0];
  const f = new Function('S', fn + '; return bpmTxt;')({ bpm: 120 });
  assert.equal(f(240), '240'); assert.equal(f(119.96), '120'); assert.equal(f(131.04), '131'); assert.equal(f(131.26), '131.3'); assert.equal(f(0), '120'); assert.equal(f(undefined), '120');
  assert.match(html, /setText\(\$\('tClkB'\), live \? bpmTxt\(tp\.bpm\) : S\.bpm\)/);
  assert.ok(!/S\.bpm\s*=\s*tp\.bpm|S\.bpm\s*=\s*bpmTxt/.test(html), 'the live tempo never becomes the song tempo');
});
