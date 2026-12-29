// WALKING, RENDERING AND RE-SENDING THE SONG (audit D5, build 866). Written on the code BEFORE walkSong / renderPipe / rtResync existed and kept unchanged by that refactor:
//   1. every place that runs the sequencer to the end keeps its own caps, start row and options (a stand-in makeSeq that never ends);
//   2. RENDER SONG, RENDER STEMS and RENDER PART hand the player the same events and write the same files (the real sequencer on ELECTRO, a stand-in pass(); goldens in
//      tests/golden/render-walk.json. The real pass() needs a browser: tests/sweep/render-hash.mjs compares the audio itself);
//   3. every place that sends the whole song to the live engine again sends the same calls in the same order.
// The functions are taken by name; names the refactor adds are taken when they are there.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), crypto = require('node:crypto');
const H = require('./helpers'), X = require('./helpers/extract');
const has = n => X.parse('index.html').decl.has(n), HELPERS = ['walkSong', 'lenWalk', 'lenMark', 'renderPipe', 'rtResync'].filter(has);
const copy = o => JSON.parse(JSON.stringify(o)), tick = () => new Promise(r => setImmediate(r));
const sha = b => crypto.createHash('sha1').update(b).digest('hex').slice(0, 16);

// The named functions in one closure inside `ctx` (its globals are the stand-ins), with `lets` as their own file-level variables.
function take(ctx, want, lets = '') {
  if (!vm.isContext(ctx)) vm.createContext(ctx);
  return vm.runInContext(`(() => { ${lets}\n${X.extract('index.html', [...new Set([...HELPERS, ...want])])}\nreturn {${want.join(', ')}, ev: s => eval(s)}; })()`, ctx);
}

/* ---- 1. the caps ---- */
// A song that never ends: a step every `dt` s, each line `line` s long. calls: what makeSeq was asked for; n: the steps taken.
function endless(dt, line = dt, evs = () => []) {
  const f = (S, mode, o) => { let i = 0; f.calls.push({ S, mode, o: copy(o) });
    return { bpm: 120, time: 0, alive: () => true, step() { f.n++; const t = i++ * dt; this.time = i * dt; return { t, line, evs: evs(t), pos: [{ row: i % 7 }] }; } }; };
  f.calls = []; f.n = 0; return f;
}
const defined = o => JSON.parse(JSON.stringify(o));   // (an option that is undefined is an option not given)
const SEQ = (o, S) => ({ mode: 'song', o: defined(o), S });
const asked = f => ({ mode: f.calls[0].mode, o: f.calls[0].o, S: f.calls[0].S });

