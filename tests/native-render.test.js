// THE EXPORT THROUGH THE NATIVE RENDER, page side (build 808; PARITY-AUDIT 'Offline song render to WAV, stems, MIDI file'; shells and core: CORE-BRIDGE 7.4 on `native`, n1/native-render, caps2 bit 2): with hello
// caps.nativeRender, the engine up, native wanted and the export rate the engine's, NC.render makes sure the engine has this song (verdict ok) and every pad, then asks `render.start {rid, what, stems?, names?, bits, norm,
// tail, pdc, sr, name, path?}`; the `render` events drive the progress and end it; NC.renderCancel sends `render.cancel {rid}`. In every other case NC.renderOk is false or NC.render rejects, and renderOut renders on the
// page as before. The client runs in a vm with a fake host and core (as native-note-on.test.js); index.html's renderNative runs in a vm with stubs; the hook in renderOut is pinned by source.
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

test('renderOk: the cap, the engine up, native wanted, nothing forcing the old engine, the export rate the engine\'s', async () => {
  const r = await up({ caps: { nativeRender: true } });
  assert.equal(r.NC.renderOk(48000), true); assert.equal(r.NC.renderOk(44100), false, 'another rate: the page renders');
  r.host.aset.core = 'page'; assert.equal(r.NC.renderOk(48000), false); r.host.aset.core = 'native';
  r.host.blocked = () => 'Ableton Link needs the old engine'; assert.equal(r.NC.renderOk(48000), false); r.host.blocked = () => '';
  r.emit('engine', { up: false }); assert.equal(r.NC.renderOk(48000), false, 'engine down');
  const n = await up({ caps: {} }); assert.equal(n.NC.renderOk(48000), false, 'an older shell: no cap');
  await assert.rejects(n.NC.render(song), /not available/); assert.equal(starts(n).length, 0);
});

test('RENDER SONG: render.start carries the schema\'s fields; progress goes to the callback; the end resolves', async () => {
  const r = await up({ caps: { nativeRender: true } });
  const prog = []; const p = r.NC.render(song, m => prog.push(m)); await flush();
  const s = starts(r); assert.equal(s.length, 1);
  assert.deepEqual(Object.assign({}, s[0], { rid: 0, id: undefined }), { t: 'render.start', rid: 0, what: 'song', bits: 24, norm: true, tail: false, pdc: 2, sr: 48000, name: 'x mix.wav', path: '/home/me/x mix.wav', id: undefined });
  const rid = s[0].rid; assert.ok(rid > 0);
  r.emit('render', { rid: rid + 1, pass: 0, passes: 1, done: 0.9 }); r.emit('render', { rid, pass: 0, passes: 1, done: 0.25, stage: 'mix', track: 0 });
  assert.equal(prog.length, 1, 'another render\'s event is not ours'); assert.equal(prog[0].done, 0.25);
  r.emit('render', { rid, ok: true, bytes: 1234, frames: 100, path: '/home/me/x mix.wav' });
  const res = await p; assert.equal(res.ok, true); assert.equal(res.path, '/home/me/x mix.wav');
});

test('RENDER STEMS: what stems with the track numbers and names; a refusal of the shell rejects (the page renders)', async () => {
  const r = await up({ caps: { nativeRender: true } });
  const p = r.NC.render(Object.assign({}, song, { stems: [1, 4], names: ['x mix.wav', 'x 01 Kick.wav', 'x 04 Bass.wav'], bits: 16, tail: true, path: '' })); await flush();
  const s = starts(r)[0]; assert.equal(s.what, 'stems'); assert.deepEqual(s.stems, [1, 4]); assert.deepEqual(s.names, ['x mix.wav', 'x 01 Kick.wav', 'x 04 Bass.wav']); assert.equal(s.bits, 16); assert.equal(s.tail, true); assert.ok(!('path' in s), 'no path: Android writes to its cache');
  r.emit('render', { rid: s.rid, ok: true }); await p;
  const q = await up({ caps: { nativeRender: true }, startReply: m => ({ t: 'reply', ok: false, rid: m.rid, error: 'busy: another render is running' }) });
  await assert.rejects(q.NC.render(song), /busy/);
});

