// Build 722: the track and master meters on the native engine. The client hands the shell's `meters` record (70 floats) to host.metersIn; the page's draw() uses it in place of the analysers
// only for a native run (NCON() && tp.nc), once per record, with its own decay / hold / floors, silent after 600 ms, ignored under meterHold(). Against a FAKE core, no browser.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), src = H.read('index.html');
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

function clock() {
  let now = 1000, id = 0; const T = new Map();
  const add = (fn, ms, every) => { const k = ++id; T.set(k, { fn, at: now + Math.max(0, ms | 0), every: every ? Math.max(1, ms | 0) : 0 }); return k; };
  return { now: () => now, setTimeout: (fn, ms) => add(fn, ms, false), clearTimeout: k => T.delete(k), setInterval: (fn, ms) => add(fn, ms, true), clearInterval: k => T.delete(k),
    async advance(ms) { const end = now + ms; for (;;) { let best = null; for (const [k, t] of T) if (t.at <= end && (!best || t.at < best[1].at)) best = [k, t]; if (!best) break; now = Math.max(now, best[1].at); const [k, t] = best; if (t.every) t.at = now + t.every; else T.delete(k); t.fn(); await Promise.resolve(); } now = end; await new Promise(r => setImmediate(r)); } };
}
function rig() {
  const ck = clock(); let now = 1000; const handlers = {}, got = [], sent = [];
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: ck.setTimeout, clearTimeout: ck.clearTimeout, setInterval: ck.setInterval, clearInterval: ck.clearInterval }; sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(m), ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true }, sr: 48000, outLat: 480, host: 'android' } : { t: 'reply', ok: true, rev: m.rev, reasons: [], warn: [] }),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const S = { name: 'n', bpm: 120, song: [], master: 255, mout: 255, mix: [], mst: {}, tfx: Array.from({ length: 32 }, () => [null, null, null, null]), mfx: [null, null, null, null] };
  const host = { S: () => S, songVer: () => 1, aset: { core: 'native' }, toast: () => {}, tpLog: () => {}, pbLog: () => {}, now: () => now, prerender: () => {}, build: () => 722, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep: () => {}, begin: (mode, o) => o || {}, fallback: () => {}, stopped: () => {}, pdc: () => 1, fxSlot: () => null, chainMods: () => ({}), meterHold: () => false, metersIn: a => got.push(a) };
  const NC = sb.__thunderClient, emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  return { NC, host, emit, got, handlers, ck };
}
const rec = (fill) => { const a = new Array(70).fill(0); if (fill) fill(a); return { seq: 1, at: 1, a }; };
async function playing() { const r = rig(); await r.NC.attach(r.host); r.emit('clock', { f: 0, sr: 48000 }); await r.ck.advance(300); r.NC.start('song', { row: 0 }); await r.ck.advance(50); r.emit('clock', { f: 0, sr: 48000 }); await r.ck.advance(200); return r; }

test('client: a meters record reaches host.metersIn as 70 checked numbers, only while a native PLAY runs', async () => {
  const r = rig(); await r.NC.attach(r.host); r.emit('clock', { f: 0, sr: 48000 }); await r.ck.advance(300);
  assert.ok(r.handlers.meters && r.handlers.meters.length === 1, 'subscribed to meters');
  r.emit('meters', rec(a => { a[0] = 0.5; })); assert.equal(r.got.length, 0, 'no PLAY: ignored');
  const p = await playing();
  p.emit('meters', rec(a => { a[0] = 0.5; a[1] = 0.25; a[66] = 0.9; a[68] = 0.8; a[3] = NaN; a[4] = -2; a[5] = 'x'; a[6] = Infinity; }));
  assert.equal(p.got.length, 1); const a = p.got[0]; assert.equal(a.length, 70);
  assert.deepEqual([a[0], a[1], a[66], a[68], a[3], a[4], a[5], a[6]], [0.5, 0.25, 0.9, 0.8, 0, 0, 0, 0]);
  p.emit('meters', { a: [1, 2, 3] }); p.emit('meters', null); p.emit('meters', {}); assert.equal(p.got.length, 1, 'a short or missing array is dropped');
  p.host.metersIn = () => { throw new Error('x'); }; p.emit('meters', rec()); delete p.host.metersIn; p.emit('meters', rec());
});