function lenRig(makeSeq) {
  const S = { renderFrom: 5, insts: [] }, q = []; let clock = 0;
  const ctx = { S, makeSeq, MT: 32, NT: 32, performance: { now: () => clock }, setTimeout: f => { q.push(f); return 1; }, songVer: 1, tp: { on: false }, COARSE: false, MID_PPQ: 480, audible: () => true };
  const f = take(ctx, ['songRemain', 'songLenTab', 'songLenTabAsync', 'songMidiEvents', 'lenFresh', 'lenTabOk'], 'let lenTab = null, lenBuild = null, lenVer = -1, lenS = null; const lenCache = new Map();');
  return { f, S, q, tick: ms => { clock += ms; } };
}
test('length readouts: 7200 s of song (to the end of the last line), or 200000 steps; from the row asked, without rendering chops', async () => {
  for (const [dt, line, steps, end] of [[100, 100, 72, 7200], [70, 100, 103, 7240], [0.001, 0.001, 200000, 200]]) {
    let m = endless(dt, line), r = lenRig(m); const secs = r.f.songRemain(9);
    assert.equal(m.n, steps, 'songRemain'); assert.ok(Math.abs(secs - end) < 1e-6); assert.deepEqual(asked(m), SEQ({ row: 9, once: true, sim: true }, r.S));
    assert.equal(r.f.songRemain(9), secs); assert.equal(m.calls.length, 1, 'kept until an edit');
    m = endless(dt, line); r = lenRig(m); const T = r.f.songLenTab(4);
    assert.equal(m.n, steps, 'songLenTab'); assert.ok(Math.abs(T.end - end) < 1e-6); assert.equal(T.at.size, 7); assert.deepEqual(asked(m), SEQ({ row: 4, once: true, sim: true }, r.S));
    m = endless(dt, line); r = lenRig(m); let done = 0; r.f.songLenTabAsync(4, () => done++); assert.equal(m.n, 0, 'nothing is run in the caller'); assert.equal(m.calls.length, 1, 'but the song is read there');
    while (r.q.length) r.q.shift()();
    assert.equal(done, 1); assert.equal(m.n, steps, 'songLenTabAsync'); assert.deepEqual(asked(m), SEQ({ row: 4, once: true, sim: true }, r.S));
    const A = r.f.ev('lenTab'); assert.equal(A.end, T.end); assert.equal(JSON.stringify([...A.at]), JSON.stringify([...T.at]));
  }
});
test('the sliced readout looks at the clock every 4 steps and stops for a newer job', () => {
  const m = endless(100), step0 = m; const r = lenRig((...a) => { const s = step0(...a), st = s.step; s.step = function () { r.tick(3); return st.call(this); }; return s; });
  let done = 0; r.f.songLenTabAsync(1, () => done++); r.q.shift()(); assert.equal(m.n, 4, '8 ms are over at the third step, seen at the fourth');
  r.q.shift()(); assert.equal(m.n, 8);
  r.f.songLenTabAsync(2, () => done++); r.q.shift()(); assert.equal(m.n, 8, 'the old job takes no more steps'); while (r.q.length) r.q.shift()();
  assert.equal(done, 2, 'its waiter is handed on'); assert.equal(r.f.ev('lenTab').top, 2); assert.equal(m.n, 8 + 72);
});
test('a sequencer that throws: the total reads 0, the tables keep what they had', () => {
  const bad = at => { const m = endless(1); return (...a) => { const s = m(...a), st = s.step; let i = 0; s.step = function () { if (i++ === at) throw new Error('x'); return st.call(this); }; return s; }; };
  assert.equal(lenRig(bad(5)).f.songRemain(0), 0);
  assert.equal(lenRig(bad(5)).f.songLenTab(0).end, 5);
  const r = lenRig(bad(5)); let done = 0; r.f.songLenTabAsync(0, () => done++); while (r.q.length) r.q.shift()(); assert.equal(done, 1); assert.equal(r.f.ev('lenTab').end, 5);
  const no = () => { throw new Error('no song'); }; assert.equal(lenRig(no).f.songRemain(0), 0); assert.equal(lenRig(no).f.songLenTab(0).end, 0);
  const q = lenRig(no); q.f.songLenTabAsync(0, () => done++); while (q.q.length) q.q.shift()(); assert.equal(done, 2); assert.equal(q.f.ev('lenTab').end, 0);
});
test('MIDI export: 1200 s of the sequencer\'s time, or 200000 steps, from RENDER FROM, without rendering chops', () => {
  for (const [dt, steps] of [[100, 12], [0.001, 200000]]) { const m = endless(dt), r = lenRig(m); r.f.songMidiEvents(); assert.equal(m.n, steps); assert.deepEqual(asked(m), SEQ({ row: 5, once: true, sim: true }, r.S)); }
  assert.equal(lenRig(() => ({ alive: () => false, time: 0, bpm: 120 })).f.songMidiEvents(), null, 'an empty row');
});

/* ---- 2. the renders ---- */
const E = JSON.parse(H.read('sounds/ELECTRO.thunder'));
const PURE = ['clamp', 'int', 'hx', 'hp', 'd2', 'rS', 'curve', 'safe', 'isNote', 'rowNote', 'isSyn', 'NPAD', 'NCOL', 'IC', 'ntr', 'plen', 'PROWS', 'tName', 'audible', 'freshPhrase', 'blankRow', 'blockMuted', 'stemName', 'busStemPlan', 'wavN', 'RENDER_CANCEL'];
let SONG = null;
function song() {
  if (!SONG) { const P = X.runClosure('index.html', ['normSong'], { console, setTimeout() {}, clearTimeout() {}, Float32Array, localStorage: { getItem: () => null, setItem() {} }, tpLog() {}, document: { addEventListener() {} } }, { stop: ['S', 'localStorage', 'tpLog'] });
    SONG = copy(P.normSong(copy(E.song))); }
  return copy(SONG);
}
// A stand-in for pass(): repeatable noise that falls away after `N - tail`, so the trim, the fade, the peak and the normalise all have work to do.
function noise(N, keep) { let s = 1 + [...keep].reduce((a, t) => a * 33 + t, 7) >>> 0; const g = keep.size === 1 ? 0.3 : 0.6, end = Math.round(N * 0.8);
  return [0, 1].map(() => { const d = new Float32Array(N); for (let i = 0; i < N; i++) { s = Math.imul(s, 1664525) + 1013904223 >>> 0; d[i] = i < end ? (s / 4294967296 - 0.5) * 2 * g : 0; } return d; }); }
