// N3 of the native page client (docs/port/PADFLASH-DESIGN.md 3.3): the `notes` records -> host.note, on the playhead's clock; meters.want {notes}. No browser: the client runs in a vm with a fake host and core.
// Covers: a record becomes host.note events with t = the rows' map applied to f + df; notes wait for the first good clock pair; a late note is dropped; flags map; meters.want carries notes only with caps.notes
// and only while a native PLAY runs and host.notesWant says so; a shell without caps.notes is sent nothing new and not listened to.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js');

function rig({ caps, want = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0, wantNow = want;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } }, notes = [];
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 718, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (mode, o) => o || {}, fallback() {}, stopped() {}, row() {}, note: e => notes.push(e), notesWant: () => wantNow };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, emit, sent, notes, handlers, fire, setWant: v => { wantNow = v; }, setNow: v => { now = v; } };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
async function playing(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); r.NC.start('song', { row: 0 }); await flush(); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 }); return r; }
const wants = r => r.sent.filter(m => m.t === 'meters.want');
const N = (df, tr, pad, ii, fl = 0, extra = {}) => Object.assign({ df, tr, pad, ii, fl, v: 200, rate: 1, ofs: 0, dur: 0 }, extra);

test('a notes record becomes host.note events: t = the rows\' map of f + df (wall + offset + output latency), flags and scope fields mapped', async () => {
  const r = await playing({ caps: { notes: true } });
  // the clock pair (48000, 100e9) arrived at page time 5000 ms: offset -95000 ms; 480 frames (10 ms) of output latency
  r.emit('notes', { f: 52800, n: 3, dropped: 0, ev: [N(0, 0, 3, 1), N(480, 2, 7, 4, 1 | 4, { rate: 1.5, ofs: 128 }), N(0, 5, -1, -1, 8 | 16, { ofs: 0.25, dur: 0.5 })] });
  assert.equal(r.notes.length, 3);
  assert.ok(Math.abs(r.notes[0].t - (5000 + 100 + 10) / 1000) < 1e-9, 'due ' + r.notes[0].t);
  assert.ok(Math.abs(r.notes[1].t - (5000 + 100 + 10 + 10) / 1000) < 1e-9, 'df adds frames');
  assert.deepEqual(JSON.parse(JSON.stringify(r.notes[0])), { type: 'note', track: 0, pad: 3, ii: 1, t: r.notes[0].t, rate: 1, rev: false, poly: false, acc: false, midi: false, vel: 200, ofs: 0 });
  const b = r.notes[1]; assert.equal(b.track, 2); assert.equal(b.pad, 7); assert.equal(b.rate, 1.5); assert.equal(b.rev, true); assert.equal(b.acc, true); assert.equal(b.ofs, 128); assert.equal(b.ofsSec, undefined);
  const c = r.notes[2]; assert.equal(c.midi, true); assert.equal(c.pad, -1); assert.equal(c.ii, null, 'no instrument'); assert.equal(c.ofsSec, 0.25); assert.equal(c.durSec, 0.5); assert.equal(c.ofs, undefined, 'chop: seconds');
});
test('the same map as the rows: a note and a row at one frame get one t', async () => {
  const r = await playing({ caps: { notes: true } }); const rows = [];
  r.host.row = it => rows.push(it);
  r.emit('rows', { f: 60000, evs: [{ tr: 0, row: 0, cr: 0, step: 0, phrase: 0 }] }); r.emit('notes', { f: 60000, n: 1, dropped: 0, ev: [N(0, 0, 1, 0)] });
  assert.equal(rows.length, 1); assert.equal(r.notes.length, 1); assert.equal(r.notes[0].t, rows[0].t);
});
test('notes before the first good clock pair wait for it; a note already 30 ms past is dropped', async () => {
  const r = rig({ caps: { notes: true } }); await r.NC.attach(r.host); r.emit('clock', { f: 0, wallNs: 0, sr: 48000, outLat: 480 }); await flush();
  r.NC.start('song', { row: 0 }); await flush();
  r.emit('notes', { f: 1000, n: 1, dropped: 0, ev: [N(0, 0, 1, 0)] }); r.emit('notes', { f: 5800, n: 1, dropped: 0, ev: [N(0, 0, 2, 0)] });
  assert.equal(r.notes.length, 0);
  r.emit('clock', { f: 4800, wallNs: 50e9, sr: 48000, outLat: 480 });   // arrived at 5000: offset -45000
  // pad 1: wall 50000 + (1000-4800)/48 ms - 45000 + 10 = 4930.8 ms = 69 ms before now: late; pad 2: 5000 + 20.8 + 10 > now: kept
  assert.deepEqual(r.notes.map(n => n.pad), [2]);
});
test('no notes events are handed over when nothing plays natively', async () => {
  const r = rig({ caps: { notes: true } }); await r.NC.attach(r.host); r.emit('clock', { f: 48000, wallNs: 100e9, sr: 48000, outLat: 480 });
  r.emit('notes', { f: 52800, n: 1, dropped: 0, ev: [N(0, 0, 1, 0)] }); assert.equal(r.notes.length, 0);
});
test('meters.want carries notes:true while a native PLAY runs and the page wants them; notes:false when it stops wanting or at STOP; no other key changes', async () => {
  const r = await playing({ caps: { notes: true, meters2: true } });
  r.fire(); const w = wants(r); assert.ok(w.length >= 1, 'a meters.want went out'); const last = w[w.length - 1];
  assert.equal(last.notes, true); assert.deepEqual(last.fx, []); assert.equal(last.rate, 30);
  r.setWant(false); r.NC.metersSync(); r.fire(); assert.equal(wants(r).pop().notes, false, 'the screen shows nothing: off');
  r.setWant(true); r.NC.metersSync(); r.fire(); assert.equal(wants(r).pop().notes, true);
  r.NC.stop(); await flush(); r.fire(); assert.equal(wants(r).pop().notes, false, 'STOP switches it off');
});
test('notes alone (no meters2) still goes out as a meters.want; without caps.notes nothing new is sent and nothing is listened to', async () => {
  const a = await playing({ caps: { notes: true } }); a.fire(); assert.equal(wants(a).pop().notes, true);
  for (const caps of [{}, { meters2: true }]) {
    const r = await playing({ caps }); r.fire(); r.setWant(true); r.NC.metersSync(true); r.fire();
    assert.ok(wants(r).every(m => !('notes' in m)), 'no notes key: ' + JSON.stringify(wants(r)));
    assert.equal((r.handlers.notes || []).length, 0, 'no listener');
    r.emit('notes', { f: 52800, n: 1, dropped: 0, ev: [N(0, 0, 1, 0)] }); assert.equal(r.notes.length, 0);
  }
  const r = await playing({ caps: {} }); r.fire(); assert.equal(wants(r).length, 0, 'a shell with neither cap is sent no meters.want at all');
});

