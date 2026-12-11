// HAND-PLAYED NOTES THROUGH THE NATIVE CORE, page side (build 801; PARITY-AUDIT 9 / item 3; shells: docs/port/NOTE-ON-BRIDGE.md on `n1/note-on-bridges`): with hello caps.noteOn and the native engine carrying this song (verdict ok, pad in the core)
// NC.noteOn sends `note.on {track, pad, note, vel, pan, col, flags}` and NC.noteOff `note.off {track, cols}`; in every other case (no cap, song fell back, engine down, native not wanted, pad not in the core) NC.noteOn is null and the page plays the key as before.
// The client runs in a vm with a fake host and core (as native-clock-follow.test.js); the index.html hook is pinned by source.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig({ caps, want = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))), put: () => Promise.resolve(),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  const host = { S: () => song, songVer: () => 1, aset: { core: want ? 'native' : 'page' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 801, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false };
  const c3 = { sr: 48000, data: new Float32Array(10).fill(0.5), data2: null };
  const api = { cache: i => i === 3 ? c3 : null, nslots: () => 4, kitV: () => [], kitJSON: () => ({ app: 'thunder', voices: [] }), insts: () => [], loopSecs: () => 1, slicePoints: () => [], toast() {} };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, api, tc, emit, sent, fire };
}
const flush = async () => { for (let i = 0; i < 8; i++) await new Promise(r => setImmediate(r)); };
const clk = { f: 0, wallNs: 0, sr: 48000, outLat: 480 };
const notes = r => r.sent.filter(m => m.t === 'note.on' || m.t === 'note.off');
// attached, the song fitted, pad 3 held by the core
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); r.NC.pad(3, r.api); await flush(); r.fire(); await flush(); return r; }
const hit = { track: 2, pad: 3, note: 48, vel: 0.8, pan: 128, poly: false, rev: false, hold: false };

