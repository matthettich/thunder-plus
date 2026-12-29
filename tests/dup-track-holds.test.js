// DUPLICATE TRACK only takes a track that holds nothing (audit D5): a track with no blocks was overwritten even when it was a bus, or had effects or mixer
// settings of its own. dupTrack, trackHolds and setTracks are the real ones, cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), { EDIT } = require('./helpers/song-edit');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i >= 0 && j > i, 'moved: ' + a); return src.slice(i, j); };
const line = a => { const i = src.indexOf(a); assert.ok(i >= 0, 'moved: ' + a); return src.slice(i, src.indexOf('\n', i)); };
const NT = 32;
// 16 tracks: 1 to 3 have a block, the rest are empty (voices: a voice per track, every one its own, as the factory kit's pads are)
function rig(o = {}) {
  const c = { NT, MT: NT, SCK_SEND: 8, NPAD: 8, TRIM_0: 128, vtrk: !!o.vtrk, kit: o.vtrk ? { voices: [] } : null, perfLive: { sent: new Map(), pno: new Map() },
    clamp: (v, a, b) => Math.max(a, Math.min(b, v)), d2: n => String(n).padStart(2, '0'), freshMix: () => ({ vol: 224, trim: 128, pan: 128, mute: false, solo: false, sc: false, nm: '', col: 0 }),
    sckTrack: v => { v = Math.round(+v) || 0; return v > 8 ? v - 9 : -1; }, cTrack: 0, cs: { song: { x: 0, y: 0 }, mixer: { x: 0 } }, cFxT: 0, tp: {}, busPlanH: 1, rt: null, CH: {}, chainsDropFrame() {}, PumpFX: { _notifyAll() {} },
    dirty: [], cache: [], arrSig: 'x', draw() {}, growKit() {}, saveSong() {}, tpLog() {}, undo: {}, kitFlush() {}, kitUndoBase() {}, vSnap: v => JSON.stringify(v),
    voiceToJSON: v => ({ name: v.name, x: v.x }), trackVoice: t => ({ name: 'T' + t, x: 'stock' }), trackVoiceOf: t => ({ name: 'T' + t, x: 'stock' }),
    tv: 'fx', onMasterCell: () => false, dkTrack: () => 0, busTrack: () => false, clone: v => JSON.parse(JSON.stringify(v)), freshFxSlots: () => [null, null], mixChanged() {}, rtFx() {}, keyHint: k => k,
    pvActive: () => false, newBlock() {}, bmu: () => false, setBlockMute() {}, toasts: [], toast(m) { c.toasts.push(m); } };
  vm.createContext(c);
  vm.runInContext(EDIT + line('const ntr = () => S.ntr') + '\n' + line('const polyFrom = ') + '\n' + cut('function ntrPermOld(', '// The window of tracks a Song or Mixer line has room for')
    + cut('function dupTrack(notes, tAt){', '// CLN↓ (command row') + '\nthis.dupTrack = dupTrack;', c);
  const S = { ntr: 16, song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), smute: [], tfx: Array.from({ length: NT }, () => [null, null]), mfx: [], chainOn: new Array(NT).fill(false), chains: [], phrases: [], chainPatch: null, perf: null, parts: [],
    mix: Array.from({ length: NT }, () => c.freshMix()) };
  for (let t = 0; t < 3; t++) { S.song[0][t] = t; S.chains[t] = [[t]]; S.phrases[t] = [[40 + t, -1, -1, -1]]; }
  S.tfx[2] = [{ type: 'delay' }, null]; S.mix[2].vol = 111;   // the track that is copied
  c.S = S; if (o.vtrk) for (let t = 0; t < 16; t++) c.kit.voices[8 + t] = { name: 'mine' + t, x: 'mine' };
  return c;
}
const HELD = [['effects (a reverb bus)', S => { S.tfx[3] = [{ type: 'reverb' }, null]; }], ['a mixer setting', S => { S.mix[3].vol = 90; }], ['chains on', S => { S.chainOn[3] = true; }],
  ['a send pointing at it', S => { S.tfx[0] = [{ type: 'send', sck: 9 + 3 }, null]; }]];
for (const [what, setup] of HELD) for (const notes of [false, true]) test('a track with no blocks but ' + what + ' is left alone' + (notes ? ' (with notes)' : ''), () => {
  const c = rig(), S = c.S; setup(S); const was = JSON.stringify([S.tfx[3], S.mix[3]]);
  c.dupTrack(notes, 2);
  assert.equal(JSON.stringify([S.tfx[3], S.mix[3]]), was, 'track 4 untouched');
  assert.equal(S.mix[4].vol, 111, 'the copy went to track 5'); assert.equal(S.tfx[4][0].type, 'delay');
});
test('an empty track is still the destination, also with a voice per track where every pad has a voice of its own', () => {
  for (const vtrk of [false, true]) { const c = rig({ vtrk }); c.dupTrack(false, 2); assert.equal(c.S.mix[3].vol, 111, 'track 4, vtrk ' + vtrk); assert.equal(c.S.ntr, 16); }
});
test('a hidden track that comes back with effects is not overwritten either: the song grows again', () => {
  const c = rig(), S = c.S;
  for (let t = 3; t < 8; t++) S.mix[t].vol = 50 + t;                                   // every mono track right of track 3 holds something
  S.tfx[16] = [{ type: 'reverb' }, null];                                             // the hidden track the first new mono number brings back
  c.dupTrack(false, 2);
  assert.equal(S.ntr, 20, 'two mono and two poly added'); assert.equal(S.tfx[8][0].type, 'reverb', 'the returned track keeps its effects');
  assert.equal(S.tfx[9][0].type, 'delay'); assert.equal(S.mix[9].vol, 111);
  assert.match(c.toasts[c.toasts.length - 1], /20 tracks now \(2 mono and 2 poly tracks added\).*duplicated to track 10/);
});
