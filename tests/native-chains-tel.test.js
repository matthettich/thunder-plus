// CHAINS SCREEN LIVE READ-OUTS FROM THE NATIVE ENGINE, page side (build 803; native #769, docs/port/CHAINS-TELEMETRY.md): with hello caps.chainsTel, while a native PLAY runs and the chains screen shows tracks (host.chWant()),
// chains.tel {on:true} goes once and {on:false} when it leaves / STOP / METERS off / the engine goes down; chains.tel events reach host.chTelIn and index.html's chNativeFeed. Fake thunderCore as native-client-m5b.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), src = H.read('index.html');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, 'not found: ' + what); return m[0]; };

function clock() {
  let now = 1000, id = 0; const T = new Map();
  const add = (fn, ms, every) => { const k = ++id; T.set(k, { fn, at: now + Math.max(0, ms | 0), every: every ? Math.max(1, ms | 0) : 0 }); return k; };
  return { now: () => now, setTimeout: (fn, ms) => add(fn, ms, false), clearTimeout: k => T.delete(k), setInterval: (fn, ms) => add(fn, ms, true), clearInterval: k => T.delete(k),
    async advance(ms) { const end = now + ms; for (;;) { let best = null; for (const [k, t] of T) if (t.at <= end && (!best || t.at < best[1].at)) best = [k, t]; if (!best) break; now = Math.max(now, best[1].at); const [k, t] = best; if (t.every) t.at = now + t.every; else T.delete(k); t.fn(); await Promise.resolve(); } now = end; await new Promise(r => setImmediate(r)); } };
}
const adv = async (r, ms) => { for (let t = 0; t < ms; t += 100) { r.beat(); await r.ck.advance(100); } };   // the engine's clock keeps coming
const J = x => JSON.parse(JSON.stringify(x));
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

function rig({ caps = {}, hold = false } = {}) {
  const ck = clock(), sent = [], handlers = {}, st = { hold, dyn: [], ch: [], lv: [], tel: [] };
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: ck.setTimeout, clearTimeout: ck.clearTimeout, setInterval: ck.setInterval, clearInterval: ck.clearInterval };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : { t: 'reply', ok: true, rev: m.rev, reasons: [], warn: [] }),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const S = { name: 'n', bpm: 120, song: [], master: 255, mout: 255, mix: [], mst: {}, tfx: Array.from({ length: 32 }, () => [null, null, null, null]), mfx: [null, null, null, null] };
  S.tfx[3] = [{ type: 'compressor', on: true }, { type: 'delay', on: true }, null, null]; S.mfx = [{ type: 'limiter', on: true }, null, null, null];
  const host = { S: () => S, songVer: () => 1, aset: { core: 'native' }, toast: () => {}, tpLog: () => {}, pbLog: () => {}, now: () => ck.now(), prerender: () => {}, build: () => 680, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep: () => {}, begin: (mode, o) => o || {}, fallback: () => {}, stopped: () => {}, pdc: () => 1, fxSlot: () => null, chainMods: () => ({}),
    meterHold: () => st.hold, chWant: () => st.ch, chLvlIn: (t, i, o) => { st.lv.push([t, i, o]); }, fxDynIn: (n, list) => { st.dyn.push([n, list]); }, chTelIn: f => { st.tel.push(J(f)); } };
  const NC = sb.__thunderClient, emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m))), beat = () => emit('clock', { f: 0, sr: 48000 });
  return { sb, NC, tc, host, ck, sent, S, st, emit, beat, handlers, tel: () => sent.filter(m => m.t === 'chains.tel'), edits: () => sent.filter(m => m.t === 'waves.edit'), clear() { sent.length = 0; } };
}
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.beat(); await r.ck.advance(300); return r; }
async function playing(o) { const r = await up(o); r.NC.start('song', { row: 0 }); await r.ck.advance(50); r.beat(); await r.ck.advance(200); return r; }
const port = (r, tr) => r.NC.fxNode(tr).port;