test('caps.noteOn, native carrying the song, the pad in the core: note.on goes with the schema\'s fields', async () => {
  const r = await up({ caps: { noteOn: true } });
  assert.equal(r.NC.noteOnOk(3), true);
  const h = r.NC.noteOn(Object.assign({}, hit, { note: 53, poly: true, rev: true, pan: 64.4 })); assert.ok(h);
  assert.deepEqual(notes(r), [{ t: 'note.on', track: 2, pad: 3, note: 53, vel: 0.8, pan: 64, col: -1, flags: 3 }]);
  r.NC.noteOff(h); assert.equal(notes(r).length, 1, 'a key with no column has nothing to release');
});
test('a held key takes a column; its note.off releases only that column; eight held = the ninth is the page\'s', async () => {
  const r = await up({ caps: { noteOn: true } });
  const hs = []; for (let k = 0; k < 8; k++) hs.push(r.NC.noteOn(Object.assign({}, hit, { hold: true, poly: true })));
  assert.deepEqual(notes(r).map(m => m.col), [0, 1, 2, 3, 4, 5, 6, 7]);
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { hold: true })), null, 'no free column');
  r.NC.noteOff(hs[2]); assert.deepEqual(notes(r).pop(), { t: 'note.off', track: 2, cols: 4 });
  const again = r.NC.noteOn(Object.assign({}, hit, { hold: true })); assert.equal(again.col, 2, 'the freed column is used again');
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { track: 5, hold: true })).col, 0, 'columns are per track');
});
test('vel and note are clamped to the schema; a track or pad outside it is the page\'s', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.NC.noteOn(Object.assign({}, hit, { vel: 1.7, note: 200, pan: undefined })); const m = notes(r)[0]; assert.equal(m.vel, 1); assert.equal(m.note, 127); assert.equal(m.pan, -1);
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { track: 32 })), null); assert.equal(r.NC.noteOn(Object.assign({}, hit, { track: -1 })), null); assert.equal(r.NC.noteOn(Object.assign({}, hit, { pad: 256 })), null);
});
test('no caps.noteOn: nothing is sent and noteOn is null (the page plays it)', async () => {
  const r = await up({ caps: {} });
  assert.equal(r.NC.noteOnOk(3), false); assert.equal(r.NC.noteOn(hit), null); assert.equal(notes(r).length, 0);
});
test('a pad the core does not hold is the page\'s', async () => {
  const r = await up({ caps: { noteOn: true } });
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { pad: 1 })), null); assert.equal(notes(r).length, 0);
});
test('no fit yet, or the song fell back to the page: the page plays', async () => {
  const r = rig({ caps: { noteOn: true } }); r.tc.ask = m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true, noteOn: true }, sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: false, reasons: ['notes-from'], warn: [] } : {});
  await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); r.NC.pad(3, r.api); await flush(); r.fire(); await flush();
  assert.equal(r.NC.noteOn(hit), null); assert.equal(notes(r).length, 0);
});
test('Sequencer on web, or the page needs the old engine (host.blocked): the page plays', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.host.aset.core = 'page'; assert.equal(r.NC.noteOn(hit), null); r.host.aset.core = 'native'; assert.ok(r.NC.noteOn(hit));
  r.host.blocked = () => 'Ableton Link needs the old engine'; assert.equal(r.NC.noteOn(hit), null); assert.equal(notes(r).length, 1);
});
test('engine down: the page plays, and a key held across the loss is not released into the new engine; back up with its fit: the core again', async () => {
  const r = await up({ caps: { noteOn: true } }); const h = r.NC.noteOn(Object.assign({}, hit, { hold: true })); assert.ok(h);
  r.emit('engine', { up: false }); assert.equal(r.NC.noteOn(hit), null); r.NC.noteOff(h); assert.equal(notes(r).filter(m => m.t === 'note.off').length, 0);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire(); await flush(); r.fire(); await flush();
  r.NC.noteOff(h); assert.equal(notes(r).filter(m => m.t === 'note.off').length, 0, 'an old handle');
  r.NC.pad(3, r.api); await flush(); r.fire(); await flush(); assert.ok(r.NC.noteOn(hit), 'the engine carries the song again');
});
test('err events for note.on / note.off are that note only: nothing fatal, the engine stays up', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.emit('err', { where: 'note.on', msg: 'rc -8', fatal: false }); r.emit('err', { where: 'note.off', msg: 'note.off: cols must be a mask 0..255', fatal: false });
  assert.equal(r.NC.noteOnOk(3), true); assert.ok(r.NC.noteOn(hit), 'the next key goes again');
});
test('an older shell that refuses note.on ("not in the live API"): no more note.on this attach', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.emit('err', { where: 'note.on', msg: 'notes from the host are not in the live API ...', fatal: false });
  assert.equal(r.NC.noteOn(hit), null); assert.equal(r.NC.noteOnOk(3), false);
});
test('index.html: the hook is in preview(), the page keeps MIDI-only / live / sliced / offset / short-synth notes, and previewOff lets the core\'s voice go', () => {
  assert.match(PAGE, /function ncHandNote\(ii, I, ev, note, vol, poly, hold, trk, hand, when\)/);
  assert.match(PAGE, /\(I\.mo \| 0\) === 1 \|\| \(I\.slc \| 0\) > 1 \|\| I\.sync \|\| \+I\.ofs \|\| isLivePad\(I\.pad\) \|\| \(isSyn\(I\.pad\) && !hold\)/);
  assert.match(PAGE, /const nh = I\.mo === 1 \? null : ncHandNote\([^)]*\);[^\n]*\n\s*if \(nh\)\{ if \(h\) h\.nc = nh; return h; \}/);
  assert.match(PAGE, /if \(h\.nc\)\{ try \{ NC\(\)\.noteOff\(h\.nc\); \} catch\(e\)\{\} return; \}/);
  assert.match(PAGE, /preview\(ii, n - 12, vol, true, null, true, -1, true\)/); assert.match(PAGE, /preview\(ii, note, -1, true, null, true, -1, true\)/);
});
test('build 801 or later, cache and client URL agree', () => {
  assert.ok(+(PAGE.match(/const BUILD = (\d+);/) || [])[1] >= 801); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 801);
  assert.match(PAGE, /const CHANGES = \[[\s\S]*?\n\s*\[801, '11 Dec'/);
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=37'") && H.read('sw.js').includes("'./thunder-core-client.js?v=37'"));
});
