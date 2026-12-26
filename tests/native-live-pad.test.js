// LIVE-ENGINE PADS PLAYED BY HAND THROUGH THE NATIVE CORE, page side (build 807; PARITY-AUDIT row 'Hand-played notes that stay on the page'; native n1/live-pad-note-on: caps2 bit 1 THUNDER_LIVE_CAP2_LIVE_PAD,
// live.h thunder_live_live_ready, the shells' `live.ready` event). The core plays a live-engine pad (bass, voice, x engines: the page's isLivePad) only on the tracks its node is on in the pool the engine holds,
// so the shell REPORTS them ({t:'live.ready', gen, pads:[[pad, mask]]}, mask bit t = track t) and the client sends a hand-played note.on for such a pad only where NC.livePadOk(pad, track); everything else stays
// on the page as before. The client runs in a vm with a fake host and core (as native-note-on.test.js); ncHandNote is cut out of index.html and run with stand-ins.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig({ caps } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))), put: () => Promise.resolve(),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  const host = { S: () => song, songVer: () => 1, aset: { core: 'native' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 807, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
    begin: (m, o) => o || {}, fallback() {}, stopped() {}, row() {}, note() {}, notesWant: () => false, metro: () => ({ on: false, lvl: 0.6 }), lowLat: () => true, clkIn: () => false };
  const c3 = { sr: 48000, data: new Float32Array(10).fill(0.5), data2: null };
  const api = { cache: i => i === 3 ? c3 : null, nslots: () => 4, kitV: () => [], kitJSON: () => ({ app: 'thunder', voices: [] }), insts: () => [], loopSecs: () => 1, slicePoints: () => [], toast() {} };
  const emit = (t, m) => (handlers[t] || []).forEach(f => f(Object.assign({ t }, m)));
  const fire = () => { const f = [...tm.values()]; tm.clear(); f.forEach(fn => fn()); };
  return { sb, NC: sb.__thunderClient, host, api, tc, emit, sent, fire };
}
const flush = async () => { for (let i = 0; i < 8; i++) await new Promise(r => setImmediate(r)); };
const clk = { f: 0, wallNs: 0, sr: 48000, outLat: 480 };
const notes = r => r.sent.filter(m => m.t === 'note.on' || m.t === 'note.off');
const asks = r => r.sent.filter(m => m.t === 'live.ready').length;
// attached, the song fitted, sample pad 3 held by the core (pad 13 is a live-engine pad: never put, the shell builds its engine from the kit)
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); r.NC.pad(3, r.api); await flush(); r.fire(); await flush(); return r; }
const ALL = { noteOn: true, noteChop: true, livePad: true };
const live = { track: 5, pad: 13, note: 40, vel: 0.9, pan: 128, poly: false, rev: false, hold: false, live: true };

