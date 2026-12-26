// SCOPE / SPECTRUM FROM THE NATIVE ENGINE, page side (build 802; PARITY-AUDIT item 13; shells: docs/port/SCOPE-TAP.md on `n1/spectrum-tap`): with hello caps.scope NC.scopeAn(kind, fftSize, tau) returns an AnalyserNode-like object fed by
// `scope` events and keeps `scope.want` on only while a screen asks (a lease). No cap, engine down: null (the page's own analyser). The client runs in a vm with a fake host and core; the index.html hooks are pinned by source.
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
  const host = { S: () => ({ name: 'x' }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 802, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  return { sb, NC: sb.__thunderClient, host, tc, emit, sent, tick: ms => { now += ms; }, fire: () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); }, timers: () => tm.size };
}
const flush = async () => { for (let i = 0; i < 8; i++) await new Promise(r => setImmediate(r)); };
async function up(o) { const r = rig(o); await r.NC.attach(r.host); await flush(); return r; }
const wants = r => r.sent.filter(m => m.t === 'scope.want');
const b64 = f32 => Buffer.from(new Uint8Array(f32.buffer, f32.byteOffset, f32.byteLength)).toString('base64');
const win = (r, samples, sr = 48000) => r.emit('scope', { seq: 1, f: 1000, sr, n: samples.length, lapped: 0, b: b64(Float32Array.from(samples)) });
const sine = (n, cyc, amp = 0.5) => Array.from({ length: n }, (_, i) => amp * Math.sin(2 * Math.PI * cyc * i / n));

test('no caps.scope: scopeAn is null and nothing is sent', async () => {
  const r = await up({ caps: {} });
  assert.equal(r.NC.scopeAn('spec', 4096, 0.8), null); assert.equal(wants(r).length, 0);
});
test('caps.scope: the first ask sends scope.want on with the fftSize as frames; the largest of the live kinds wins; an unchanged wish is not re-sent', async () => {
  const r = await up({ caps: { scope: true } });
  const a = r.NC.scopeAn('snd', 2048, 0); assert.ok(a);
  assert.deepEqual(wants(r), [{ t: 'scope.want', on: true, hz: 24, frames: 2048 }]);
  r.NC.scopeAn('snd', 2048, 0); assert.equal(wants(r).length, 1);
  r.NC.scopeAn('spec', 4096, 0.8); assert.deepEqual(wants(r).pop(), { t: 'scope.want', on: true, hz: 24, frames: 4096 });
  r.NC.scopeAn('spec', 100000, 0.8); assert.equal(wants(r).pop().frames, 8192, 'clamped to the schema');
});
test('the lease lapses: with no screen asking, scope.want off goes once, and the cost stops (no windows kept)', async () => {
  const r = await up({ caps: { scope: true } });
  r.NC.scopeAn('snd', 2048, 0); win(r, sine(2048, 8));
  r.tick(2000); r.fire();
  assert.deepEqual(wants(r).pop(), { t: 'scope.want', on: false }); assert.equal(wants(r).length, 2);
  r.tick(2000); r.fire(); assert.equal(wants(r).length, 2, 'not repeated');
  win(r, sine(2048, 8)); assert.equal(r.NC.scopeState().win, 0, 'a late window after off is dropped');
  r.NC.scopeAn('snd', 2048, 0); assert.equal(wants(r).pop().on, true, 'asked again: on again');
});
test('a screen that stops asking while another still does keeps the tap on, with the smaller size', async () => {
  const r = await up({ caps: { scope: true } });
  r.NC.scopeAn('spec', 4096, 0.8); r.tick(500); r.NC.scopeAn('snd', 2048, 0); r.tick(400); r.NC.scopeAn('snd', 2048, 0); r.fire();
  assert.deepEqual(wants(r).pop(), { t: 'scope.want', on: true, hz: 24, frames: 2048 });
});
test('engine down then up: the wish is sent again; down with no ask sends nothing', async () => {
  const r = await up({ caps: { scope: true } });
  r.NC.scopeAn('snd', 2048, 0); assert.equal(wants(r).length, 1);
  r.emit('engine', { up: false }); assert.equal(r.NC.scopeAn('snd', 2048, 0), null, 'down: the page analyser');
  r.emit('engine', { up: true }); assert.equal(wants(r).length, 2); assert.equal(wants(r)[1].on, true);
  const q = await up({ caps: { scope: true } }); q.emit('engine', { up: true }); assert.equal(wants(q).length, 0);
});
test('a refusal (err where scope.want, not in the live API) stops asking this attach', async () => {
  const r = await up({ caps: { scope: true } });
  r.NC.scopeAn('snd', 2048, 0); r.emit('err', { where: 'scope.want', msg: 'not in the live API' });
  assert.equal(r.NC.scopeAn('snd', 2048, 0), null);
});
test('time domain: the last fftSize samples of the newest window, oldest first; a short window is left-padded with zeros; byte form is 128 + 128 x', async () => {
  const r = await up({ caps: { scope: true } });
  const a = r.NC.scopeAn('snd', 128, 0);
  const z = new Float32Array(128); a.getFloatTimeDomainData(z); assert.ok(z.every(v => v === 0), 'no window yet: silence');
  win(r, Array.from({ length: 256 }, (_, i) => i / 256));
  a.getFloatTimeDomainData(z); assert.ok(Math.abs(z[0] - 128 / 256) < 1e-6 && Math.abs(z[127] - 255 / 256) < 1e-6);
  win(r, [1, -1, 0.5]); a.getFloatTimeDomainData(z); assert.equal(z[124], 0); assert.equal(z[125], 1); assert.equal(z[126], -1); assert.equal(z[127], 0.5);
  const u = new Uint8Array(128); a.getByteTimeDomainData(u); assert.deepEqual([u[124], u[125], u[126], u[127]], [128, 255, 0, 192]);
  assert.equal(a.fftSize, 128); assert.equal(a.frequencyBinCount, 64);
});
test('spectrum: a sine on bin 100 of 2048 peaks there at about the Web Audio level; smoothing advances once per window; byte form scales -100..-30 dB', async () => {
  const r = await up({ caps: { scope: true } });
  const a = r.NC.scopeAn('spec', 2048, 0); assert.equal(a.minDecibels, -100); assert.equal(a.maxDecibels, -30);
  const f = new Float32Array(1024); a.getFloatFrequencyData(f); assert.ok(f.every(v => v === -Infinity), 'no window: -Infinity');
  win(r, sine(2048, 100, 0.5)); a.getFloatFrequencyData(f);
  let pk = 0; for (let i = 1; i < f.length; i++) if (f[i] > f[pk]) pk = i;
  assert.equal(pk, 100);
  // a unit-amplitude-A sine under a Blackman window: |X|/N = A * (sum w) / (2N) = A * 0.42 / 2 -> 0.5 * 0.21 = 0.105 -> -19.6 dB
  assert.ok(Math.abs(f[100] - 20 * Math.log10(0.105)) < 0.3, 'level ' + f[100]);
  const g = new Float32Array(1024); a.getFloatFrequencyData(g); assert.deepEqual(Array.from(g.subarray(95, 105)), Array.from(f.subarray(95, 105)), 'same window: not smoothed twice');
  const u = new Uint8Array(1024); a.getByteFrequencyData(u); const want = Math.round(255 * (f[100] + 100) / 70); assert.equal(u[100], Math.max(0, Math.min(255, want))); assert.equal(u[600], 0);
  win(r, sine(2048, 100, 0.5)); const h = new Float32Array(1024); a.getFloatFrequencyData(h); assert.equal(h[100], f[100], 'tau 0: the same window gives the same level');
});
test('smoothing: tau 0.8 moves 20% toward a new window each window', async () => {
  const r = await up({ caps: { scope: true } });
  const a = r.NC.scopeAn('spec', 1024, 0.8), f = new Float32Array(512), g = new Float32Array(512);
  win(r, sine(1024, 50, 0.5)); a.getFloatFrequencyData(f);
  win(r, sine(1024, 50, 0.5)); a.getFloatFrequencyData(g);
  assert.ok(Math.abs((10 ** (g[50] / 20)) / (10 ** (f[50] / 20)) - 1.8) < 0.02, 'the second window adds 0.2 x X to 0.2 x X: 0.2 + 0.16 = 0.36 vs 0.2');
});
test('windows of the wrong length or garbage are dropped; the sample rate follows the window', async () => {
  const r = await up({ caps: { scope: true } });
  const a = r.NC.scopeAn('snd', 128, 0);
  r.emit('scope', { n: 256, sr: 48000, f: 1, b: b64(new Float32Array(10)) }); assert.equal(r.NC.scopeState().win, 0);
  r.emit('scope', { n: 4, sr: 48000, f: 1, b: '!!' }); assert.equal(r.NC.scopeState().win, 0);
  assert.equal(a.sr, 48000); win(r, [0, 0, 0, 0], 44100); assert.equal(a.sr, 44100);
});

