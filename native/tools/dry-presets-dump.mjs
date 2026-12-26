// The fixtures of ctest `desktop_dry_presets` (native/desktop/tests/test_dry_presets.cpp): a kit JSON of real factory pads, each made by index.html's own preset function (tools/engine-golden.js cuts them out),
// and small songs on a FLAT track (VOL E0, TRIM 80, PAN 80, MASTER FF, OUT FF, mastering off) that play them.
//   node native/tools/dry-presets-dump.mjs <outdir>
// Slots 0..4 are compared, slot 5 is the pad of the "other" song. Songs run at bpm 40, 1 line a beat: a row is 1.5 s, the phrase (32 rows) 48 s, so no tail is retriggered within the test.
//   song-<slot>-<lim>.json   one note at row 0 (lim 0: the song's LIMITER off; 1: on)
//   off-<slot>-<lim>.json    the same with a note OFF at row 1 (1.5 s later)
//   other.json               slot 5 on every row of track 1 (no other pad), LIMITER off
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const G = createRequire(import.meta.url)(path.join(root, 'tools/engine-golden.js'));
const out = process.argv[2];
if (!out) { console.error('usage: node native/tools/dry-presets-dump.mjs <outdir>'); process.exit(2); }
fs.mkdirSync(out, { recursive: true });

const PADS = [['Shear', 'Sub impact', false], ['Shear', 'Debris', false], ['Grid', 'Glass m9 stab', false], ['Grid', 'Dry m7 blip', false], ['Shear', 'Reed cluster', true], ['Grid', 'Tight kick', false]];
const E = G.engine(), groups = E.fvp();
const voices = PADS.map(([g, n]) => { const p = groups.find(x => x[0] === g)[1].find(x => x[0] === n); if (!p) throw new Error('no preset ' + g + ' / ' + n); E.setSeed(G.seedFor('voice|' + g + '|' + n)); return p[1](); });
fs.writeFileSync(path.join(out, 'kit.json'), JSON.stringify({ voices, held: PADS.map(p => p[2]) }));
fs.writeFileSync(path.join(out, 'kit-nofx.json'), JSON.stringify({ voices: voices.map(v => Object.assign({}, v, { fx: [] })), held: PADS.map(p => p[2]) }));   // the test proves the effects are in the renders

const base = JSON.parse(fs.readFileSync(path.join(root, 'sounds/ELECTRO.thunder'), 'utf8')).song;
const NOTE_OFF = 200, row = () => Array(12).fill(-1);
function song(limiter, notes) {   // notes: [track, pad, {row: note}]
  const S = JSON.parse(JSON.stringify(base));
  Object.assign(S, { bpm: 40, lpb: 1, swing: 50, limiter, master: 255, mout: 255, mst: { on: false }, renderFrom: 0 });
  for (const k of ['chainPatch', 'tfx', 'mfx', 'perf', 'fxPre', 'irs', 'secs', 'presets', 'flx256']) delete S[k];
  S.chainOn = S.chainOn.map(() => false); S.tune = S.tune.map(() => 0); S.smute = S.smute.map(() => 0);
  S.mix = S.mix.map(m => Object.assign({}, m, { vol: 224, trim: 128, pan: 128, mute: false, solo: false, sc: false }));
  S.insts = S.insts.map((I, i) => Object.assign({}, I, { pad: i, tsp: 0, vol: 255, pan: 128, rev: 0, ofs: 0, slc: 0, sync: 0, mo: 0, eco: 0, kf: 0, lsh: 0 }));
  S.song = S.song.map(r => r.map(() => -1)); S.phrases = S.phrases.map(() => null); S.chains = S.chains.map(() => null); S.plen = S.plen.map(() => 32); S.plpb = S.plpb.map(() => 0);
  notes.forEach(([track, pad, at], k) => {
    const ph = Array.from({ length: 32 }, row);
    for (const [y, note] of Object.entries(at)) { ph[y][0] = note; if (note !== NOTE_OFF) ph[y][5] = pad; }
    S.phrases[k] = ph; S.chains[k] = Array.from({ length: 16 }, (_, i) => [i ? -1 : k, 0]); S.song[0][track] = k;
  });
  return JSON.stringify(S);
}
for (let slot = 0; slot < 5; slot++) for (const lim of [0, 1]) {
  fs.writeFileSync(path.join(out, `song-${slot}-${lim}.json`), song(!!lim, [[0, slot, { 0: 48 }]]));
  fs.writeFileSync(path.join(out, `off-${slot}-${lim}.json`), song(!!lim, [[0, slot, { 0: 48, 1: NOTE_OFF }]]));
}
fs.writeFileSync(path.join(out, 'other.json'), song(false, [[1, 5, Object.fromEntries(Array.from({ length: 32 }, (_, y) => [y, 48]))]]));
console.log(`wrote ${out}: ${PADS.length} pads, ${5 * 4 + 1} songs`);