const flat = evs => JSON.stringify(evs, (k, v) => typeof v === 'number' ? Math.round(v * 1e6) / 1e6 : v instanceof Set || Object.prototype.toString.call(v) === '[object Set]' ? [...v] : v);
function renderRig(o = {}) {
  const ctx = H.workletScope({ Math: Object.assign(Object.create(Math), {}) }); let s = 0x2545F491;
  ctx.Math.random = () => { let x = s += 0x6D2B79F5; x = Math.imul(x ^ x >>> 15, x | 1); x ^= x + Math.imul(x ^ x >>> 7, x | 61); return ((x ^ x >>> 14) >>> 0) / 4294967296; };
  vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' });
  renderRig.ctx = ctx; const S = song(); if (o.edit) o.edit(S);
  const log = { toasts: [], files: [], passes: [], prog: [], seeds: [], asked: [], native: 0, rest: [], evs: [] };
  const kit = { voices: E.kit.voices.map(v => ({ name: v.name, len: v.len || 0.5, layers: [{ on: true }], sel: 0 })) };
  ctx.__S = S; ctx.__kit = kit; vm.runInContext('S = __S; kit = __kit; TFX = {}; globalThis.__makeSeq = makeSeq;', ctx);
  const real = ctx.__makeSeq;
  Object.assign(ctx, { ex: { sr: 8000, bits: 16, norm: true }, view: 'tracker', tv: 'song', selA: null, cs: { song: { x: 0, y: 40 } }, cTrack: 0, cPhrase: 0, cur: 3, stepDec: false, slotHeld: null, inAI: false, log,
    __mk: (Sx, m, q) => { log.asked.push({ part: Sx !== S, mode: m, o: copy(q) }); return (o.makeSeq || real)(Sx, m, q); },
    toast: t => log.toasts.push(t), toastErr: t => log.toasts.push('ERR ' + t), pickOut: async () => ({ dl: true }), writeOut: async (to, name, blob) => log.files.push([name, blob]), deliver: async (name, blob) => log.files.push([name, blob]),
    Blob: class { constructor(p) { this.p = p; } }, zipBlob: f => f.map(x => [x.name, sha(x.data)]), tStop: () => log.rest.push('stop'), draw: () => log.rest.push('draw'), saveSong: () => {}, idle: async () => {},
    rprog: { n: 0, open: (t, n) => log.prog.push(['open', t, n]), close: () => log.prog.push(['close']), step(i, l) { log.prog.push(['step', Math.round(i * 1000) / 1000, l, Math.round(this.n * 1000) / 1000]); }, set: f => log.prog.push(['set', Math.round(f * 1000) / 1000]), check() { if (o.cancelAt && log.prog.length >= o.cancelAt) throw new Error('render-cancelled'); } },
    rsGet: () => 4242, rsLastPut: v => log.seeds.push(v), renderNative: async () => { log.native++; return !!o.native; }, busPlan: () => o.bus || { pure: new Set(), feeds: new Map(), targets: new Map() },
    hasTailAny: A => (A || []).some(f => f && f.type === 'delay'), chainsFeed: t => !!(S.chainOn && S.chainOn[t]), padRender: async (v, sr, hold) => ({ d: new Float32Array(Math.round(sr * (0.2 + (v.name.length % 5) * 0.3 + (hold || 0) * 0.1))), d2: null }), renderGetB: () => () => null,
    askPick: async () => 0, askText: async () => null, freeSlot: () => -1, nslots: () => 40, assignSample: (pad, d, sr, name, d2) => log.files.push(['slot ' + pad + ' ' + name, [sha(Buffer.from(d.buffer)), sha(Buffer.from(d2.buffer))]]),
    pass: async (evs, keep, N, sr, getB, lim, mfx) => { log.evs.push(evs); log.passes.push({ n: evs.length, evs: sha(flat(evs)), keep: [...keep].join(), N, sr, lim: !!lim, mfx: !!mfx, seed: f.ev('rsActive'), types: [...new Set(evs.map(e => e.type))].sort().join(), t0: evs.filter(e => e.t === 0).length }); if (f.ev('passProg')) f.ev('passProg')(0.5); return (o.pass || noise)(N, keep); } });
  // (the sequencer's own copy keeps its scope; the page's functions get theirs, and __mk as makeSeq so what they ask for is seen)
  const f = take(ctx, ['renderOut', 'renderPart', 'renderScope', 'chaseEvs', 'CHASE_T', 'selRect', ...PURE], 'let rendering = false, lastR = null, rsActive = null, passProg = null; const makeSeq = __mk;');
  return { f, S, log, ctx, kit };
}
const fileSum = L => L.map(([n, b]) => n + ' ' + sha(Buffer.from(JSON.stringify(b.p ? [...b.p].map(x => sha(x)) : b))));
const sum = r => copy({ asked: r.log.asked, passes: r.log.passes, files: fileSum(r.log.files), toasts: r.log.toasts, prog: sha(JSON.stringify(r.log.prog)), seeds: r.log.seeds });
const goldens = {}; const G = (k, r) => { const s = sum(r); for (const q in s) goldens[k + ' · ' + q] = JSON.stringify(s[q]); return s; };

