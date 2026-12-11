// PER-TRACK SPECTRUM FROM THE NATIVE ENGINE, page side (build 805; native #777, docs/port/SCOPE-TAP.md "Per-track taps" on `n1/track-analysers`): with hello caps.scopeTracks (a number, 4) NC.scopeAn(kind, 512, 0.8, track) returns an
// AnalyserNode-like object fed by `{t:'scope', tr, ...}` events and keeps `scope.want {on, tr, hz, frames}` on only while a screen asks (a lease per track, at most caps.scopeTracks tracks). The master's path is unchanged.
// The client runs in a vm with a fake host and core (as native-scope.test.js); the index.html hooks are pinned by source.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig({ caps } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, Float64Array, Uint8Array, atob: s => Buffer.from(s, 'base64').toString('binary'), setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'desktop', send: m => sent.push(JSON.parse(JSON.stringify(m))), put: () => Promise.resolve(),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'desktop' } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const host = { S: () => ({ name: 'x' }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 805, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  return { sb, NC: sb.__thunderClient, host, emit, sent, tick: ms => { now += ms; }, fire: () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); } };
}
const flush = async () => { for (let i = 0; i < 8; i++) await new Promise(r => setImmediate(r)); };
async function up(o) { const r = rig(o); await r.NC.attach(r.host); await flush(); return r; }
const wants = r => r.sent.filter(m => m.t === 'scope.want');
const b64 = f32 => Buffer.from(new Uint8Array(f32.buffer, f32.byteOffset, f32.byteLength)).toString('base64');
const win = (r, tr, samples, sr = 48000) => r.emit('scope', Object.assign({ seq: 1, f: 1000, sr, n: samples.length, lapped: 0, b: b64(Float32Array.from(samples)) }, tr == null ? {} : { tr }));
const sine = (n, cyc, amp = 0.5) => Array.from({ length: n }, (_, i) => amp * Math.sin(2 * Math.PI * cyc * i / n));
const trk = (r, t) => r.NC.scopeAn('trk', 512, 0.8, t);

