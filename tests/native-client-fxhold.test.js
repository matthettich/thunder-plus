// Build 769 (docs/port/MASTER-LEARN-NATIVE.md on `native`): the pump windows on the native engine, the page client's half, against a FAKE thunderCore (the rig of native-client-meters.test.js).
// Covers: the fxNode view exists with caps.fxHold alone; {phold} -> fx.hold {tr, slot, type, kind, a..d}; {ptel} -> fx.telOn {back, mask from rings} / fx.telOff; the watchings stated again on engine up; fx.tel decoded
// (base64 float32, exact) into the worklet's {pump} frame for host.pumpFeed, with the key from the page's slot type now; a report for an unwatched slot or another effect dropped; nothing without caps.fxHold;
// and the page side: PumpFX.hold no longer refuses on a native run when the client says fxHoldOn, subscribe passes rings, master.js asks for feed 1, the release note and the cache busters.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), src = H.read('index.html');

function clock() {
  let now = 1000, id = 0; const T = new Map();
  const add = (fn, ms, every) => { const k = ++id; T.set(k, { fn, at: now + Math.max(0, ms | 0), every: every ? Math.max(1, ms | 0) : 0 }); return k; };
  return { now: () => now, setTimeout: (fn, ms) => add(fn, ms, false), clearTimeout: k => T.delete(k), setInterval: (fn, ms) => add(fn, ms, true), clearInterval: k => T.delete(k),
    async advance(ms) { const end = now + ms; for (;;) { let best = null; for (const [k, t] of T) if (t.at <= end && (!best || t.at < best[1].at)) best = [k, t]; if (!best) break; now = Math.max(now, best[1].at); const [k, t] = best; if (t.every) t.at = now + t.every; else T.delete(k); t.fn(); await Promise.resolve(); } now = end; await new Promise(r => setImmediate(r)); } };
}
const J = x => JSON.parse(JSON.stringify(x));
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

function rig({ meters2 = false, fxHold = true, hold = false } = {}) {
  const ck = clock(), sent = [], handlers = {}, st = { hold, dyn: [], feed: [] };
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: ck.setTimeout, clearTimeout: ck.clearTimeout, setInterval: ck.setInterval, clearInterval: ck.clearInterval };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, meters2 ? { meters2: true } : {}, fxHold ? { fxHold: true } : {}), sr: 48000, outLat: 480, host: 'android' } : { t: 'reply', ok: true, rev: m.rev, reasons: [], warn: [] }),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const S = { name: 'n', bpm: 120, song: [], master: 255, mout: 255, mix: [], mst: {}, tfx: Array.from({ length: 32 }, () => [null, null, null, null]), mfx: [null, null, null, null] };
  S.tfx[3] = [{ type: 'peq', on: true }, null, null, null]; S.mfx = [{ type: 'pmaster', on: true }, null, null, null];
  const host = { S: () => S, songVer: () => 1, aset: { core: 'native' }, toast: () => {}, tpLog: () => {}, pbLog: () => {}, now: () => ck.now(), prerender: () => {}, build: () => 680, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep: () => {}, begin: (mode, o) => o || {}, fallback: () => {}, stopped: () => {}, pdc: () => 1, fxSlot: () => null, chainMods: () => ({}),
    meterHold: () => st.hold, fxDynIn: (n, list) => { st.dyn.push([n, list]); }, pumpFeed: (n, frames) => { st.feed.push([n, frames]); } };
  const NC = sb.__thunderClient, emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m))), beat = () => emit('clock', { f: 0, sr: 48000 });
  return { sb, NC, tc, host, ck, sent, S, st, emit, beat, handlers, want: () => sent.filter(m => m.t === 'meters.want'), clear() { sent.length = 0; } };
}
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.beat(); await r.ck.advance(300); return r; }
async function playing(o) { const r = await up(o); r.NC.start('song', { row: 0 }); await r.ck.advance(50); r.beat(); await r.ck.advance(200); return r; }
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.beat(); await r.ck.advance(300); return r; }
const port = (r, tr) => r.NC.fxNode(tr).port;
const b64 = a => Buffer.from(new Float32Array(a).buffer).toString('base64');
const tel = r => r.sent.filter(m => /^fx\.(hold|telOn|telOff)$/.test(m.t));

