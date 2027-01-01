// DRY NOTES (N2, build 909; native N1, docs/port/NOTE-ON-BRIDGE.md "Dry notes: track -1" on `native`): with hello caps.noteDry the Synth page (Play, pads, keys, MIDI, Audition) and the previews with no track sound through the
// native engine; without it, or whenever the client says no, the page plays them exactly as before.
//   A. the client (NC.dryNote) in a vm with a fake shell: the messages, a note right after an edit, voices, a pad that never arrives, engine loss, no verdict needed.
//   B. the page's play / playNote / holdNote / releaseNote / stopVoice / hushPad, cut out of index.html, on the real client: glide, Mono + Legato, choke, gate, release; and on the web path: the same calls as before.
//   C. dryPreview and PLAY SLICES.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');
const between = (a, b) => { const i = PAGE.indexOf(a), j = PAGE.indexOf(b, i); assert.ok(i > 0 && j > i, a); return PAGE.slice(i, j); };
const VOICES = between('// Every source a pad has sounding', '/* ---------- effect meters'), PREVIEW = between('let pvDry = []', 'function preview(ii,');
const flush = async () => { for (let i = 0; i < 12; i++) await new Promise(r => setImmediate(r)); };

function rig({ caps = { noteDry: true, noteOn: true, noteChop: true }, want = true, fitOk = true, puts = 'now' } = {}) {
  let now = 5000, id = 0; const handlers = {}, sent = [], tm = new Map(), open = [];
  const sb = { Promise, Error, JSON, Object, Array, Map, Set, isFinite, Math, Date, Float32Array, setTimeout: (fn, ms) => { tm.set(++id, { fn, at: now + (ms || 0) }); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))), put: () => puts === 'now' ? Promise.resolve() : new Promise(r => open.push(r)),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: fitOk, reasons: fitOk ? [] : ['soundfont'], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb);
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] }, tune: null, limiter: true, master: 255, mout: 255 };
  const host = { S: () => song, songVer: () => 1, aset: { core: want ? 'native' : 'page' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 909, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false };
  const mk = v => ({ sr: 48000, data: new Float32Array(48000).fill(v), data2: null }), cache = [mk(0.1), mk(0.2), mk(0.3), mk(0.4)];
  const api = { cache: i => cache[i] || null, nslots: () => 4, kitV: () => [], kitJSON: () => ({ app: 'thunder', voices: [] }), insts: () => [], loopSecs: () => 1, slicePoints: () => [], toast() {} };
  const r = { sb, NC: sb.__thunderClient, host, api, tc, sent, song, cache, mk, open, get now() { return now; },
    emit: (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m))),
    clock: () => r.emit('clock', { f: Math.round(now * 48), wallNs: now * 1e6, sr: 48000, outLat: 480 }),
    // time passes: timers due run in order; the engine's clock ticks
    go: async ms => { const end = now + ms; for (;;) { await flush(); let k = null; for (const [i, t] of tm) if (t.at <= end && (k == null || t.at < tm.get(k).at)) k = i; if (k == null) break; const t = tm.get(k); tm.delete(k); now = Math.max(now, t.at); r.clock(); t.fn(); } now = end; r.clock(); await flush(); } };
  return r;
}
const NOTE = m => m.t === 'note.on' || m.t === 'note.off', notes = r => r.sent.filter(NOTE), order = r => r.sent.filter(m => NOTE(m) || m.t === 'buf.use' || m.t === 'pads.commit').map(m => m.t + (m.pad != null ? ' ' + m.pad : ''));
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.clock(); await flush(); for (let i = 0; i < 4; i++) r.NC.pad(i, r.api); await r.go(300); r.sent.length = 0; return r; }
const N = (o) => Object.assign({ pad: 3, note: 48, vel: 1, release: 0, dur: 1 }, o);

