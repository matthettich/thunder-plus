// LIVE ENGINES ON DRY NOTES (N3, build 911; hello caps.dryLive; docs/port/NOTE-ON-BRIDGE.md "Live engines on the dry path" on `native`): the client's dry.live, and the page's Synth keys, Play, knob edits and previews of a live pad.
// The rig is tests/native-dry-note.test.js's own (its text up to section A, and its page()).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const SRC = require('fs').readFileSync(require('path').join(__dirname, 'native-dry-note.test.js'), 'utf8');
const cut = (a, b) => SRC.slice(SRC.indexOf(a), SRC.indexOf(b, SRC.indexOf(a)));
const M = { require, __dirname, console, Buffer, process, setImmediate }; vm.createContext(M);
const T = new Function('require', '__dirname', cut("const test = require('node:test')", "test('A: note.on with track -1") + cut('const V = o =>', "test('B: Play on a drum pad") + '\nreturn {rig, up, page, V, N, flush, notes};')(require, __dirname);
const { up, page, V, flush, notes } = T;
const CAPS = { noteDry: true, noteOn: true, noteChop: true, wavesEdit: true, dryLive: true };
const lives = r => r.sent.filter(m => m.t === 'dry.live'), seq = r => r.sent.filter(m => /^(note|dry)\./.test(m.t)).map(m => m.t + ' ' + (m.pad != null ? m.pad : m.voices));
const answer = (r, pad, pads, rc = 0) => r.emit('dry.live', { pad, rc, pads });
const L = (o = {}) => ({ voice: Object.assign({ engine: 'bass', cut: 600 }, o), waves: null, bpm: 120 });
const N = o => Object.assign({ pad: 3, note: 48, vel: 1, release: 0.2, live: L() }, o);

