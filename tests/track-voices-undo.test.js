// A KIT SLOT PER TRACK: the voices follow their tracks through a MONO / POLY TRACKS change, and through its undo and redo (audit D1).
// setTracks, ntrRemap, growKit, the undo history and undoStep are the real ones, cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), { EDIT } = require('./helpers/song-edit');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i >= 0 && j > i, 'moved: ' + a); return src.slice(i, j); };
const line = a => { const i = src.indexOf(a); assert.ok(i >= 0, 'moved: ' + a); return src.slice(i, src.indexOf('\n', i)); };
const NT = 32;
function rig() {
  const micro = [], timers = [];
  const c = { NT, MT: NT, SCK_SEND: 8, NPAD: 8, TRIM_0: 128, vtrk: true, perfLive: { sent: new Map(), pno: new Map() },
    clamp: (v, a, b) => Math.max(a, Math.min(b, v)), d2: n => String(n).padStart(2, '0'), freshMix: () => ({ vol: 224, trim: 128, pan: 128, mute: false, solo: false, sc: false, nm: '', col: 0 }),
    sckTrack: v => { v = Math.round(+v) || 0; return v > 8 ? v - 9 : -1; }, cTrack: 0, cs: { song: { x: 0 }, mixer: { x: 0 } }, cFxT: 0, tp: {}, busPlanH: 1, rt: null, ctx: null, CH: {}, chainsDropFrame() {}, chApi: () => null,
    PumpFX: { _notifyAll() {} }, dirty: [], cache: [], arrSig: 'x', arrV: { top: 0 }, arrGrid: {}, arrRows: () => 16, draw() {}, toasts: [], toast(m) { c.toasts.push(m); }, toastErr(m) { c.toasts.push(m); },
    logs: [], tpLog(w, e) { c.logs.push(w + ': ' + (e && e.message || e)); }, prerender() {}, buildPads() {}, refreshAll() {}, changed() {}, resolveSamples() {}, recEndTake() {}, markChange() {}, performance: { now: () => 0 },
    addEventListener() {}, queueMicrotask: f => micro.push(f), setTimeout: f => timers.push(f), clearTimeout: i => { if (i > 0) timers[i - 1] = null; }, cur: 0, smpHeld: new Map(), smpId: () => 'id', hx: n => n.toString(16), normSong: j => j,
    voiceToJSON: v => ({ name: v.name, x: v.x, layers: [] }), voiceFromJSON: j => ({ name: j.name, x: j.x, layers: [] }),
    trackVoiceOf: (t, p) => ({ name: 'new', x: p ? 'poly' : 'mono', layers: [] }), saved: [] };
  c.trackVoice = t => c.trackVoiceOf(t, t >= c.polyFrom());
  c.saveKit = () => c.saved.push(JSON.stringify(c.kit.voices.map(c.voiceToJSON)));
  c.saveSong = () => c.snap();
  c.flush = () => { for (let n = 0; n < 9 && (micro.length || timers.length); n++) { while (micro.length) micro.shift()(); for (const f of timers.splice(0)) if (f) f(); } };
  vm.createContext(c);
  vm.runInContext('var S = null, recTake = false, workT = 0, kit = null;\nconst nslots = () => S.ntr + NPAD, trackOfPad = i => i - NPAD;\n'
    + EDIT + line('const ntr = () => S.ntr') + '\n' + line('const polyFrom = ') + '\n' + cut('function ntrPermOld(', '// The window of tracks a Song or Mixer line has room for')
    + cut('function growKit(){', 'function setVtrk(') + cut('const undo = {past:[]', 'setTimeout(kitUndoReset, 0);')
    + '\nObject.assign(this, {polyFrom, setTracks, setNtr, snap, undoStep, undoReset, kitSnap}); this.put = (s, k) => { S = s; kit = k; }; this.get = () => ({S, kit, undo});', c);
  return c;
}
// 16 tracks, 8 mono + 8 poly. Track t has the note 40 + t and its own voice 'V' + t; the kit is exactly as long as the app keeps it (8 pads + 16 tracks).
function song() {
  const c = rig(), S = { ntr: 16, song: [new Array(NT + 1).fill(-1)], smute: [], tfx: Array.from({ length: NT }, () => []), mfx: [], chainOn: new Array(NT).fill(false), chains: [], phrases: [], chainPatch: null, perf: null, parts: [],
    mix: Array.from({ length: NT }, () => c.freshMix()) };
  for (let t = 0; t < 16; t++) { S.song[0][t] = t; S.chains[t] = [[t]]; S.phrases[t] = [[40 + t, -1, -1, -1]]; S.mix[t].vol = 100 + t; }
  const voices = [];
  for (let i = 0; i < 8; i++) voices.push({ name: 'P' + i, x: 'pad', layers: [] });
  for (let t = 0; t < 16; t++) voices.push({ name: 'V' + t, x: 'mine', layers: [] });
  c.put(S, { voices, name: 'k' }); c.undoReset(); c.flush(); return c;
}
// which voice each track that has notes would play: "40:V0 41:V1 ..."
const heard = c => { const { S, kit } = c.get(), out = []; for (let t = 0; t < S.ntr; t++) { const id = S.song[0][t]; if (id >= 0) out.push(S.phrases[S.chains[id][0][0]][0][0] + ':' + kit.voices[8 + t].name); } return out.sort().join(' '); };
const own = list => list.map(t => (40 + t) + ':V' + t).join(' ');
const ALL = own([...Array(16).keys()]);
const state = c => { const { S, kit } = c.get(); return JSON.stringify([S, kit.voices.map(c.voiceToJSON)]); };
const kitSaved = c => assert.equal(c.saved[c.saved.length - 1], JSON.stringify(c.get().kit.voices.map(c.voiceToJSON)), 'the saved kit is the kit');
const set = (c, m, p) => { const r = c.setTracks(m, p); assert.equal(r.why, '', 'refused: ' + r.why); c.flush(); };

