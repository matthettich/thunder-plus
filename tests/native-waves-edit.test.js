// WAVES LIVE EDITS ON THE NATIVE ENGINE, page side (build 803; native #768, docs/port/WAVES-LIVE-NOTES.md "Live edits"): with hello caps.wavesEdit, while a native PLAY runs NC.wavesEdit(ed, doc) sends waves.edit {ed, doc?};
// index.html's wvLiveMod calls it through ncWavesEdit (structural ops carry the patch after the edit). Without the cap, nothing is sent. Fake thunderCore as native-client-m5b.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), X = require('./helpers/extract');
const CLIENT = H.read('thunder-core-client.js');

function clock() {
  let now = 1000, id = 0; const T = new Map();
  const add = (fn, ms, every) => { const k = ++id; T.set(k, { fn, at: now + Math.max(0, ms | 0), every: every ? Math.max(1, ms | 0) : 0 }); return k; };
  return { now: () => now, setTimeout: (fn, ms) => add(fn, ms, false), clearTimeout: k => T.delete(k), setInterval: (fn, ms) => add(fn, ms, true), clearInterval: k => T.delete(k),
    async advance(ms) { const end = now + ms; for (;;) { let best = null; for (const [k, t] of T) if (t.at <= end && (!best || t.at < best[1].at)) best = [k, t]; if (!best) break; now = Math.max(now, best[1].at); const [k, t] = best; if (t.every) t.at = now + t.every; else T.delete(k); t.fn(); await Promise.resolve(); } now = end; await new Promise(r => setImmediate(r)); } };
}
const adv = async (r, ms) => { for (let t = 0; t < ms; t += 100) { r.beat(); await r.ck.advance(100); } };   // the engine's clock keeps coming
const J = x => JSON.parse(JSON.stringify(x));
const flush = async () => { for (let i = 0; i < 6; i++) await new Promise(r => setImmediate(r)); };

function rig({ caps = {}, hold = false } = {}) {
  const ck = clock(), sent = [], handlers = {}, st = { hold, dyn: [], ch: [], lv: [], tel: [] };
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, setTimeout: ck.setTimeout, clearTimeout: ck.clearTimeout, setInterval: ck.setInterval, clearInterval: ck.clearInterval };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : { t: 'reply', ok: true, rev: m.rev, reasons: [], warn: [] }),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const S = { name: 'n', bpm: 120, song: [], master: 255, mout: 255, mix: [], mst: {}, tfx: Array.from({ length: 32 }, () => [null, null, null, null]), mfx: [null, null, null, null] };
  S.tfx[3] = [{ type: 'compressor', on: true }, { type: 'delay', on: true }, null, null]; S.mfx = [{ type: 'limiter', on: true }, null, null, null];
  const host = { S: () => S, songVer: () => 1, aset: { core: 'native' }, toast: () => {}, tpLog: () => {}, pbLog: () => {}, now: () => ck.now(), prerender: () => {}, build: () => 680, vars: () => ({}), title: () => 'x', lxp: () => 0,
    perf: () => null, blocked: () => '', prep: () => {}, begin: (mode, o) => o || {}, fallback: () => {}, stopped: () => {}, pdc: () => 1, fxSlot: () => null, chainMods: () => ({}),
    meterHold: () => st.hold, chWant: () => st.ch, chLvlIn: (t, i, o) => { st.lv.push([t, i, o]); }, fxDynIn: (n, list) => { st.dyn.push([n, list]); }, chTelIn: f => { st.tel.push(J(f)); } };
  const NC = sb.__thunderClient, emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m))), beat = () => emit('clock', { f: 0, sr: 48000 });
  return { sb, NC, tc, host, ck, sent, S, st, emit, beat, handlers, tel: () => sent.filter(m => m.t === 'chains.tel'), edits: () => sent.filter(m => m.t === 'waves.edit'), clear() { sent.length = 0; } };
}
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.beat(); await r.ck.advance(300); return r; }
async function playing(o) { const r = await up(o); r.NC.start('song', { row: 0 }); await r.ck.advance(50); r.beat(); await r.ck.advance(200); return r; }
const port = (r, tr) => r.NC.fxNode(tr).port;

