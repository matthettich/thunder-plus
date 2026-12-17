// THE REFERENCE OF THE CHIP LAYERS (exact, Node only): nkopl / nkopn2 / nkopm (Nuked OPL3 / OPN2 / OPM) and ymopl / ymopll / ymopn / ymopm (ymfm), web builds 846-851. The real ENGINE block of the web app's index.html
// (nkOsc / nkoOsc / nkmOsc / ymOsc, the register mapping and the kernel design) runs in Node's vm with the app's own WebAssembly modules attached (nuked-opl3/nuked-opl3.wasm, nuked-opn2/..., nuked-opm/..., ymfm/ymfm.wasm),
// exactly as the page attaches them (nkAttach / nkoAttach / nkmAttach / ymAttach), and renders a fixed set of patches through renderVoice(v, sr, null, hold). The native engine (core/src/engine/layer_chips.cpp) renders the SAME cases
// from the same JSON; the gate is the SHA-256 of the float32 bytes: BIT-EXACT (no tolerance), as every layer golden of this port.
// The native branch's own index.html is older than the chip layers (it has FM OPL only), so the web tree is a parameter: a checkout / export of `beta` at web build 851 or later (index.html + the four .wasm files).
//   node native/tools/engine-chip-dump.mjs --golden --web <webRoot>   writes native/tests/golden/engine_chip_cases.json (the cases) and engine_chip_golden.inc (name, sha256, length of each render; the .wasm files' sha256 in its header)
//   node native/tools/engine-chip-dump.mjs --check [--web <webRoot>]  exits 1 if the web tree's render of a case is not the committed hash (the web tree defaults to this repo's root when it has the chip modules)
//   node native/tools/engine-chip-dump.mjs --ref <outDir> [--web <webRoot>] [--samples]   <outDir>/ref.json (name, sha256, len) and, with --samples, <outDir>/<name>.f32 (to find the first differing sample)
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '../..');
const golden = path.join(ROOT, 'native/tests/golden');
const MODS = { nk: 'nuked-opl3/nuked-opl3.wasm', nko: 'nuked-opn2/nuked-opn2.wasm', nkm: 'nuked-opm/nuked-opm.wasm', ym: 'ymfm/ymfm.wasm' };
const sha = a => crypto.createHash('sha256').update(Buffer.from(a.buffer, a.byteOffset, a.byteLength)).digest('hex');
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

export function hasWeb(root) { return fs.existsSync(path.join(root, 'index.html')) && Object.values(MODS).every(f => fs.existsSync(path.join(root, f))) && /function ymOsc\(/.test(fs.readFileSync(path.join(root, 'index.html'), 'utf8')); }
// the ENGINE block as a standalone script (as engine-dump.mjs's engineOf), plus the chip modules attached the way the page does it
function engineOf(root) {
  const html = fs.readFileSync(path.join(root, 'index.html'), 'utf8').replace(/\r\n/g, '\n');
  const A = html.indexOf('/* ===ENGINE START=== */'), B = html.indexOf('/* ===ENGINE END=== */');
  if (A < 0 || B < 0) throw new Error('engine markers not found');
  const ctx = vm.createContext({ console: { log() {}, warn() {}, error() {} }, Math, Float32Array, Float64Array, Int16Array, Int32Array, Uint8Array, Uint32Array, Array, Object, JSON, Map, Set, WeakMap, Number, String, Boolean, Error, Promise, setTimeout, clearTimeout, performance, WebAssembly, RegExp, Date, Symbol, isFinite, isNaN, parseInt, parseFloat });
  ctx.globalThis = ctx; ctx.self = ctx;
  const mod = f => new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(root, f))), {});
  ctx.__mods = { nk: mod(MODS.nk), nko: mod(MODS.nko), nkm: mod(MODS.nkm), ym: mod(MODS.ym) };
  vm.runInContext(html.slice(A, B) + '\n;nkAttach(__mods.nk); nkoAttach(__mods.nko); nkmAttach(__mods.nkm); ymAttach(__mods.ym);' +
    'globalThis.__E = {renderVoice, mkVoice, freshLayer, setBpm: b => { globalThis.S = { bpm: b }; }, oplPatch, nkoPatch, nkmPatch, ymoPatch, ymnPatch, ymmPatch, ymlPatch, OPL_PRESETS, OPN_PRESETS, OPM_PRESETS, YMO_PRESETS, YMN_PRESETS, YMM_PRESETS};', ctx, { filename: 'index.html(engine)' });
  return ctx.__E;
}
function slim(v, D) {
  const out = { v: {}, L: [], fx: [] };
  for (const k of Object.keys(v)) if (k !== 'layers' && k !== 'fx' && k !== 'name' && !same(v[k], D.voice[k])) out.v[k] = v[k];
  for (const l of v.layers) if (l.on && l.level > 0) { const o = {}; for (const k of Object.keys(l)) if (k === 'seed' || k === 'on' || !same(l[k], D.layer[k])) o[k] = l[k]; out.L.push(o); }
  return out;
}
function defaultsOf(E) { const v = E.mkVoice('x', [], {}), l = E.freshLayer(); delete v.layers; return { voice: JSON.parse(JSON.stringify(v)), layer: JSON.parse(JSON.stringify(l)) }; }
function build(E, s, name) { const layers = s.L.map(l => ({ ...l })); const v = E.mkVoice(name, layers, JSON.parse(JSON.stringify(s.v))); v.fx = []; return v; }

