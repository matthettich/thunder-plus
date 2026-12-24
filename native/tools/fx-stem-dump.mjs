// STEM (phase 5): THE REFERENCE OF THE STEM TRACK EFFECT (exact, Node only): the real ThunderFx worklet (the TFX_SRC template of index.html with StemCore cut out of
// index.html as the page has it) run in Node on noise and loops with parameter moves (new chains, FXV, FXO), odd block sizes, two STEMs in series and beside another effect.
// It reuses the machinery of fx-clk-dump.mjs (the signals, runCase) and writes the same file kinds.
//   node native/tools/fx-stem-dump.mjs [outDir]   writes <outDir>/<case>.json, <case>.in.f32, <case>.bp.f32, <case>.f32 and maps.json (TFX.stem.map on every byte and 200 value sets)
//   node native/tools/fx-stem-dump.mjs --golden   writes native/tests/golden/fxstem_golden.inc (FNV-1a 64 of every case's output)
//   node native/tools/fx-stem-dump.mjs --check    exits 1 if the committed fxstem_golden.inc differs
// The core calls Math.tan / Math.pow: the committed golden is made on x86-64 Linux, Node 22 (the rule of U16 / U17).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { ROOT, SR, load, stemEffects } from './fx-src.mjs';
import { lcg, f32b, fnv } from './fx-dump.mjs';
import { SIG, runCase, hex, BLK } from './fx-clk-dump.mjs';

const F = load(), E = stemEffects(), PS = E[0].ps;
const t = f => f / SR;
SIG.noise = n => { const r = lcg(104), L = new Float32Array(n), R = new Float32Array(n); for (let i = 0; i < n; i++) { L[i] = Math.fround(r() - 0.5); R[i] = Math.fround((r() - 0.5) * 0.7); } return [L, R]; };
SIG.burst = n => { const [L, R] = SIG.noise(n); for (let i = 6000; i < n - 6000; i++) L[i] = R[i] = 0; return [L, R]; };

const stem = (o = {}) => { const v = { type: 'stem', on: true }; for (const p of PS) v[p.k] = p.d; return Object.assign(v, o); };
function chainOf(objs) { const A = new Array(8).fill(null); objs.forEach((o, i) => { A[i] = o && F.normTfx(o); }); return F.tfxChain(A, SR, 120); }
const rand = seed => { const r = lcg(seed * 7919), pick = () => Math.floor(r() * 256); return stem({ grp: 1 + (seed % 8), lvl: pick(), lc: r() < 0.3 ? 0 : pick(), hc: r() < 0.3 ? 255 : pick() }); };

const CASES = [];
const add = c => CASES.push(Object.assign({ sig: 'noise', frames: 24000, clock: [], bpMode: 'none' }, c));
add({ name: 'stem_def', chain: chainOf([stem()]) });
for (const v of [0, 1, 2, 102, 203, 205, 255]) add({ name: `stem_lvl${v}`, chain: chainOf([stem({ lvl: v })]) });
for (const v of [1, 64, 128, 254, 255]) add({ name: `stem_lc${v}`, chain: chainOf([stem({ lc: v })]) });
for (const v of [0, 1, 128, 253, 254]) add({ name: `stem_hc${v}`, chain: chainOf([stem({ hc: v })]) });
add({ name: 'stem_both', chain: chainOf([stem({ lvl: 230, lc: 90, hc: 170 })]) });
for (let i = 1; i <= 16; i++) add({ name: `stem_rand${i}`, sig: i % 2 ? 'noise' : 'loop', chain: chainOf([rand(i)]) });
// PARAMETER MOVES: new chains at block numbers (the 5 ms ramps, a cut switched on, moved, switched off, and back to bit-exact), moves closer together than a ramp
const moves = [[20, {}], [40, { lvl: 0 }], [60, { lvl: 255 }], [61, { lvl: 100 }], [62, { lvl: 204 }], [80, { lc: 120 }], [81, { lc: 200 }], [100, { hc: 100 }], [101, {}], [102, { hc: 40 }], [104, { lc: 30, hc: 250 }], [130, {}], [150, { lvl: 90, lc: 255, hc: 0 }], [151, { lvl: 204 }]];
for (const n of [1, 37, 128, 480, 1024]) add({ name: `stem_moves_blk${n}`, frames: n === 1 ? 6000 : 32000, sizes: [n], chain: chainOf([stem()]), msgs: moves.map(([b, o]) => ({ b: n === 1 ? b * 30 : n >= 480 ? Math.ceil(b / 4) : n < 100 ? b * 3 : b, msg: chainOf([stem(o)]) })).filter((m, i, a) => !i || a[i - 1].b !== m.b) });
add({ name: 'stem_moves_mixed', sizes: [128, 7, 130, 1, 99, 128, 4097, 300, 2, 64], frames: 32000, chain: chainOf([stem({ lc: 100 })]), msgs: moves.map(([b, o]) => ({ b: Math.ceil(b / 5), msg: chainOf([stem(o)]) })).filter((m, i, a) => !i || a[i - 1].b !== m.b) });
// FXV (pset) and FXO (the slot's switch, a 5 ms crossfade; a switched-off STEM is not run)
{ const pv = o => ({ pset: { slot: 0, p: chainOf([stem(o)])[0].p } });
  add({ name: 'stem_pset', chain: chainOf([stem()]), q: [[1000 / SR + 1e-7, pv({ lvl: 120, lc: 80 })], [8000.3 / SR, pv({ hc: 90 })], [16000 / SR, pv({})], [20000 / SR, { pset: { slot: 5, p: [0, 0, 0] } }]] }); }