const FR = { t: 'chains.tel', seq: 3, tr: -1, nodes: 2, dropped: 0, mismatch: 0, mods: [['u1', 'gain', -1.5]], shows: [['m1', [-11, -12, -3, -12]]], jacks: [['i1', 'out', 'out', 0.8]], byp: ['b1'] };
test('no caps.chainsTel: nothing is sent and an event is ignored', async () => {
  const r = await playing({ caps: { meters2: true } }); r.st.ch = [0, 1]; await adv(r, 700);
  assert.equal(r.tel().length, 0); r.emit('chains.tel', FR); assert.equal(r.st.tel.length, 0);
});
test('on goes once while a native PLAY runs and the chains screen shows tracks; off when it leaves; on again; off at STOP; not re-sent when unchanged', async () => {
  const r = await playing({ caps: { chainsTel: true, meters2: true } }); r.clear();
  await adv(r, 700); assert.equal(r.tel().length, 0, 'screen not shown: nothing was ever asked');
  r.st.ch = [0, 2]; await adv(r, 1200); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: true }]);
  r.clear(); r.st.ch = [3]; await adv(r, 1200); assert.equal(r.tel().length, 0, 'another track: the same watching (every node)');
  r.st.ch = []; await adv(r, 700); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: false }]);
  r.clear(); r.st.ch = [1]; await adv(r, 700); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: true }]);
  r.clear(); r.NC.stop(); await adv(r, 700); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: false }]);
});
test('METERS off (meterHold) turns it off; on again when it is back; works without meters2 too', async () => {
  const r = await playing({ caps: { chainsTel: true } }); r.st.ch = [0]; await adv(r, 700); assert.equal(r.tel().length, 1);
  r.clear(); r.st.hold = true; await adv(r, 700); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: false }]);
  r.clear(); r.st.hold = false; await adv(r, 700); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: true }]);
});
test('engine down then up: nothing is sent while down, and none after a rebuild with no PLAY (the next PLAY states it again)', async () => {
  const r = await playing({ caps: { chainsTel: true } }); r.st.ch = [0]; await adv(r, 700);
  r.clear(); r.emit('engine', { up: false }); await adv(r, 700); assert.equal(r.tel().length, 0);
  r.emit('engine', { up: true }); await adv(r, 700); assert.equal(r.tel().length, 0, 'no PLAY after a rebuild: nothing to watch');
});
test('chains.tel events reach host.chTelIn as {mods, shows, jacks, byp} only while on and playing; missing keys are []', async () => {
  const r = await up({ caps: { chainsTel: true } }); r.emit('chains.tel', FR); assert.equal(r.st.tel.length, 0, 'not asked, not playing');
  const p = await playing({ caps: { chainsTel: true } }); p.emit('chains.tel', FR); assert.equal(p.st.tel.length, 0, 'playing but the screen is not shown');
  p.st.ch = [0]; await adv(p, 700);
  p.emit('chains.tel', FR); p.emit('chains.tel', { t: 'chains.tel', mods: 'x', byp: [] });
  assert.deepEqual(p.st.tel, [{ mods: FR.mods, shows: FR.shows, jacks: FR.jacks, byp: ['b1'] }, { mods: [], shows: [], jacks: [], byp: [] }]);
  p.NC.stop(); await adv(p, 700); p.emit('chains.tel', FR); assert.equal(p.st.tel.length, 2, 'after STOP: ignored');
});
test('err where:chains.tel: that feature only; E_BUSY is sent again at the next tick; "not in the live API" stops it until the next hello', async () => {
  const r = await playing({ caps: { chainsTel: true } }); r.st.ch = [0]; await adv(r, 700); r.clear();
  r.emit('err', { where: 'chains.tel', msg: 'rc -3 (E_BUSY)' }); await adv(r, 700); assert.deepEqual(r.tel(), [{ t: 'chains.tel', on: true }], 'asked again');
  r.clear(); r.emit('err', { where: 'chains.tel', msg: 'chains.tel: not in the live API' }); await adv(r, 1200); assert.equal(r.tel().length, 0);
});
test('index.html: chains.tel frames reach chNativeFeed through chTelIn; a frame older than 500 ms shows nothing; with no frame the feed is the peaks only (as before)', () => {
  assert.ok(src.includes('chTelIn:f => chNativeTel(f),'));
  const fn = cut(/let ncChTel = null;\nfunction chNativeTel\(f\)[\s\S]*?\nfunction chNativeFeed\(\)\{[\s\S]*?\n\}\n/, 'chNativeFeed');
  let t = 1000; const calls = [], api = { meters: o => calls.push(o) };
  const sb = { NT: 4, ncChLv: {}, performance: { now: () => t }, chApi: () => api, globalCpuValue: () => 0.25 }; vm.createContext(sb);
  vm.runInContext(fn + ';this.tel = chNativeTel; this.feed = chNativeFeed;', sb);
  sb.feed(); assert.deepEqual(Object.keys(calls[0]).sort(), ['peaks', 'peaksIn'], 'no frame yet: the old call');
  sb.tel({ mods: FR.mods, shows: FR.shows, jacks: FR.jacks, byp: FR.byp }); t += 100; sb.feed();
  const c = calls[1]; assert.equal(c.load, 0.25); assert.deepEqual(J([c.mods, c.shows, c.jacks, c.byp]), J([FR.mods, FR.shows, FR.jacks, FR.byp]));
  t += 450; sb.feed(); assert.deepEqual(J([calls[2].mods, calls[2].shows, calls[2].jacks, calls[2].byp]), [[], [], [], []], 'older than 500 ms: none now');
});
