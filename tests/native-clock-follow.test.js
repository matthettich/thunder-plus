// MIDI CLOCK FOLLOW, page side (build 799; native live.h section 10, docs/port/CLOCK-FOLLOW-NOTES.md on `n1/clock-follow`): with hello caps.clockFollow the page no longer blocks the native engine for MIDI clock in, and
// the client sends `clock.follow {on:true}` while the native engine plays the song AND host.clkIn() is on, `{on:false}` when either stops being true (STOP, fall-back, engine down / rebuilt). Without the cap: nothing is
// sent and the page's block stays. Also the reason text for SongFit's `notes-from`.
// No browser: the client runs in a vm with a fake host and core (as native-lowlat.test.js).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');

function rig({ caps, want = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0, wantNow = want, metroWish = { on: false, lvl: 0.6 }, llWish = true, clkWish = true;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } }, notes = [];
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 718, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note: e => notes.push(e), notesWant: () => wantNow, metro: () => metroWish, lowLat: () => llWish, clkIn: () => clkWish };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, emit, sent, notes, handlers, fire, setWant: v => { wantNow = v; }, setMetro: w => { metroWish = w; }, setLL: w => { llWish = w; }, setClk: v => { clkWish = v; }, setNow: v => { now = v; } };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
const ck = r => r.sent.filter(m => m.t === 'clock.follow');
const clk = { f: 0, wallNs: 0, sr: 48000, outLat: 480 };
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); return r; }
test('caps.clockFollow + clkIn on: the client says it can follow, and clock.follow on:true goes with the native play', async () => {
  const r = await up({ caps: { clockFollow: true } });
  assert.equal(r.NC.clockFollowOk(), true); assert.equal(ck(r).length, 0, 'nothing while stopped');
  r.NC.start('song', { row: 0 }); await flush();
  assert.deepEqual(ck(r), [{ t: 'clock.follow', on: true }]);
  assert.ok(r.sent.findIndex(m => m.t === 'play') >= 0);
});
test('on:false when clkIn is switched off during a play, on:true again when switched back on', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  r.setClk(false); r.NC.clockFollowSync(); assert.deepEqual(ck(r).map(m => m.on), [true, false]);
  r.setClk(true); r.NC.clockFollowSync(); assert.deepEqual(ck(r).map(m => m.on), [true, false, true]);
  r.NC.clockFollowSync(); assert.equal(ck(r).length, 3, 'unchanged: not again');
});
test('on:false on STOP', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  r.NC.stop(); assert.deepEqual(ck(r).map(m => m.on), [true, false]);
});
test('on:false when the native play ends by itself (song ran out) or the shell stops it', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  r.emit('state', { state: 'stopped', arg: 1 }); assert.deepEqual(ck(r).map(m => m.on), [true, false], 'the song ran out');
  const q = await up({ caps: { clockFollow: true } }); q.NC.start('song', { row: 0 }); await flush();
  q.emit('device', { stopped: true, reason: 'noisy' }); assert.deepEqual(ck(q).map(m => m.on), [true, false], 'the shell stopped');
});
test('a verdict that is not ok hands the PLAY back: clock.follow is never turned on', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.sb.thunderCore.ask = m => Promise.resolve(m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: false, reasons: ['notes-from'], warn: [] } : { t: 'reply' });
  r.NC.start('song', { row: 0 }); await flush(); assert.equal(ck(r).length, 0);
});
test('an engine that restarts: on:true goes again at the next play', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  r.emit('engine', { up: false }); r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire();
  r.NC.start('song', { row: 0 }); await flush();
  assert.deepEqual(ck(r).map(m => m.on), [true, false, true], 'off when the engine goes down (best effort), on again at the next play');
});
test('clkIn off: nothing is sent even with the cap', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.setClk(false);
  r.NC.start('song', { row: 0 }); await flush(); r.NC.stop(); assert.equal(ck(r).length, 0);
});
test('without caps.clockFollow: never sent, and the page stays blocked', async () => {
  const r = await up({ caps: {} }); r.NC.start('song', { row: 0 }); await flush(); r.NC.clockFollowSync(); r.NC.stop();
  assert.equal(ck(r).length, 0); assert.equal(r.NC.clockFollowOk(), false);
  const src = H.read('index.html');
  assert.ok(src.includes("midi.clkIn && !ncClockFollowOk() ? 'MIDI clock follow needs the old engine' : ''"), 'the block is lifted only by the cap');
  assert.ok(src.includes('const ncClockFollowOk = () =>') && src.includes('clkIn:() => !!midi.clkIn,'));
});
test('notes-from has its reason text', async () => {
  const r = await up({ caps: {} });
  r.emit('fit', { rev: 1, ok: false, reasons: ['notes-from'], reasonTexts: [], warn: [] });
  assert.ok(CLIENT.includes("'notes-from': 'a pump effect takes its notes from a track'"));
});
test('build 799 or later, cache and client URL agree', () => {
  assert.ok(+(H.read('index.html').match(/const BUILD = (\d+);/) || [])[1] >= 799); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 799);
});