// ---- the cases: 2-3 patches per chip type and DAC mode (presets are the web app's own; the random ones from a fixed seed), 4-op OPL3, every DAC mode, the OPLL ROM instruments, OPZ waves, key-off, pitch glide, 44.1 / 96 / 32 kHz
const lcg = seed => { let s = seed >>> 0; return () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 4294967296; }; };
function directCases(E) {
  const D = defaultsOf(E), cases = [];
  const base = (over = {}) => ({ on: true, a: 0, b: 0, level: 0.9, seed: 987654321, atk: 0.5, dec: 400, sus: 1, rel: 150, mode: 'ADSR', ...over });
  const add = (name, layers, o = {}, sr = 48000, hold = 0.3) => { const v = E.mkVoice(name, layers, { len: 0.6, gate: 300, ...o }); v.fx = []; cases.push({ name, sr, hold, bpm: 120, ...slim(v, D) }); };
  const fromPreset = (patchFn, p, type, extra = {}) => { const [, patch, lf, drum] = p; const o = patchFn(patch); const L = base({ ...o, ...lf, ...extra }); if (type) L.type = type; if (drum) { L.mode = 'AHD'; L.sus = 0.6; } return L; };
  const nm = s => s.toLowerCase().replace(/[^a-z0-9]+/g, '_');
  // -- nkopl (Nuked OPL3): presets in the YAC512 DAC and clean, 4-op connections, deep tremolo / vibrato, waves
  for (const [i, dac] of [[0, 0], [2, 1], [5, 0], [4, 1], [6, 0]]) { const p = E.OPL_PRESETS[i]; add('nkopl_' + nm(p[0]) + '_dac' + dac, [fromPreset(E.oplPatch, p, 'nkopl', { oDac: dac })], { len: p[3] ? 0.5 : 0.7, gate: 250 }); }
  for (const m of [3, 4, 5]) add('nkopl_4op_mode' + m, [base({ type: 'nkopl', a: m / 5, b: 0.6, oDac: m & 1, o1W: m, o2W: 7 - m, o3W: m + 1, o4M: 3, o3L: 12, o2L: 6, vb: 1, oAmD: 1, oVbD: m & 1, o1T: 1, o4V: 1 })], { len: 0.6, gate: 300 });
  add('nkopl_sr44100', [fromPreset(E.oplPatch, E.OPL_PRESETS[1], 'nkopl')], { len: 0.5 }, 44100);
  add('nkopl_sr96000_glide', [fromPreset(E.oplPatch, E.OPL_PRESETS[3], 'nkopl', { pAmt: 14, pDec: 120, tune: 7 })], { len: 0.5 }, 96000);
  add('nkopl_hi_lo_stack', [fromPreset(E.oplPatch, E.OPL_PRESETS[0], 'nkopl', { tune: 38 }), fromPreset(E.oplPatch, E.OPL_PRESETS[2], 'nkopl', { tune: -40, oDac: 1 })], { len: 0.5 });
  // -- nkopn2 (Nuked OPN2): the three DACs (YM2612 / YM3438 / clean), algorithms, LFO, SSG-EG
  for (const [i, dac] of [[0, 0], [2, 1], [4, 2], [5, 0], [3, 2]]) { const p = E.OPN_PRESETS[i]; add('nkopn2_' + nm(p[0]) + '_dac' + dac, [fromPreset(E.nkoPatch, p, null, { nDac: dac })], { len: p[3] ? 0.5 : 0.7, gate: 250 }); }
  for (const alg of [0, 3, 5, 7]) add('nkopn2_alg' + alg, [fromPreset(E.nkoPatch, E.OPN_PRESETS[2], null, { a: alg / 7, b: 0.5, nDac: alg % 3, n2G: alg === 3 ? 4 : 0, n4G: alg === 5 ? 1 : 0 })], { len: 0.5, gate: 250 });
  add('nkopn2_lfo_sr44100', [fromPreset(E.nkoPatch, E.OPN_PRESETS[4], null, { nLfo: 6, nAms: 2, nFms: 5, n1T: 1 })], { len: 0.6 }, 44100);
  add('nkopn2_glide_sr96000', [fromPreset(E.nkoPatch, E.OPN_PRESETS[1], null, { pAmt: -10, pDec: 90, tune: -5 })], { len: 0.5 }, 96000);
  // -- nkopm (Nuked OPM, YM2151 and YM2164 / OPP), both DACs, noise, LFO
  for (const [i, chip, dac] of [[0, 0, 0], [2, 1, 1], [4, 0, 1], [3, 1, 0]]) { const p = E.OPM_PRESETS[i]; add('nkopm_' + nm(p[0]) + '_chp' + chip + '_dac' + dac, [fromPreset(E.nkmPatch, p, null, { mChp: chip, mDac: dac })], { len: 0.6, gate: 250 }); }
  for (const i of [5, 6, 7]) { const p = E.OPM_PRESETS[i]; add('nkopm_' + nm(p[0]), [fromPreset(E.nkmPatch, p, null, { mChp: i & 1, mDac: (i >> 1) & 1 })], { len: 0.4 }); }
  add('nkopm_sr44100_lfo', [fromPreset(E.nkmPatch, E.OPM_PRESETS[2], null, { mLfr: 0xB0, mLfw: 3, mPmd: 60, mAmd: 40, mPms: 5, mAms: 2, m1T: 1 })], { len: 0.6 }, 44100);
  // -- ymopl: OPL, OPL2, OPL3 (chip yoC), both DACs; 4-op on OPL3 and its fallback to 2-op on OPL / OPL2; the eight waves
  for (const [i, c, dac] of [[0, 1, 0], [2, 0, 1], [3, 1, 1], [4, 2, 0], [1, 2, 1]]) { const p = E.YMO_PRESETS[i]; add('ymopl_' + nm(p[0]) + '_chip' + c + '_dac' + dac, [fromPreset(E.oplPatch, p, 'ymopl', { yoC: c, oDac: dac })], { len: 0.6, gate: 250 }); }
  for (const [m, c] of [[2, 2], [4, 2], [5, 2], [3, 0], [2, 1]]) add('ymopl_4op_mode' + m + '_chip' + c, [base({ type: 'ymopl', yoC: c, a: m / 5, b: 0.4, oDac: c & 1, o1W: 5, o2W: 1, o3W: 6, o4W: 7, o3L: 10, o4M: 2, oAmD: 1, oVbD: 1, o2V: 1, o3T: 1 })], { len: 0.6, gate: 300 });
  for (const c of [0, 1, 2]) add('ymopl_waves_chip' + c, [base({ type: 'ymopl', yoC: c, a: 0, b: 0.2, o1W: 1 + c * 2, o2W: 3 + c * 2, o2L: 4 })], { len: 0.4, gate: 200 });
  add('ymopl_glide_sr32000', [fromPreset(E.oplPatch, E.YMO_PRESETS[0], 'ymopl', { yoC: 1, pAmt: 9, pDec: 80 })], { len: 0.5 }, 32000);
  // -- ymopll (OPLL, YM2413): ROM instruments 1..15 (a = i / 15) and the custom instrument 0 with the FM OPL operator fields
  for (const i of [1, 3, 8, 12, 15]) add('ymopll_rom' + i, [base({ type: 'ymopll', a: i / 15, b: 0, tune: i === 14 ? -12 : 0 })], { len: 0.6, gate: 300 });
  add('ymopll_custom0', [base({ type: 'ymopll', a: 0, b: 0.5, o1M: 4, o1L: 14, o1W: 1, o1A: 13, o1D: 6, o1S: 5, o1R: 7, o1E: 1, o1V: 1, o2M: 1, o2L: 8, o2W: 0, o2A: 14, o2D: 4, o2S: 3, o2R: 5, o2E: 1, o2T: 1 })], { len: 0.6, gate: 300 });
  add('ymopll_rom4_glide_sr44100', [base({ type: 'ymopll', a: 4 / 15, pAmt: 12, pDec: 100 })], { len: 0.5 }, 44100);
  // -- ymopn: OPN, OPNA, OPNB, OPN2, OPN2C (chip ynC), the DAC (ynD) where the chip has one, LFO where it has one
  for (const [i, c, dac] of [[0, 0, 0], [1, 1, 0], [3, 2, 1], [4, 3, 0], [2, 4, 1]]) { const p = E.YMN_PRESETS[i]; add('ymopn_' + nm(p[0]) + '_chip' + c + '_dac' + dac, [fromPreset(E.nkoPatch, p, 'ymopn', { ynC: c, ynD: dac })], { len: 0.6, gate: 250 }); }
  for (const c of [0, 1, 2, 3, 4]) add('ymopn_alg5_chip' + c, [fromPreset(E.nkoPatch, E.YMN_PRESETS[1], 'ymopn', { ynC: c, a: 5 / 7, b: 0.3, nLfo: 4, nFms: 3, n3G: c === 1 ? 2 : 0 })], { len: 0.5, gate: 250 });
  add('ymopn_glide_sr96000', [fromPreset(E.nkoPatch, E.YMN_PRESETS[3], 'ymopn', { ynC: 1, pAmt: -8, pDec: 70 })], { len: 0.5 }, 96000);
  // -- ymopm: OPM (YM2151) and OPZ (YM2414, one wave per operator), both DACs
  for (const [i, c, dac] of [[0, 0, 0], [1, 0, 1], [3, 1, 0], [4, 1, 1], [2, 1, 0]]) { const p = E.YMM_PRESETS[i]; const L = fromPreset(E.nkmPatch, p, 'ymopm', { ymC: c, mDac: dac }); (p[1].w || [0, 0, 0, 0]).forEach((w, k) => { L['m' + (k + 1) + 'W'] = w; }); add('ymopm_' + nm(p[0]) + '_chip' + c + '_dac' + dac, [L], { len: 0.6, gate: 250 }); }
  for (const w of [1, 3, 5, 7]) add('ymopz_wave' + w, [base({ type: 'ymopm', ymC: 1, a: 4 / 7, b: 0.4, m1W: w, m2W: (w + 2) & 7, m3W: w, m4W: 0 })], { len: 0.5, gate: 250 });
  add('ymopm_lfo_noise_sr44100', [base({ type: 'ymopm', ymC: 0, a: 1, b: 0.1, mNoi: 1, mNfq: 12, mLfr: 0xB8, mPmd: 40, mPms: 4, m4L: 0, m4A: 31, m4R: 20 })], { len: 0.5 }, 44100);
  // -- fixed-seed random patches for each type (every register range), mixed sample rates and gates
  const r = lcg(851), ri = (lo, hi) => lo + Math.floor(r() * (hi - lo + 1)), ur = (lo, hi) => lo + r() * (hi - lo), pk = a => a[Math.floor(r() * a.length)];
  const common = () => base({ level: ur(0.5, 1), tune: ri(-20, 28), pAmt: r() < 0.3 ? ri(-10, 10) : 0, pDec: 60, dec: ur(100, 500), rel: ur(20, 300), mode: r() < 0.8 ? 'ADSR' : 'AHD' });
  const sr = i => [48000, 44100, 96000, 32000, 48000, 22050][i % 6];
  const opl = (L, ops) => { L.oAmD = ri(0, 1); L.oVbD = ri(0, 1); for (let k = 1; k <= ops; k++) Object.assign(L, { ['o' + k + 'M']: ri(0, 15), ['o' + k + 'W']: ri(0, 7), ['o' + k + 'L']: ri(0, 63), ['o' + k + 'K']: ri(0, 3), ['o' + k + 'A']: ri(0, 15), ['o' + k + 'D']: ri(0, 15), ['o' + k + 'S']: ri(0, 15), ['o' + k + 'R']: ri(0, 15), ['o' + k + 'E']: ri(0, 1), ['o' + k + 'Q']: ri(0, 1), ['o' + k + 'T']: ri(0, 1), ['o' + k + 'V']: ri(0, 1) }); return L; };
  const opn = L => { Object.assign(L, { nLfo: ri(0, 8), nAms: ri(0, 3), nFms: ri(0, 7) }); for (let k = 1; k <= 4; k++) Object.assign(L, { ['n' + k + 'M']: ri(0, 15), ['n' + k + 'D']: ri(-3, 3), ['n' + k + 'L']: ri(0, 90), ['n' + k + 'K']: ri(0, 3), ['n' + k + 'A']: ri(8, 31), ['n' + k + 'R']: ri(0, 31), ['n' + k + 'S']: ri(0, 31), ['n' + k + 'E']: ri(0, 15), ['n' + k + 'Q']: ri(0, 15), ['n' + k + 'T']: ri(0, 1), ['n' + k + 'G']: r() < 0.25 ? ri(1, 8) : 0 }); return L; };
  const opm = L => { Object.assign(L, { mLfr: ri(0, 255), mLfw: ri(0, 3), mPmd: ri(0, 127), mAmd: ri(0, 127), mPms: ri(0, 7), mAms: ri(0, 3), mNoi: r() < 0.2 ? 1 : 0, mNfq: ri(0, 31) }); for (let k = 1; k <= 4; k++) Object.assign(L, { ['m' + k + 'M']: ri(0, 15), ['m' + k + 'D']: ri(-3, 3), ['m' + k + 'E']: ri(0, 3), ['m' + k + 'L']: ri(0, 90), ['m' + k + 'K']: ri(0, 3), ['m' + k + 'A']: ri(8, 31), ['m' + k + 'R']: ri(0, 31), ['m' + k + 'S']: ri(0, 31), ['m' + k + 'Y']: ri(0, 15), ['m' + k + 'Q']: ri(0, 15), ['m' + k + 'T']: ri(0, 1), ['m' + k + 'W']: ri(0, 7) }); return L; };
  for (let i = 0; i < 6; i++) { const m = ri(0, 5); add('rnd_nkopl' + i, [opl({ ...common(), type: 'nkopl', a: m / 5, b: ri(0, 7) / 7, oDac: ri(0, 1) }, m < 2 ? 2 : 4)], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4)); }
  for (let i = 0; i < 6; i++) add('rnd_nkopn2_' + i, [opn({ ...common(), type: 'nkopn2', a: ri(0, 7) / 7, b: ri(0, 7) / 7, nDac: ri(0, 2) })], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4));
  for (let i = 0; i < 6; i++) add('rnd_nkopm_' + i, [opm({ ...common(), type: 'nkopm', a: ri(0, 7) / 7, b: ri(0, 7) / 7, mChp: ri(0, 1), mDac: ri(0, 1) })], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4));
  for (let i = 0; i < 9; i++) { const c = i % 3, m = ri(0, 5); add('rnd_ymopl_' + i, [opl({ ...common(), type: 'ymopl', yoC: c, a: m / 5, b: ri(0, 7) / 7, oDac: ri(0, 1) }, m < 2 ? 2 : 4)], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4)); }
  for (let i = 0; i < 4; i++) add('rnd_ymopll_' + i, [opl({ ...common(), type: 'ymopll', a: i < 2 ? 0 : ri(1, 15) / 15, b: ri(0, 7) / 7 }, 2)], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4));
  for (let i = 0; i < 10; i++) add('rnd_ymopn_' + i, [opn({ ...common(), type: 'ymopn', ynC: i % 5, ynD: ri(0, 1), a: ri(0, 7) / 7, b: ri(0, 7) / 7 })], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4));
  for (let i = 0; i < 8; i++) add('rnd_ymopm_' + i, [opm({ ...common(), type: 'ymopm', ymC: i % 2, mDac: ri(0, 1), a: ri(0, 7) / 7, b: ri(0, 7) / 7 })], { len: ur(0.3, 0.7), gate: ur(100, 400) }, sr(i), ur(0.1, 0.4));
  return cases;
}
function renderCase(E, c) { const v = build(E, c, c.name); E.setBpm(c.bpm); try { return E.renderVoice(v, c.sr, null, c.hold); } finally { E.setBpm(120); } }
const incOf = (rows, mods) => ['// GENERATED by native/tools/engine-chip-dump.mjs --golden from the real ENGINE block of the web app (index.html, web build 851+) with its chip modules attached (' + mods + '):',
  '// sha256 of the float32 bytes of renderVoice(v, sr, null, hold) and its length in samples, Node 22 on x86-64 Linux. The native render must give the SAME hash (bit-exact, no tolerance).',
  '// Do not edit: a mismatch means the port is wrong (or the web chip code changed on purpose: regenerate with --golden --web <webRoot> and say so).',
  'struct EngineChipGolden { const char* name; const char* sha256; long len; };', 'static const EngineChipGolden kEngineChipGolden[] = {', ...rows.map(r => `  {${JSON.stringify(r.name)}, ${JSON.stringify(r.sha256)}, ${r.len}},`), '};',
  'static const int kEngineChipGoldenN = ' + rows.length + ';', ''].join('\n');

