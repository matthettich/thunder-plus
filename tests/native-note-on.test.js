// HAND-PLAYED NOTES THROUGH THE NATIVE CORE, page side (build 801; PARITY-AUDIT 9 / item 3; shells: docs/port/NOTE-ON-BRIDGE.md on `n1/note-on-bridges`): with hello caps.noteOn and the native engine carrying this song (verdict ok, pad in the core)
// NC.noteOn sends `note.on {track, pad, note, vel, pan, col, flags}` and NC.noteOff `note.off {track, cols}`; in every other case (no cap, song fell back, engine down, native not wanted, pad not in the core) NC.noteOn is null and the page plays the key as before.
// The client runs in a vm with a fake host and core (as native-clock-follow.test.js); the index.html hook is pinned by source.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const CLIENT = H.read('thunder-core-client.js'), PAGE = H.read('index.html');

function rig({ caps, want = true } = {}) {
  let now = 5000; const handlers = {}, sent = [], tm = new Map(); let id = 0;
  const sb = { window: null, Promise, Error, JSON, Object, Array, Map, isFinite, Math, Date, Float32Array, setTimeout: (fn, ms) => { tm.set(++id, fn); return id; }, clearTimeout: k => tm.delete(k), setInterval: () => ++id, clearInterval() {} };
  sb.window = sb;
  const tc = { host: 'android', send: m => sent.push(JSON.parse(JSON.stringify(m))), put: () => Promise.resolve(),
    ask: m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: Object.assign({ nativeAudio: true }, caps), sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: true, reasons: [], warn: [] } : {}),
    on: (t, fn) => { (handlers[t] = handlers[t] || []).push(fn); }, off: (t, fn) => { handlers[t] = (handlers[t] || []).filter(f => f !== fn); } };
  sb.thunderCore = tc; vm.createContext(sb); vm.runInContext(CLIENT, sb, { filename: 'thunder-core-client.js' });
  const song = { name: 'x', bpm: 120, ticks: 6, lpb: 4, song: [[3, -1, 5]], mix: [], tfx: [], mfx: [null], chainPatch: { modules: [] } };
  const host = { S: () => song, songVer: () => 1, aset: { core: want ? 'native' : 'page' }, toast() {}, tpLog() {}, pbLog() {}, now: () => now, prerender() {}, build: () => 801, vars: () => ({}), title: () => 'x', lxp: () => 0, perf: () => null, blocked: () => '', prep() {},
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
// attached, the song fitted, pad 3 held by the core
async function up(o) { const r = rig(o); await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); r.NC.pad(3, r.api); await flush(); r.fire(); await flush(); return r; }
const hit = { track: 2, pad: 3, note: 48, vel: 0.8, pan: 128, poly: false, rev: false, hold: false };