// A ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
test('A: note.on with track -1 and its voice; off and cut name the voice', async () => {
  const r = await up(); const h = r.NC.dryNote(N({ vel: 0.5, release: 0.3, nolim: true, rev: true, from: 40, glide: 0.1, hold: true }), r.api);
  assert.deepEqual(notes(r), [{ t: 'note.on', track: -1, voice: 0, pad: 3, note: 48, vel: 0.5, pan: -1, flags: 6, release: 0.3, from: 40, glide: 0.1 }]);
  h.off(); assert.deepEqual(notes(r)[1], { t: 'note.off', track: -1, voices: 1 }); h.cut(); assert.deepEqual(notes(r)[2], { t: 'note.off', track: -1, voices: 1, cut: true });
});
test('A: the client says no: no cap (an older shell), Classic engine, engine down, a clock that stopped, a pad with no render', async () => {
  let r = await up({ caps: { noteOn: true } }); assert.equal(r.NC.dryNote(N(), r.api), null);
  r = await up(); r.host.aset.core = 'page'; assert.equal(r.NC.dryNote(N(), r.api), null); r.host.aset.core = 'native'; assert.ok(r.NC.dryNote(N(), r.api));
  assert.equal(r.NC.dryNote(N({ pad: 9 }), r.api), null); assert.equal(r.NC.dryNote(N({ note: 128 }), r.api), null); assert.equal(r.NC.dryNote(N({ x: { ofsSec: 0, durSec: 0 } }), r.api), null);
  r.emit('engine', { up: false }); assert.equal(r.NC.dryNote(N(), r.api), null); assert.equal(notes(r).length, 1);
});
test('A: a song that fell back to the web engine, and a page blocked for the song: dry notes still go to the engine', async () => {
  const r = await up({ fitOk: false }); r.host.blocked = () => 'Ableton Link needs the old engine';
  assert.equal(r.NC.noteOnOk(3), false, 'a track note may not'); assert.ok(r.NC.dryNote(N(), r.api)); assert.equal(notes(r).length, 1);
});
test('A: right after an edit: the new render, its commit, then the note, with no wait for the 40 ms commit', async () => {
  const r = await up(); r.cache[3] = r.mk(0.9); r.NC.pad(3, r.api); const h = r.NC.dryNote(N(), r.api); assert.ok(h); assert.equal(notes(r).length, 0, 'not on the old sound');
  const t = r.now; await flush(); assert.equal(r.now, t); assert.deepEqual(order(r), ['buf.use 3', 'pads.commit', 'note.on 3']);
});
test('A: the render not even queued yet (the note itself found it): the same', async () => {
  const r = await up(); r.cache[3] = r.mk(0.9); assert.ok(r.NC.dryNote(N(), r.api)); await flush(); assert.deepEqual(order(r), ['buf.use 3', 'pads.commit', 'note.on 3']);
});
test('A: put but not committed: the commit goes at once; while another pad is in flight it waits for that transfer to end', async () => {
  const r = await up({ puts: 'now' }); r.cache[3] = r.mk(0.9); r.NC.pad(3, r.api); await flush(); assert.deepEqual(order(r), ['buf.use 3']);
  r.NC.dryNote(N(), r.api); assert.deepEqual(order(r), ['buf.use 3', 'pads.commit', 'note.on 3']);
  const q = await up(); q.tc.put = () => new Promise(z => q.open.push(z)); q.cache[0] = q.mk(0.7); q.cache[1] = q.mk(0.7); q.cache[3] = q.mk(0.7); q.NC.pad(0, q.api); q.NC.pad(1, q.api); q.NC.pad(3, q.api);
  q.NC.dryNote(N(), q.api); await flush(); assert.deepEqual(order(q), []); q.open.shift()(); await flush(); assert.deepEqual(order(q), ['buf.use 0'], 'pad 3 goes before pad 1'); q.open.shift()(); await flush();
  assert.deepEqual(order(q), ['buf.use 0', 'buf.use 3', 'pads.commit', 'note.on 3'], 'no commit while a transfer is open');
});
test('A: a pad that never arrives: the page plays it after 600 ms, once; let go or cut while it waited', async () => {
  const r = await up(); r.tc.put = () => new Promise(() => {}); r.cache[3] = r.mk(0.9); let failed = 0; const h = r.NC.dryNote(N({ fail: () => failed++ }), r.api), c = r.NC.dryNote(N({ fail: () => failed += 10 }), r.api); c.cut();
  await r.go(500); assert.equal(failed, 0); await r.go(200); assert.equal(failed, 1); assert.equal(h.state, 2); h.off(); h.cut(); assert.equal(notes(r).length, 0);
});
test('A: a key let go while its pad was on the way sounds for as long as it was held', async () => {
  const r = await up(); r.tc.put = () => new Promise(z => r.open.push(z)); r.cache[3] = r.mk(0.9); const h = r.NC.dryNote(N({ hold: true, release: 0.2 }), r.api); await r.go(80); h.off(); await r.go(50); r.open.shift()(); await flush();
  const m = notes(r); assert.equal(m.length, 1); assert.ok(Math.abs(m[0].rel - 0.08) < 1e-9, String(m[0].rel));
});
test('A: 32 voices: a held key is never the one taken; a handle whose voice was taken is silent', async () => {
  const r = await up(); const held = r.NC.dryNote(N({ hold: true }), r.api), first = r.NC.dryNote(N(), r.api); for (let k = 0; k < 31; k++) { await r.go(1); assert.ok(r.NC.dryNote(N(), r.api)); }
  const v = notes(r).map(m => m.voice); assert.equal(new Set(v.slice(0, 32)).size, 32); assert.equal(v[32], first.voice, 'the oldest that no key holds'); r.sent.length = 0; first.off(); first.cut(); assert.equal(notes(r).length, 0); held.off(); assert.equal(notes(r).length, 1);
});
test('A: an engine rebuilt: old handles are dead, the pads go again, then the notes', async () => {
  const r = await up(); const h = r.NC.dryNote(N({ hold: true }), r.api); r.emit('engine', { up: false }); r.emit('engine', { up: true, sr: 48000 }); h.off(); h.cut(); assert.equal(h.tie(50, 0), false); assert.equal(notes(r).length, 1);
  await r.go(400); r.sent.length = 0; assert.ok(r.NC.dryNote(N(), r.api)); assert.equal(notes(r).length, 1);
});
test('A: dry.lvl feeds the meter for a moment', async () => { const r = await up(); r.emit('dry.lvl', { pk: 0.4, voices: 1, notes: 1, noPad: 0 }); assert.equal(r.NC.dryLevel(), 0.4); await r.go(200); assert.equal(r.NC.dryLevel(), 0); });

