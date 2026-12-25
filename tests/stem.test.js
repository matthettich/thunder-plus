// STEM (build 900; phase 5 stage S2): the byte maps, the DSP, the linked groups and what a song keeps. Run on the app's own declarations.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), X = require('./helpers/extract');

const copy = o => JSON.parse(JSON.stringify(o));
function app(answer = true) {
  const asked = [], toasts = [], moved = [];
  const g = { console, setTimeout() {}, clearTimeout() {}, Float32Array, Float64Array, localStorage: { getItem: () => null, setItem() {} }, tpLog() {}, document: { addEventListener() {} },
    queueMicrotask() {}, rtFx: t => moved.push(t), draw() {}, pumpSyncT() {}, PumpFX: { _notify() {} }, toast: m => toasts.push(m), cFxT: 0, ntr: () => 16,
    askYes: m => { asked.push(m); return { then: f => f(answer) }; } };
  const P = X.runClosure('index.html', ['normSong', 'freshSong', 'songOut', 'normTfx', 'freshTfx', 'stemSync', 'stemSetName', 'stemGrpName', 'stemRebase', 'stemGain', 'stemDb', 'stemLcHz', 'stemHcHz', 'StemCore',
    'TFX', 'FXT_LIST', 'fxtL', 'fxtOk', 'tfxChain', 'fxSwap', 'fxMove'], g, { stop: ['S', 'localStorage', 'tpLog', 'rtFx', 'draw', 'pumpSyncT', 'PumpFX', 'toast', 'cFxT', 'ntr', 'askYes', 'fxChanged', 'queueMicrotask'] });
  P.S = P.normSong(copy(P.freshSong()));
  P.fxChanged = () => P.stemSync();   // (the page's: saveSong, which calls stemSync first)
  const add = (t, k, type, set) => { const A = P.S.tfx[t]; P.fxSwap(t, k, A, type); Object.assign(A[k], set); P.stemSync(); return A[k]; };
  const edit = (t, k, set) => { Object.assign(P.S.tfx[t][k], set); P.stemSync(); };
  const at = (t, k) => P.S.tfx[t][k];
  return { P, add, edit, at, asked, toasts, moved };
}

test('the maps: off, exactly 1.0 at 204, -60 to +6 dB, the cuts', () => {
  const { P } = app();
  assert.equal(P.stemGain(0), 0); assert.equal(P.stemGain(204), 1); assert.equal(P.stemDb(1), -60); assert.equal(P.stemDb(255), 6);
  for (let v = 2; v <= 255; v++) assert.ok(P.stemGain(v) > P.stemGain(v - 1), 'rising at ' + v);
  assert.equal(P.stemLcHz(0), 0); assert.equal(P.stemLcHz(1), 20); assert.ok(Math.abs(P.stemLcHz(255) - 2000) < 1e-9);
  assert.equal(P.stemHcHz(255), 0); assert.equal(P.stemHcHz(0), 200); assert.ok(Math.abs(P.stemHcHz(254) - 20000) < 1e-6);
});
test('the effect: params in FXV order, defaults, on tracks and not the master', () => {
  const { P } = app();
  assert.deepEqual(copy(P.TFX.stem.ps.map(q => q.k)), ['grp', 'lvl', 'lc', 'hc', 'link']);
  assert.deepEqual(copy(P.freshTfx('stem')), { type: 'stem', on: true, grp: 1, lvl: 204, lc: 0, hc: 255, link: 0 });
  assert.ok(P.fxtL(0).includes('stem') && P.fxtL(15).includes('stem')); assert.ok(!P.fxtL(32).includes('stem')); assert.ok(!P.fxtOk(32, 'stem'));
  const c = copy(P.tfxChain([P.freshTfx('stem')], 48000, 120));
  assert.equal(c[0].t, 104); assert.deepEqual(c[0].p.slice(0, 3), [1, 0, 0]);
});

