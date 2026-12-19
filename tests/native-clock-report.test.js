// 5 Dec 2026 (build 761): the playback report's "native clock" block (Mac lag investigation): the figures come from NC.clockInfo() and are absent without a shell.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), H = require('./helpers');
const src = H.read('index.html');
const block = src.match(/function nativeClockText\(\)\{[\s\S]*?\n\}\n/);

function rig() {
  const handlers = {}; let clock = 5000;
  const tc = { host: 'mac', send: () => {}, ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', id: 1, v: 1, core: 'n2-live', caps: { nativeAudio: true }, sr: 48000, host: 'mac', build: '1234', outLat: 480, maxPadBytes: 0, maxSongBytes: 1 << 24 } : { ok: true }),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: () => {} };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const sb = { Promise, Error, JSON, Object, Array, Map, Math, isFinite, setTimeout, clearTimeout, setInterval, clearInterval, Float32Array, Date, thunderCore: tc };
  sb.window = sb; vm.createContext(sb); vm.runInContext(H.read('thunder-core-client.js'), sb, { filename: 'thunder-core-client.js' });
  const rows = [];
  const host = { tpLog: () => {}, pbLog: () => {}, nativeChanged: () => {}, build: () => 761, prerender: () => {}, now: () => clock, S: () => ({ bpm: 120, ticks: 6, lpb: 4, song: [] }), songVer: () => 1, toast: () => {}, row: it => rows.push(it), nativeWanted: () => true };
  return { sb, NC: sb.__thunderClient, host, emit, rows, setNow: v => { clock = v; } };
}
const textOf = (NC) => { const c = vm.createContext({ NC: () => NC, Math, isFinite }); vm.runInContext(block[0] + ';this.out = nativeClockText();', c); return c.out; };

test('with a Mac-like clock the report has the native clock block with the right numbers', async () => {
  assert.ok(block, 'nativeClockText exists');
  const r = rig(); await r.NC.attach(r.host); assert.equal(r.NC.on, true);
  assert.equal(r.NC.clockInfo().have, false);
  assert.match(textOf(r.NC), /clock map: no clock event yet/);
  // wallNs is 7 s behind nowNs (two clocks): wall 100 s, now 107 s
  r.setNow(5000); r.emit('clock', { f: 48000, sr: 48000, wallNs: 100e9, nowNs: 107e9, outLat: 960, fxLat: 2400 });
  const i = r.NC.clockInfo();
  assert.equal(i.host, 'mac'); assert.equal(i.build, '1234'); assert.equal(i.sr, 48000); assert.equal(i.f0, 48000); assert.equal(i.w0, 100000);
  assert.equal(i.outLat, 960); assert.equal(i.outLatMs, 20); assert.equal(i.fxLat, 2400); assert.equal(i.fxLatMs, 50);
  assert.equal(i.hasNowNs, true); assert.equal(i.nowMinusWallMs, 7000); assert.ok(Math.abs(i.ageMs - 7000) < 1e-6); assert.equal(i.off, 5000 - 107000);
  r.setNow(5100);
  const txt = textOf(r.NC);
  assert.match(txt, /^--- native clock ---\nhost mac · shell build 1234 · sample rate 48000 Hz\n/);
  assert.match(txt, /clock map: w0 100000 ms · f0 48000 · off -102000 ms\n/);
  assert.match(txt, /output \(device, reported by the shell\) 960 frames \(20 ms\) \+ fx look-ahead \+ PDC \(master chain, pump effects; already compensated in the playhead\) 2400 frames \(50 ms\) = heard 70 ms after the engine renders \(outLat \/ fxLat\)\n/);
  assert.match(txt, /nowNs present · nowNs - wallNs 7000 ms · age when handled 7000 ms\n/);
  assert.match(txt, /newest queued position item: due - ms ahead of now/);
});

test('a clock event without nowNs says so, and the ahead figure follows the newest row item', async () => {
  const r = rig(); await r.NC.attach(r.host);
  r.setNow(5000); r.emit('clock', { f: 0, sr: 48000, wallNs: 4990e6, outLat: 0, fxLat: 0 });
  let txt = textOf(r.NC); assert.match(txt, /nowNs ABSENT \(wallNs used\) · nowNs - wallNs - ms/);
  assert.equal(r.NC.clockInfo().outLat, 480, 'the hello outLat when the event has none');
});

test('no shell: no clock info and no block', () => {
  const c = vm.createContext({ NC: () => undefined, Math, isFinite }); vm.runInContext(block[0] + ';this.out = nativeClockText();', c); assert.equal(c.out, '');
  const c2 = vm.createContext({ NC: () => ({ on: false, clockInfo: () => null }), Math, isFinite }); vm.runInContext(block[0] + ';this.out = nativeClockText();', c2); assert.equal(c2.out, '');
  assert.match(src, /return head \+ nativeClockText\(\) \+ PB\.log\.join/);
  assert.match(src, /const BUILD = \d+;/);
});

test('the report head calls the page context latency "NOT what you hear" when the native engine is on, and keeps the plain line otherwise', () => {
  assert.ok(src.includes("return nativeClockText() ? 'page context latency (NOT what you hear: the native engine plays; see the native clock block) ' + pc : 'latency ' + pc"));
});