// B ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
const V = o => Object.assign({ choke: 0, gate: 300, glide: 0, legato: false, mono: false, rel: 0.2 }, o);
function page(r, kitV, syn) {
  const log = []; let sn = 0;   // the web path's calls
  const prm = (n, name) => ({ _v: 0, get value() { return this._v; }, set value(x) { this._v = x; log.push([n, name + '=', +x.toFixed(6)]); }, setValueAtTime(x) { this._v = x; log.push([n, name + '.set', +x.toFixed(6)]); }, linearRampToValueAtTime(x, t) { log.push([n, name + '.lin', +x.toFixed(6)]); }, setTargetAtTime(x, t, tc) { log.push([n, name + '.target', x, +tc.toFixed(6)]); }, cancelScheduledValues() {} });
  const ctx = { get currentTime() { return r.now / 1000; }, createBufferSource() { const n = ++sn; return { n, playbackRate: prm(n, 'rate'), connect() {}, start() { log.push([n, 'start']); }, stop() { log.push([n, 'stop']); }, addEventListener() {} }; }, createGain() { return { gain: prm(sn, 'gain'), connect() {} }; } };
  const env = { ctx, kit: { voices: kitV }, S: r.song, isSyn: i => syn.has(i), nslots: () => 4, playing: [null, null, null, null], heldLive: [], cache: r.cache, slotAt: (a, i) => a[i], ROOT: 48, relOf: v => v.rel, audio() {}, buffer: i => ({ i }), ensureLive: i => r.cache[i], padOut: () => ({}),
    flash() {}, pgWake() {}, vuHit() {}, synMeterOn() {}, sndNote() {}, sndDb: String, sndPk: () => 0, hx: String, tpLog: (a, e) => { throw e; }, RCD: {}, NCON: () => !!(r.NC && r.NC.on), NC: () => r.NC, ncPadApi: () => r.api, performance: { now: () => r.now }, setTimeout: r.sb.setTimeout, clearTimeout: r.sb.clearTimeout, setInterval: () => 0, clearInterval() {}, Math, Object, Set, console,
    curve: v => (v / 255) ** 2, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), isLivePad: i => !!kitV[i].live, isClV: () => false, ensure: i => r.cache[i], rt: { pl: { play: e => log.push(['bus', e.type]) } }, applyChop: (e, I, p, note) => { e.ofsSec = (note - 48) * 0.1; e.durSec = 0.1; e.rate = 1; if (I.st) e.st = { mode: 2, bpm: 120, beats: 4 }; } };
  vm.createContext(env); vm.runInContext(VOICES + '\n' + PREVIEW + '\nthis.setBase = b => { pvBase = b; }; this.P = {play, playNote, holdNote, releaseNote, stopVoice, hushPad, dryPreview, pvDryStop, synHeld, padSrcs, noteRate};', env);
  return { P: env.P, env, log };
}
test('B: Play on a drum pad: a retrigger cuts the last one, the choke group is cut, other pads ring; no source on the page', async () => {
  const r = await up(), { P, log } = page(r, [V({ choke: 1 }), V({ choke: 1 }), V(), V()], new Set()); P.play(2, 0.5); P.play(0); P.play(1); P.play(1);
  assert.deepEqual(notes(r).map(m => m.t === 'note.on' ? 'on ' + m.voice + ' pad ' + m.pad : (m.cut ? 'cut ' : 'off ') + m.voices), ['on 0 pad 2', 'on 1 pad 0', 'cut 2', 'on 2 pad 1', 'cut 4', 'on ' + notes(r).pop().voice + ' pad 1']);
  assert.equal(notes(r)[0].vel, 0.5); assert.equal(notes(r)[0].release, 0); assert.deepEqual(log, []);
});
test('B: Play on a synth pad: the gate goes with the note, its release too; again: the last one is cut', async () => {
  const r = await up(), { P } = page(r, [V(), V(), V(), V({ gate: 250, rel: 0.4 })], new Set([3])); P.play(3); const m = notes(r); assert.equal(m.length, 1); assert.equal(m[0].rel, 0.25); assert.equal(m[0].release, 0.4); assert.equal(P.synHeld[3], null);
  P.play(3); assert.deepEqual(notes(r).slice(1).map(x => [x.t, !!x.cut]), [['note.off', true], ['note.on', false]]);
});
test('B: keys: poly notes, microtuning, release; Mono + glide starts from the last pitch; Mono + Legato moves the sounding note', async () => {
  let r = await up(), p = page(r, [V(), V(), V(), V()], new Set([3])); r.song.tune = [0, 50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]; const a = p.P.holdNote(3, 1), b = p.P.holdNote(3, 7, 0.3); let m = notes(r); assert.ok(Math.abs(m[0].note - 49.5) < 1e-9); assert.ok(Math.abs(m[1].note - 55) < 1e-9); assert.notEqual(m[0].voice, m[1].voice);
  p.P.releaseNote(a); p.P.releaseNote(a); m = notes(r); assert.equal(m.length, 3); assert.equal(m[2].voices, 1 << m[0].voice); assert.ok(!m[2].cut); p.P.releaseNote(b);
  r = await up(); p = page(r, [V(), V(), V(), V({ mono: true, glide: 120 })], new Set([3])); p.P.holdNote(3, 0); p.P.holdNote(3, 12); m = notes(r); assert.equal(m.length, 2); assert.ok(Math.abs(m[1].from - 48) < 1e-9); assert.equal(m[1].glide, 0.12); assert.ok(!('from' in m[0]));
  r = await up(); p = page(r, [V(), V(), V(), V({ mono: true, legato: true, glide: 80 })], new Set([3])); const h = p.P.holdNote(3, 0), h2 = p.P.holdNote(3, 5); assert.equal(h, h2); m = notes(r); assert.equal(m[1].flags, 8); assert.equal(m[1].voice, m[0].voice); assert.ok(Math.abs(m[1].note - 53) < 1e-9); assert.equal(m[1].glide, 0.08);
  p.P.releaseNote(h); p.P.holdNote(3, 5); assert.equal(notes(r).pop().flags, 0, 'let go: the next key is a new note');
});
test('B: playNote rings; hushPad (an engine change) cuts everything of that pad', async () => {
  const r = await up(), { P } = page(r, [V(), V(), V(), V()], new Set([3])); P.playNote(0, 3); P.playNote(0, 5); P.playNote(1, 0); r.sent.length = 0; P.hushPad(0); assert.deepEqual(notes(r).map(m => [m.voices, m.cut]), [[1, true], [2, true]]);
});
test('B: LIMITER off goes with the note', async () => { const r = await up(), { P } = page(r, [V(), V(), V(), V()], new Set()); r.song.limiter = false; P.play(0); assert.equal(notes(r)[0].flags, 4); });
test('B: the engine did not get the pad in time: the page plays it (a pad, a gated synth pad, a held key, not a key already let go)', async () => {
  const r = await up(), { P, log } = page(r, [V(), V(), V(), V()], new Set([3])); r.tc.put = () => new Promise(() => {}); r.cache[0] = r.mk(0.9); r.cache[3] = r.mk(0.9); const st = () => log.filter(l => l[1] === 'start').length;
  P.play(0); P.play(3); const k = P.holdNote(3, 4), gone = P.holdNote(3, 7); P.releaseNote(gone); assert.equal(st(), 0); await r.go(700); assert.equal(st(), 3); assert.ok(log.some(l => l[1] === 'gain.target' && l[3] === +(0.2 / 4.6).toFixed(6)), 'the gate still lets go'); const n = log.length; P.releaseNote(k); assert.ok(log.length > n); assert.equal(notes(r).length, 0);
});
test('B: the web app: no client, no cap: exactly the calls of build 908', async () => {
  const OLD = require('child_process').spawnSync('git', ['show', 'a45c268c:index.html'], { cwd: require('path').resolve(__dirname, '..'), maxBuffer: 1 << 28 }); if (OLD.status !== 0) return;   // (a shallow checkout has no build 908 to compare with)
  const old = String(OLD.stdout), i = old.indexOf('// Every source a pad has sounding'), was = old.slice(i, old.indexOf('/* ---------- effect meters', i));
  const run = async code => { const r = await up({ caps: { noteOn: true } }); const kv = [V({ choke: 1 }), V({ choke: 1 }), V({ mono: true, glide: 90 }), V({ mono: true, legato: true, glide: 50 })], p = page(r, kv, new Set([2, 3])); if (code){ vm.runInContext('(()=>{' + code + '\nObject.assign(P, {play, playNote, holdNote, releaseNote, stopVoice, hushPad});})()', p.env); }
    const P = p.P; P.play(0); P.play(1, 0.4); P.play(1); P.play(2); P.play(2); P.playNote(0, 5, 0.7); const a = P.holdNote(2, 0); const b = P.holdNote(2, 7); P.releaseNote(a); P.releaseNote(b); const c = P.holdNote(3, 0); P.holdNote(3, 4); P.play(3); P.releaseNote(c); P.holdNote(3, 2); P.hushPad(3); P.hushPad(0); return p.log; };
  const a = await run(was), b = await run(null); assert.ok(a.length > 60); assert.deepEqual(b, a);
});