test('caps.fxHold alone gives the view; a hold goes as fx.hold with the slot and type from the key', async () => {
  const r = await up(); r.clear();
  assert.ok(r.NC.fxNode(32), 'a view without meters2'); assert.equal(r.NC.fxHoldOn(), true);
  port(r, 32).postMessage({ phold: { key: '0:pmaster', kind: 3, a: 1, b: 0, c: 0, d: 0 } });
  port(r, 3).postMessage({ phold: { key: '0:peq', kind: 0, a: 2, b: 'x' } });
  port(r, 3).postMessage({ phold: { key: 'nope', kind: 0 } });
  assert.deepEqual(J(tel(r)), [{ t: 'fx.hold', tr: 32, slot: 0, type: 'pmaster', kind: 3, a: 1, b: 0, c: 0, d: 0 }, { t: 'fx.hold', tr: 3, slot: 0, type: 'peq', kind: 0, a: 2, b: 0, c: 0, d: 0 }]);
  port(r, 32).postMessage({ lvl: true }); await r.ck.advance(200); assert.equal(r.want().length, 0, 'the meter wish still needs meters2');
});
test('a watching: fx.telOn with back and the feeds mask, fx.telOff once; stated again when the engine comes back up', async () => {
  const r = await up(); r.clear();
  port(r, 32).postMessage({ ptel: { key: '0:pmaster', on: true, back: 8192, rings: [1] } });
  port(r, 3).postMessage({ ptel: { key: '0:peq', on: true, back: 99999 } });
  assert.deepEqual(J(tel(r)), [{ t: 'fx.telOn', tr: 32, slot: 0, type: 'pmaster', back: 8192, mask: 2 }, { t: 'fx.telOn', tr: 3, slot: 0, type: 'peq', back: 32768, mask: 15 }]);
  r.clear(); port(r, 3).postMessage({ ptel: { key: '0:peq', on: false } }); port(r, 3).postMessage({ ptel: { key: '0:peq', on: false } });
  assert.deepEqual(J(tel(r)), [{ t: 'fx.telOff', tr: 3, slot: 0 }], 'off once, for a watched key only');
  r.clear(); r.emit('engine', { up: false }); port(r, 32).postMessage({ phold: { key: '0:pmaster', kind: 3, a: 1 } }); assert.equal(tel(r).length, 0, 'nothing while the engine is down'); assert.equal(r.NC.fxHoldOn(), false);
  r.emit('engine', { up: true, sr: 48000 }); await r.ck.advance(10);
  assert.deepEqual(J(tel(r)), [{ t: 'fx.telOn', tr: 32, slot: 0, type: 'pmaster', back: 8192, mask: 2 }], 'the watching that is still on goes again');
});
test('fx.tel becomes the worklet frame for host.pumpFeed (exact floats); unwatched or replaced slots are dropped', async () => {
  const r = await up();
  port(r, 32).postMessage({ ptel: { key: '0:pmaster', on: true, back: 0, rings: [1] } });
  const t = [1, 0.1, -2.5, 3.4e38, -0], d = [0.25, Math.fround(0.3)];
  r.emit('fx.tel', { tr: 32, slot: 0, pt: 26, seq: 4, sr: 48000, lat: 4454, lost: 0, t64: b64(t), rings: [{ k: 0, pos: 10, d64: '' }, { k: 1, pos: 99, d64: b64(d) }] });
  assert.equal(r.st.feed.length, 1); const [n, frames] = r.st.feed[0];
  assert.equal(n, r.NC.fxNode(32)); assert.equal(frames.length, 1); const f = frames[0];
  assert.equal(f.key, '0:pmaster'); assert.equal(f.slot, 0); assert.equal(f.type, 26); assert.equal(f.sr, 48000); assert.equal(f.lat, 4454);
  assert.deepEqual(Array.from(f.t), Array.from(new Float32Array(t))); assert.equal(f.rings.length, 2); assert.equal(f.rings[1].pos, 99); assert.deepEqual(Array.from(f.rings[1].d), Array.from(new Float32Array(d))); assert.equal(f.rings[0].d.length, 0);
  r.emit('fx.tel', { tr: 3, slot: 0, pt: 0, t64: b64([1]), rings: [] }); assert.equal(r.st.feed.length, 1, 'a slot not watched');
  r.S.mfx[0] = { type: 'plimit', on: true }; r.emit('fx.tel', { tr: 32, slot: 0, pt: 2, t64: b64([1]), rings: [] }); assert.equal(r.st.feed.length, 1, 'the slot holds another effect now');
  r.S.mfx[0] = { type: 'pmaster', on: true }; r.emit('fx.tel', { tr: 32, slot: 0, pt: 26, t64: 'abc', rings: [] }); assert.equal(r.st.feed.length, 1, 'bad base64');
  assert.equal(r.NC._f32Of('AACAPwAAIMA=').join(), '1,-2.5'); assert.equal(r.NC._f32Of('AAAAPw==').join(), '0.5'); assert.equal(r.NC._f32Of('').length, 0); assert.equal(r.NC._f32Of('AAA'), null);
});
test('without caps.fxHold: no view (without meters2), holds and watchings send nothing, fx.tel is not listened to', async () => {
  const r = await up({ fxHold: false }); assert.equal(r.NC.fxNode(32), null); assert.equal(!!r.NC.fxHoldOn(), false); assert.ok(!r.handlers['fx.tel']);
  const r2 = await up({ fxHold: false, meters2: true }); r2.clear();
  port(r2, 32).postMessage({ phold: { key: '0:pmaster', kind: 3, a: 1 } }); port(r2, 32).postMessage({ ptel: { key: '0:pmaster', on: true } });
  assert.equal(tel(r2).length, 0);
});
test('the page: PumpFX.hold on a native run asks fxHoldOn, subscribe passes rings, master.js wants feed 1, build and cache busters', () => {
  assert.match(src, /if \(NCON\(\) && \(tp\.nc \|\| !rt\) && !\(NC\(\)\.fxHoldOn && NC\(\)\.fxHoldOn\(\)\)\) return false;/);
  assert.match(src, /\{ptel:\{key:s\.key, on:true, back:s\.back, rings:s\.rings\}\}/);
  assert.match(src, /pumpFeed:\(n, frames\) => PumpFX\._feed\(n, frames\)/);
  assert.match(src, /const fxDynNodeOf = t => NCON\(\) && \(tp\.nc \|\| !rt\) \? NC\(\)\.fxNode/);
  assert.match(H.read('pump/ui/master.js'), /back:8192, rings:\[1\], make\(ui\)/);
  assert.match(H.read('pump/ui/kit.js'), /rings:this\.D\.rings\}/);
  assert.match(src, /^const BUILD = 769;$/m); assert.match(src, /\[769, '5 Dec', \['Native apps \(phone and computer\): auto master works/);
  const sw = H.read('sw.js'); assert.ok(sw.includes("'./pump/ui/kit.js?v=12'") && sw.includes("'./pump/ui/master.js?v=5'") && sw.includes("'./thunder-core-client.js?v=25'"));
  assert.ok(src.includes('<script src="pump/ui/kit.js?v=12"></script>') && src.includes('<script src="pump/ui/master.js?v=5"></script>'));
});