test('RENDER SONG and STEMS from the top of the last rows: seeded, chased, every event to the player, normalised to the peak', async () => {
  const from = S => { S.renderFrom = S.song.reduce((a, r, y) => r.some(v => v >= 0) ? y : a, 0) - 1; };
  let r = renderRig({ edit: from }); await r.f.renderOut(false); let g = G('song', r);
  assert.equal(g.asked.length, 2, 'the song, then the CHASE run'); assert.deepEqual(g.asked[0].o, { row: r.S.renderFrom, once: true, seed: 4242 }); assert.deepEqual(g.asked[1].o, { row: 0, once: true, seed: 4242 });
  assert.equal(g.passes.length, 1); assert.equal(g.passes[0].seed, 4242, 'rsActive while it renders'); assert.ok(g.passes[0].n > 100); assert.equal(g.files.length, 1); assert.deepEqual(g.seeds, [4242]); assert.equal(r.f.ev('rsActive'), null); assert.equal(r.f.ev('rendering'), false);
  r = renderRig({ edit: from }); await r.f.renderOut(true); g = G('stems', r); assert.ok(g.passes.length > 5); assert.ok(g.passes.slice(1).every(p => !p.lim && !p.mfx && p.N === g.passes[0].N && p.evs === g.passes[0].evs), 'stems: the same events, no limiter, no master effects');
  r = renderRig({ edit: S => { from(S); S.mst.lim.on = !S.mst.lim.on; } }); await r.f.renderOut(false); G('song, the mastering limiter the other way', r);
  r = renderRig({ edit: S => { from(S); S.tfx = S.tfx.map(() => []); S.mfx = []; S.chainOn = []; } }); await r.f.renderOut(false); G('song, no tails', r);
});
test('RENDER SONG: an empty start row, no notes, all muted, handed to the native engine, cancelled', async () => {
  for (const [k, o] of Object.entries({ 'empty row': { edit: S => { S.renderFrom = 200; } }, 'no notes': { edit: S => { S.renderFrom = 39; S.phrases = S.phrases.map(p => p && p.map(x => x.map(() => -1))); } },
    muted: { edit: S => { S.renderFrom = 39; S.mix.forEach(m => { m.mute = true; m.solo = false; }); } }, native: { native: true, edit: S => { S.renderFrom = 39; } }, cancelled: { cancelAt: 4, edit: S => { S.renderFrom = 39; } } })) {
    const r = renderRig(o); await r.f.renderOut(false); const g = G('song: ' + k, r); assert.equal(g.files.length, 0, k); assert.equal(g.passes.length, 0, k); assert.equal(r.log.native, k === 'native' || k === 'cancelled' ? 1 : 0, k); assert.equal(r.f.ev('rendering'), false); assert.equal(r.f.ev('passProg'), null);
  }
});
test('RENDER PART: a phrase, song rows and to a slot: seeded, song rows chased from the rows above, only its tracks', async () => {
  const at = (r, o) => Object.assign(r.ctx, o);
  let r = renderRig(); at(r, { tv: 'phrase', cPhrase: r.S.chains[r.S.song[5][0]][0][0], cTrack: 0 }); await r.f.renderPart('wav'); let g = G('part: phrase', r);
  assert.equal(g.asked.length, 1, 'no CHASE run: a phrase has no song position'); assert.deepEqual(g.asked[0], { part: true, mode: 'song', o: { row: 0, once: true, seed: 4242 } }); assert.equal(g.passes.length, 1); assert.equal(g.passes[0].seed, 4242); assert.equal(r.f.ev('rsActive'), null); assert.equal(g.passes[0].keep, '0'); assert.equal(g.passes[0].mfx, false); assert.equal(g.passes[0].lim, false); assert.equal(g.files.length, 1);
  assert.deepEqual(r.log.prog, [], 'no progress window');
  r = renderRig(); at(r, { cs: { song: { x: 0, y: 30 } } }); await r.f.renderPart('wav'); g = G('part: song row', r); assert.deepEqual(g.asked, [{ part: true, mode: 'song', o: { row: 30, once: true, seed: 4242 } }, { part: false, mode: 'song', o: { row: 0, once: true, seed: 4242 } }], 'its own row, then the CHASE run over the real song'); assert.equal(g.passes[0].mfx, true); assert.equal(g.passes[0].lim, !!r.S.limiter); assert.ok(g.passes[0].keep.split(',').length > 3);
  r = renderRig({ edit: S => { S.mst.on = true; S.mst.lim.on = true; S.mix[1].mute = true; } }); at(r, { cs: { song: { x: 2, y: 31 } }, selA: { v: 'song', x: 0, y: 30 } }); await r.f.renderPart('pad'); g = G('part: rows to a slot, mastered', r); assert.equal(g.files.length, 1); assert.equal(g.passes[0].keep, '0,2');
  r = renderRig({ pass: N => [new Float32Array(N), new Float32Array(N)] }); at(r, { cs: { song: { x: 0, y: 30 } } }); await r.f.renderPart('wav'); g = G('part: silent', r); assert.equal(g.files.length, 0); assert.match(g.toasts.at(-1), /silent/);
  r = renderRig({ pass: () => { throw new Error('boom'); } }); await r.f.renderPart('wav'); g = G('part: failed', r); assert.match(g.toasts.at(-1), /^ERR Render failed: boom/); assert.equal(r.f.ev('rendering'), false); assert.equal(r.f.ev('rsActive'), null);
});
/* RENDER PART is seeded and chased (22 Dec). A song made for it: HUMAN on every instrument, a CHA on every note, and above the part (row 29) an SED and a FXO that turns slot 1 off on track 0, a TVL on
   track 1, a VOL and a TCH in the master column, SKP on track 2 and a muted block. The yardstick is RENDER SONG with RENDER FROM = the part's first row. */