// ---- the page hooks, by source -----------------------------------------------------------------------------------------------------
test('index.html: the three screens take the native analyser first, only on a native run (tp.nc; build 909: or stopped, just after a dry note) and not with METERS off; the page analyser is the fallback', () => {
  assert.match(PAGE, /function ncScopeAn\(kind, fft, tau\)\{ try \{ if \(\(!tp\.nc && !\(dryLast && !tp\.on && \(performance\.now\(\) - dryLast < 1500 \|\| dryLvl\(\) > 0\) && dryC\(\)\)\) \|\| meterHold\(\)\) return null;[^\n]*\n\s*const C = NCON\(\) && NC\(\); return C && C\.scopeAn \? C\.scopeAn\(kind, fft, tau\) : null; \}/);
  assert.match(PAGE, /function sndAnalyser\(\)\{\n  const nn = ncScopeAn\('snd', 2048, 0\);/);
  assert.match(PAGE, /function specAnalyser\(\)\{\n  const nn = ncScopeAn\('spec', 4096, 0\.8\);/);
  assert.match(PAGE, /const dan = live \? specAnalyser\(\) : null;/); assert.match(PAGE, /dan\.getFloatFrequencyData\(dkSpec\); const sr = dan\.sr \|\| ctx\.sampleRate/);
  assert.equal((PAGE.match(/an\.getFloatFrequencyData\(dkSpec\); const sr = an\.sr \|\| ctx\.sampleRate/g) || []).length, 2, 'stage spectrum and the EQ spectrum');
  assert.equal((PAGE.match(/ncScopeAn\(/g) || []).length, 3 + 0, 'the definition and the two analysers');
});
test('thunder-core-client.js: the wish is re-sent after hello and engine up, and dropped with the engine; the tap is not asked for without the cap', () => {
  assert.match(CLIENT, /NC\.caps\.scope === true/); assert.match(CLIENT, /on\('scope', onScope\)/);
  assert.match(CLIENT, /SC\.refused = false; SC\.errN = 0; scopeUp\(\);/); assert.match(CLIENT, /liveReset\(\); fxForget\(\); noteReset\(\); scopeUp\(\);/); assert.match(CLIENT, /noteReset\(\); scopeDown\(\);/);
});
