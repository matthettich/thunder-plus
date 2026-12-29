// REC-NATIVE (docs/port/REC-NATIVE.md on `native`): tracker REC on the native engine.
//  (1) the client sends the COUNT-IN with `play` (ci, beats) only to a shell whose hello says caps.countIn and caps.metro; NC.countInOk() says so.
//  (2) the page: a count-in no longer hands PLAY to the old engine when the client can send it; the native run's begin works out the beats as tStart does (REC on, from stopped, not slaved).
//  (3) notes played during a native run land on the step heard: the native playhead's steps feed rec.hist (recHistNat), and recLive / recOff read the press on the same clock (performance.now()).
// No browser: the client runs in a vm with a fake host and core (as native-client-metro.test.js); the page functions are taken from index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), SRC = H.read('index.html');

function rig({ caps, countIn = 0 } = {}) {
  let id = 0; const handlers = {}, sent = [], tm = new Map(); let ci = countIn;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  let played = 0;
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => 5000, prerender() {}, build: () => 769, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, metro: () => ({ on: false, lvl: 0.6 }), countIn: () => ci, played: () => { played++; } };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  return { NC: sb.__thunderClient, host, emit, sent, setCi: v => { ci = v; }, played: () => played };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
async function play(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); await flush(); r.NC.start('song', { row: 0 }); await flush(); return r; }
const plays = r => r.sent.filter(m => m.t === 'play');

test('caps.countIn + caps.metro: `play` carries ci (the count-in beats)', async () => {
  const r = await play({ caps: { metro: true, countIn: true }, countIn: 4 });
  assert.equal(r.NC.countInOk(), true);
  assert.equal(plays(r).length, 1); assert.equal(plays(r)[0].ci, 4);
  assert.equal(r.played(), 1, 'host.played runs after play (the page starts the COUNT display there)');
});
test('no count-in wanted: no ci key', async () => {
  const r = await play({ caps: { metro: true, countIn: true }, countIn: 0 });
  assert.equal(plays(r).length, 1); assert.ok(!('ci' in plays(r)[0]));
});
test('ci is clamped to 8', async () => {
  const r = await play({ caps: { metro: true, countIn: true }, countIn: 12 });
  assert.equal(plays(r)[0].ci, 8);
});
test('a shell without caps.countIn (or without the click) is never sent ci, and countInOk is false', async () => {
  for (const caps of [{ metro: true }, { countIn: true }, {}]) {
    const r = await play({ caps, countIn: 4 });
    assert.equal(r.NC.countInOk(), false, JSON.stringify(caps));
    assert.equal(plays(r).length, 1); assert.ok(!('ci' in plays(r)[0]), JSON.stringify(caps));
  }
});