const noise = n => { let s = 1; return Float32Array.from({ length: n }, () => { s = (s * 16807) % 2147483647; return s / 2147483647 - 0.5; }); };
function run(core, L, p, block = 128) { const R = Float32Array.from(L); const l = Float32Array.from(L); for (let i = 0; i < L.length; i += block) core.process(l.subarray(i, i + block), R.subarray(i, i + block), Math.min(block, L.length - i), p); return l; }
test('DSP: unity with both cuts off is the input bit for bit', () => {
  const { P } = app(), x = noise(4096); x[5] = -0; x[6] = 1e-40;
  const y = run(new P.StemCore(48000), x, { gain: 1, lc: 0, hc: 0 });
  assert.equal(Buffer.compare(Buffer.from(y.buffer), Buffer.from(x.buffer)), 0);
});
test('DSP: 12 dB an octave Butterworth, -3 dB at the cutoff; level and off', () => {
  const { P } = app(), sr = 48000;
  const resp = (p, f) => { const x = Float32Array.from({ length: sr }, (_, i) => Math.sin(2 * Math.PI * f * i / sr)); const y = run(new P.StemCore(sr), x, p); let a = 0, b = 0; for (let i = sr / 2; i < sr; i++) { a += y[i] * y[i]; b += x[i] * x[i]; } return 10 * Math.log10(a / b); };
  const near = (v, w, tol) => assert.ok(Math.abs(v - w) < tol, `${v} not near ${w}`);
  near(resp({ gain: 1, lc: 1000, hc: 0 }, 1000), -3.01, 0.05); near(resp({ gain: 1, lc: 1000, hc: 0 }, 125), -36, 1); near(resp({ gain: 1, lc: 1000, hc: 0 }, 8000), 0, 0.1);
  near(resp({ gain: 1, lc: 0, hc: 1000 }, 1000), -3.01, 0.05); near(resp({ gain: 1, lc: 0, hc: 1000 }, 4000), -25, 2); near(resp({ gain: 1, lc: 0, hc: 1000 }, 100), 0, 0.1);
  near(resp({ gain: 0.5, lc: 0, hc: 0 }, 440), -6.02, 0.01); assert.equal(run(new P.StemCore(sr), noise(256), { gain: 0, lc: 0, hc: 0 }).every(v => v === 0), true);
});
test('DSP: changes ramp over 5 ms, whatever the block size, and a cut switched off ends bit-exact', () => {
  const { P } = app(), x = Float32Array.from({ length: 2048 }, () => 0.5), a = { gain: 1, lc: 0, hc: 0 }, b = { gain: 0, lc: 0, hc: 0 };
  const go = block => { const c = new P.StemCore(48000), L = Float32Array.from(x), R = Float32Array.from(x); c.process(L.subarray(0, 512), R.subarray(0, 512), 512, a);
    for (let i = 512; i < 2048; i += block) c.process(L.subarray(i, i + block), R.subarray(i, i + block), Math.min(block, 2048 - i), b); return L; };
  const y = go(128); for (let i = 513; i < 2048; i++) assert.ok(Math.abs(y[i] - y[i - 1]) <= 0.5 / 240 + 1e-6, 'step at ' + i);
  assert.equal(y[512 + 240], 0); assert.deepEqual(Array.from(go(64)), Array.from(y));
  const n = noise(4096), c = new P.StemCore(48000), L = Float32Array.from(n), R = Float32Array.from(n);
  c.process(L.subarray(0, 1024), R.subarray(0, 1024), 1024, a); c.process(L.subarray(1024, 2048), R.subarray(1024, 2048), 1024, { gain: 1, lc: 500, hc: 3000 });
  assert.ok(Math.abs(L[1024] - n[1024]) < 0.02, 'a cut switched on fades in from dry');
  c.process(L.subarray(2048, 3072), R.subarray(2048, 3072), 1024, a); c.process(L.subarray(3072), R.subarray(3072), 1024, a);
  assert.deepEqual(Array.from(L.subarray(3072)), Array.from(n.subarray(3072)));
});