// ---- the page: the draw() meter block, cut from index.html and run with stubs ----
const BLK = (src.match(/    const hold = meterHold\(\);   \/\/ METERS: OFF while playing: the track meters[^\n]*\n[\s\S]*?\n    if \(hold\)\{ if \(!mtrBlank\)/) || [])[0];
const HOOK = (src.match(/let nmA = null[^\n]*\nfunction metersNativeIn[^\n]*\nfunction ncMeters[^\n]*\n/) || [])[0];
function page({ nc = true, hold = false } = {}) {
  assert.ok(BLK && HOOK, 'the draw block and the hook are in index.html');
  let t = 10000; const an = () => ({ getFloatTimeDomainData: b => b.fill(0.7) });   // the analysers read a LOUD signal: a native run must not look at them
  const buses = Array.from({ length: 32 }, () => ({ an: an(), lv: 0, lvA: 0 }));
  const sb = { performance: { now: () => t }, Math, Float32Array, isFinite, NCON: () => nc, tp: { on: true, nc }, meterHold: () => hold, ntr: () => 16, mbuf: new Float32Array(512), mbuf2: new Float32Array(1024), mDirty: false, mtrBlank: false,
    tv: 'song', trimEls: [], mixN: 0, mixL: 0, mt: t,
    rt: { pl: { buses }, man: [an(), an()], mlv: [0, 0], mlA: [0, 0], mpk: [0, 0], mpt: [0, 0] }, dk: 0.5 };
  vm.createContext(sb);
  vm.runInContext(HOOK + '\nfunction tick(mt){ ' + BLK.replace(/\n    if \(hold\)\{ if \(!mtrBlank\)$/, '\n') + ' }', sb);
  return { sb, buses, at: x => { t = x; }, tick: x => { t = x; sb.mt = x; sb.dk = 0.5; vm.runInContext('tick(' + x + ')', sb); }, push: a => vm.runInContext('metersNativeIn(' + JSON.stringify(a) + ')', sb) };
}
const A = f => { const a = new Array(70).fill(0); f(a); return a; };

test('page: a native run moves b.lv and the master pair from the record, not the analysers; they decay between records', () => {
  const p = page(); p.push(A(a => { a[2 * 3] = 0.6; a[2 * 5] = 0.2; a[66] = 0.8; a[68] = 0.4; }));
  p.tick(10010);
  assert.equal(p.buses[3].lv, 0.6); assert.equal(p.buses[5].lv, 0.2); assert.equal(p.buses[0].lv, 0, 'a track with no signal stays 0 though its analyser reads 0.7');
  assert.equal(p.sb.rt.mlv[0], 0.8); assert.equal(p.sb.rt.mlv[1], 0.4); assert.equal(p.sb.rt.mpk[0], 0.8, 'the peak hold');
  p.tick(10043); assert.ok(p.buses[3].lv < 0.6 && p.buses[3].lv > 0, 'falls, the page\'s decay'); assert.equal(p.sb.rt.mpk[0], 0.8, 'the peak holds 1.5 s');
  p.tick(10043 + 1600); assert.equal(p.sb.rt.mpk[0], 0, 'then drops');
  p.push(A(a => { a[2 * 3] = 0.9; })); p.tick(12000); assert.equal(p.buses[3].lv, 0.9, 'the next record');
});
test('page: a record older than 600 ms is silence (the levels fall to 0)', () => {
  const p = page(); p.push(A(a => { a[0] = 0.5; a[66] = 0.5; })); p.tick(10010); assert.equal(p.buses[0].lv, 0.5);
  for (let k = 1; k < 400; k++) p.tick(10010 + 33 * k); assert.equal(p.buses[0].lv, 0); assert.equal(p.sb.rt.mlv[0], 0);
  const q = page(); q.push(A(a => { a[0] = 0.5; })); q.at(10700); q.tick(10700); assert.equal(q.buses[0].lv, 0, 'first read 700 ms after the record: not used');
});
test('page: a record is used once (a second tick with the same record adds nothing)', () => {
  const p = page(); p.push(A(a => { a[0] = 0.5; })); p.tick(10010); const v = p.buses[0].lv; p.tick(10043); assert.ok(p.buses[0].lv < v);
});
test('page: METERS OFF (meterHold) leaves the tracks unread; the master pair still reads', () => {
  const p = page({ hold: true }); p.push(A(a => { a[0] = 0.5; a[66] = 0.5; })); p.tick(10010);
  assert.equal(p.buses[0].lv, 0); assert.equal(p.sb.rt.mlv[0], 0.5, 'the master is still read (its peak and CLIP), as with the analysers');
});
test('page: with the native engine off the analysers drive everything, the record is ignored', () => {
  const p = page({ nc: false }); p.push(A(a => { a[0] = 0.5; a[66] = 0.5; })); p.tick(10010);
  assert.equal(p.buses[0].lv, Math.fround(0.7), 'the analyser\'s peak'); assert.equal(p.sb.rt.mlv[0], Math.fround(0.7)); assert.equal(p.sb.rt.mpk[1], Math.fround(0.7));
});
test('page: pins (one hook, one gate, the client handler, the build)', () => {
  assert.equal((src.match(/\bncMeters\(\)/g) || []).length, 4, 'ncMeters: its definition, the draw() block, the top bar meter (hmDraw) and the FX bar strip (deckStripMeter), build 725');
  assert.equal((src.match(/\bmetersNativeIn\b/g) || []).length, 2, 'metersNativeIn: its definition and the host hook');
  assert.match(CLIENT, /on\('meters', onMeters\);/);
  assert.match(CLIENT, /var METER_RATE = 30;/, '30 Hz: every meters.want re-states it');
  assert.ok(+(src.match(/const BUILD = (\d+);/) || [])[1] >= 724, 'build 724 or later'); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 724, 'cache 724 or later');
});

test('build 725: the top bar master meter and the FX bar strip read the native record (master L / R = 66, 68)', () => {
  const hm = src.slice(src.indexOf('function hmDraw('), src.indexOf('function hmDraw(') + 1500);
  assert.match(hm, /if \(nat\)\{ if \(nfr\) p = \+nmA\[66 \+ 2 \* s\] \|\| 0; \} else if \(live\)/);
  const dk = src.slice(src.indexOf('function deckStripMeter('), src.indexOf('function deckStripMeter(') + 2500);
  assert.match(dk, /p = \+nmA\[t === 'm' \? 66 \+ 2 \* i : \(t < 32 \? 2 \* t : -1\)\] \|\| 0;/);
  assert.match(dk, /now - nmT <= 600/);
});
