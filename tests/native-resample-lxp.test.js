// Build 798: (1) the native chains host's Resample takes (chains.resample.chunk pieces + the closing chains.resample) are rebuilt by the client into the web worklet's take
// {id, L, R, sr, bars, tempo, pad, slices, track} for host.resampleIn; a missing piece or a closing event alone calls nothing. (2) setLxp (LIVE TRANSPOSE mode change) tells the native engine
// {t:'lxp', st:0} through the client, only on a native run (tp.nc); the web engine path is unchanged. Rig: the fake thunderCore of native-client-fxhold.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), src = H.read('index.html');
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };
const b64 = a => Buffer.from(new Float32Array(a).buffer).toString('base64');

function rig(withHost = true) {
  const sent = [], handlers = {}, got = [];
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Number, Float32Array, Uint8Array, DataView, setTimeout, clearTimeout, setInterval: () => 0, clearInterval: () => {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))), ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true }, sr: 48000 } : { ok: true }),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const S = { name: 'n', bpm: 120, song: [], master: 255, mout: 255, mix: [], mst: {}, tfx: Array.from({ length: 32 }, () => [null, null, null, null]), mfx: [null, null, null, null] };
  const host = { S: () => S, songVer: () => 1, aset: { core: 'native' }, toast: () => {}, tpLog: () => {}, pbLog: () => {}, now: () => Date.now(), prerender: () => {}, build: () => 798, vars: () => ({}), title: () => 'x',
    perf: () => null, blocked: () => '', prep: () => {}, begin: (mode, o) => o || {}, fallback: () => {}, stopped: () => {}, pdc: () => 1, fxSlot: () => null, chainMods: () => ({}) };
  if (withHost) host.resampleIn = v => got.push(v);
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  return { sb, NC: sb.__thunderClient, host, sent, got, handlers, emit };
}
const up = async o => { const r = rig(o); await r.NC.attach(r.host); await flush(); return r; };
const meta = (o = {}) => Object.assign({ rid: 7, tr: 3, id: 'm5', n: 6, sr: 48000, bars: 2, tempo: 120, pad: 9, slices: 4, dropped: 0 }, o);
const L = [0.5, -0.25, 0.125, 1, -1, 0.75], R = Array.from(new Float32Array([0.1, 0.2, 0.3, 0.4, 0.5, 0.6]));
function feed(r, o = {}) {   // pieces of 4 + 2 frames per channel, Left first
  const rid = o.rid == null ? 7 : o.rid;
  r.emit('chains.resample.chunk', { rid, c: 0, off: 0, n: 4, b: b64(L.slice(0, 4)) }); r.emit('chains.resample.chunk', { rid, c: 0, off: 4, n: 2, b: b64(L.slice(4)) });
  r.emit('chains.resample.chunk', { rid, c: 1, off: 0, n: 4, b: b64(R.slice(0, 4)) }); if (!o.noLast) r.emit('chains.resample.chunk', { rid, c: 1, off: 4, n: 2, b: b64(R.slice(4)) });
}