// C ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
const I = o => Object.assign({ pad: 0, vol: 255, pan: 128, ofs: 0, tsp: 0, slc: 0, sync: 0, rev: 0, mo: 0 }, o), E = o => Object.assign({ type: 'note', rate: 1, gain: 0.8, rel: null }, o);
test('C: a mono preview takes the last one\'s voice; poly ones join up to four; STOP ends them; MASTER and OUT scale them', async () => {
  const r = await up(), { P } = page(r, [V(), V(), V(), V()], new Set([3])); r.song.master = 128; const a = P.dryPreview(0, I({ pan: 30, rev: 1 }), E(), 48, false, 0, false), b = P.dryPreview(0, I(), E(), 48, false, 0, false); assert.ok(a && b); let m = notes(r);
  assert.equal(m.length, 2); assert.equal(m[0].voice, m[1].voice); assert.equal(m[0].pan, 30); assert.equal(m[0].flags, 2); assert.ok(Math.abs(m[0].vel - 0.8 * (128 / 255) ** 2) < 1e-9);
  for (let k = 0; k < 4; k++) P.dryPreview(0, I(), E(), 48, true, 0, false); m = notes(r); assert.equal(m.filter(x => x.t === 'note.on').length, 6); assert.deepEqual(m.filter(x => x.cut).map(x => x.voices), [1 << m[1].voice], 'the fifth: the oldest lets go'); r.sent.length = 0; P.pvDryStop(); assert.equal(notes(r).filter(x => x.cut).length, 4);
});
test('C: a short synth preview has its 0.45 s gate, a held one none; OFFSET; live engines, SoundFonts and an unknown song\'s stretch stay on the page', async () => {
  const kv = [V(), V({ live: true }), V({ engine: 'sf' }), V({ rel: 0.7 })], r = await up({ fitOk: false }), { P } = page(r, kv, new Set([1, 2, 3])); P.dryPreview(0, I({ pad: 3 }), E(), 48, false, 0, false); P.dryPreview(0, I({ pad: 3, ofs: 64 }), E(), 48, false, 0, true); const m = notes(r); assert.equal(m[0].rel, 0.45); assert.equal(m[0].release, 0.7); assert.ok(!('rel' in m[1])); assert.equal(m[1].ofs, 64);
  assert.equal(P.dryPreview(0, I({ pad: 1 }), E(), 48, false, 0, false), null); assert.equal(P.dryPreview(0, I({ pad: 2 }), E(), 48, false, 0, false), null); assert.equal(P.dryPreview(0, I({ sync: 2, st: 1 }), E(), 48, false, 0, false), null, 'its stretched buffer is the song\'s');
});
test('C: PLAY SLICES: every slice on one voice, on the engine\'s frames, exactly a step apart', async () => {
  const r = await up(), p = page(r, [V(), V(), V(), V()], new Set()); const t0 = r.now / 1000 + 0.05, f = r.NC.frameIn(50); p.env.setBase({ t: t0, f, sr: 48000 }); for (let k = 0; k < 8; k++) assert.ok(p.P.dryPreview(0, I({ slc: 8 }), E(), 48 + k, false, t0 + k * 0.125, false));
  const m = notes(r); assert.equal(m.length, 8); assert.equal(new Set(m.map(x => x.voice)).size, 1); m.forEach((x, k) => { assert.equal(x.at, f + k * 6000); assert.ok(Math.abs(x.ofsSec - k * 0.1) < 1e-9); assert.equal(x.durSec, 0.1); }); assert.equal(f, Math.round((r.now + 50) * 48));
});
// what the review of build 909 found ----------------------------------------------------------------------------------------------------------------------------------------------------------
test('a short pad that reaches the engine late: played by the page when it never comes, by the engine when it does, and then choked and hushed like any other', async () => {
  const short = r => { r.cache[0] = { sr: 48000, data: new Float32Array(4800).fill(0.5), data2: null }; };
  let r = await up(), p = page(r, [V(), V(), V(), V()], new Set()); r.tc.put = () => new Promise(() => {}); short(r); p.P.play(0); await r.go(700); assert.equal(p.log.filter(l => l[1] === 'start').length, 1);
  r = await up(); p = page(r, [V(), V(), V(), V()], new Set()); r.tc.put = () => new Promise(z => r.open.push(z)); short(r); p.P.play(0); await r.go(400); r.open.shift()(); await flush(); assert.equal(notes(r).length, 1); assert.equal(p.P.padSrcs[0].size, 1); p.P.play(0); assert.ok(notes(r)[1].cut, 'the retrigger cuts it');
  await r.go(2000); assert.equal(p.P.padSrcs[0].size, 0, 'over'); assert.equal(p.env.playing[0], null);
});
test('Mono + Legato moved two octaves down: still tracked for as long as it can sound; hushPad cuts it, its release is sent', async () => {
  for (const how of ['hush', 'release']) { const r = await up(), { P, env } = page(r, [V(), V(), V(), V({ mono: true, legato: true })], new Set([3])); const h = P.holdNote(3, 12); await r.go(100); P.holdNote(3, -12); await r.go(1500); assert.equal(P.padSrcs[3].size, 1); assert.equal(env.heldLive[3].size, 1, 'Audition stays off'); r.sent.length = 0; if (how === 'hush') P.hushPad(3); else P.releaseNote(h); assert.equal(notes(r).length, 1); await r.go(3000); assert.equal(P.padSrcs[3].size, 0); }
});
test('a cut long sample does not keep the pad busy', async () => { const r = await up(), { P } = page(r, [V(), V(), V(), V()], new Set()); r.cache[1] = { sr: 48000, data: new Float32Array(48000 * 60), data2: null }; r.NC.pad(1, r.api); await r.go(200); P.play(1); P.stopVoice(1); assert.equal(P.padSrcs[1].size, 0); });
test('PLAY SLICES waiting for its pad: STOP cancels every slice; late: the whole run starts late, in time; never: the page keeps the spacing', async () => {
  const go = async () => { const r = await up(), p = page(r, [V(), V(), V(), V()], new Set()); r.tc.put = () => new Promise(z => r.open.push(z)); r.cache[0] = r.mk(0.9); const t0 = r.now / 1000 + 0.05; p.env.setBase({ t: t0, f: r.NC.frameIn(50), sr: 48000 }); const bus = []; p.env.rt.pl.play = e => bus.push(e.t); for (let k = 0; k < 8; k++) assert.ok(p.P.dryPreview(0, I({ slc: 8 }), E(), 48 + k, false, t0 + k * 0.125, false)); return { r, p, bus }; };
  let { r, p, bus } = await go(); p.P.pvDryStop(); r.open.shift()(); await r.go(900); assert.equal(notes(r).length, 0); assert.equal(bus.length, 0);
  ({ r, p, bus } = await go()); await r.go(300); const f = r.NC.frameIn(0); r.open.shift()(); await flush(); const at = notes(r).map(m => m.at); assert.equal(at.length, 8); assert.ok(at[0] >= f); at.forEach((a, k) => assert.equal(a, at[0] + k * 6000)); p.P.pvDryStop(); assert.equal(notes(r).filter(m => m.cut).length, 1);
  ({ r, p, bus } = await go()); await r.go(700); assert.equal(bus.length, 8); bus.forEach((t, k) => assert.ok(Math.abs(t - bus[0] - k * 0.125) < 1e-9)); assert.ok(bus[0] >= r.now / 1000 - 0.2);
});
test('two mono previews that wait for the same pad: only the last is left, and STOP cancels it', async () => {
  const r = await up(), { P } = page(r, [V(), V(), V(), V()], new Set()); r.tc.put = () => new Promise(z => r.open.push(z)); r.cache[0] = r.mk(0.9); P.dryPreview(0, I(), E(), 48, false, 0, false); P.dryPreview(0, I(), E(), 50, false, 0, false); P.pvDryStop(); r.open.shift()(); await r.go(900); assert.equal(notes(r).length, 0);
});
test('build 909 pins: preview asks for the dry note after the track\'s, previewOff lets it go, STOP ends the previews', () => {
  assert.ok(PAGE.includes('const BUILD = 909;') || +/const BUILD = (\d+);/.exec(PAGE)[1] > 909);
  assert.ok(/const nh = I\.mo === 1 \? null : ncHandNote\([^\n]*\n  if \(nh\)[^\n]*\n  const dh = I\.mo === 1 \|\| \(tr !== NT && !hand\) \? null : dryPreview\(ii, I, ev, note, !!poly, when, !!hold, hand\);/.test(PAGE));
  assert.ok(/if \(h\.nc && h\.nc\.dry\)\{ if \(h\.nc\.state !== 2\)\{ if \(h\.syn\) h\.nc\.off\(\); return; \} \}/.test(PAGE)); assert.ok(/if \(!handing\) pvDryStop\(\);/.test(PAGE));
});
