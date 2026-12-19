// REC step 4, build 794: the Android shim (native/android/.../res/raw/thunder_bridge.js) has no thunderCore.take(), so the client reads the take itself: ask({t:'take'}) and the
// `take.chunk` events {rid, c, off, b} the shell sends before the reply (the wire the desktop shim decodes). A shim WITH take() (the desktop) is still used as is. No browser: the client runs in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), SRC = H.read('index.html');

const b64 = f => Buffer.from(new Uint8Array(f.buffer, f.byteOffset, f.byteLength)).toString('base64');
function rig(caps, withTake) {
  const asks = [], handlers = {}, sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, Uint8Array, atob: s => Buffer.from(s, 'base64').toString('latin1'),
    setTimeout: () => 0, clearTimeout() {}, setInterval: () => 0, clearInterval() {} };
  sb.window = sb; let nextId = 1;
  const emit = (t, m) => (handlers[t] || []).slice().forEach(fn => fn(m));
  const tc = { host: 'android', send() {},
    ask: (m, ms) => { m.id = nextId++; asks.push({ m, ms });
      if (m.t === 'hello') return Promise.resolve({ t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' });
      if (m.t === 'dev.list') return Promise.resolve({ ok: true, devices: [], out: '', in: '' });
      if (m.t === 'take') { if (m.take !== 7) return Promise.resolve({ t: 'reply', id: m.id, ok: false, error: 'no take with id ' + m.take });
        const n = m.n, a = new Float32Array(n).map((_, i) => (m.off + i) / 100), half = n >> 1;   // two chunks, out of order, plus another request's chunk that must be ignored
        return new Promise(r => setImmediate(() => { emit('take.chunk', { t: 'take.chunk', rid: m.id, c: 0, off: half, b: b64(a.subarray(half)) }); emit('take.chunk', { t: 'take.chunk', rid: m.id + 99, c: 0, off: 0, b: b64(new Float32Array(n).fill(9)) });
          emit('take.chunk', { t: 'take.chunk', rid: m.id, c: 0, off: 0, b: b64(a.subarray(0, half)) }); r({ t: 'reply', id: m.id, ok: true, sr: 48000, nch: 1, frames: n, hostNs0: 123456789, latencyFrames: 0 }); })); }
      return Promise.resolve({}); },
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(h => h !== fn); } };
  if (withTake) tc.take = (id, o) => { tc.tookVia = 'shim'; return Promise.resolve({ sr: 44100, ch: 1, frames: o.n, data: [new Float32Array(o.n).fill(0.5)], hostNs0: 5, latencyFrames: 3 }); };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const host = { S: () => ({ song: [] }), songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => 0, prerender() {}, build: () => 794, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep() {}, begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, midiCfg: () => ({}) };
  return { NC: sb.__thunderClient, host, asks, handlers, tc };
}
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

test('Android shim without take(): recTake asks `take` and assembles the take.chunk events (by rid, at their off), with hostNs0', async () => {
  const r = rig({ inputs: true, inDevs: true }, false); await r.NC.attach(r.host); await flush();
  const got = await r.NC.recTake(7, [0], 10);
  assert.equal(got.ok, true); assert.equal(got.sr, 48000); assert.equal(got.hostNs0, 123456789);
  assert.deepEqual(Array.from(got.data[0]).map(v => Math.round(v * 100)), [0, 1, 2, 3, 4, 5, 6, 7, 8, 9]);
  const a = r.asks.find(x => x.m.t === 'take'); assert.equal(a.m.ch, 0); assert.equal(a.m.off, 0); assert.equal(a.m.n, 10); assert.ok(a.ms >= 60000, 'a long timeout: a big take takes a while');
  assert.equal((r.handlers['take.chunk'] || []).length, 0, 'the chunk listener is removed');
});
test('Android shim without take(): a refused take resolves {ok:false} with the shell\'s reason', async () => {
  const r = rig({ inputs: true, inDevs: true }, false); await r.NC.attach(r.host); await flush();
  const got = await r.NC.recTake(3, [0], 4); assert.equal(got.ok, false); assert.match(got.error, /no take with id 3/);
  assert.equal((r.handlers['take.chunk'] || []).length, 0);
});
test('a shim with take() (the desktop): used as before', async () => {
  const r = rig({ devices: true, inputs: true }, true); await r.NC.attach(r.host); await flush();
  const got = await r.NC.recTake(7, [0], 4); assert.equal(r.tc.tookVia, 'shim'); assert.equal(got.sr, 44100); assert.equal(got.hostNs0, 5);
  assert.ok(!r.asks.some(x => x.m.t === 'take'));
});
test('index.html: a native PATTERN take is cut from the take\'s hostNs0 (latency inside it), rec.start\'s hostNs + input latency only without one', () => {
  assert.match(SRC, /const h0 = \+got\.hostNs0 \|\| \+\(r && r\.hostNs0\) \|\| 0;/);
  assert.match(SRC, /RCD\.natMap = h0 > 0 \? \{hostNs:h0, latS:0\} : \{hostNs:nat\.startNs \|\| 0, latS:nat\.opened\.latencyMs \/ 1000\};/);
  // B2 is gated on the input (natIn = NC.inOn: desktop caps.devices or Android caps.inDevs), never on natDev
  assert.match(SRC, /const natIn = \(\) => \{ const c = natC\(\); return c && c\.inOn && c\.inOn\(\) \? c : null; \};/);
  assert.match(SRC, /blocked:\(\) => \(RCD\.sync \|\| RCD\.starting\) && !\(RCD\.sync && RCD\.sync\.nat\)/);
});