add({ name: 'stem_fxo', frames: 48000, chain: chainOf([stem({ on: false, lvl: 0, lc: 100 })]), ops: [['sw0', t(5000), 1], ['sw0', t(15000), 0], ['sw0', t(25000), -1], ['sw0', t(30000), 1], ['sw0', t(30100), 0], ['sw0', t(30200), 1]] });
add({ name: 'stem_series', frames: 32000, chain: chainOf([stem({ lc: 60, lvl: 240 }), stem({ grp: 2, hc: 120, lvl: 180 })]), ops: [['sw0', t(9000), 0], ['sw0', t(14000), -1], ['sw1', t(20000), 0]] });
add({ name: 'stem_set', chain: chainOf([stem({ lvl: 150 })]), msgs: [{ b: 40, msg: chainOf([null, stem({ lvl: 150 })]) }, { b: 80, msg: chainOf([stem({ hc: 80 }), stem({ lvl: 150 })]) }, { b: 120, msg: chainOf([stem({ hc: 80 })]) }] });
add({ name: 'stem_vsamp', chain: chainOf([stem({ lc: 110, lvl: 220 }), { type: 'vsamp', on: true }, stem({ grp: 3, hc: 150 })]) });
add({ name: 'stem_sleep', sig: 'burst', frames: 2 * SR, chain: chainOf([stem({ lvl: 255, lc: 40, hc: 200 })]) });
add({ name: 'stem_rest', chain: chainOf([stem({ lc: 100 })]), msgs: [{ b: 40, msg: { rest: true } }, { b: 140, msg: { rest: false } }] });

// ---- map() value sets (normTfx + tfxChain): every byte of the three maps, then random sets with odd values ------------------------------------
function mapSets() {
  const sets = [], r = lcg(2104);
  for (let i = 0; i < 456; i++) {
    let o;
    if (i < 256) o = { type: 'stem', on: i % 13 !== 12, grp: 1 + i % 8, lvl: i, lc: i, hc: i, link: i & 1 };
    else {
      o = { type: 'stem', on: i % 13 !== 12 }; for (const p of PS) o[p.k] = p.min + Math.floor(r() * (p.max - p.min + 1));
      if (i % 3 === 0) PS.forEach((p, j) => { const m = (i + j) % 6; if (m === 0) o[p.k] = p.max + 40; else if (m === 1) o[p.k] = String(o[p.k]); else if (m === 2) delete o[p.k]; else if (m === 3) o[p.k] = -5.7; else if (m === 4) o[p.k] = null; else o[p.k] = p.min + 0.4; });
    }
    const sr = i % 5 === 4 ? 44100 : SR, norm = F.normTfx(o), ch = F.tfxChain([norm], sr, 120)[0];
    sets.push({ obj: o, on: ch.on, key: ch.key, v: PS.map(p => norm[p.k]), sr, bpm: 120, restartN: 0, p: ch.p });
  }
  return [{ key: 'stem', id: E[0].id, sets }];
}

export function main(argv) {
  const golden = argv[0] === '--golden' || argv[0] === '--check', outDir = golden ? null : (argv[0] || '/tmp/stem/fxstem-ref');
  if (outDir) fs.mkdirSync(outDir, { recursive: true });
  const rows = [];
  for (const c of CASES) {
    const r = runCase(c), all = new Float32Array(r.n * 2); all.set(r.oL, 0); all.set(r.oR, r.n);
    rows.push(`  {"${c.name}", ${hex(fnv(new Uint8Array(f32b(all))))}, ${r.n * 2}},`);
    if (outDir) {
      const inn = new Float32Array(r.n * 2); inn.set(r.iL, 0); inn.set(r.iR, r.n);
      fs.writeFileSync(path.join(outDir, c.name + '.json'), JSON.stringify({ name: c.name, n: r.n, sizes: c.sizes || [BLK], bpMode: c.bpMode, chain: c.chain, ops: c.ops || [], msgs: c.msgs || [], q: c.q || [] }));
      fs.writeFileSync(path.join(outDir, c.name + '.in.f32'), f32b(inn)); fs.writeFileSync(path.join(outDir, c.name + '.bp.f32'), f32b(r.bpAll)); fs.writeFileSync(path.join(outDir, c.name + '.f32'), f32b(all));
    }
  }
  if (outDir) { fs.writeFileSync(path.join(outDir, 'maps.json'), JSON.stringify(mapSets())); console.log(`wrote ${CASES.length} cases to ${outDir}`); }
  const inc = ['// GENERATED by native/tools/fx-stem-dump.mjs (--golden) from the ThunderFx worklet (StemCore cut out of index.html). Do not edit: a mismatch means the port is wrong.',
    '// FNV-1a 64 over each case\'s float32 output (L then R), the real worklet run in Node 22 on x86-64 Linux.',
    'struct FxStemGolden { const char* name; unsigned long long hash; int floats; };', 'static const FxStemGolden kFxStemGolden[] = {', ...rows, '};', 'static const int kFxStemGoldenN = ' + rows.length + ';', ''].join('\n');
  const incPath = path.join(ROOT, 'native/tests/golden/fxstem_golden.inc');
  if (argv[0] === '--golden') { fs.writeFileSync(incPath, inc); console.log('wrote ' + incPath); }
  else if (argv[0] === '--check') { const cur = fs.readFileSync(incPath, 'utf8'); if (cur !== inc) { console.error('fxstem_golden.inc differs from what the JS gives now'); process.exit(1); } console.log('fxstem_golden.inc is current (' + rows.length + ' cases)'); }
}
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main(process.argv.slice(2));