function partSong(more) {
  return S => {
    const X = vm.runInContext('({FXC, FX0, RW, MT})', renderRig.ctx), I = n => X.FXC.indexOf(n), blank = () => Array.from({ length: 256 }, () => new Array(X.RW).fill(-1));
    S.insts.forEach(i => { if (i) { i.hut = 30; i.huv = 50; } });
    S.phrases = S.phrases.map(p => p && p.map(r => { r = r.slice(); if (r[0] >= 0 && r[X.FX0] < 0) { r[X.FX0] = I('CHA'); r[X.FX0 + 1] = 160; } return r; }));
    let next = Math.max(S.chains.length, S.phrases.length);   // (ELECTRO uses every chain and phrase: new ones go after its lists)
    const put = (row, t, cmds) => { const id = next++, p = blank(); cmds.forEach(([n, v], i) => { p[i >> 1][X.FX0 + (i & 1) * 2] = I(n); p[i >> 1][X.FX0 + (i & 1) * 2 + 1] = v; assert.ok(I(n) >= 0, n); });
      S.phrases[id] = p; S.plen[id] = S.plen[S.chains[S.song[row].find(v => v >= 0)][0][0]] || 16; S.chains[id] = Array.from({ length: 16 }, (_, k) => k ? [-1, 0] : [id, 0]); S.song[row][t] = id; };
    put(29, 0, [['SED', 0x21], ['FXO', 0x10], ['GAT', 0x03]]); put(29, 1, [['TVL', 0x40]]); put(29, X.MT, [['VOL', 0x70], ['TCH', 0xC0]]); put(29, 2, [['SKP', 1]]);
    S.smute[30] |= 1 << 4;
    if (more) more(S, put);
  };
}
const partRun = async (at, edit, fn = f => f.renderPart('wav')) => { const r = renderRig({ edit: partSong(edit) }); Object.assign(r.ctx, at); await fn(r.f); assert.equal(r.log.evs.length, 1, r.log.toasts.join()); return r; };
const rows = (y0, y1, x0 = 0, x1 = 32) => ({ cs: { song: { x: x1, y: y1 } }, selA: { v: 'song', x: x0, y: y0 } });
test('RENDER PART: the same part twice is the same render, song rows and a phrase, with HUMAN and chance in it; another seed is another one', async () => {
  for (const [k, at] of [['rows', rows(30, 31)], ['phrase', { tv: 'phrase', cPhrase: song().chains[song().song[5][0]][0][0], cTrack: 0 }]]) {
    // Math.random is moved on before the second one: nothing of the render may come from it
    const go = async (seed, skip) => { const r = renderRig({ edit: partSong() }); Object.assign(r.ctx, at, { rsGet: () => seed }); for (let i = 0; i < skip; i++) r.ctx.Math.random(); await r.f.renderPart('wav'); assert.equal(r.log.passes[0].seed, seed, k + ': rsActive while it renders'); assert.equal(r.f.ev('rsActive'), null, k + ': and not after');
      return [flat(r.log.evs[0]), fileSum(r.log.files)]; };
    const a = await go(5, 0); assert.deepEqual(await go(5, 7), a, k); assert.notEqual((await go(6, 0))[0], a[0], k);
  }
});
test('RENDER PART of song rows plays what RENDER SONG plays there from RENDER FROM: notes, chance, HUMAN and the effect state', async () => {
  const p = await partRun(rows(30, 31)), s = await partRun({}, S => { S.renderFrom = 30; }, f => f.renderOut(false));
  const P = p.log.evs[0], end = Math.max(...P.filter(e => e.type === 'beat').map(e => e.t)) + 1e-9, S = s.log.evs[0].filter(e => e.t <= end);
  const kept = new Set(p.log.passes[0].keep.split(',').map(Number)), mine = L => L.filter(e => e.track == null || e.track === 32 || kept.has(e.track));
  assert.ok(P.filter(e => e.type === 'note').length > 20); assert.equal(flat(P.filter(e => e.t <= end)), flat(mine(S)));
  // and it is the chase that gives it: the state above the part is there
  const at0 = (type, track) => P.filter(e => e.type === type && e.track === track && e.t === 0);
  for (const x of ['sw0=0', 'gat=3']) assert.ok(at0('fxc', 0).some(e => e.p + '=' + e.v === x), x); assert.equal(at0('tvl', 1).length, 1); assert.ok(P.some(e => e.type === 'mvol' && e.t === 0));
});
test('RENDER PART: an effect switched off above the part is off in it; only the part\'s tracks and the master are chased; the top row has nothing to chase', async () => {
  let r = await partRun(rows(30, 30, 0, 0)); let e = r.log.evs[0];
  assert.equal(r.log.passes[0].keep, '0'); assert.ok(e.some(x => x.type === 'fxc' && x.track === 0 && x.p === 'sw0' && x.v === 0 && x.t === 0), 'slot 1 is off from the start'); assert.ok(e.some(x => x.type === 'mvol'), 'the master VOL'); assert.ok(!e.some(x => x.type === 'tvl'), 'track 1 is not in the part');
  r = await partRun({ cs: { song: { x: 0, y: 0 } } }); assert.deepEqual(r.log.asked.map(a => a.o.row), [0], 'no CHASE run from the top row');
  r = await partRun({ tv: 'phrase', cPhrase: song().chains[song().song[5][0]][0][0], cTrack: 0 }); assert.equal(r.log.asked.length, 1); assert.ok(!r.log.evs[0].some(x => x.type === 'fxc' || x.type === 'mvol'), 'a phrase has no song position: no chase');
});
test('RENDER PART: JMP and block mutes are read at the rows\' own numbers', async () => {
  // JMP 1F on row 1E goes to row 1F (row numbers in the stand-in used to start at 0, so it went to an empty row and the part ended there)
  const j = (S, put) => put(30, 32, [['JMP', 31]]), notes = r => flat(r.log.evs[0].filter(e => e.type === 'note'));
  assert.equal(notes(await partRun(rows(30, 31), j)), notes(await partRun(rows(31, 31), j)));
  const m = await partRun(rows(30, 30), (S, put) => { put(30, 32, [['VOL', 0x11]]); S.smuteM = [30]; }), u = await partRun(rows(30, 30), (S, put) => { put(30, 32, [['VOL', 0x11]]); S.smuteM = [0]; });
  assert.equal(m.log.evs[0].filter(e => e.type === 'mvol').length, 1, 'muted: only the chased VOL'); assert.equal(u.log.evs[0].filter(e => e.type === 'mvol').length, 2);
});
test('the caps of the renders: 1200 s for the song, 600 s for a part, 100000 steps for both', async () => {
  const note = t => t === 0 ? [{ type: 'note', t: 0, pad: 0, track: 0, rate: 1, vel: 1, ii: 0 }] : [];
  for (const [fn, dt, steps] of [['renderOut', 100, 12], ['renderPart', 100, 6], ['renderOut', 0.001, 100000], ['renderPart', 0.001, 100000]]) {
    const m = endless(dt, dt, note), r = renderRig({ makeSeq: m, pass: () => [new Float32Array(64).fill(0.5), new Float32Array(64)] }); r.ctx.ex.sr = 10; r.ctx.cs.song.y = 0;   // (a part from the top row: this stand-in never gets past a row, so a CHASE run would go to its own cap)
    await r.f[fn](fn === 'renderOut' ? false : 'wav');
    assert.equal(m.n, steps, fn + ' ' + dt); assert.equal(r.log.passes.length, 1);
  }
});
test('the renders match the goldens (events to the player, lengths, files, messages, progress)', () => { const g = H.golden('render-walk', goldens); assert.deepEqual(g.diff || [], []); });