test('more tracks: every track keeps its voice, the last one too (the kit is no longer than the tracks it had)', () => {
  const c = song(); assert.equal(heard(c), ALL);
  set(c, 9, 8); assert.equal(c.get().S.ntr, 17); assert.equal(heard(c), ALL); kitSaved(c);
});
// the song is as it was, and so is every voice the kit had (a track that was made and taken back may leave its new, unused voice on a hidden number)
const same = (c, was, m) => { const [S, V] = JSON.parse(was), now = JSON.parse(state(c)); assert.equal(JSON.stringify(now[0]), JSON.stringify(S), m + ': song'); assert.equal(JSON.stringify(now[1].slice(0, V.length)), JSON.stringify(V), m + ': voices'); };
const step = (c, d) => { c.undoStep(d); c.flush(); };

test('undo and redo of a track-count change move the voices with the song, as one step, and save the kit', () => {
  const c = song(), a = state(c);
  set(c, 9, 8); const b = state(c); assert.equal(c.get().undo.past.map(e => e.k).join(''), 'S', 'one step');
  step(c, -1); assert.equal(heard(c), ALL, 'after undo'); same(c, a, 'undo'); kitSaved(c);
  step(c, 1); assert.equal(heard(c), ALL, 'after redo'); same(c, b, 'redo'); kitSaved(c);
  step(c, -1); same(c, a, 'undo again'); kitSaved(c);
});
test('several changes, each undone and redone in turn', () => {
  const c = song(), states = [state(c)];
  for (const [m, p] of [[9, 8], [5, 8], [5, 12], [8, 12], [6, 6], [10, 14], [8, 8]]) { if (!c.setTracks(m, p).why) { c.flush(); states.push(state(c)); } }
  assert.ok(states.length > 5, 'changes made');
  for (let i = states.length - 2; i >= 0; i--) { step(c, -1); same(c, states[i], 'undo ' + i); kitSaved(c); }
  assert.equal(heard(c), ALL);
  for (let i = 1; i < states.length; i++) { step(c, 1); same(c, states[i], 'redo ' + i); kitSaved(c); }
});
test('two changes in one go (no step between them) come back together', () => {
  const c = song(), a = state(c);
  c.setTracks(9, 8); c.setTracks(10, 9); c.flush(); assert.equal(c.get().undo.past.length, 1); const b = state(c);
  step(c, -1); same(c, a, 'undo'); step(c, 1); same(c, b, 'redo');
});
test('a hidden slot of the other kind that gets the new kind\'s stock voice has its own back after undo', () => {
  const c = song(), { S, kit } = c.get(); S.hmono = 0;   // every hidden number is a POLY one
  for (let t = 16; t < 24; t++) kit.voices[8 + t] = { name: 'hid' + t, x: 'poly', layers: [] };
  c.undoReset(); const a = state(c);
  set(c, 9, 8); const b = state(c); assert.ok(c.get().kit.voices.some(v => v.name === 'new' && v.x === 'mono'), 'the over slot got a mono voice');
  step(c, -1); same(c, a, 'undo'); step(c, 1); same(c, b, 'redo'); step(c, -1); same(c, a, 'undo again');
});
test('sound edits before and after the change undo onto the pad they were made on', () => {
  const c = song(), { kit } = c.get();
  kit.voices[8 + 12] = { name: 'V12 edited', x: 'mine', layers: [] }; c.kitSnap(8 + 12);   // still settling when the tracks change
  set(c, 9, 8);
  const at = name => kit.voices.findIndex(v => v.name === name);
  const i = at('V14'); kit.voices[i] = { name: 'V14 edited', x: 'mine', layers: [] }; c.kitSnap(i); c.flush();
  step(c, -1); assert.equal(at('V14'), i, 'the later edit is undone on its own pad');
  step(c, -1); assert.equal(at('V14'), 8 + 14, 'the voices are back');
  step(c, -1); assert.equal(kit.voices[8 + 12].name, 'V12', 'the earlier edit is undone on track 13');
  assert.equal(heard(c), ALL);
});
