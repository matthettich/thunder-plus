// RENDER SEED ON THE NATIVE ENGINE, page side (build 825; native: n1/render-seed, THUNDER_LIVE_CAP2_RENDER_SEED = caps2 bit 3, hello caps.renderSeed). Build 824 gave page renders a seed (makeSeq o.seed); the native render
// (render.start) had none. Now: the client sends `seed` in render.start ONLY when the shell advertises caps.renderSeed (absent otherwise, and for a missing or bad seed); renderNative hands the page's render seed (rsActive,
// else rsGet) to NC.render and remembers it like a page render (rsLastPut, "Repeat last") only when the engine took it.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig({ caps, want = true, startReply } = {}) {
  let now = 5000; const handlers = {}, sent = [], asks = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))), put: () => Promise.resolve(),
    ask: m => { asks.push(JSON.parse(JSON.stringify(m)));
      return Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' }
        : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] }
        : m.t === 'render.start' ? (startReply ? startReply(m) : { t: 'reply', ok: true, rid: m.rid }) : {}); },
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  const host = { S: () => song, songVer: () => 1, aset: { core: want ? 'native' : 'page' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 808, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false, pdc: () => 2 };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, tc, emit, sent, asks, fire };
}
const flush = async () => { for (let i = 0; i < 8; i++) await new Promise(r => setImmediate(r)); };
const clk = { f: 0, wallNs: 0, sr: 48000, outLat: 480 };
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); return r; }
const starts = r => r.asks.filter(m => m.t === 'render.start');
const song = { stems: null, bits: 24, norm: true, tail: false, sr: 48000, name: 'x mix.wav', path: '/home/me/x mix.wav' };

const seedOf = r => starts(r)[0];

test('client: render.start carries seed only when the shell advertises caps.renderSeed', async () => {
  const a = await up({ caps: { nativeRender: true, renderSeed: true } });
  assert.equal(a.NC.renderSeedOk(), true);
  const p = a.NC.render(Object.assign({}, song, { seed: 123456789 })); await flush();
  assert.equal(seedOf(a).seed, 123456789); a.emit('render', { rid: seedOf(a).rid, ok: true }); await p;
  const hi = await up({ caps: { nativeRender: true, renderSeed: true } }); const q = hi.NC.render(Object.assign({}, song, { seed: 4294967295 })); await flush();
  assert.equal(seedOf(hi).seed, 4294967295, 'the largest seed'); hi.emit('render', { rid: seedOf(hi).rid, ok: true }); await q;
  const z = await up({ caps: { nativeRender: true, renderSeed: true } }); const w = z.NC.render(Object.assign({}, song, { seed: 0 })); await flush();
  assert.equal(seedOf(z).seed, 0, 'seed 0 is a seed'); z.emit('render', { rid: seedOf(z).rid, ok: true }); await w;
});

test('client: no seed field without the cap, without a seed, or with a bad seed', async () => {
  const old = await up({ caps: { nativeRender: true } });   // a shell with native render but no render seed
  assert.equal(old.NC.renderSeedOk(), false);
  const p = old.NC.render(Object.assign({}, song, { seed: 42 })); await flush();
  assert.ok(!('seed' in seedOf(old)), 'caps.renderSeed absent: no seed field'); old.emit('render', { rid: seedOf(old).rid, ok: true }); await p;
  const off = await up({ caps: { nativeRender: true, renderSeed: false } }); const o = off.NC.render(Object.assign({}, song, { seed: 42 })); await flush();
  assert.ok(!('seed' in seedOf(off)), 'caps.renderSeed false'); off.emit('render', { rid: seedOf(off).rid, ok: true }); await o;
  for (const bad of [undefined, null, NaN, -1, 4294967296, 'x', Infinity]) {
    const r = await up({ caps: { nativeRender: true, renderSeed: true } }); const k = r.NC.render(Object.assign({}, song, { seed: bad })); await flush();
    assert.ok(!('seed' in seedOf(r)), 'seed ' + String(bad) + ': left out'); r.emit('render', { rid: seedOf(r).rid, ok: true }); await k;
  }
  const none = await up({ caps: { nativeRender: true, renderSeed: true } }); const n = none.NC.render(song); await flush();
  assert.ok(!('seed' in seedOf(none)), 'no seed given: none sent'); none.emit('render', { rid: seedOf(none).rid, ok: true }); await n;
});

