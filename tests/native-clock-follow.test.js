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
// attached, the song published and fitted (nothing plays): the follow state is whatever the page wishes
async function up(o) { const r = rig(o); r.states = []; r.begins = []; const hb = r.host.begin, hs = r.host.stopped; r.host.begin = (m, op, sq) => { r.begins.push({ m, op }); return hb(m, op, sq); }; r.host.stopped = () => { r.states.push('stopped'); hs(); };
  await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); return r; }
const refuse = r => { r.sb.thunderCore.ask = m => Promise.resolve(m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: false, reasons: ['notes-from'], warn: [] } : { t: 'reply' }); };
test('caps.clockFollow, clkIn on, native wanted, the fit ok: on:true goes with the song loaded and STOPPED (no play needed)', async () => {
  const r = await up({ caps: { clockFollow: true } });
  assert.equal(r.NC.clockFollowOk(), true);
  assert.equal(r.sent.filter(m => m.t === 'play').length, 0);
  assert.deepEqual(ck(r), [{ t: 'clock.follow', on: true }]);
});
test('on:false when the fit falls back (another song edit that the engine cannot play)', async () => {
  const r = await up({ caps: { clockFollow: true } }); let ver = 1; r.host.songVer = () => ver; ver = 2; refuse(r); r.NC.edit(); r.fire(); await flush(); r.fire(); await flush();
  assert.deepEqual(ck(r).map(m => m.on), [true, false]);
});
test('on:false when MIDI clock in is switched off, on:true again when switched back on', async () => {
  const r = await up({ caps: { clockFollow: true } });
  r.setClk(false); r.NC.clockFollowSync(); assert.deepEqual(ck(r).map(m => m.on), [true, false]);
  r.setClk(true); r.NC.clockFollowSync(); assert.deepEqual(ck(r).map(m => m.on), [true, false, true]);
  r.NC.clockFollowSync(); assert.equal(ck(r).length, 3, 'unchanged: not again');
});
test('on:false when the Sequencer is switched to web (native no longer wanted)', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.host.aset.core = 'page'; r.NC.clockFollowSync();
  assert.deepEqual(ck(r).map(m => m.on), [true, false]);
  r.host.aset.core = 'native'; r.NC.clockFollowSync(); assert.deepEqual(ck(r).map(m => m.on), [true, false, true]);
});
test('on:false when the page needs the old engine for something else (host.blocked)', async () => {
  const r = await up({ caps: { clockFollow: true } }); let why = 'Ableton Link needs the old engine'; r.host.blocked = () => why; r.NC.clockFollowSync();
  assert.deepEqual(ck(r).map(m => m.on), [true, false]); why = ''; r.NC.clockFollowSync(); assert.equal(ck(r).length, 3);
});
test('on:false when the engine goes down, and on:true again once it is back with its fit', async () => {
  const r = await up({ caps: { clockFollow: true } });
  r.emit('engine', { up: false }); assert.deepEqual(ck(r).map(m => m.on), [true, false]);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire(); await flush(); r.fire(); await flush();
  assert.deepEqual(ck(r).map(m => m.on), [true, false, true]);
});
test('no follow without a fit (the song is not accepted yet) and none while the fit is a fall-back', async () => {
  const r = rig({ caps: { clockFollow: true } }); refuse(r); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); r.fire(); await flush();
  assert.equal(ck(r).length, 0);
});
test('a play of the page keeps follow on (it does not toggle) and its own stop is not taken as the core\'s', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.NC.start('song', { row: 0 }); await flush();
  r.emit('state', { state: 'stopped', arg: 0 }); r.emit('state', { state: 'playing', arg: 0 });
  assert.deepEqual(ck(r).map(m => m.on), [true]); assert.deepEqual(r.states, [], 'the shell\'s answers to our own stop / play within 600 ms are ignored'); assert.equal(r.begins.length, 1);
});
test('the CORE starts a play (clock Start): the page adopts it at the row of the first pos, and a core stop stops the page', async () => {
  const r = await up({ caps: { clockFollow: true } });
  r.emit('state', { state: 'playing', arg: 0 }); await flush(); assert.equal(r.begins.length, 0, 'waits for the row');
  r.emit('pos', { row: 0, step: 0 }); await flush();
  assert.equal(r.begins.length, 1); assert.equal(r.begins[0].m, 'song'); assert.equal(r.begins[0].op.row, 0); assert.equal(r.begins[0].op._adopt, true);
  assert.deepEqual(ck(r).map(m => m.on), [true], 'follow stays on'); assert.equal(r.sent.filter(m => m.t === 'stop').length, 0, 'the core is not stopped');
  r.setNow(99999); r.emit('state', { state: 'stopped', arg: 0 }); await flush();
  assert.deepEqual(r.states, ['stopped'], 'the core stopped (clock Stop): the page transport stops');
  assert.equal(r.sent.filter(m => m.t === 'stop').length, 0);
});
test('a core play while follow is off is not adopted by this path', async () => {
  const r = await up({ caps: { clockFollow: true } }); r.setClk(false); r.NC.clockFollowSync();
  r.emit('state', { state: 'playing', arg: 0 }); r.emit('pos', { row: 0, step: 0 }); await flush(); assert.equal(r.begins.length, 0);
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