test('caps.livePad: the client asks for the report after hello; a live pad goes only on the tracks the report names', async () => {
  const r = await up({ caps: ALL });
  assert.equal(asks(r), 1, 'live.ready {} sent once after the hello');
  assert.equal(r.NC.livePadOk(13, 5), false, 'no report yet: the page plays it');
  assert.equal(r.NC.noteOn(live), null); assert.equal(notes(r).length, 0);
  r.emit('live.ready', { gen: 1, pads: [[13, (1 << 5) | (1 << 2)], [20, 4294967295]] });
  assert.equal(r.NC.livePadOk(13, 5), true); assert.equal(r.NC.livePadOk(13, 2), true); assert.equal(r.NC.livePadOk(13, 3), false); assert.equal(r.NC.livePadOk(20, 31), true, 'bit 31 (an unsigned mask)');
  assert.deepEqual(Array.from(r.NC.liveTracks(13)), [2, 5]); assert.deepEqual(Array.from(r.NC.liveTracks(4)), []);
  const h = r.NC.noteOn(Object.assign({}, live, { hold: true, x: { rel: 0.45 } }));
  assert.ok(h, 'a ready live pad goes though the page never put it (P.sent is the sample pads\' test)');
  assert.deepEqual(notes(r), [{ t: 'note.on', track: 5, pad: 13, note: 40, vel: 0.9, pan: 128, col: 0, flags: 0, rel: 0.45 }]);
  r.NC.noteOff(h); assert.deepEqual(notes(r).pop(), { t: 'note.off', track: 5, cols: 1 });
  assert.equal(r.NC.noteOn(Object.assign({}, live, { track: 3 })), null, 'a track outside the report: the page');
  assert.equal(r.NC.noteOn(Object.assign({}, live, { pad: 4 })), null, 'a live pad the report does not list: the page');
  assert.ok(r.NC.noteOn({ track: 2, pad: 3, note: 48, vel: 1 }), 'a sample pad still goes by P.sent');
});
test('the report is replaced whole; a bad entry is skipped', async () => {
  const r = await up({ caps: ALL });
  r.emit('live.ready', { gen: 1, pads: [[13, 32]] }); assert.equal(r.NC.livePadOk(13, 5), true);
  r.emit('live.ready', { gen: 2, pads: [[7, 1], [300, 1], ['x', 1], [8, 0], 5] });
  assert.equal(r.NC.livePadOk(13, 5), false, 'pad 13 left the report'); assert.equal(r.NC.livePadOk(7, 0), true); assert.equal(r.NC.livePadOk(8, 0), false);
  r.emit('live.ready', { gen: 3 }); assert.equal(r.NC.livePadOk(7, 0), true, 'an event without pads is ignored');
});
test('no caps.livePad (an older shell): nothing asked, a live pad is the page\'s even if a report came', async () => {
  const r = await up({ caps: { noteOn: true, noteChop: true } });
  assert.equal(asks(r), 0);
  r.emit('live.ready', { gen: 1, pads: [[13, 32]] });
  assert.equal(r.NC.livePadOk(13, 5), false); assert.equal(r.NC.noteOn(live), null); assert.equal(notes(r).length, 0);
  assert.deepEqual(Array.from(r.NC.liveTracks(13)), []);
});
test('the rest of note.on\'s rules still hold for a live pad: native not wanted, the old engine forced, engine down', async () => {
  const r = await up({ caps: ALL }); r.emit('live.ready', { gen: 1, pads: [[13, 32]] });
  r.host.aset.core = 'page'; assert.equal(r.NC.noteOn(live), null); r.host.aset.core = 'native'; assert.ok(r.NC.noteOn(live));
  r.host.blocked = () => 'needs the old engine'; assert.equal(r.NC.noteOn(live), null); r.host.blocked = () => '';
  r.emit('engine', { up: false }); assert.equal(r.NC.livePadOk(13, 5), false);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire(); await flush(); r.fire(); await flush();
  assert.equal(asks(r), 2, 'asked again after engine up'); assert.equal(r.NC.livePadOk(13, 5), false, 'the old report does not carry over');
  r.emit('live.ready', { gen: 1, pads: [[13, 32]] }); r.NC.pad(3, r.api); await flush(); r.fire(); await flush();
  assert.equal(r.NC.livePadOk(13, 5), true, 'the new engine\'s report');
});
test('an err for live.ready (an older shell) is quiet: nothing fatal', async () => {
  const r = await up({ caps: ALL }); let died = false; r.host.stopped = () => { died = true; };
  r.emit('err', { where: 'live.ready', msg: 'unknown message', fatal: false }); r.emit('live.ready', { gen: 1, pads: [[13, 32]] });
  assert.equal(died, false); assert.equal(r.NC.livePadOk(13, 5), true);
});