test('a failed native render rejects; a cancelled one resolves cancelled; renderCancel sends render.cancel {rid}', async () => {
  const r = await up({ caps: { nativeRender: true } });
  let p = r.NC.render(song); await flush(); let rid = starts(r)[0].rid;
  r.emit('render', { rid, ok: false, err: 'could not write the file (disk full?)' }); await assert.rejects(p, /disk full/);
  p = r.NC.render(song); await flush(); rid = starts(r)[1].rid;
  r.NC.renderCancel(); assert.deepEqual(r.sent.filter(m => m.t === 'render.cancel').pop(), { t: 'render.cancel', rid });
  r.emit('render', { rid, ok: false, cancelled: true }); assert.equal((await p).cancelled, true);
  assert.ok(r.NC.render(song), 'free again'); await flush(); assert.equal(starts(r).length, 3);
});

test('cancelled while the song and pads are made current: nothing is asked, it resolves cancelled', async () => {
  const r = await up({ caps: { nativeRender: true } });
  const p = r.NC.render(song); r.NC.renderCancel();
  assert.equal((await p).cancelled, true); assert.equal(starts(r).length, 0);
  const p2 = r.NC.render(song); await flush(); assert.equal(starts(r).length, 1, 'a later render is not cancelled by the old request'); r.emit('render', { rid: starts(r)[0].rid, ok: true }); await p2;
});

test('the song fell back to the page: no render.start, it rejects (the page renders)', async () => {
  const r = rig({ caps: { nativeRender: true } }); const ask0 = r.tc.ask;
  r.tc.ask = m => m.t === 'song.load' ? Promise.resolve({ t: 'reply', rev: m.rev, ok: false, reasons: ['notes-from'], warn: [] }) : ask0(m);
  await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush();
  await assert.rejects(r.NC.render(song), /cannot play this song/); assert.equal(starts(r).length, 0);
});

// ---- index.html: renderNative, run with stubs ----
function pageFn(name, next) {
  const i = PAGE.indexOf('async function ' + name + '('), j = PAGE.indexOf(next, i);
  assert.ok(i > 0 && j > i, name + ' found'); return PAGE.slice(i, j);
}
function pageRig({ ok = true, to = { path: '/home/me/Song mix.wav' }, result = { ok: true, path: '/home/me/Song mix.wav' }, reject = null, saves = false } = {}) {
  const calls = { render: [], cancel: 0, toast: [], act: [], put: [] };
  let cancelRej = null;
  const sb = { Promise, Error, console: { warn() {} }, RENDER_CANCEL: 'render-cancelled', lastR: [1],
    NCON: () => true, NC: () => ({ renderSeedOk: () => false, renderOk: sr => ok && sr === 48000, render: (o, cb) => { calls.render.push(o); cb({ pass: 0, done: 0.5 }); return reject ? Promise.reject(new Error(reject)) : Promise.resolve(result); }, renderCancel: () => { calls.cancel++; } }),
    S: { name: 'Song', tfx: [[], [{ t: 'verb' }], [], []], mfx: [], mst: { on: true, lim: { on: false } } }, ex: { bits: 16, norm: true },
    safe: s => s, d2: n => String(n).padStart(2, '0'), tName: t => t === 0 ? 'Kick' : '', stemName: () => 'Pad 2', hasTailAny: a => !!(a && a.some(x => x && x.t === 'verb')), chainsFeed: () => false, shellSaves: () => saves,
    rsActive: 123, rsGet: () => 123, rsLastPut: v => { calls.put.push(v); }, rprog: { n: 0, i: 0, step(i) { this.i = i; }, set() {}, close() { this.closed = true; }, cancelP: new Promise((_, rej) => { cancelRej = rej; }) },
    toast: (m) => calls.toast.push(m), toastAct: (m) => calls.act.push(m), DESK: { outShow() {} } };
  sb.rprog.cancelP.catch(() => {});
  vm.createContext(sb); vm.runInContext(pageFn('renderNative', '/* ===== RENDER PART'), sb);
  const run = (stems, keepT, inBus = () => false) => sb.renderNative(stems, { to, fname: 'Song stems.zip', sr: 48000, keepT, inBus, BP: { feeds: new Map([[3, [2]]]) }, notes: [{ track: 0, pad: 0 }, { track: 1, pad: 1 }] });
  return { sb, calls, run, cancel: () => cancelRej(new Error('render-cancelled')) };
}