test('the page: the count-in falls back only when the client cannot send it; begin and the host hooks', () => {
  assert.match(SRC, /rec\.on && recS\.cnt > 0 && !tp\.on && !mx\.slave && !ncCountInOk\(\) \? 'the REC count-in needs the old engine'/);
  assert.match(SRC, /const ncCi = rec\.on && recS\.cnt > 0 && !mx\.slave && !wasOn && ncCountInOk\(\) \? recS\.cnt \* 4 : 0; rec\.hist = \[\];/);
  assert.match(SRC, /Object\.assign\(tp, \{ncCi, on:true, mode, seq,/);
  assert.match(SRC, /countIn:\(\) => \(tp\.nc && tp\.ncCi\) \| 0,/);
  assert.match(SRC, /played:\(\) => \{ if \(tp\.nc\)\{ tp\.ncP = performance\.now\(\); if \(tp\.ncCi > 0\) ncCountIn\(tp\.ncCi\); \} \},/);
  assert.match(SRC, /row:it => \{ if \(!tp\.nc \|\| !tp\.on \|\| !it\) return; if \(rec\.on\) recHistNat\(it\);/);
  assert.match(SRC, /const at = recStep\(tp\.nc \? \(ts \|\| performance\.now\(\)\) \/ 1000 : p2a\(ts \|\| performance\.now\(\)\), tr\);/);
  assert.match(SRC, /const at = recStep\(tp\.nc \? performance\.now\(\) \/ 1000 : p2a\(performance\.now\(\)\), r0\.tr\);/);
});

// the page's recHistNat and recStep, run on a native run's playhead items
function fnSrc(name) { const i = SRC.indexOf('function ' + name + '('); assert.ok(i >= 0, name); const j = SRC.indexOf('\n}\n', i); return SRC.slice(i, j + 2); }
function pageRec(track = 1, q = 1) {
  const ctx = { rec: { hist: [] }, recS: { q }, TICKS: 6, S: { bpm: 120 }, recTrack: () => track, plpbOf: () => 4, clamp: (v, a, b) => Math.max(a, Math.min(b, v)) };
  vm.createContext(ctx); vm.runInContext(fnSrc('recHistNat') + fnSrc('recStep'), ctx);
  return ctx;
}
const item = (t, track, step, phrase = 7) => { const pos = new Array(33).fill(null); pos[track] = { row: 0, cr: 0, step, sect: 3, phrase }; return { t, pos, bpm: 120, tks: 6, line: 0.125 }; };
test('recHistNat + recStep: a press lands on the step heard at that moment (STEP and TICKS timing)', () => {
  const c = pageRec(1, 1);
  for (let s = 0; s < 16; s++) c.recHistNat(item(10 + s * 0.125, 1, s));   // 120 bpm, lpb 4: a step every 0.125 s
  c.recHistNat(item(10.25, 1, 2));   // a repeat of a row already logged: not twice
  assert.equal(c.rec.hist.length, 16);
  assert.deepEqual(JSON.parse(JSON.stringify(c.recStep(10.25, 1))), { ph: 7, y: 2, del: 0 });
  assert.deepEqual(JSON.parse(JSON.stringify(c.recStep(10.25 + 0.07, 1))), { ph: 7, y: 3, del: 0 }, 'past half a step: the next one (STEP)');
  assert.equal(c.recStep(9, 1), null, 'before the first step (counting in): nothing');
  const t = pageRec(1, 0);
  for (let s = 0; s < 4; s++) t.recHistNat(item(10 + s * 0.125, 1, s));
  assert.deepEqual(JSON.parse(JSON.stringify(t.recStep(10.125 + 0.125 / 6 * 2 + 1e-4, 1))), { ph: 7, y: 1, del: 2 }, 'TICKS: two ticks late is DEL 02');
});
test('recHistNat: other tracks and rows out of order', () => {
  const c = pageRec(2);
  c.recHistNat(item(10, 1, 0)); assert.equal(c.rec.hist.length, 0, 'the recording track has no entry in this row');
  c.recHistNat(item(10.25, 2, 2)); c.recHistNat(item(10.125, 2, 1)); c.recHistNat(item(10.375, 2, 3));
  assert.deepEqual(c.rec.hist.map(e => e.y), [1, 2, 3], 'kept in time order');
  for (let s = 4; s < 200; s++) c.recHistNat(item(10 + s * 0.125, 2, s % 16));
  assert.ok(c.rec.hist[0].t >= 10 + 199 * 0.125 - 8 - 1e-9, 'older than 8 s: dropped');
});

// ---- part (b): PATTERN takes on the desktop shell's own input (REC-NATIVE 2 (b)) ----
test('(b) NC.nsOfPage: the shell clock of a page time, null before the first clock pair', async () => {
  const r = rig({ caps: { metro: true } }); await r.NC.attach(r.host);
  assert.equal(r.NC.nsOfPage(5000), null);
  r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); await flush();
  assert.equal(r.NC.nsOfPage(5000), 100e9);
  assert.equal(r.NC.nsOfPage(5250), 100.25e9, 'a page ms is 1e6 ns');
  assert.equal(r.NC.nsOfPage(NaN), null);
});
test('(b) the page wiring: armed with R.nat, the native playhead feeds rcdStep, blocked() lets it stay native', () => {
  assert.match(SRC, /if \(rcdSet\.mode === 'free'\)\{ RCD\.on = true;/);
  assert.doesNotMatch(SRC, /not cut at pattern edges yet/);
  assert.match(SRC, /nat:!!\(RCD\.io && RCD\.io\.nat\), nc:playing \? !!tp\.nc : null\}/);
  assert.match(SRC, /if \(rec\.on\) recHistNat\(it\); if \(RCD\.sync\) rcdStep\(it\);/);
  assert.match(SRC, /blocked:\(\) => \(RCD\.sync \|\| RCD\.starting\) && !\(RCD\.sync && RCD\.sync\.nat\) \? 'a pattern recording take needs the old engine'/);
  assert.match(SRC, /RCD\.natMap = h0 > 0 \? \{hostNs:h0, latS:0\} : \{hostNs:nat\.startNs \|\| 0, latS:nat\.opened\.latencyMs \/ 1000\}/);   // build 794: the take's hostNs0 (latency inside it) first
  assert.match(SRC, /if \(R\.nc == null\) R\.nc = !!tp\.nc;/);
});
function pageCut({ off = 100, nc = true } = {}) {
  const ctx = { RCD: { natMap: { hostNs: 200e9, latS: 0.01 }, natSr: 48000, io: { sr: 48000 } }, NC: () => ({ nsOfPage: ms => (ms - off) * 1e6 }), rcdLat: () => 0.002, a2p: t => t * 1000 + 7 };
  vm.createContext(ctx); vm.runInContext(SRC.slice(SRC.indexOf('const rcdPerfS'), SRC.indexOf('function rcdEndAt')) , ctx);
  return ctx;
}
test('(b) rcdNatCut: heard page seconds -> frames of the take (shell clock, input latency, EXTRA LATENCY)', () => {
  const c = pageCut();
  // page time 300.5 s -> ns (300500-100)*1e6 = 300.4e9; frame 0 at 200e9: 100.4 s after; +12 ms
  const r = c.rcdNatCut({ nc: true }, 300.5, 301.5);
  assert.equal(r.fa, Math.round((100.4 + 0.012) * 48000));
  assert.equal(r.fb - r.fa, 48000, 'one second of page time is one second of frames');
  const p = c.rcdNatCut({ nc: false }, 300.493, 301.493);   // a page-engine run: audio time t -> a2p (+7 ms here) -> same page ms 300.5
  assert.equal(p.fa, r.fa);
  c.RCD.natMap = null; assert.equal(c.rcdNatCut({ nc: true }, 1, 2), null, 'no map: null');
  c.RCD.natMap = { hostNs: 0, latS: 0 }; assert.equal(c.rcdNatCut({ nc: true }, 1, 2), null, 'no host time: null');
});
test('(b) rcdStep on native heard times arms at the first edge, ends the take after LENGTH patterns; rcdEndAt cuts by frames', async () => {
  const calls = [], tm = [];
  const ctx = { RCD: { sync: null, natMap: { hostNs: 1e9, latS: 0 }, natSr: 48000, io: { opened: { latencyMs: 10 }, sr: 48000 }, onDone: null, on: true }, tp: { nc: true, bpm: 120 }, S: { bpm: 120 }, performance: { now: () => 1e6 }, ctx: { currentTime: 1, sampleRate: 48000 },
    rcdUi() {}, rcdLat: () => 0, rcdGo: m => { calls.push(m); if (m === 'stop') setImmediate(() => ctx.RCD.onDone && ctx.RCD.onDone()); }, rcdCollect: (a, b) => { calls.push(['collect', a, b]); return { data: new Float32Array(4) }; }, rcdTake: (t, how, beats, n) => calls.push(['take', how, beats, n]), toast() {}, setTimeout: (f) => { tm.push(f); f(); },
    NC: () => ({ nsOfPage: ms => ms * 1e6 }), a2p: t => t * 1000, Math, SMP_MAX: 300 };
  vm.createContext(ctx); vm.runInContext(fnSrc('rcdStep') + SRC.slice(SRC.indexOf('const rcdNowR'), SRC.indexOf('async function rcdStart')), ctx);
  const R = ctx.RCD.sync = { phase: 'armed', pats: 1, n: 0, row: null, st: null, stopReq: false, nat: true, nc: null };
  const it = (t, row, step) => ({ t, bpm: 120, pos: [{ row, step }] });
  ctx.rcdStep(it(500, 0, 0)); assert.equal(R.phase, 'rec'); assert.equal(R.t0, 500); assert.equal(R.nc, true);
  ctx.rcdStep(it(500.5, 0, 4)); assert.equal(R.phase, 'rec', 'same row, later step: no edge');
  ctx.rcdStep(it(502, 1, 0));   // the next row: the edge after one pattern
  assert.equal(R.phase, 'closing'); assert.equal(R.t1, 502);
  await flush();
  const col = calls.find(c => Array.isArray(c) && c[0] === 'collect'); assert.ok(col, 'the take was cut'); assert.equal(col[1], Math.round(499 * 48000)); assert.equal(col[2], Math.round(501 * 48000));
  assert.deepEqual(calls.find(c => Array.isArray(c) && c[0] === 'take'), ['take', 'sync', 4, 1]);
  assert.equal(ctx.RCD.sync, null);
});