test('no caps.scopeTracks (or 0): the track analyser is null and nothing is sent; caps.scope alone does not give track taps', async () => {
  for (const caps of [{}, { scope: true }, { scopeTracks: 0 }]) { const r = await up({ caps }); assert.equal(trk(r, 3), null); assert.equal(wants(r).length, 0); }
});
test('caps.scopeTracks 4: the first ask for track 3 sends scope.want {on, tr:3, hz, frames:512}; asked again it is not re-sent; the object has the AnalyserNode shape', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); const a = trk(r, 3);
  assert.ok(a); assert.equal(a.fftSize, 512); assert.equal(a.frequencyBinCount, 256); assert.equal(a.smoothingTimeConstant, 0.8);
  assert.deepEqual(wants(r), [{ t: 'scope.want', on: true, tr: 3, hz: 20, frames: 512 }]);
  trk(r, 3); assert.equal(wants(r).length, 1); assert.equal(trk(r, 3), a, 'one object per track');
  assert.notEqual(trk(r, 4), a); assert.deepEqual(wants(r).pop(), { t: 'scope.want', on: true, tr: 4, hz: 20, frames: 512 });
});
test('at most caps.scopeTracks tracks: a fifth gets null and nothing is sent; once a lease lapses the fifth is served', async () => {
  const r = await up({ caps: { scopeTracks: 4 } });
  for (let t = 0; t < 4; t++) assert.ok(trk(r, t)); assert.equal(trk(r, 9), null); assert.equal(wants(r).length, 4);
  r.tick(500); for (let t = 1; t < 4; t++) trk(r, t);   // track 0 stops being asked
  r.tick(400); const a = trk(r, 9); assert.ok(a, 'a slot is free'); const w = wants(r), last = w.slice(-2);
  assert.deepEqual(last, [{ t: 'scope.want', on: false, tr: 0 }, { t: 'scope.want', on: true, tr: 9, hz: 20, frames: 512 }], 'the end goes before the start');
  r.NC.scopeAn('trk', 512, 0.8, 32); assert.equal(trk(r, 32), null, 'the master column and beyond: no track tap'); assert.equal(trk(r, -1), null); assert.equal(trk(r, 1.5), null);
});
test('the lease lapses: scope.want {on:false, tr} goes once per track, the window is dropped, a late window is ignored; asked again: on again', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); trk(r, 2); win(r, 2, sine(512, 8)); assert.equal(r.NC.scopeState().tr[2].win, 1);
  r.tick(2000); r.fire(); assert.deepEqual(wants(r).pop(), { t: 'scope.want', on: false, tr: 2 }); assert.equal(wants(r).length, 2);
  r.tick(2000); r.fire(); assert.equal(wants(r).length, 2, 'not repeated');
  win(r, 2, sine(512, 8)); assert.equal(r.NC.scopeState().tr[2].win, 0);
  trk(r, 2); assert.deepEqual(wants(r).pop(), { t: 'scope.want', on: true, tr: 2, hz: 20, frames: 512 });
});
test('the master tap is untouched: its want has no tr, its events (no tr) never feed a track, a track\'s events never feed the master', async () => {
  const r = await up({ caps: { scope: true, scopeTracks: 4 } });
  const m = r.NC.scopeAn('snd', 2048, 0), a = trk(r, 5);
  assert.deepEqual(wants(r), [{ t: 'scope.want', on: true, hz: 24, frames: 2048 }, { t: 'scope.want', on: true, tr: 5, hz: 20, frames: 512 }]);
  win(r, null, sine(2048, 100)); assert.equal(r.NC.scopeState().win, 1); assert.equal(r.NC.scopeState().tr[5].win, 0);
  win(r, 5, sine(512, 40)); assert.equal(r.NC.scopeState().win, 1); assert.equal(r.NC.scopeState().tr[5].win, 1);
  r.tick(2000); r.fire(); assert.ok(wants(r).some(w => w.on === false && w.tr == null), 'master off'); assert.ok(wants(r).some(w => w.on === false && w.tr === 5), 'track off');
  assert.ok(m && a);
});
test('a window for a track nobody watches (or a bad tr) is ignored', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); trk(r, 1);
  win(r, 7, sine(512, 8)); win(r, '1', sine(512, 8)); assert.equal(r.NC.scopeState().tr[1].win, 0); assert.equal(r.NC.scopeState().tr[7], undefined);
});
test('spectrum: a sine on bin 40 of 512 peaks there at about the Web Audio level; time domain and byte form work; smoothing advances once per window', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); const a = trk(r, 0);
  const f = new Float32Array(256); a.getFloatFrequencyData(f); assert.ok(f.every(v => v === -Infinity), 'no window: -Infinity');
  win(r, 0, sine(512, 40, 0.5)); a.getFloatFrequencyData(f);
  let pk = 0; for (let i = 1; i < f.length; i++) if (f[i] > f[pk]) pk = i; assert.equal(pk, 40);
  // tau 0.8: one window gives (1 - 0.8) x the Blackman level 0.5 * 0.21 = 0.105
  assert.ok(Math.abs(f[40] - 20 * Math.log10(0.2 * 0.105)) < 0.3, 'level ' + f[40]);
  const g = new Float32Array(256); a.getFloatFrequencyData(g); assert.deepEqual(Array.from(g.subarray(35, 45)), Array.from(f.subarray(35, 45)), 'same window: not smoothed twice');
  const u = new Uint8Array(256); a.getByteFrequencyData(u); assert.equal(u[40], Math.max(0, Math.min(255, Math.round(255 * (f[40] + 100) / 70)))); assert.equal(u[200], 0);
  const z = new Float32Array(512); a.getFloatTimeDomainData(z); assert.ok(Math.abs(z[10] - 0.5 * Math.sin(2 * Math.PI * 40 * 10 / 512)) < 1e-6);
  assert.equal(a.sr, 48000); win(r, 0, sine(512, 40), 44100); assert.equal(a.sr, 44100);
});
test('two tracks keep their own windows and smoothing', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); const a = trk(r, 0), b = trk(r, 1);
  win(r, 0, sine(512, 40)); win(r, 1, sine(512, 90));
  const fa = new Float32Array(256), fb = new Float32Array(256); a.getFloatFrequencyData(fa); b.getFloatFrequencyData(fb);
  const pk = f => { let p = 0; for (let i = 1; i < f.length; i++) if (f[i] > f[p]) p = i; return p; }; assert.equal(pk(fa), 40); assert.equal(pk(fb), 90);
});
test('engine down then up: every watch is sent again; down with no ask sends nothing; a track watch is not asked while down', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); trk(r, 1); trk(r, 6); assert.equal(wants(r).length, 2);
  r.emit('engine', { up: false }); assert.equal(trk(r, 1), null, 'down: no analyser'); r.emit('engine', { up: true }); assert.equal(wants(r).length, 4);
  assert.deepEqual(wants(r).slice(2).map(w => w.tr).sort(), [1, 6]); assert.ok(wants(r).slice(2).every(w => w.on === true));
  const q = await up({ caps: { scopeTracks: 4 } }); q.emit('engine', { up: true }); assert.equal(wants(q).length, 0);
});
test('a refusal for a track (err scope.want with tr) sends that watch again; "not in the live API" with only tracks watched stops the track taps (this attach)', async () => {
  const r = await up({ caps: { scopeTracks: 4 } }); trk(r, 1); r.emit('err', { where: 'scope.want', tr: 1, msg: 'busy' }); r.fire(); assert.equal(wants(r).length, 2, 'asked again at the tick');
  r.emit('err', { where: 'scope.want', msg: 'not in the live API' }); assert.equal(trk(r, 1), null);
});
test('index.html: the FX curve takes the engine\'s track tap first on a native run and the page\'s buses[t].an otherwise; the sample rate follows the analyser', () => {
  assert.match(PAGE, /function ncTrackAn\(t\)\{ try \{ if \(!tp\.nc \|\| meterHold\(\) \|\| !\(t >= 0 && t < NT\)\) return null; const C = NCON\(\) && NC\(\); return C && C\.scopeAn \? C\.scopeAn\('trk', 512, 0\.8, t\) : null; \}/);
  assert.match(PAGE, /an = ncTrackAn\(t\) \|\| \(rt && rt\.pl && rt\.pl\.buses\[t\] && rt\.pl\.buses\[t\]\.an\); \} catch\(_\)\{\}/);
  assert.match(PAGE, /const sr = an\.sr \|\| \(ctx \? ctx\.sampleRate : 48000\), bin = sr \/ 2 \/ A\.fd\.length;/);
  assert.equal((PAGE.match(/ncTrackAn\(/g) || []).length, 2, 'the definition and the FX curve');
  assert.equal((PAGE.match(/ncScopeAn\(/g) || []).length, 3, 'the master path is unchanged');
});
test('thunder-core-client.js: caps.scopeTracks, the track events are told apart by tr, the watches are re-sent after hello / engine up', () => {
  assert.match(CLIENT, /NC\.caps\.scopeTracks \| 0\) > 0/); assert.match(CLIENT, /if \(m\.tr != null\) \{ var q = TS\.t\[m\.tr\]/);
  assert.match(CLIENT, /TS\.refused = false; TS\.errN = 0;/); assert.match(CLIENT, /tscopeUp\(\); \}/); assert.match(CLIENT, /clearTimeout\(SC\.t\); SC\.t = 0; tscopeDown\(\); \}/);
});