test('source: the page\'s flash path reads the heard clock with PLAYHEAD OFFSET on a native run and the audio clock otherwise; the hooks are there', () => {
  const src = H.read('index.html');
  const blink = (src.match(/const blinkMs = [^\n]*/) || [])[0]; assert.ok(blink, 'blinkMs');
  const run = (nc, t) => vm.runInNewContext(blink + '; blinkMs({t})', { tp: { nc }, phOff: 50, performance: { now: () => 10000 }, ctx: { currentTime: 20 }, heardLat: () => 0.1, moFxLat: () => 0.02, Math, t });
  assert.ok(Math.abs(run(true, 10.2) - 250) < 1e-6, 'native: (t + phOff - now) ms');
  assert.equal(run(true, 9), 0, 'a note already past flashes now');
  assert.ok(Math.abs(run(false, 20.5) - 620) < 1e-6, 'page: t - ctx.currentTime + heardLat + moFxLat');
  assert.equal((src.match(/blinkMs\(e\)/g) || []).length, 2, 'padBlink and inlBlink');
  assert.match(src, /note:e => \{ if \(tp\.nc && tp\.on && e\) padBlink\(e\); \}/); assert.match(src, /notesWant:\(\) => !document\.hidden && tp\.on && tp\.nc && \(view === 'synth' \|\| \(view === 'tracker' && inlWant\(\)\)\)/);
  assert.equal((src.match(/heardNow\(\)/g) || []).length, 6, 'sndFrame and the scope line, plus build 797: modScBeat, the beats display and dkFxPat, plus build 885: the dot on the waveform');
});