test('a chunked take is rebuilt exactly and passed to host.resampleIn with the worklet message\'s fields plus track', async () => {
  const r = await up(); feed(r); assert.equal(r.got.length, 0, 'nothing before the closing event');
  r.emit('chains.resample', meta());
  assert.equal(r.got.length, 1); const v = r.got[0];
  assert.deepEqual(Object.keys(v).sort(), ['L', 'R', 'bars', 'id', 'pad', 'sr', 'slices', 'tempo', 'track'].sort());
  assert.ok(v.L instanceof r.sb.Float32Array && v.R instanceof r.sb.Float32Array);
  assert.deepEqual(Array.from(v.L), L); assert.deepEqual(Array.from(v.R), R);
  assert.equal(v.id, 'm5'); assert.equal(v.sr, 48000); assert.equal(v.bars, 2); assert.equal(v.tempo, 120); assert.equal(v.pad, 9); assert.equal(v.slices, 4); assert.equal(v.track, 3);
  r.emit('chains.resample', meta()); assert.equal(r.got.length, 1, 'the pieces were freed: a second closing event has nothing');
});
test('a missing piece, a closing event alone, or a bad size calls nothing; the next take still works', async () => {
  const r = await up(); feed(r, { noLast: true }); r.emit('chains.resample', meta()); assert.equal(r.got.length, 0, 'Right is short');
  r.emit('chains.resample', meta({ rid: 99 })); assert.equal(r.got.length, 0, 'no chunks at all');
  feed(r, { rid: 8 }); r.emit('chains.resample', meta({ rid: 8, n: 48000 * 33 })); assert.equal(r.got.length, 0, 'more than 32 s');
  feed(r, { rid: 9 }); r.emit('chains.resample', meta({ rid: 9, n: 7 })); assert.equal(r.got.length, 0, 'n larger than what arrived');
  feed(r, { rid: 10 }); r.emit('chains.resample', meta({ rid: 10 })); assert.equal(r.got.length, 1);
});
test('bad chunks are ignored; at most 4 takes wait (the oldest goes); no host.resampleIn is harmless', async () => {
  const r = await up(); r.emit('chains.resample.chunk', { rid: 1, c: 2, off: 0, n: 1, b: b64([1]) }); r.emit('chains.resample.chunk', { rid: 1, c: 0, off: 0, n: 2, b: b64([1]) }); r.emit('chains.resample.chunk', { rid: 1, c: 0, off: -1, n: 1, b: b64([1]) });
  r.emit('chains.resample.chunk', { rid: 1, c: 0, off: 0, n: 1, b: '!!!' }); r.emit('chains.resample', meta({ rid: 1, n: 1 })); assert.equal(r.got.length, 0);
  for (let i = 20; i < 26; i++) feed(r, { rid: i }); r.emit('chains.resample', meta({ rid: 20 })); assert.equal(r.got.length, 0, 'rid 20 was evicted'); r.emit('chains.resample', meta({ rid: 25 })); assert.equal(r.got.length, 1);
  const r2 = await up(false); feed(r2); r2.emit('chains.resample', meta()); assert.equal(r2.got.length, 0);
});
test('page: host.resampleIn is the page\'s resampleIn; the client file is v=35 in the page and the service worker', () => {
  assert.match(src, /^  resampleIn:v => resampleIn\(v\),$/m);
  assert.ok(src.includes("s.src = 'thunder-core-client.js?v=36'") && H.read('sw.js').includes("'./thunder-core-client.js?v=36'"));
  assert.ok(/\bRS_MAX\b/.test(CLIENT) && !/resampleIn\(/.test(CLIENT.replace(/host\.resampleIn/g, '')), 'the client only calls the host');
});

// LIVE TRANSPOSE mode change
const sl = src.match(/function setLxp\(m\)\{[^\n]*\n[^\n]*\n/); assert.ok(sl, 'setLxp not found');
function lxpRig(nc, attached) {
  const c = { tp: { nc }, lxp: { mode: 1, st: 5 }, LXK: 'k', clamp: (v, a, b) => Math.max(a, Math.min(b, v)), localStorage: { setItem() {} }, posted: [], legacy: [] };
  c.NC = () => ({ legacy: m => { if (attached) c.legacy.push(m); } });
  c.corePost = m => { if (c.tp.nc) return c.NC().legacy(m); c.posted.push(m); };   // the page's corePost (pinned in native-client-inert.test.js)
  vm.createContext(c); vm.runInContext(sl[0], c); return c;
}
test('LIVE TRANSPOSE mode change: on a native run {op:lxp, st:0} goes to the client (which sends {t:lxp}); on the web nothing new is posted', () => {
  const c = lxpRig(true, true); vm.runInContext('setLxp(2)', c);
  assert.equal(c.lxp.mode, 2); assert.equal(c.lxp.st, 0); assert.deepEqual(JSON.parse(JSON.stringify(c.legacy)), [{ op: 'lxp', st: 0 }]); assert.equal(c.posted.length, 0);
  const w = lxpRig(false, true); vm.runInContext('setLxp(0)', w);
  assert.equal(w.lxp.mode, 0); assert.equal(w.lxp.st, 0); assert.equal(w.legacy.length, 0); assert.equal(w.posted.length, 0, 'the web engine is told nothing here, as before');
  const n = lxpRig(true, false); vm.runInContext('setLxp(1)', n); assert.equal(n.legacy.length, 0);
});
test('client: legacy lxp sends {t:lxp, st} only when attached and the value changed', async () => {
  const r = await up(); r.NC.legacy({ op: 'lxp', st: 5 }); r.NC.legacy({ op: 'lxp', st: 5 }); r.NC.legacy({ op: 'lxp', st: 0 });
  assert.deepEqual(r.sent.filter(m => m.t === 'lxp'), [{ t: 'lxp', st: 5 }, { t: 'lxp', st: 0 }]);
  const off = rig(); off.NC.legacy({ op: 'lxp', st: 3 }); assert.equal(off.sent.filter(m => m.t === 'lxp').length, 0, 'not attached: nothing');
});