test('DSP: a NaN in one block does not stay, and a slot switched off forgets what its filters held', () => {
  const { P } = app(), p = { gain: 1, lc: 300, hc: 2000 }, c = new P.StemCore(48000), bad = noise(128); bad[7] = NaN;
  const go = x => { const L = Float32Array.from(x), R = Float32Array.from(x); c.process(L, R, x.length, p); return L; };
  go(noise(512)); go(bad); assert.ok(go(noise(512)).every(Number.isFinite), 'the next block is sound again');
  go(Float32Array.from({ length: 4800 }, (_, i) => Math.sin(2 * Math.PI * 440 * i / 48000))); c.feed();
  assert.ok(go(new Float32Array(512)).every(v => v === 0), 'silence in, silence out after it was off');
});
test('any STEM keeps a native song on the page engine until the engine says it has it: at 0 dB and switched off too', () => {
  for (const [set, want] of [[null, false], [{}, true], [{ on: false }, true]]) for (const has of [false, true]) {
    const S = { mfx: [], tfx: [[null], [set && { type: 'stem', on: true, grp: 1, lvl: 204, lc: 0, hc: 255, link: 0, ...set }]] };
    const f = X.runClosure('index.html', ['stemNeedsPage'], { NCON: () => true, NC: () => ({ stemOk: () => has }) }, { stop: ['S', 'NCON', 'NC'] }); f.S = S;
    assert.equal(f.stemNeedsPage(), want && !has, JSON.stringify([set, has]));
    f.S = { tfx: [[null]], mfx: S.tfx[1] }; assert.equal(f.stemNeedsPage(), want && !has, 'on the master, from a song file');
  }
});