test('index.html renderNative: RENDER SONG goes native with the page\'s rules (norm unless mastered, tail from the effects), saved where the dialog said', async () => {
  const p = pageRig();
  assert.equal(await p.run(false, [0, 1]), true);
  assert.deepEqual(JSON.parse(JSON.stringify(p.calls.render[0])), { stems: null, names: null, bits: 16, norm: true, tail: true, sr: 48000, name: 'Song mix.wav', path: '/home/me/Song mix.wav', seed: 123 });
  assert.equal(p.sb.lastR, null); assert.ok(p.sb.rprog.closed); assert.match(p.calls.act[0], /^Saved Song mix\.wav in \/home\/me/);
  const q = pageRig(); q.sb.S.mst.lim.on = true; await q.run(false, [0]); assert.equal(q.calls.render[0].norm, false, 'the mastering limiter on: no normalise (renderOut\'s rule)'); assert.equal(q.calls.render[0].tail, false);
});

test('index.html renderNative: RENDER STEMS sends the track numbers and renderOut\'s names; a source heard through its bus has no stem', async () => {
  const p = pageRig();
  await p.run(true, [0, 1, 2, 3], t => t === 2);
  const o = p.calls.render[0];
  assert.deepEqual(JSON.parse(JSON.stringify(o.stems)), [1, 2, 4]);
  assert.deepEqual(JSON.parse(JSON.stringify(o.names)), ['Song mix.wav', 'Song 01 Kick.wav', 'Song 02 Pad 2.wav', 'Song 04 Bus.wav']);
  assert.equal(o.name, 'Song stems.zip'); assert.equal(p.sb.rprog.n, 4);
});

test('index.html renderNative: the page renders when the client says no, the file is not the shell\'s to write, or the native render fails', async () => {
  assert.equal(await pageRig({ ok: false }).run(false, [0]), false);
  const a = pageRig({ to: { dl: true }, saves: false }); assert.equal(await a.run(false, [0]), false, 'a download the shell does not take'); assert.equal(a.calls.render.length, 0);
  const b = pageRig({ to: { dl: true }, saves: true }); assert.equal(await b.run(false, [0]), true, 'Android: the shell\'s own save dialog'); assert.equal(b.calls.render[0].path, '');
  assert.equal(await pageRig({ to: { h: {} } }).run(false, [0]), false, 'a browser file handle: the page writes it');
  const f = pageRig({ reject: 'the native engine cannot play this song' }); assert.equal(await f.run(false, [0]), false); assert.match(f.calls.toast[0], /Rendering in the app’s page instead/);
});

test('index.html renderNative: Cancel goes to the engine and ends as renderOut\'s cancel', async () => {
  const p = pageRig({ result: { ok: false, cancelled: true } });
  await assert.rejects(p.run(false, [0]), /render-cancelled/);
  const q = pageRig(); q.cancel(); await flush(); await assert.rejects(q.run(false, [0]), /render-cancelled/); assert.equal(q.calls.cancel, 1);
});

test('index.html: renderOut asks renderNative before the page renders its pads; the page\'s own path is unchanged after it', () => {
  assert.match(PAGE, /if \(await renderNative\(stems, \{to, fname, sr, keepT, inBus, BP, notes\}\)\) return null;[^\n]*\n\s*nStem = stems \? keepT\.filter\(t => !inBus\(t\)\)\.length : 0; rprog\.n = 1\.15 \+ nStem; rprog\.step\(0, 'Rendering the pads…'\);/);
  assert.match(PAGE, /const tracks = await o\.plan\(notes, alive, sr\); if \(!tracks\) return null;\n  const pads = new Map\(\)/, 'nothing given back: renderPipe stops before the pads (run in tests/walk-song.test.js)');
  assert.match(PAGE, /if \(!\(to && \(to\.path \|\| \(to\.dl && shellSaves\(\)\)\)\)\) return false;/);
});

test('build 808 pins: BUILD, sw cache, CHANGES, client v=44', () => {
  const b = +PAGE.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 808); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.match(PAGE, /\[808, '11 Dec', \['RENDER SONG and RENDER STEMS in the Android and desktop apps run on the native engine/);
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=53'") && H.read('sw.js').includes("'./thunder-core-client.js?v=53'"));
});