/* ---- 3. the whole song to the live engine again ---- */
function liveRig() {
  const log = [], chn = () => { const c = {}; let v = 'old'; Object.defineProperty(c, '_sent', { get: () => v, set: x => { v = x; log.push('sent=' + x); } }); return { chn: c }; };
  const L = n => (...a) => { log.push(n + (a.length ? ' ' + a.join() : '')); };
  return { log, g: { rt: { pl: { buses: [chn(), null, {}, chn()], applyMix: L('applyMix') } }, rtAllFx: L('rtAllFx'), rtRoute: L('rtRoute'), mstSync: L('mstSync'), pumpSyncT: L('pumpSyncT'), tpLog: L('tpLog') } };
}
const NOP = () => {}, SENT = ['sent=null', 'sent=null'];
const sceneS = () => ({ song: [[0]], chainPatch: null, bpm: 120 });
test('undo / redo and RELOAD: the chains patch, effects, route, mix and mastering, in that order', () => {
  for (const fn of ['undoStep', 'perfSongIn']) {
    const { log, g } = liveRig(), S = sceneS(), was = JSON.stringify(S); S.bpm = 99;
    const f = take(Object.assign(g, { performance, S, JSON, undoHeld: false, undoWant: false, undoQuiet: false, recTake: null, recEndTake: NOP, kitFlush: NOP, undo: { past: [{ k: 'S', j: was }], future: [], cur: JSON.stringify(S), busy: false, pend: false }, normSong: x => x, CH: {}, chApi: () => null, chainsDropFrame: NOP, saveSong: NOP, draw: NOP, toast: NOP, clamp: (v, a, b) => Math.min(b, Math.max(a, v)),
      cs: { song: { top: 0 } }, arrGrid: {}, arrRowAt: () => 0, arrRows: () => 4, arrKeepOff: 0, PumpFX: { _notifyAll: NOP }, clearTimeout: NOP, setTimeout: NOP, flushSong: NOP, kitUndoReset: NOP, console }), [fn]);
    if (fn === 'undoStep') f.undoStep(-1); else f.perfSongIn(was);
    assert.equal(S.bpm, 120); assert.deepEqual(log, [...SENT, 'rtAllFx', 'rtRoute', 'applyMix', 'mstSync'], fn);
    g.rt = null; log.length = 0; if (fn === 'undoStep') f.undoStep(1); else f.perfSongIn(was); assert.deepEqual(log, [], fn + ': no engine yet');
  }
});
test('a song opened: the same without the mastering (that is asked for on its own, a moment later)', () => {
  const { log, g } = liveRig(), later = [];
  const f = take(Object.assign(g, { S: sceneS(), songRelease: NOP, undo: {}, tStop: NOP, lpSelClear: NOP, tp: {}, freeBt: 0, pendPlace: null, sectPicked: 0, lastChord: 0, lastOff: 0, irsAdopt: NOP, NCON: () => false, irsResolve: NOP, swingNote: NOP, scNote: NOP, projSet: NOP, resetCursors: NOP, last: {}, phraseToCursor: NOP, CH: {}, chainsDropFrame: NOP,
    saveSong: NOP, draw: NOP, toast: NOP, PumpFX: { clearLast: NOP, _notifyAll: NOP }, setTimeout: h => later.push(h) }), ['setSong']);
  f.setSong(sceneS(), ''); assert.deepEqual(log, [...SENT, 'rtAllFx', 'rtRoute', 'applyMix']); log.length = 0; later.forEach(h => h()); assert.deepEqual(log, ['mstSync']);
});
function tracksRig(edit) {
  const { log, g } = liveRig(); if (edit) edit(g, log); const S = Object.assign(sceneS(), { ntr: 16 });
  const f = take(Object.assign(g, { S, vtrk: false, NT: 4, MT: 4, tracksCheck: () => ({ why: '', n0: 16, m0: 8, n1: 18, plan: { P: [], h1: null } }), ntrRemap: () => t => t, cTrack: 0, cFxT: 0, cs: { song: { x: 0 }, mixer: { x: 0 } }, tp: {}, busPlanH: null, CH: {}, chainsDropFrame: NOP, PumpFX: { _notifyAll: NOP } }), ['setTracks']);
  try { f.setTracks(9, 9); } catch (e) { /* the voices of the new tracks come after the re-send and need the kit */ } return log;
}
test('MONO / POLY count changed: every track\'s pump effects first, no mastering; a failure is logged and goes no further', () => {
  assert.deepEqual(tracksRig(), [...SENT, 'pumpSyncT 0', 'pumpSyncT 1', 'pumpSyncT 2', 'pumpSyncT 3', 'pumpSyncT 4', 'rtAllFx', 'rtRoute', 'applyMix']);
  assert.deepEqual(tracksRig((g, log) => { g.pumpSyncT = t => { log.push('p' + t); throw new Error('no'); }; g.rtRoute = () => { throw new Error('bad'); }; }), [...SENT, 'p0', 'p1', 'p2', 'p3', 'p4', 'rtAllFx', 'tpLog tracks: re-routing the sound,Error: bad']);
});
test('LOAD PART (scenes): effects and mix only: no chains patch, no rtRoute, no mastering', () => {
  const { log, g } = liveRig(), S = Object.assign(sceneS(), { mix: [{ vol: 1, pan: 1 }], tfx: [[]], mfx: [], insts: [], parts: [{ insts: [], mix: [[200, 128]], fx: {} }] });
  const f = take(Object.assign(g, { S, clamp: (v, a, b) => Math.min(b, Math.max(a, v)), int: (v, d) => Number.isFinite(v) ? v : d, MT: 32, TFX: {}, saveSong: NOP, draw: NOP, toast: NOP }), ['partLoad']);
  f.partLoad(0); assert.equal(S.mix[0].vol, 200); assert.deepEqual(log, ['rtAllFx', 'applyMix']);
  g.rt = null; log.length = 0; f.partLoad(0); assert.deepEqual(log, []);
});