function main(argv) {
  const wi = argv.indexOf('--web'); let web = wi >= 0 ? path.resolve(argv[wi + 1]) : ROOT;
  const gen = argv.includes('--golden'), check = argv.includes('--check'), ri = argv.indexOf('--ref'), withSamples = argv.includes('--samples');
  if (!hasWeb(web)) { console.error('engine-chip-dump: ' + web + ' is not a web tree with the chip layers (index.html with ymOsc, and ' + Object.values(MODS).join(', ') + ')'); process.exit(check && wi < 0 ? 0 : 2); }
  const E = engineOf(web), cases = directCases(E);
  const rows = cases.map(c => { const r = renderCase(E, c); return { name: c.name, sha256: sha(r), len: r.length, r }; });
  const mods = Object.values(MODS).map(f => f.split('/')[1] + ' ' + crypto.createHash('sha256').update(fs.readFileSync(path.join(web, f))).digest('hex').slice(0, 16)).join(', ');
  const casesPath = path.join(golden, 'engine_chip_cases.json'), incPath = path.join(golden, 'engine_chip_golden.inc');
  const casesText = JSON.stringify({ _about: 'GENERATED by native/tools/engine-chip-dump.mjs --golden: the chip layer cases (nkopl nkopn2 nkopm ymopl ymopll ymopn ymopm). Only what differs from mkVoice / freshLayer defaults.', cases: cases.map(c => ({ name: c.name, sr: c.sr, hold: c.hold, bpm: c.bpm, v: c.v, L: c.L, fx: c.fx })) }) + '\n';
  if (gen) { fs.writeFileSync(casesPath, casesText); fs.writeFileSync(incPath, incOf(rows, mods)); console.log('wrote ' + rows.length + ' cases'); return; }
  if (check) {
    let bad = 0; const cur = incOf(rows, mods);
    if (fs.readFileSync(casesPath, 'utf8') !== casesText) { bad++; console.error('engine_chip_cases.json differs from what the tool makes now'); }
    const old = fs.readFileSync(incPath, 'utf8').split('\n').filter(l => l.startsWith('  {')), now = cur.split('\n').filter(l => l.startsWith('  {'));
    if (old.length !== now.length || old.some((l, i) => l !== now[i])) { bad++; console.error('engine_chip_golden.inc differs from the JS render now'); }
    if (bad) process.exit(1); console.log('engine chip golden is current (' + rows.length + ' cases)'); return; }
  if (ri >= 0) { const out = path.resolve(argv[ri + 1]); fs.mkdirSync(out, { recursive: true }); if (withSamples) for (const x of rows) fs.writeFileSync(path.join(out, x.name + '.f32'), Buffer.from(x.r.buffer, x.r.byteOffset, x.r.byteLength));
    fs.writeFileSync(path.join(out, 'ref.json'), JSON.stringify(rows.map(({ name, sha256, len }) => ({ name, sha256, len })))); console.log('wrote ' + rows.length + ' cases to ' + out); return; }
  console.error('usage: engine-chip-dump.mjs --golden --web <webRoot> | --check [--web <webRoot>] | --ref <outDir> [--web <webRoot>] [--samples]'); process.exit(2);
}
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main(process.argv.slice(2));