test('a group moves together: level, cuts, link, on / off; another group does not', () => {
  const { add, edit, at, moved } = app();
  add(0, 0, 'stem'); add(1, 3, 'stem'); add(2, 0, 'stem', { grp: 2 });
  for (const [k, v] of [['lvl', 100], ['lc', 40], ['hc', 90], ['on', false]]) { edit(1, 3, { [k]: v }); assert.equal(at(0, 0)[k], v, k); assert.notEqual(at(2, 0)[k], v, k); }
  edit(0, 0, { on: true, lvl: 7 }); assert.equal(at(1, 3).on, true); assert.equal(at(1, 3).lvl, 7); assert.ok(moved.includes(0) && moved.includes(1));
});
test('a new STEM, or one moved to a group, takes over that group’s values', () => {
  const { add, edit, at } = app();
  add(0, 0, 'stem', { lvl: 60, lc: 5 }); add(1, 0, 'stem');
  assert.equal(at(1, 0).lvl, 60); assert.equal(at(1, 0).lc, 5); assert.equal(at(0, 0).lvl, 60);
  add(2, 0, 'stem', { grp: 2 }); edit(2, 0, { lvl: 33 }); edit(2, 0, { grp: 1 }); assert.equal(at(2, 0).lvl, 60); assert.equal(at(0, 0).lvl, 60);
});
test('stepping GROUP through a group in use leaves nothing behind: own values and own insert come back', () => {
  const { P, add, edit, at, toasts } = app();
  add(0, 0, 'stem', { grp: 2 }); edit(0, 0, { lvl: 50, lc: 9 }); add(0, 1, 'comp'); edit(0, 0, { link: 1 });
  add(1, 0, 'stem', { grp: 1 }); edit(1, 0, { lvl: 180 }); add(1, 1, 'reverb', { big: 7 });
  const verb = copy(at(1, 1));
  edit(1, 0, { grp: 2 }); assert.equal(at(1, 0).lvl, 50); assert.equal(at(1, 1).type, 'comp'); assert.match(toasts.at(-1), /joined group 2/);
  edit(1, 0, { grp: 3 }); assert.equal(at(1, 0).lvl, 180); assert.equal(at(1, 0).lc, 0); assert.equal(at(1, 0).link, 0); assert.deepEqual(copy(at(1, 1)), verb);
  assert.equal(at(0, 0).lvl, 50); assert.equal(at(0, 1).type, 'comp');
  // an edit in the group settles it: leaving then keeps what it has
  edit(1, 0, { grp: 2 }); edit(1, 0, { lvl: 90 }); edit(1, 0, { grp: 3 }); assert.equal(at(1, 0).lvl, 90); assert.equal(at(0, 0).lvl, 90); assert.equal(at(1, 1).type, 'comp');
  // so does an edit made on ANOTHER member, of the values or of the linked insert
  edit(1, 0, { lvl: 180 }); edit(1, 0, { grp: 2 }); edit(0, 0, { lvl: 70 }); edit(1, 0, { grp: 3 }); assert.equal(at(1, 0).lvl, 70);
  P.S.tfx[1][1] = P.freshTfx('eq'); edit(1, 0, { link: 0 }); edit(1, 0, { grp: 2 }); assert.equal(at(1, 1).type, 'comp');
  P.fxSwap(0, 1, P.S.tfx[0], 'drive'); P.stemSync(); assert.equal(at(1, 1).type, 'drive'); edit(1, 0, { grp: 3 }); assert.equal(at(1, 1).type, 'drive');
});
test('LINK: the slot after each member is the group’s insert, each with its own copy', () => {
  const { P, add, edit, at, asked } = app();
  add(0, 0, 'stem'); add(1, 2, 'stem'); edit(0, 0, { link: 1 }); assert.equal(at(1, 2).link, 1); assert.equal(asked.length, 0);
  add(0, 1, 'eq'); assert.equal(at(1, 3).type, 'eq'); assert.notEqual(at(1, 3), at(0, 1));
  edit(1, 3, { treble: 200 }); assert.equal(at(0, 1).treble, 200);
  P.fxSwap(1, 3, P.S.tfx[1], 'comp'); P.stemSync(); assert.equal(at(0, 1).type, 'comp');
  P.S.tfx[0][1] = null; P.stemSync(); assert.equal(at(1, 3), null);
  add(0, 1, 'drive'); add(4, 5, 'stem'); assert.equal(at(4, 6).type, 'drive', 'a joiner takes the insert too');
});
test('LINK turned on over different effects asks, naming the tracks; no keeps them, yes replaces them', () => {
  for (const yes of [false, true]) {
    const { add, edit, at, asked } = app(yes);
    add(0, 0, 'stem'); add(0, 1, 'eq'); add(2, 0, 'stem'); add(2, 1, 'comp'); add(3, 0, 'stem');
    edit(0, 0, { link: 1 });
    assert.equal(asked.length, 1); assert.match(asked[0], /track 03 \(COMP\)/); assert.doesNotMatch(asked[0], /track 04/);
    assert.equal(at(2, 1).type, yes ? 'eq' : 'comp'); assert.equal(at(0, 0).link, yes ? 1 : 0); assert.equal(at(2, 0).link, yes ? 1 : 0); assert.equal(at(3, 1) && at(3, 1).type, yes ? 'eq' : null);
  }
});
test('slot 8 cannot link, and says so', () => {
  const { add, edit, at, toasts } = app();
  add(0, 7, 'stem'); edit(0, 7, { link: 1 }); assert.equal(at(0, 7).link, 0); assert.match(toasts.pop(), /slot 8 cannot link/i);
});
test('slot 8 in a linked group: it stays unlinked, says so, moves with the group, and never unlinks the others', () => {
  const { add, edit, at, toasts } = app();
  add(0, 0, 'stem'); add(1, 7, 'stem'); edit(0, 0, { link: 1 }); assert.deepEqual([at(0, 0).link, at(1, 7).link], [1, 0]); assert.match(toasts.at(-1), /slot 8 cannot link/i);
  add(0, 1, 'eq'); edit(1, 7, { lvl: 90 }); assert.deepEqual([at(0, 0).lvl, at(0, 0).link, at(0, 1).type], [90, 1, 'eq'], 'its level goes to the group, its LINK does not');
  edit(1, 7, { link: 1 }); assert.deepEqual([at(0, 0).link, at(1, 7).link], [1, 0], 'pressing LINK there changes nobody');
  add(2, 7, 'stem'); assert.deepEqual([at(2, 7).link, at(2, 7).lvl], [0, 90]); assert.match(toasts.at(-1), /slot 8 cannot link/i);
  add(3, 2, 'stem'); assert.deepEqual([at(3, 2).link, at(3, 3).type], [1, 'eq'], 'a joiner elsewhere is linked');
  edit(3, 2, { link: 0 }); assert.deepEqual([at(0, 0).link, at(1, 7).link, at(2, 7).link], [0, 0, 0], 'LINK off goes to all');
});
test('moved out of slot 8 a STEM is linked again, moved into it it lets go; the group keeps its LINK and its insert', () => {
  const { P, add, edit, at } = app();
  add(0, 0, 'stem'); add(0, 1, 'eq'); add(1, 7, 'stem'); edit(0, 0, { link: 1 }); assert.deepEqual([at(0, 0).link, at(1, 7).link], [1, 0]);
  P.fxMove(1, 7, 3); assert.deepEqual([at(1, 3).link, at(1, 4) && at(1, 4).type], [1, 'eq'], 'back in the group');
  edit(0, 1, { treble: 200 }); assert.equal(at(1, 4).treble, 200, 'insert edits reach it'); edit(1, 3, { lvl: 50 }); assert.deepEqual([at(0, 0).lvl, at(0, 0).link], [50, 1]);
  P.fxMove(1, 3, 7); assert.deepEqual([at(1, 7).link, at(0, 0).link, at(0, 1).type], [0, 1, 'eq'], 'into slot 8');
  P.fxMove(1, 3, 7); assert.equal(at(1, 6).type, 'stem'); assert.deepEqual([at(1, 6).link, at(0, 0).link], [1, 1], 'pushed up out of slot 8 by another effect');
});
test('an effect dragged in behind a STEM that leaves slot 8 is kept; LINK pressed there takes the group’s insert and asks nothing', () => {
  const { P, add, edit, at, asked, toasts } = app();
  add(0, 0, 'stem'); add(0, 1, 'eq'); add(1, 7, 'stem'); edit(0, 0, { link: 1 }); add(1, 2, 'comp');
  P.fxMove(1, 2, 7); assert.deepEqual([at(1, 6).type, at(1, 6).link, at(1, 7).type], ['stem', 0, 'comp']); assert.match(toasts.join(' | '), /stays unlinked: linking it would replace/);
  edit(1, 6, { link: 1 }); assert.deepEqual([at(1, 7).type, at(0, 1).type, at(0, 0).link, at(1, 6).link], ['eq', 'eq', 1, 1]); assert.equal(asked.length, 0);
  // two held unlinked: LINK on one leaves the other, and the effect behind it, alone
  add(2, 7, 'stem'); add(2, 2, 'drive'); P.fxMove(2, 2, 7); add(3, 7, 'stem'); add(3, 2, 'comp'); P.fxMove(3, 2, 7); assert.deepEqual([at(2, 6).link, at(3, 6).link], [0, 0]);
  edit(2, 6, { link: 1 }); assert.deepEqual([at(2, 6).link, at(2, 7).type, at(3, 6).link, at(3, 7).type], [1, 'eq', 0, 'comp']);
  edit(0, 1, { treble: 77 }); assert.deepEqual([at(2, 7).treble, at(3, 7).type], [77, 'comp']);
});
test('a move copies nothing (stemRebase), and fxMove uses it', () => {
  const { P, add, edit, at } = app();
  add(0, 0, 'stem'); add(1, 0, 'stem'); edit(0, 0, { link: 1 }); add(0, 1, 'eq');
  const A = P.S.tfx[0], f = A.splice(1, 1)[0]; A.splice(3, 0, f); A.length = 8; P.stemRebase(A); P.stemSync();
  assert.equal(at(1, 1).type, 'eq');
  assert.match(H.read('index.html'), /function fxMove[\s\S]{0,400}stemMoved\(t, A\)/);
});
test('a loaded song whose members disagree is left alone until the next edit', () => {
  const { P, edit, at } = app();
  const j = copy(P.freshSong()); j.tfx[0][0] = { ...P.freshTfx('stem'), lvl: 10 }; j.tfx[1][0] = { ...P.freshTfx('stem'), lvl: 20 }; j.tfx[0][1] = P.freshTfx('eq');
  P.S = P.normSong(j); P.stemSync(); assert.deepEqual([at(0, 0).lvl, at(1, 0).lvl], [10, 20]);
  edit(1, 0, { lc: 9 }); assert.deepEqual([at(0, 0).lvl, at(0, 0).lc, at(1, 0).lvl], [20, 9, 20]);
});
test('group names: kept with the song only when set, 16 characters', () => {
  const { P } = app();
  const plain = JSON.stringify(P.songOut(P.normSong(copy(P.freshSong())))); assert.ok(!plain.includes('stemNm'));
  P.stemSetName(1, '  drums and percussion kit '); assert.equal(P.S.stemNm[0], 'drums and percus'); assert.equal(P.stemGrpName(1), '1 drums and percus'); assert.equal(P.stemGrpName(2), '2');
  const o = copy(P.songOut(P.S)); assert.deepEqual(copy(P.normSong(o).stemNm), copy(P.S.stemNm));
  P.stemSetName(1, ''); assert.ok(!('stemNm' in P.S));
});
test('songs load and save byte for byte: without STEM, and with it', () => {
  const { P } = app();
  const j = copy(P.songOut(P.normSong(copy(P.freshSong())))); j.tfx[0][0] = copy(P.freshTfx('eq'));
  assert.equal(JSON.stringify(P.songOut(P.normSong(copy(j)))), JSON.stringify(j));
  j.tfx[1][2] = copy(P.freshTfx('stem')); j.stemNm = ['drums', '', '', '', '', '', '', ''];
  const once = JSON.stringify(P.songOut(P.normSong(copy(j))));
  assert.equal(JSON.stringify(P.songOut(P.normSong(JSON.parse(once)))), once); assert.ok(!once.includes('_was'));
  assert.deepEqual(JSON.parse(once).tfx[1][2], j.tfx[1][2]);
});
test('pins: the funnel is first in saveSong (so it is one undo step), presets keep GROUP and LINK, the core has the map', () => {
  const src = H.read('index.html');
  assert.match(src, /function saveSong\(\)\{ try \{ stemSync\(\); \}[^\n]*try \{ markChange\(\);/);
  assert.match(src, /function fxChanged\(t\)\{ pumpSyncT\(t\); saveSong\(\)/);
  assert.match(src, /f\.type === 'stem' && \(q\.k === 'grp' \|\| q\.k === 'link'\)/);
  assert.ok(src.includes("stemNeedsPage() ? 'STEM needs the old engine'"), 'a native PLAY falls back');
  assert.match(H.read('core/seq-core.js'), /"stem":f => \[stemGain\(f\.lvl\), stemLcHz\(f\.lc\), stemHcHz\(f\.hc\)\]/);
});
// The native side (phase 5 stage S3): the client says STEM only with hello caps.stem, on an attached core.
test('native client: NC.stemOk follows hello caps.stem', () => {
  const C = H.read('thunder-core-client.js');
  assert.ok(C.includes('NC.stemOk = function () { return !!(NC.on && tc && NC.caps && NC.caps.stem === true); };'));
  // (the wasm parity job runs the suite in a copy of the tree without native/)
  if (require('fs').existsSync(require('path').join(__dirname, '../native/core/include/thunder/live.h'))) assert.ok(H.read('native/core/include/thunder/live.h').includes('#define THUNDER_LIVE_CAP2_STEM 32u'));
});