test('client: renderSeedOk is false without the native render cap, with the engine down, or with an older shell', async () => {
  assert.equal((await up({ caps: { renderSeed: true } })).NC.renderSeedOk(), false, 'renderSeed without nativeRender');
  const r = await up({ caps: { nativeRender: true, renderSeed: true } }); r.emit('engine', { up: false }); assert.equal(r.NC.renderSeedOk(), false);
});

// ---- index.html: renderNative remembers the seed ----
function pageFn(name, next) { const i = PAGE.indexOf('async function ' + name + '('), j = PAGE.indexOf(next, i); assert.ok(i > 0 && j > i, name + ' found'); return PAGE.slice(i, j); }
function pageRig({ seeded, rsActive = 777, to = { path: '/home/me/Song mix.wav' } } = {}) {
  const calls = { render: [], put: [], toast: [], act: [] };
  const sb = { Promise, Error, console: { warn() {} }, RENDER_CANCEL: 'render-cancelled', lastR: [1], rsActive, rsGet: () => 555, rsLastPut: v => calls.put.push(v),
    NCON: () => true, NC: () => Object.assign({ renderOk: () => true, render: (o, cb) => { calls.render.push(o); return Promise.resolve({ ok: true, path: to.path }); }, renderCancel() {} }, seeded === undefined ? {} : { renderSeedOk: () => seeded }),
    S: { name: 'Song', tfx: [[]], mfx: [], mst: { on: false, lim: { on: false } } }, ex: { bits: 24, norm: true },
    safe: s => s, d2: n => String(n).padStart(2, '0'), tName: () => '', stemName: () => 'x', hasTailAny: () => false, chainsFeed: () => false, shellSaves: () => true,
    rprog: { n: 0, step() {}, set() {}, close() {}, cancelP: new Promise(() => {}) }, toast: m => calls.toast.push(m), toastAct: m => calls.act.push(m), DESK: { outShow() {} } };
  vm.createContext(sb); vm.runInContext(pageFn('renderNative', '/* ===== RENDER PART'), sb);
  return { calls, run: () => sb.renderNative(false, { to, fname: 'x', sr: 48000, keepT: [0], inBus: () => false, BP: { feeds: new Map() }, notes: [{ track: 0, pad: 0 }] }) };
}

test('index.html renderNative: sends the render seed (rsActive) and remembers it when the engine took it', async () => {
  const p = pageRig({ seeded: true }); assert.equal(await p.run(), true);
  assert.equal(p.calls.render[0].seed, 777, 'the seed of the render in progress'); assert.deepEqual(p.calls.put, [777]);
  assert.match(p.calls.act[0], /^Saved Song mix\.wav in \/home\/me \(seed 777\)$/);
  const q = pageRig({ seeded: true, rsActive: null }); await q.run(); assert.equal(q.calls.render[0].seed, 555, 'no render in progress: rsGet()');
  const a = pageRig({ seeded: true, to: { dl: true } }); await a.run(); assert.deepEqual(a.calls.toast, ['Rendered with seed 777'], 'Android: the shell\'s save dialog, so the toast carries the seed');
});

test('index.html renderNative: an engine without the seed cap renders unseeded and the page does not remember a seed it did not use', async () => {
  for (const s of [false, undefined]) {
    const p = pageRig({ seeded: s }); await p.run();
    assert.deepEqual(p.calls.put, [], 'no rsLastPut'); assert.ok(!/seed/.test(p.calls.act[0]), 'no seed in the toast'); assert.deepEqual(p.calls.toast, []);
  }
});

test('index.html source: renderOut still remembers a page render\'s seed; the build 825 pins', () => {
  assert.ok(PAGE.includes("rsLastPut(seed); toast('Rendered with seed ' + seed);"));
  assert.ok(PAGE.includes("const seed = rsActive != null ? rsActive : rsGet(), seeded = typeof C.renderSeedOk === 'function' && C.renderSeedOk();"));
  const b = +PAGE.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 825); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.match(PAGE, /\[825, '15 Dec', \['The Render seed now reaches the native engine too/);
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=49'") && H.read('sw.js').includes("'./thunder-core-client.js?v=49'"));
});