test('caps.noteOn, native carrying the song, the pad in the core: note.on goes with the schema\'s fields', async () => {
  const r = await up({ caps: { noteOn: true } });
  assert.equal(r.NC.noteOnOk(3), true);
  const h = r.NC.noteOn(Object.assign({}, hit, { note: 53, poly: true, rev: true, pan: 64.4 })); assert.ok(h);
  assert.deepEqual(notes(r), [{ t: 'note.on', track: 2, pad: 3, note: 53, vel: 0.8, pan: 64, col: -1, flags: 3 }]);
  r.NC.noteOff(h); assert.equal(notes(r).length, 1, 'a key with no column has nothing to release');
});
test('a held key takes a column; its note.off releases only that column; eight held = the ninth is the page\'s', async () => {
  const r = await up({ caps: { noteOn: true } });
  const hs = []; for (let k = 0; k < 8; k++) hs.push(r.NC.noteOn(Object.assign({}, hit, { hold: true, poly: true })));
  assert.deepEqual(notes(r).map(m => m.col), [0, 1, 2, 3, 4, 5, 6, 7]);
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { hold: true })), null, 'no free column');
  r.NC.noteOff(hs[2]); assert.deepEqual(notes(r).pop(), { t: 'note.off', track: 2, cols: 4 });
  const again = r.NC.noteOn(Object.assign({}, hit, { hold: true })); assert.equal(again.col, 2, 'the freed column is used again');
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { track: 5, hold: true })).col, 0, 'columns are per track');
});
test('vel and note are clamped to the schema; a track or pad outside it is the page\'s', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.NC.noteOn(Object.assign({}, hit, { vel: 1.7, note: 200, pan: undefined })); const m = notes(r)[0]; assert.equal(m.vel, 1); assert.equal(m.note, 127); assert.equal(m.pan, -1);
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { track: 32 })), null); assert.equal(r.NC.noteOn(Object.assign({}, hit, { track: -1 })), null); assert.equal(r.NC.noteOn(Object.assign({}, hit, { pad: 256 })), null);
});
test('no caps.noteOn: nothing is sent and noteOn is null (the page plays it)', async () => {
  const r = await up({ caps: {} });
  assert.equal(r.NC.noteOnOk(3), false); assert.equal(r.NC.noteOn(hit), null); assert.equal(notes(r).length, 0);
});
test('a pad the core does not hold is the page\'s', async () => {
  const r = await up({ caps: { noteOn: true } });
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { pad: 1 })), null); assert.equal(notes(r).length, 0);
});
test('no fit yet, or the song fell back to the page: the page plays', async () => {
  const r = rig({ caps: { noteOn: true } }); r.tc.ask = m => Promise.resolve(m.t === 'hello' ? { t: 'reply', v: 1, core: 'r1', caps: { nativeAudio: true, noteOn: true }, sr: 48000, outLat: 480, host: 'android' } : m.t === 'song.load' ? { t: 'reply', rev: m.rev, ok: false, reasons: ['notes-from'], warn: [] } : {});
  await r.NC.attach(r.host); r.emit('clock', clk); await flush(); r.fire(); await flush(); r.NC.pad(3, r.api); await flush(); r.fire(); await flush();
  assert.equal(r.NC.noteOn(hit), null); assert.equal(notes(r).length, 0);
});
test('Sequencer on web, or the page needs the old engine (host.blocked): the page plays', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.host.aset.core = 'page'; assert.equal(r.NC.noteOn(hit), null); r.host.aset.core = 'native'; assert.ok(r.NC.noteOn(hit));
  r.host.blocked = () => 'Ableton Link needs the old engine'; assert.equal(r.NC.noteOn(hit), null); assert.equal(notes(r).length, 1);
});
test('engine down: the page plays, and a key held across the loss is not released into the new engine; back up with its fit: the core again', async () => {
  const r = await up({ caps: { noteOn: true } }); const h = r.NC.noteOn(Object.assign({}, hit, { hold: true })); assert.ok(h);
  r.emit('engine', { up: false }); assert.equal(r.NC.noteOn(hit), null); r.NC.noteOff(h); assert.equal(notes(r).filter(m => m.t === 'note.off').length, 0);
  r.emit('engine', { up: true, sr: 48000 }); await flush(); r.fire(); await flush(); r.fire(); await flush();
  r.NC.noteOff(h); assert.equal(notes(r).filter(m => m.t === 'note.off').length, 0, 'an old handle');
  r.NC.pad(3, r.api); await flush(); r.fire(); await flush(); assert.ok(r.NC.noteOn(hit), 'the engine carries the song again');
});
test('err events for note.on / note.off are that note only: nothing fatal, the engine stays up', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.emit('err', { where: 'note.on', msg: 'rc -8', fatal: false }); r.emit('err', { where: 'note.off', msg: 'note.off: cols must be a mask 0..255', fatal: false });
  assert.equal(r.NC.noteOnOk(3), true); assert.ok(r.NC.noteOn(hit), 'the next key goes again');
});
test('an older shell that refuses note.on ("not in the live API"): no more note.on this attach', async () => {
  const r = await up({ caps: { noteOn: true } });
  r.emit('err', { where: 'note.on', msg: 'notes from the host are not in the live API ...', fatal: false });
  assert.equal(r.NC.noteOn(hit), null); assert.equal(r.NC.noteOnOk(3), false);
});
test('index.html: the hook is in preview(), the page keeps MIDI-only / live / timed notes (and, without caps.noteChop, sliced / offset / short-synth ones), and previewOff lets the core\'s voice go', () => {
  assert.match(PAGE, /function ncHandNote\(ii, I, ev, note, vol, poly, hold, trk, hand, when\)/);
  assert.match(PAGE, /if \(!C \|\| !C\.noteOn \|\| when \|\| \(I\.mo \| 0\) === 1\) return null;\n\s*const live = isLivePad\(I\.pad\) && !isClV\(kit\.voices\[I\.pad\]\)[^\n]*fileSamples[^\n]*\n[^\n]*\n\s*if \(live \? !C\.livePadOk : !C\.noteOnOk\(I\.pad\)\) return null;/);   // build 807: a live pad goes by the shell's live.ready report (tests/native-live-pad.test.js)
  assert.match(PAGE, /const chop = \(I\.slc \| 0\) > 1 \|\| !!I\.sync, ofs = \+I\.ofs > 0, short = isSyn\(I\.pad\) && !hold;\n\s*if \(\(chop \|\| ofs \|\| short\) && !\(C\.noteChopOk && C\.noteChopOk\(\)\)\) return null;/);
  assert.match(PAGE, /const nh = I\.mo === 1 \? null : ncHandNote\([^)]*\);[^\n]*\n\s*if \(nh\)\{ if \(h\) h\.nc = nh; return h; \}/);
  assert.match(PAGE, /if \(h\.nc\)\{ try \{ NC\(\)\.noteOff\(h\.nc\); \} catch\(e\)\{\} return; \}/);
  assert.match(PAGE, /preview\(ii, n - 12, vol, true, null, true, entryTrack\(\), true\)/); assert.match(PAGE, /preview\(ii, note, -1, true, null, true, entryTrack\(\), true\)/);
});
test('build 801 or later, cache and client URL agree', () => {
  assert.ok(+(PAGE.match(/const BUILD = (\d+);/) || [])[1] >= 801); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 801);
  assert.match(PAGE, /const CHANGES = \[[\s\S]*?\n\s*\[801, '11 Dec'/);
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=62'") && H.read('sw.js').includes("'./thunder-core-client.js?v=62'"));
});

// ---- build 806: the SHAPE (hello caps.noteChop; native n1/note-on-chop, NOTE-ON-BRIDGE.md "The shape") ----
test('build 806: with caps.noteChop the shape goes with the note.on (ofsSec / durSec / st, ofs, rel)', async () => {
  const r = await up({ caps: { noteOn: true, noteChop: true } });
  assert.equal(r.NC.noteChopOk(), true);
  r.NC.noteOn(Object.assign({}, hit, { note: 50.5, x: { ofsSec: 0.25, durSec: 0.125, st: { mode: 3, bpm: 120, beats: 4, grain: 2, sx: 1, gs: 0.05, rp: 1, x: 2, pt: -3 } } }));
  r.NC.noteOn(Object.assign({}, hit, { x: { ofs: 64 } }));
  r.NC.noteOn(Object.assign({}, hit, { x: { rel: 0.45 } }));
  r.NC.noteOn(Object.assign({}, hit, { x: { ofsSec: 0, durSec: 1, rel: 0.45, st: { mode: 2, bpm: 100, beats: 2 } } }));
  assert.deepEqual(notes(r), [
    { t: 'note.on', track: 2, pad: 3, note: 50.5, vel: 0.8, pan: 128, col: -1, flags: 0, ofsSec: 0.25, durSec: 0.125, st: { mode: 3, bpm: 120, beats: 4, grain: 2, sx: 1, gs: 0.05, rp: 1, x: 2, pt: -3 } },
    { t: 'note.on', track: 2, pad: 3, note: 48, vel: 0.8, pan: 128, col: -1, flags: 0, ofs: 64 },
    { t: 'note.on', track: 2, pad: 3, note: 48, vel: 0.8, pan: 128, col: -1, flags: 0, rel: 0.45 },
    { t: 'note.on', track: 2, pad: 3, note: 48, vel: 0.8, pan: 128, col: -1, flags: 0, ofsSec: 0, durSec: 1, rel: 0.45, st: { mode: 2, bpm: 100, beats: 2, grain: 1 } }]);
});
test('build 806: without caps.noteChop (an older shell) a shaped note is the page\'s; a plain one still goes', async () => {
  const r = await up({ caps: { noteOn: true } });
  assert.equal(r.NC.noteChopOk(), false);
  assert.equal(r.NC.noteOn(Object.assign({}, hit, { x: { ofs: 10 } })), null); assert.equal(r.NC.noteOn(Object.assign({}, hit, { hold: true, x: { rel: 0.45 } })), null);
  assert.equal(notes(r).length, 0); assert.equal(r.NC.noteOn(Object.assign({}, hit, { hold: true })).col, 0, 'the refused held key took no column');
});
test('build 806: a shape the shell would refuse is the page\'s (nothing sent, no column taken)', async () => {
  const r = await up({ caps: { noteOn: true, noteChop: true } });
  for (const x of [{ ofsSec: 0.1 }, { ofsSec: -1, durSec: 1 }, { ofsSec: 0, durSec: 0 }, { ofs: 300 }, { rel: 0 }, { st: { mode: 2, bpm: 100, beats: 2 } }, { ofsSec: 0, durSec: 1, st: { mode: 1, bpm: 100, beats: 2 } },
                   { ofsSec: 0, durSec: 1, st: { mode: 2, bpm: 0, beats: 2 } }, { ofsSec: 0, durSec: 1, st: { mode: 3, bpm: 100, beats: 2, sx: 1, pt: 200 } }])
    assert.equal(r.NC.noteOn(Object.assign({}, hit, { hold: true, x })), null, JSON.stringify(x));
  assert.equal(notes(r).length, 0); assert.equal(r.NC.noteOn(Object.assign({}, hit, { hold: true })).col, 0);
});
// ncHandNote itself, cut out of index.html and run with stand-ins for the page's pieces (applyChop is the REAL one, with loopSecs / slicePoints / instBeats)
function handRig({ chopCap = true } = {}) {
  const cut = name => { const i = PAGE.indexOf('function ' + name + '('); assert.ok(i >= 0, name); let d = 0, j = PAGE.indexOf('{', i); for (; j < PAGE.length; j++) { if (PAGE[j] === '{') d++; else if (PAGE[j] === '}' && --d === 0) break; } return PAGE.slice(i, j + 1); };
  const sent = [];
  const sb = { Math, Object, isFinite, Array, ROOT: 48, NT: 32, S: { bpm: 120, lpb: 4 }, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), isLivePad: p => p === 40, isSyn: p => p >= 8,
    instTracks: () => [5], ensure: p => p === 1 ? null : { data: new Float32Array(48000), sr: 48000 }, stSettled: () => null, osGrainSecs: () => 0.05, sent,
    loopSecs: (pad, d, sr) => d.length / sr, slicePoints: (pad, I, d, sr) => Array.from({ length: I.slc }, (_, k) => d.length / sr * k / I.slc), instBeats: I => I.beats || 4,
    NCON: () => true, NC: () => ({ noteOn: o => { sent.push(o); return { h: 1 }; }, noteOnOk: () => true, noteChopOk: () => chopCap }) };
  vm.createContext(sb); vm.runInContext(cut('applyChop') + '\n' + cut('ncHandNote'), sb);
  // the page's own isClV / clLayer: a pad is a live chip when its voice says cl (no pad here does, unless a test sets it)
  sb.kit = { voices: [] }; sb.CL_TYPES = ['nkopl', 'nkopn2', 'nkopm', 'ymopl', 'ymopll', 'ymopn', 'ymopm'];
  vm.runInContext(cut('clLayer') + '\n' + PAGE.match(/^const isClV = [^\n]*$/m)[0], sb);
  const ev = { gain: 0.7, ofs: 0 };
  const go = (I, note = 48, o = {}) => vm.runInContext('ncHandNote(0, I, ev, note, -1, false, hold, 2, false, when)', Object.assign(sb, { I: Object.assign({ pad: 0, tsp: 0, pan: 128, vol: 255 }, I), ev: Object.assign({}, ev, { ofs: I.ofs || 0 }), note, hold: !!o.hold, when: o.when || 0 }));
  return { sb, sent, go };
}
test('build 806: ncHandNote sends a SLICES key as its slice (applyChop: ofsSec / durSec, the rate as the note)', () => {
  const r = handRig();
  assert.ok(r.go({ slc: 4, tsp: 3 }, 49)); const o = r.sent.pop();
  assert.equal(o.track, 2); assert.equal(o.pad, 0); assert.ok(Math.abs(o.note - 51) < 1e-9, 'rate 2^(tsp / 12): note 48 + tsp (' + o.note + ')');
  assert.equal(o.x.ofsSec, 0.25); assert.equal(o.x.durSec, 0.25); assert.equal(o.x.st, undefined);
});
test('build 806: ncHandNote: SYNC 1 changes the rate; SYNC 2 sends the stretch key; an OFFSET sends ofs; a short synth note sends rel 0.45; a held one does not', () => {
  const r = handRig();
  r.go({ sync: 1, beats: 4 }); let o = r.sent.pop(); assert.ok(Math.abs(o.note - (48 + 12 * Math.log2(1 / 2))) < 1e-9, 'loop 1 s over 2 s target: half the rate (' + o.note + ')'); assert.equal(o.x.ofsSec, 0); assert.equal(o.x.durSec, 1);
  r.go({ sync: 2, beats: 4, grain: 2 }); o = r.sent.pop(); assert.deepEqual(JSON.parse(JSON.stringify(o.x.st)), { mode: 2, bpm: 120, beats: 4, grain: 2 }); assert.equal(o.x.durSec, 2);
  r.go({ ofs: 64 }); o = r.sent.pop(); assert.deepEqual(JSON.parse(JSON.stringify(o.x)), { ofs: 64 });
  r.go({ pad: 9 }); o = r.sent.pop(); assert.deepEqual(JSON.parse(JSON.stringify(o.x)), { rel: 0.45 });
  r.go({ pad: 9 }, 48, { hold: true }); o = r.sent.pop(); assert.equal(o.x, undefined);
  r.go({}); o = r.sent.pop(); assert.equal(o.x, undefined, 'a plain key has no shape'); assert.equal(o.note, 48);
});
test('build 806: ncHandNote keeps on the page: no caps.noteChop for a shaped key; a timed preview; a live pad; MIDI-only; a pad the page has no data for', () => {
  const r = handRig({ chopCap: false });
  assert.equal(r.go({ slc: 4 }), null); assert.equal(r.go({ ofs: 10 }), null); assert.equal(r.go({ pad: 9 }), null); assert.ok(r.go({}), 'a plain key still goes');
  const q = handRig();
  assert.equal(q.go({ slc: 4 }, 48, { when: 3 }), null); assert.equal(q.go({ pad: 40 }), null); assert.equal(q.go({ mo: 1 }), null); assert.equal(q.go({ pad: 1, slc: 4 }), null);
});
// CHIP LIVE (review, 21 Dec): the native engine has no live chips yet; its song plays the pad's render, so a hand-played key must too
test('a hand-played key on a live-chip pad goes to the native client as note.on (the pad\'s render), not kept on the page', async () => {
  const r = await up({ caps: { noteOn: true } });
  const h = handRig();
  h.sb.NC = () => r.NC; h.sb.isLivePad = p => p === 3;   // a chip pad counts as live on the page; the shell's live.ready never lists it
  const I = { pad: 3 }, cl = { engine: 'layers', cl: 1, layers: [{ type: 'nkopn2', on: true }] };
  h.sb.kit.voices[3] = cl;
  assert.equal(vm.runInContext('isClV(kit.voices[3])', h.sb), true);
  assert.ok(h.go(I, 53), 'a handle: the page does not play it');
  assert.deepEqual(notes(r), [{ t: 'note.on', track: 2, pad: 3, note: 53, vel: 0.7, pan: 128, col: -1, flags: 0 }]);
  h.sb.isSyn = p => p === 3;   // (a live chip is a synth slot; build 910: only those are held)
  assert.ok(h.go(I, 48, { hold: true })); assert.equal(notes(r).length, 2); assert.equal(notes(r)[1].col, 0, 'a held key takes a column');
  h.sb.kit.voices[3] = Object.assign({}, cl, { cl: 0, engine: 'bass' });   // any other live engine the shell has not reported stays on the page
  assert.equal(h.go(I, 53), null); assert.equal(notes(r).length, 2);
});
test('build 806 pins: BUILD, sw cache, CHANGES, client v=44', () => {
  const b = +PAGE.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 806); assert.ok(H.read('sw.js').includes("'thunderplus-v" + b + "'"));
  assert.match(PAGE, /\[806, '11 Dec', \['Keys played by hand on a SLICES or SYNC instrument/);
  assert.ok(PAGE.includes("s.src = 'thunder-core-client.js?v=62'") && H.read('sw.js').includes("'./thunder-core-client.js?v=62'"));
});
test('build 910: a DRUM key held on a track is no held voice for the engine, so letting it go sends nothing and it rings; a synth slot\'s is held', () => {
  assert.match(PAGE, /poly:!!poly, rev:!!I\.rev, hold:!!hold && isSyn\(I\.pad\)\}; if \(x\) o\.x = x;/);
});
test('build 910: a note that is not held has no column, and its noteOff sends nothing', async () => {
  const r = await up({ caps: { noteOn: true } }); const h = r.NC.noteOn(Object.assign({}, hit, { hold: false })); assert.equal(h.col, -1); r.NC.noteOff(h); assert.equal(notes(r).length, 1);
});