// ncHandNote itself, cut out of index.html (applyChop too) and run with stand-ins
function handRig({ ready = { 40: [2, 7] }, chopCap = true, hasLive = true, tracks = [1, 5, 7] } = {}) {
  const cut = name => { const i = PAGE.indexOf('function ' + name + '('); assert.ok(i >= 0, name); let d = 0, j = PAGE.indexOf('{', i); for (; j < PAGE.length; j++) { if (PAGE[j] === '{') d++; else if (PAGE[j] === '}' && --d === 0) break; } return PAGE.slice(i, j + 1); };
  const sent = [];
  const nc = { noteOn: o => { sent.push(o); return { h: 1 }; }, noteOnOk: p => p !== 40, noteChopOk: () => chopCap };
  if (hasLive) nc.livePadOk = (p, t) => !!(ready[p] && ready[p].includes(t));
  const sb = { Math, Object, isFinite, Array, ROOT: 48, NT: 32, S: { bpm: 120, lpb: 4 }, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), isLivePad: p => p === 40, isSyn: p => p >= 8,
    instTracks: () => tracks, ensure: () => ({ data: new Float32Array(48000), sr: 48000 }), stSettled: () => null, osGrainSecs: () => 0.05, sent,
    loopSecs: (pad, d, sr) => d.length / sr, slicePoints: (pad, I, d, sr) => Array.from({ length: I.slc }, (_, k) => d.length / sr * k / I.slc), instBeats: I => I.beats || 4,
    NCON: () => true, NC: () => nc };
  vm.createContext(sb); vm.runInContext(cut('applyChop') + '\n' + cut('ncHandNote'), sb);
  // the page's own isClV / clLayer (a live chip pad is played as its render; native-note-on.test.js): no pad here is one
  sb.kit = { voices: [] }; sb.CL_TYPES = ['nkopl', 'nkopn2', 'nkopm', 'ymopl', 'ymopll', 'ymopn', 'ymopm'];
  vm.runInContext(cut('clLayer') + '\n' + PAGE.match(/^const isClV = [^\n]*$/m)[0], sb);
  const go = (I, o = {}) => vm.runInContext('ncHandNote(0, I, ev, 48, -1, false, hold, trk, hand, 0)', Object.assign(sb, { I: Object.assign({ pad: 40, tsp: 0, pan: 128, vol: 255 }, I), ev: { gain: 0.7, ofs: I.ofs || 0 }, hold: !!o.hold, trk: o.trk == null ? 2 : o.trk, hand: !!o.hand }));
  return { sent, go };
}
test('ncHandNote: a live pad on a ready track goes with live:true; a short one carries rel 0.45, a held one none', () => {
  const r = handRig();
  assert.ok(r.go({})); let o = r.sent.pop(); assert.equal(o.track, 2); assert.equal(o.pad, 40); assert.equal(o.live, true); assert.deepEqual(JSON.parse(JSON.stringify(o.x)), { rel: 0.45 });
  assert.ok(r.go({}, { hold: true })); o = r.sent.pop(); assert.equal(o.x, undefined); assert.equal(o.hold, true);
  assert.ok(r.go({ pad: 3 })); o = r.sent.pop(); assert.equal(o.live, undefined, 'a sample pad is not marked live');
});
test('ncHandNote: a hand key with no track takes the instrument\'s first READY track; none ready, or the given track not ready: the page', () => {
  let r = handRig(); assert.ok(r.go({}, { trk: -1, hand: true })); assert.equal(r.sent.pop().track, 7, 'tracks 1, 5, 7: only 7 is ready');
  r = handRig({ ready: { 40: [] } }); assert.equal(r.go({}, { trk: -1, hand: true }), null); assert.equal(r.go({}), null);
  r = handRig(); assert.equal(r.go({}, { trk: 5 }), null, 'a preview through track 5, which the report leaves out');
  r = handRig(); assert.equal(r.go({}, { trk: -1, hand: false }), null, 'the dry preview stays the page\'s');
});
test('ncHandNote keeps a live pad on the page: an older client (no livePadOk), SLICES / SYNC / OFFSET on it, no caps.noteChop for its short note', () => {
  assert.equal(handRig({ hasLive: false }).go({}, { hold: true }), null);
  const r = handRig(); assert.equal(r.go({ slc: 4 }), null); assert.equal(r.go({ sync: 1 }), null); assert.equal(r.go({ ofs: 10 }), null); assert.equal(r.sent.length, 0);
  const q = handRig({ chopCap: false }); assert.equal(q.go({}), null, 'short: needs rel'); assert.ok(q.go({}, { hold: true }), 'held: no shape needed');
});
test('index.html / client pins: build 807, the hook, the subscription, cache and client URL agree (client v=44 since 808)', () => {
  assert.match(PAGE, /if \(live \? !C\.livePadOk : !C\.noteOnOk\(I\.pad\)\) return null;/);
  assert.match(PAGE, /if \(tr < 0 \|\| \(live && !C\.livePadOk\(I\.pad, tr\)\)\) return null;/);
  assert.match(CLIENT, /on\('live\.ready', onLiveReady\);/);
  const b = +PAGE.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 807); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.match(PAGE, /\[807, '11 Dec', \['Live-engine pads \(Bass, Voice and the other live engines\) played by hand/);
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=55'") && H.read('sw.js').includes("'./thunder-core-client.js?v=55'"));
});