const ED = { op: 'param', id: 'v1', name: 'gain', value: 0.5 };
test('no caps.wavesEdit: wavesEdit sends nothing and says false, even while playing', async () => {
  const r = await playing({ caps: { meters2: true } }); assert.equal(r.NC.wavesEdit(ED), false); assert.equal(r.edits().length, 0);
});
test('with the cap and a native PLAY: a parameter edit goes alone; a structural edit carries doc; the message is {t, ed, doc?} only', async () => {
  const r = await playing({ caps: { wavesEdit: true } }); r.clear();
  assert.equal(r.NC.wavesEdit(ED), true);
  const doc = { modules: [{ id: 'v1', type: 'vca', params: {} }], cables: [] };
  assert.equal(r.NC.wavesEdit({ op: 'remove', id: 'f1' }, doc), true);
  assert.deepEqual(J(r.edits()), [{ t: 'waves.edit', ed: ED }, { t: 'waves.edit', ed: { op: 'remove', id: 'f1' }, doc }]);
  r.NC.wavesEdit(ED, 'nope'); assert.equal('doc' in r.edits()[2], false, 'a doc that is not an object is not sent');
});
test('not while stopped, with a junk edit, or or with the engine down', async () => {
  const r = await up({ caps: { wavesEdit: true } }); assert.equal(r.NC.wavesEdit(ED), false, 'no PLAY: the page nodes only');
  const p = await playing({ caps: { wavesEdit: true } });
  assert.equal(p.NC.wavesEdit(null), false); assert.equal(p.NC.wavesEdit({ op: 5 }), false); assert.equal(p.NC.wavesEdit('x'), false);
  p.emit('engine', { up: false }); assert.equal(p.NC.wavesEdit(ED), false); assert.equal(p.edits().length, 0);
  const s = await playing({ caps: { wavesEdit: true } }); s.NC.stop(); await adv(s, 200); assert.equal(s.NC.wavesEdit(ED), false, 'after STOP');
});
test('an err where:waves.edit is that edit only (not fatal, not a playback error); "not in the live API" stops sending until the next hello', async () => {
  const r = await playing({ caps: { wavesEdit: true } });
  r.emit('err', { where: 'waves.edit', msg: 'rc -1 (E_ARG)' }); assert.equal(r.NC.wavesEdit(ED), true, 'one refused edit: the next still goes');
  r.emit('err', { where: 'waves.edit', msg: 'waves.edit: not in the live API' }); assert.equal(r.NC.wavesEdit(ED), false);
  r.NC.stop(); await adv(r, 100);
});
test('index.html: wvLiveMod ends with ncWavesEdit(m, d); the hook is on a native run only, structural ops and a lab param carry doc, nothing throws out', () => {
  const seen = [], doc = { modules: [], cables: [] }, W = { doc: {}, live: doc }; W.liveOf = W.doc;
  const page = X.run('index.html', ['patchCopy', 'patchApply', 'wvLiveMod'], { WV: W, wvLiveDoc: () => doc, rt: { pl: { wlEd: m => seen.push(['page', m.op]) } }, ncWavesEdit: (m, d) => seen.push(['native', m.op, d.modules.length]) });
  page.wvLiveMod({ op: 'add', id: 'a', type: 'vca' }); assert.deepEqual(J(seen), [['page', 'add'], ['native', 'add', 1]], 'the page nodes first, then the native engine, with the patch after the edit');
  const fn = X.extract('index.html', 'ncWavesEdit');
  const run = (tpnc, C, m, d) => { const sb = { tp: { nc: tpnc }, NCON: () => !!C, NC: () => C, tpLog() {} }; vm.createContext(sb); vm.runInContext(fn + ';this.f = ncWavesEdit;', sb); sb.f(m, d); };
  const got = []; const C = { wavesEdit: (m, d) => got.push([m.op, d]) };
  const D = { d: 1 };
  run(true, C, { op: 'param', id: 'a', name: 'x', value: 1 }, D); run(true, C, { op: 'params', list: [['a', 'x', 1]] }, D);
  run(true, C, { op: 'param', id: 'a', name: 'lab', value: 1 }, D); run(true, C, { op: 'params', list: [['a', 'x', 1], ['a', 'lab', 2]] }, D);
  for (const op of ['text', 'add', 'remove', 'connect', 'disconnect']) run(true, C, { op }, D);
  assert.deepEqual(got, [['param', undefined], ['params', undefined], ['param', D], ['params', D], ['text', D], ['add', D], ['remove', D], ['connect', D], ['disconnect', D]]);
  got.length = 0; run(false, C, { op: 'text' }, D); run(true, null, { op: 'text' }, D); run(true, {}, { op: 'text' }, D); run(true, { wavesEdit() { throw new Error('x'); } }, { op: 'text', list: 5 }, D);
  assert.equal(got.length, 0, 'not a native run / no client / no method / a throw: nothing, no exception');
});
