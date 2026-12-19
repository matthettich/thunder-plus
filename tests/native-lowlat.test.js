// LOW LATENCY (live) (build 775; native live.h thunder_live_low_latency, docs/port/LOW-LATENCY-MASTER.md on `native`): the client sends ONE `lowlat.set {on}` when host.lowLat() differs from the last one
// sent: before `play` (the engine takes it at the play), on NC.lowLatSync(), at the watch tick, and again after the engine is rebuilt; nothing to a shell without caps.lowLat. The page's Settings row
// shows only where the engine has it, is ON unless switched off, and says it takes effect at the next PLAY.
// No browser: the client runs in a vm with a fake host and core (as native-client-metro.test.js).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');

function rig({ caps, want = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0, wantNow = want, metroWish = { on: false, lvl: 0.6 }, llWish = true;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } }, notes = [];
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 718, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note: e => notes.push(e), notesWant: () => wantNow, metro: () => metroWish, lowLat: () => llWish };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, emit, sent, notes, handlers, fire, setWant: v => { wantNow = v; }, setMetro: w => { metroWish = w; }, setLL: w => { llWish = w; }, setNow: v => { now = v; } };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
async function playing(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); r.NC.start('song', { row: 0 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); return r; }
const lls = r => r.sent.filter(m => m.t === 'lowlat.set');
test('a shell with caps.lowLat: the setting goes before `play`, once, and a change goes at once on lowLatSync', async () => {
  const r = rig({ caps: { lowLat: true } }); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush();
  assert.equal(r.NC.lowLatOk(), true);
  r.NC.start('song', { row: 0 }); await flush();
  const i = r.sent.findIndex(m => m.t === 'lowlat.set'), j = r.sent.findIndex(m => m.t === 'play');
  assert.ok(i >= 0 && j >= 0 && i < j, 'lowlat.set index ' + i + ' before play index ' + j);
  assert.deepEqual(lls(r), [{ t: 'lowlat.set', on: 1 }]);
  r.NC.lowLatSync(); r.fire(); assert.equal(lls(r).length, 1, 'unchanged: not again');
  r.setLL(false); r.NC.lowLatSync(); assert.deepEqual(lls(r)[1], { t: 'lowlat.set', on: 0 });
  r.setLL(true); r.NC.lowLatSync(); assert.deepEqual(lls(r)[2], { t: 'lowlat.set', on: 1 });
});
test('a rebuilt engine gets the setting again', async () => {
  const r = rig({ caps: { lowLat: true } }); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush();
  r.NC.lowLatSync(); const n = lls(r).length; assert.ok(n >= 1);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire();
  assert.equal(lls(r).length, n + 1, 'sent again after engine {up:true}');
});
test('a shell without caps.lowLat is never sent lowlat.set, and the row stays hidden', async () => {
  const r = rig({ caps: {} }); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush();
  r.NC.start('song', { row: 0 }); await flush(); r.NC.lowLatSync(); r.fire();
  assert.equal(lls(r).length, 0); assert.equal(r.NC.lowLatOk(), false);
});
test('the page: the row, its help text, ON by default, shown only with the engine\'s cap, host.lowLat, build and cache 775 or later', () => {
  const src = H.read('index.html');
  assert.ok(src.includes('<div class="segrow" id="lowLatRow" hidden title="Plays what you tap sooner by skipping the master\'s look-ahead; peaks are caught by a fast safety limiter. Exports always use full look-ahead.'), 'the row and its help text');
  assert.ok(src.includes('<span>Low latency (live)</span><div class="seg" id="segLowLat"></div>'));
  assert.ok(src.includes('const lowLatOn = () => aset.lowLat !== false;'), 'ON unless switched off');
  assert.ok(src.includes("function lowLatRow(){ const r = $('lowLatRow'); if (r) r.hidden = !(ncLowLatOk() || !NCON()); updLowLat(); }"), 'shown where the native engine has it, and (build 777) on the web engine');
  assert.ok(src.includes('updPdc(); lowLatRow();'), 'refreshed with the Sound panel');
  assert.ok(src.includes('lowLat:() => lowLatOn(),'), 'host.lowLat');
  assert.match(src, /toast\(\(v \? 'Low latency on' : 'Low latency off'\) \+ \(tp && tp\.on \? ': from the next PLAY/, 'the toast says when it applies');
  assert.ok(+(src.match(/const BUILD = (\d+);/) || [])[1] >= 775, 'build 775 or later'); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 775, 'cache 775 or later');
});
