// NC (build 724) of the native page client: the metronome click is rendered by the engine. The client sends ONE `metro` {on, lvl, every} message (whole state) when host.metro() differs from the last one sent: before `play`, on NC.metroSync(),
// and again after the engine is rebuilt; nothing is sent to a shell without caps.metro; a wish that is off and never was on sends nothing. The page's own click needs an AudioContext and never runs on a native run.
// No browser: the client runs in a vm with a fake host and core.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');

function rig({ caps, want = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0, wantNow = want, metroWish = { on: false, lvl: 0.6 };
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } }, notes = [];
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 718, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note: e => notes.push(e), notesWant: () => wantNow, metro: () => metroWish };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, emit, sent, notes, handlers, fire, setWant: v => { wantNow = v; }, setMetro: w => { metroWish = w; }, setNow: v => { now = v; } };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
async function playing(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); r.NC.start('song', { row: 0 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); return r; }
const metros = r => r.sent.filter(m => m.t === 'metro');
test('a shell with caps.metro: the wish goes at once on metroSync, only when it changed', async () => {
  const r = await playing({ caps: { metro: true } });
  assert.equal(metros(r).length, 0, 'off and never on: nothing sent');
  r.setMetro({ on: true, lvl: 0.6 }); r.NC.metroSync();
  assert.deepEqual(metros(r), [{ t: 'metro', on: true, lvl: 0.6, every: 4 }]);
  r.NC.metroSync(); assert.equal(metros(r).length, 1, 'unchanged: not again');
  r.setMetro({ on: true, lvl: 0.25 }); r.NC.metroSync(); assert.equal(metros(r).length, 2); assert.equal(metros(r)[1].lvl, 0.25);
  r.setMetro({ on: false, lvl: 0.25 }); r.NC.metroSync(); assert.equal(metros(r)[2].on, false, 'switching off is sent');
  r.setMetro({ on: true, lvl: 7 }); r.NC.metroSync(); assert.equal(metros(r)[3].lvl, 1, 'clamped to 0..1');
  r.setMetro({ on: true, lvl: NaN }); r.NC.metroSync(); assert.equal(metros(r).length, 4, 'a NaN level sends nothing');
});
test('the setting goes before `play`', async () => {
  const r = rig({ caps: { metro: true } }); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush();
  r.setMetro({ on: true, lvl: 0.6 }); r.NC.start('song', { row: 0 }); await flush();
  const i = r.sent.findIndex(m => m.t === 'metro'), j = r.sent.findIndex(m => m.t === 'play');
  assert.ok(i >= 0 && j >= 0 && i < j, 'metro index ' + i + ' before play index ' + j);
});
test('a rebuilt engine gets the setting again', async () => {
  const r = await playing({ caps: { metro: true } }); r.setMetro({ on: true, lvl: 0.6 }); r.NC.metroSync(); assert.equal(metros(r).length, 1);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire();
  assert.equal(metros(r).length, 2, 'sent again after engine {up:true}');
});
test('a shell without caps.metro is never sent metro', async () => {
  const r = await playing({ caps: {} }); r.setMetro({ on: true, lvl: 0.6 }); r.NC.metroSync(); r.fire();
  assert.equal(metros(r).length, 0);
});
test('the page: host.metro is the page\'s own wish, the build and the cache are 724 or later', () => {
  const src = H.read('index.html');
  assert.match(src, /metro:\(\) => \(\{on:metOn\(\), lvl:clamp\(recS\.lvl, 0, 100\) \/ 100\}\)/);
  assert.ok(+(src.match(/const BUILD = (\d+);/) || [])[1] >= 724, 'build 724 or later'); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 724, 'cache 724 or later');
  assert.match(src, /function setMet\(v\)\{[^\n]*metSync\(\);/); assert.match(src, /recS\.lvl = v; recSave\(\); metSync\(\);/);
});
