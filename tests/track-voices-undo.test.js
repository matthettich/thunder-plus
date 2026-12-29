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
