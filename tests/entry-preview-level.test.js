// A note heard while it is entered on a phrase is as loud as the song plays it (owner, 1 Jan: "instrument entry on phrases is louder than playback"):
// aud() sounds it through the cursor's track (TRIM, VOL, chains, FX), and a hand-played note the core's track can't take goes dry at that track's TRIM and VOL.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const PAGE = H.read('index.html');
const between = (a, b) => { const i = PAGE.indexOf(a), j = PAGE.indexOf(b, i); assert.ok(i > 0 && j > i, a); return PAGE.slice(i, j); };

const line = start => between(start, '\n');
const GAINS = ['const curve = v =>', 'const TRK_UNITY', 'const trackGain', 'const TRIM_0', 'const trimDb', 'const trimGain'].map(line).join('\n');
const AUD = between('const entryTrack', 'const audRelease'), PREVIEW = between('function preview(ii,', '// Let a held preview go'), DRY = between('function dryPreview(', 'function pvDryStop');

function page({ mix = {}, tv = 'phrase', cTrack = 2, bus = false, muted = false, dry = null } = {}) {
  const played = [], dried = [];
  const S = { master: 255, mout: 255, bpm: 120, insts: [{ pad: 0, vol: 200, pan: 128, tsp: 0, mo: 0 }], mix: Array.from({ length: 32 }, () => ({ vol: 224, trim: 128 })) };
  Object.assign(S.mix[2], mix);
  const sb = { S, tv, cTrack, NT: 32, NCOL: 4, ROOT: 48, IC: 4, VC: 5, Math, performance: { now: () => 0 }, ctx: { currentTime: 1 }, audioWake: 0, pvHoldN: 0, audKey: null, audHeld: new Map(), previewOff() {},
    busTrack: () => bus, audible: () => !muted, polyView: () => false, defInst: () => 0, isSyn: () => false, portOf: () => 0,
    rtInit: () => ({ pl: { play: e => played.push(e) } }), ncHandNote: () => null, webNote() {}, webPvWhat: () => null, pgWake() {}, tpLog(e, x) { throw x; },
    isLivePad: () => false, isClV: () => false, kit: { voices: [{}] }, pvDry: [], pvBase: null,
    dryC: () => dry ? {} : null, dryPlay: (pad, o) => { dried.push(o); return { mine: () => true, state: 1, cut() {} }; } };
  vm.createContext(sb);
  vm.runInContext(GAINS + '\n' + DRY + PREVIEW + AUD + '\nthis.G = {aud, curve, trackGain, trimGain};', sb);
  const row = [48, -1, -1, -1, 0, -1];   // a note with an empty VOL column, instrument 0
  return { sb, played, dried, enter: () => sb.G.aud(row), G: sb.G };
}
const songGain = p => p.G.curve(255) * p.G.curve(200);   // makeSeq: curve(VOL column, else FF) * curve(instrument VOL)

test('an entered note sounds on the cursor\'s track, at the gain the song gives it', () => {
  const p = page({ mix: { vol: 160, trim: 100 } }); p.enter();
  assert.equal(p.played.length, 1); assert.equal(p.played[0].track, 2, 'through the track\'s strip, not past it'); assert.equal(p.played[0].gain, songGain(p));
});
test('muted track, bus, master column: the dry preview, so entry is still heard', () => {
  for (const o of [{ muted: true }, { bus: true }, { cTrack: 32 }, { tv: 'song' }]) { const p = page(o); p.enter(); assert.equal(p.played[0].track, 32, JSON.stringify(o)); }
});
test('native, the core\'s track can\'t take the note: the dry note carries the track\'s TRIM and VOL', () => {
  const p = page({ mix: { vol: 160, trim: 100 }, dry: true }); p.enter();
  assert.equal(p.played.length, 0); assert.equal(p.dried.length, 1); assert.ok(Math.abs(p.dried[0].vel - songGain(p) * p.G.trackGain(160) * p.G.trimGain(100)) < 1e-12, String(p.dried[0].vel));
  assert.ok(p.dried[0].vel < songGain(p));
});