test('no cap: nothing is sent, the caller plays the render', async () => { const r = await up(); assert.equal(r.NC.dryLiveOk(), false); assert.equal(r.NC.dryNote(N(), r.api), null); r.NC.dryLiveArm(3, L); r.NC.dryLiveEdit(3, L); assert.deepEqual(r.sent.filter(m => m.t === 'dry.live'), []); });
test('the first note waits for the answer; the next follow at once; the same voice is told once; a change goes before the note', async () => {
  const r = await up({ caps: CAPS }); const h = r.NC.dryNote(N({ poly: true, hold: true }), r.api); assert.ok(h); assert.deepEqual(seq(r), ['dry.live 3']); assert.deepEqual(lives(r)[0], { t: 'dry.live', pad: 3, voice: { engine: 'bass', cut: 600 }, bpm: 120 });
  answer(r, 3, [3]); assert.deepEqual(seq(r), ['dry.live 3', 'note.on 3']); assert.equal(notes(r)[0].flags, 1); assert.deepEqual(r.NC.dryLivePads(), [3]);
  r.NC.dryNote(N(), r.api); assert.equal(seq(r).length, 3); r.NC.dryNote(N({ live: L({ cut: 900 }) }), r.api); assert.deepEqual(seq(r).slice(3), ['dry.live 3', 'note.on 3'], 'no wait: the same engine');
  h.off(); assert.equal(notes(r).pop().voices, 1); await r.go(5000); assert.ok(r.NC.dryNote(N(), r.api));
});
test('refused, or no answer: the page plays it, once; the same voice is not asked for again for 5 s, another at once', async () => {
  const r = await up({ caps: CAPS }); let f = 0; const h = r.NC.dryNote(N({ fail: () => f++ }), r.api); answer(r, 3, [], -4); assert.equal(f, 1); assert.equal(h.state, 2); assert.equal(notes(r).length, 0); assert.equal(r.NC.dryNote(N(), r.api), null); assert.equal(lives(r).length, 1);
  assert.ok(r.NC.dryNote(N({ live: L({ cut: 1 }) }), r.api)); answer(r, 3, [3]); assert.equal(notes(r).length, 1); await r.go(5100); r.sent.length = 0;
  r.NC.dryNote(N({ pad: 2, fail: () => f++ }), r.api); await r.go(700); assert.equal(f, 2); assert.equal(notes(r).length, 0); answer(r, 2, [2, 3]); assert.ok(r.NC.dryNote(N({ pad: 2 }), r.api)); assert.equal(notes(r).length, 1, 'late, but live now');
});
test('build 912: `t` is the first key of every dry.live: the desktop shell reads a message\'s type from the front of its text, and 911\'s came last (no answer, no live engine)', async () => {
  const r = await up({ caps: CAPS }); r.NC.dryNote(N(), r.api); answer(r, 3, [3]); r.NC.dryLiveEdit(3, () => null); await r.go(100); const l = lives(r); assert.equal(l.length, 2); for (const m of l) assert.match(JSON.stringify(m), /^\{"t":"dry\.live","pad":3/);
});
test('busy: the next note asks again', async () => { const r = await up({ caps: CAPS }); let f = 0; r.NC.dryNote(N({ fail: () => f++ }), r.api); answer(r, 3, [], -8); assert.equal(f, 1); r.NC.dryNote(N(), r.api); assert.equal(lives(r).length, 2); });
test('four pads: a fifth sends the one used longest ago away; asked for again, only its last answer counts', async () => {
  const r = await up({ caps: CAPS }), on = []; for (const p of [0, 1, 2, 3]) { r.NC.dryNote(N({ pad: p }), r.api); on.push(p); answer(r, p, on); } r.NC.dryNote(N({ pad: 0 }), r.api); r.sent.length = 0;
  r.NC.dryNote(N({ pad: 9 }), r.api); assert.deepEqual(lives(r).map(m => [m.pad, !!m.voice]), [[1, false], [9, true]]); r.NC.dryNote(N({ pad: 1 }), r.api); assert.deepEqual(lives(r).slice(2).map(m => [m.pad, !!m.voice]), [[2, false], [1, true]]);
  answer(r, 1, [0, 2, 3]); assert.equal(notes(r).length, 0, 'the answer to the clear'); answer(r, 9, [0, 2, 3, 9]); answer(r, 2, [0, 3, 9]); answer(r, 1, [0, 1, 3, 9]); assert.deepEqual(notes(r).map(m => m.pad), [9, 1]);
});
test('a knob drag: at most one every 30 ms, the last value always; not for a pad that is not live here; engine lost: forgotten', async () => {
  const r = await up({ caps: CAPS }); let c = 0; r.NC.dryLiveEdit(3, () => L({ cut: c })); await r.go(100); assert.equal(lives(r).length, 0); r.NC.dryLiveArm(3, () => L({ cut: 0 })); answer(r, 3, [3]); await r.go(100); r.sent.length = 0;
  for (let k = 0; k < 50; k++) { c = k + 1; r.NC.dryLiveEdit(3, () => L({ cut: c })); await r.go(4); } await r.go(60); const n = lives(r); assert.ok(n.length >= 4 && n.length <= 9, String(n.length)); assert.equal(n.pop().voice.cut, 50);
  r.NC.dryLiveEdit(3, () => null); await r.go(60); assert.deepEqual(lives(r).pop(), { t: 'dry.live', pad: 3 }); assert.deepEqual(r.NC.dryLivePads(), []);
  r.NC.dryLiveArm(3, L); answer(r, 3, [3]); r.emit('engine', { up: false }); r.emit('engine', { up: true, sr: 48000 }); assert.deepEqual(r.NC.dryLivePads(), []);
});
test('review: a pad the engine let go for its memory is asked for again; a pad that plays its render: its engine goes first', async () => {
  const r = await up({ caps: CAPS }); r.NC.dryLiveArm(0, L); answer(r, 0, [0]); r.NC.dryLiveArm(1, L); answer(r, 1, [1]); assert.deepEqual(r.NC.dryLivePads(), [1]); r.sent.length = 0; r.NC.dryNote(N({ pad: 0 }), r.api); assert.deepEqual(seq(r), ['dry.live 0']);
  r.sent.length = 0; r.NC.dryNote({ pad: 1, note: 48, vel: 1, release: 0, dur: 1 }, r.api); assert.deepEqual(r.sent.filter(m => /^(note|dry)/.test(m.t)).map(m => [m.t, m.pad]), [['dry.live', 1], ['note.on', 1]]);
});
test('waves.edit goes while a waves pad is live, with no PLAY', async () => {
  const r = await up({ caps: CAPS }), ed = { op: 'param', id: 'a', name: 'f', v: 1 }; assert.equal(r.NC.wavesEdit(ed), false); r.NC.dryLiveArm(3, () => ({ voice: { engine: 'wavesl' }, waves: { modules: [] }, bpm: 120 })); assert.deepEqual(lives(r)[0].waves, { modules: [] }); assert.equal(r.NC.wavesEdit(ed), true);
});
// the page ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
async function synth(v, caps = CAPS) {
  const r = await up({ caps }), p = page(r, [V(), V(), V(), V(Object.assign({ live: true, engine: 'bass' }, v))], new Set([3])); Object.assign(p.env, { isWlV: x => x.engine === 'wavesl', voiceToJSON: x => Object.assign({}, x), fileSamples: v => v.file ? [v.file] : [], WV: {}, clearTimeout: r.sb.clearTimeout, cur: 3 }); return { r, p, P: p.P }; }
test('Synth page: keys and Play of a live pad play its engine, chords as POLY, Mono without; no render is needed; gate and release', async () => {
  let { r, P } = await synth(); r.cache[3] = null; const a = P.holdNote(3, 0), b = P.holdNote(3, 7); answer(r, 3, [3]); let m = notes(r); assert.deepEqual(m.map(x => [x.pad, x.flags, x.note]), [[3, 1, 48], [3, 1, 55]]); P.releaseNote(a); assert.equal(notes(r).pop().voices, 1); P.releaseNote(b);
  P.play(3); m = notes(r).pop(); assert.equal(m.rel, 0.3); P.play(3); assert.deepEqual(notes(r).slice(-2).map(x => [x.t, !!x.cut]), [['note.off', true], ['note.on', false]]);
  ({ r, P } = await synth({ mono: true, legato: true, glide: 80 })); const h = P.holdNote(3, 0); answer(r, 3, [3]); assert.equal(P.holdNote(3, 5), h); m = notes(r); assert.equal(m[0].flags, 0); assert.equal(m[1].flags, 8); assert.equal(m[1].glide, 0.08);
});
test('Synth page: an older shell, or an engine that is refused: the pad\'s render on the engine, as in build 910', async () => {
  let { r, P } = await synth({}, { noteDry: true, noteOn: true, noteChop: true }); P.holdNote(3, 0); assert.equal(lives(r).length, 0); assert.equal(notes(r)[0].flags, 0);
  ({ r, P } = await synth()); P.holdNote(3, 0); answer(r, 3, [], -4); P.holdNote(3, 2); assert.equal(notes(r).length, 1); assert.equal(notes(r)[0].note, 50);
});
test('review: a pump pad with a File sound of its own keeps its render, on the Synth page and (build 914) in the previews: never a live engine without the sound', async () => {
  const { r, P } = await synth({ engine: 'pfreezel', file: { data: 1 } }); P.holdNote(3, 0); assert.equal(lives(r).length, 0); assert.equal(notes(r).length, 1);
  assert.equal(P.dryPreview(0, { pad: 3, vol: 255, pan: 128, ofs: 0, tsp: 0, slc: 0, sync: 0, rev: 0, mo: 0 }, { type: 'note', rate: 1, gain: 1, rel: null }, 48, true, 0, false).dry, true); assert.equal(lives(r).length, 0); assert.equal(notes(r).length, 2);
});
test('previews: a live pad with no track plays its engine; SLICES and SYNC, and an older shell, stay on the page; OFFSET is nothing to a live engine', async () => {
  const I = o => Object.assign({ pad: 3, vol: 255, pan: 128, ofs: 0, tsp: 0, slc: 0, sync: 0, rev: 0, mo: 0 }, o), E = { type: 'note', rate: 1, gain: 0.8, rel: null };
  let { r, P } = await synth(); assert.ok(P.dryPreview(0, I({ ofs: 9 }), E, 48, true, 0, false)); answer(r, 3, [3]); const m = notes(r)[0]; assert.equal(m.flags, 1); assert.equal(m.rel, 0.45); assert.equal(m.ofs, undefined); assert.equal(P.dryPreview(0, I({ slc: 4 }), E, 48, false, 0, false), null); assert.equal(P.dryPreview(0, I({ sync: 1 }), E, 48, false, 0, false), null);
  ({ r, P } = await synth({}, { noteDry: true, noteOn: true, noteChop: true })); assert.equal(P.dryPreview(0, I(), E, 48, true, 0, false), null);
});
