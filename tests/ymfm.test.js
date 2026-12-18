// ymfm (BSD-3-Clause, Aaron Giles): the layer types "ymopl", "ymopll", "ymopn", "ymopm" (index.html: ymOsc, ymoRegs, ymlRegs, ymnRegs, ymmRegs) driving ymfm as ONE
// WebAssembly module (ymfm/ymfm.wasm, built from dsp/ymfm/): OPL, OPL2, OPL3, OPLL, OPN, OPNA, OPNB, OPN2, YM3438, OPM, OPZ. Loaded the way tests/nuked-opm-opnb.test.js loads
// OPM (Nuked); the module is read and attached here (ymAttach), as the page and the render Worker do. Writes no files and calls no git.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const G = require('../tools/engine-golden');
const E = G.engine();
const ROOT = path.resolve(__dirname, '..');
const SR = 48000;
const load = f => new WebAssembly.Module(fs.readFileSync(path.join(ROOT, f)));
const mod = load('ymfm/ymfm.wasm');
const inst = new WebAssembly.Instance(mod, {});
const plain = x => JSON.parse(JSON.stringify(x));
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');
E.ymAttach(inst);

const CHIPS = [   // [wasm id, layer type, chip field, value, name, expected rate]
  [0, 'ymopl', 'yoC', 0, 'OPL (YM3526)', 3579545 / 72], [1, 'ymopl', 'yoC', 1, 'OPL2 (YM3812)', 3579545 / 72], [2, 'ymopl', 'yoC', 2, 'OPL3 (YMF262)', 14318181 / 288],
  [3, 'ymopll', null, 0, 'OPLL (YM2413)', 3579545 / 72],
  [4, 'ymopn', 'ynC', 0, 'OPN (YM2203)', 3579545 / 72], [5, 'ymopn', 'ynC', 1, 'OPNA (YM2608)', 7987200 / 144], [6, 'ymopn', 'ynC', 2, 'OPNB (YM2610)', 8000000 / 144],
  [7, 'ymopn', 'ynC', 3, 'OPN2 (YM2612)', 7670454 / 144], [8, 'ymopn', 'ynC', 4, 'YM3438', 7670454 / 144],
  [9, 'ymopm', 'ymC', 0, 'OPM (YM2151)', 3579545 / 64], [10, 'ymopm', 'ymC', 1, 'OPZ (YM2414)', 3579545 / 64]];
const layerOf = ([, type, f, v], extra) => { const L = Object.assign({ type, a: 0, b: 0, on: true }, extra || {}); E.ymEnsure(L); if (f) L[f] = v; return L; };
function render(L, secs, o = {}) {
  const f = o.f || 220, sr = o.sr || SR, out = new Float32Array(Math.round(secs * sr));
  const w = E.ymOsc(L, sr, L.a, L.b, o.gate == null ? Infinity : o.gate);
  for (let i = 0; i < out.length; i++) { if ((i & 15) === 0) w.blk(i / sr, 1, (o.fAt ? o.fAt(i / sr) : f) / sr); out[i] = w.s(); }
  return out;
}
const rms = (a, i0, i1) => { let s = 0; for (let i = i0; i < i1; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, i1 - i0)); };
const win = (a, t0, t1, sr = SR) => rms(a, Math.round(t0 * sr), Math.round(t1 * sr));
const peak = a => { let m = 0; for (const x of a) m = Math.max(m, Math.abs(x)); return m; };
const finite = a => { for (const x of a) if (!Number.isFinite(x)) return false; return true; };
// pitch by autocorrelation near an expected period (for rich waveforms), parabolic refinement
const acf = (s, i0, i1, f0, sr = SR) => { let best = -2, bl = 0; const lo = Math.floor(sr / f0 * 0.9), hi = Math.ceil(sr / f0 * 1.1), c = [];
  for (let lag = lo; lag <= hi; lag++) { let x = 0, a = 0, b = 0; for (let i = i0; i < i1; i++) { x += s[i] * s[i + lag]; a += s[i] * s[i]; b += s[i + lag] * s[i + lag]; } c[lag] = x / Math.sqrt(a * b + 1e-30); if (c[lag] > best) { best = c[lag]; bl = lag; } }
  const y0 = c[bl - 1], y1 = c[bl], y2 = c[bl + 1]; return sr / (bl + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2)); };
const zc = (s, i0, i1, sr = SR) => { let n = 0, first = -1, last = -1; for (let i = i0 + 1; i < i1; i++) if (s[i - 1] <= 0 && s[i] > 0) { n++; if (first < 0) first = i; last = i; } return (n - 1) * sr / (last - first); };
// a patch with ONE audible sine carrier per family (everything else muted): for pitch and level tests
const sineLayer = c => {
  const L = layerOf(c);
  if (c[1] === 'ymopl') Object.assign(L, { a: 1 / 5, o1L: 63, o1E: 1, o2L: 0, o2A: 15, o2D: 0, o2S: 0, o2E: 1, o2M: 1, o2W: 0, o1W: 0, o1M: 1 });
  else if (c[1] === 'ymopll') Object.assign(L, { a: 0, b: 0, o1L: 63, o1W: 0, o2W: 0 });
  else if (c[1] === 'ymopn') { Object.assign(L, { a: 1, b: 0, n4L: 0, n4M: 1, n4A: 31, n4R: 0, n4S: 0, n4E: 0, n4Q: 7 }); for (let k = 1; k <= 3; k++) L['n' + k + 'L'] = 127; }
  else { Object.assign(L, { a: 1, b: 0, m4L: 0, m4M: 1, m4A: 31, m4R: 0, m4S: 0, m4Y: 0, m4Q: 7 }); for (let k = 1; k <= 3; k++) L['m' + k + 'L'] = 127; }
  return L;
};
const rawChip = (id, regs, n) => { inst.exports.nk_init(id); for (const [r, v] of regs) inst.exports.nk_write(r, v); inst.exports.nk_chip(n); return new Int16Array(inst.exports.memory.buffer, inst.exports.nk_chip_out(), n * 2).slice(); };

test('the module is its own file: no imports, only the nk_* calls and its memory; small', () => {
  assert.deepEqual(WebAssembly.Module.imports(mod), []);
  assert.deepEqual(WebAssembly.Module.exports(mod).map(e => e.name).sort(), ['memory', 'nk_chip', 'nk_chip_out', 'nk_clock', 'nk_dac', 'nk_dacq', 'nk_flush', 'nk_init', 'nk_kernel', 'nk_out', 'nk_rate', 'nk_ref', 'nk_render', 'nk_rs_block', 'nk_rs_in', 'nk_step', 'nk_write']);
  assert.ok(fs.statSync(path.join(ROOT, 'ymfm/ymfm.wasm')).size < 256 * 1024);
});

test('ymfm is vendored unchanged (BSD-3-Clause, with its licence); one module, built by its own script, nothing else builds it', () => {
  const h = f => crypto.createHash('sha256').update(fs.readFileSync(path.join(ROOT, 'dsp/ymfm', f))).digest('hex');
  // sha256 of ymfm as cloned (aaronsgiles/ymfm 7c14828549bc, "master" on 17 Dec 2026): update these when the library is re-vendored
  const H = {
    'LICENSE': '2d2e9213c170a9866c616fa85b6da993a6724e10befc61f468ed9bfb84c4691c',
    'src/ymfm.h': 'f5ab6fed63c8669abab8403e0e93132e1dad0ae4d8e4954e7836ab9e5b228405',
    'src/ymfm_fm.h': '351b4cd0e9afc10d1a1b1285ad2dbfc56fd757dfe987f1a15e864bd611da1fe4',
    'src/ymfm_fm.ipp': 'a0b2af154f0e7b2521fc4306f79caf96e97c42078b2859c7019c0e81b972dde7',
    'src/ymfm_opl.cpp': '5385496aa4a12b7ffc422b367fcb62823cfcc406ffffbcf4b23888201d4c1adb',
    'src/ymfm_opl.h': '4a3f9e49c333fd1eb2773e785fb425d7fc5023b3e880ca26224128a5817e0440',
    'src/ymfm_opm.cpp': 'c0ca57d42bdd5b4761b2dc9827d23cf53b9440a0d4e426ae3564d648a204a2ee',
    'src/ymfm_opm.h': 'cab750257fe757cdab52fcf01917777c2b926ffa4c0aa2c8c9c714784e9aee7b',
    'src/ymfm_opn.cpp': '5dc345397c00c86e8313ba682e502f6fa8a0bf9998b11d406659481087d233ec',
    'src/ymfm_opn.h': '1950990c3ea0c6d492a20f66a683a372a7367ef39f7830aa65b20a20d1bcbef5',
    'src/ymfm_opz.cpp': '62f004468a089e55b5fba99245b18eb2e6de242e1fc788d9f81317f57c49d839',
    'src/ymfm_opz.h': '448eaebae814c8c398d708903ca1981a2724dbdbb0a51de949bb0b8a3832d9e6',
    'src/ymfm_opq.cpp': '3c02b56e89fd8f07df0460b0795809cc1cd9d69a748bbc4f27861a9c1df39fde',
    'src/ymfm_opq.h': 'd2502d688f98004172b2b74065bd3a6a88dd517341ef14e90e2d8f936b02260b',
    'src/ymfm_opx.h': '8264cafdb86e2e635e99bdc7cca712e5354a93008f50ce63c013a9cf822fe02b',
    'src/ymfm_ssg.cpp': '73a3028a77f13f3769b7705079659eb8325431a67b8164ded25e12f324f42bfd',
    'src/ymfm_ssg.h': '27966b0887fe98f2d06a96be2776c911107e2f2a13a64f9a349e1ffc19cf7584',
    'src/ymfm_adpcm.cpp': 'd2767f26790d4ff68b6ef3c472d21de4838effbbe7cad4dc36f0b374c2b6359a',
    'src/ymfm_adpcm.h': 'b691d6bfd5d627561e5a8ee44dbf6a4a02cce37b43b8d7248228e6438e0a7811',
    'src/ymfm_misc.cpp': 'a2113ec915bf55e23169d9524d9db93d6589f9b2aa000daeb495ff839b6282d9',
    'src/ymfm_misc.h': '90739bd270a7b8b035275689e0f61ad4f8e0b9bcfd3f203816f97d54fe539b9d',
    'src/ymfm_pcm.cpp': '336cd0c227fe4f3ec7c8afe21e41323cca7e5913c2c284e4a01e4244f068c082',
    'src/ymfm_pcm.h': 'd738b45f9406da413d29334ec062f217c42811af68ffa599ae4a2dc839cc2200',
  };
  for (const f in H) assert.equal(h(f), H[f], f);
  assert.match(read('dsp/ymfm/LICENSE'), /BSD 3-Clause License/); assert.match(read('dsp/ymfm/LICENSE'), /Aaron Giles/);
  const b = read('dsp/ymfm/build.sh'); assert.match(b, /ymfm\.wasm/); assert.match(b, /-nostdlib/); assert.match(b, /-fno-exceptions -fno-rtti/);
  for (const f of ['dsp/build.sh', 'lxr/build.sh', 'dsp/tfx/build.sh', 'dsp/nuked-opl3/build.sh', 'dsp/nuked-opn2/build.sh', 'dsp/nuked-opm/build.sh']) assert.doesNotMatch(read(f), /ymfm/i, f);
  assert.doesNotMatch(b, /nuked|\bopl3\.c\b|\bym3438\.c\b|\bopm\.c\b/i, 'the Nuked modules are separate');
  // the wrapper reaches the chips only through ymfm's own headers: no vendored file includes it
  assert.match(read('dsp/ymfm/ymfm_wasm.cpp'), /#include "ymfm_opl\.h"/);
});

test('every chip reports its own rate (clock / divider as ymfm gives it) and renders raw frames', () => {
  for (const c of CHIPS) {
    inst.exports.nk_init(c[0]);
    const r = inst.exports.nk_rate();
    assert.ok(Math.abs(r - c[5]) < 1.5, c[4] + ': ' + r + ' vs ' + c[5]);
    assert.ok(Math.abs(E.YM_RATES[c[0]] - r) < 1.5, 'the JS table: ' + c[4]);
  }
  assert.ok(Math.abs(inst.exports.nk_rate() - 55930.4) < 1, 'ends on OPZ at 3579545 / 64');
});

test('every chip renders non-silent with a default patch, finite, deterministic; level within the range of the Nuked layers', () => {
  for (const c of CHIPS) {
    const L = layerOf(c), a = render(L, 0.6), b = render(L, 0.6);
    assert.ok(finite(a), c[4]); assert.ok(win(a, 0.05, 0.5) > 0.03, c[4] + ' rms ' + win(a, 0.05, 0.5));
    assert.deepEqual(Array.from(a.subarray(0, 3000)), Array.from(b.subarray(0, 3000)), c[4] + ' deterministic');
    const p = peak(a);
    if (c[1] !== 'ymopll') assert.ok(p > 0.25 && p < 1.4, c[4] + ' peak ' + p.toFixed(3));
    else assert.ok(p > 0.1 && p < 1.4, c[4] + ' peak ' + p.toFixed(3));
    console.log(`# ${c[4]}: default patch peak ${p.toFixed(3)}, rms ${win(a, 0.05, 0.5).toFixed(3)}`);
  }
});

test('key-off at the pad\'s Gate releases the note on every chip; a one-shot (no gate) never releases', () => {
  for (const c of CHIPS) {
    const L = sineLayer(c);
    if (c[1] === 'ymopl') Object.assign(L, { o2R: 8 }); else if (c[1] === 'ymopll') Object.assign(L, { o2R: 8, o2E: 1, o2D: 0, o2S: 0, o2A: 15 });
    else if (c[1] === 'ymopn') Object.assign(L, { n4Q: 9 }); else Object.assign(L, { m4Q: 9 });
    const held = render(L, 1.2), rel = render(L, 1.2, { gate: 0.5 });
    assert.ok(win(held, 0.9, 1.1) > 0.05 && win(rel, 0.4, 0.5) > 0.05, c[4] + ' sustained before the gate: ' + win(rel, 0.4, 0.5));
    assert.ok(win(rel, 1.0, 1.2) < 0.05 * win(rel, 0.4, 0.5), c[4] + ' silent after the release: ' + win(rel, 1.0, 1.2) + ' vs ' + win(rel, 0.4, 0.5));
    assert.ok(win(held, 1.0, 1.2) > 0.8 * win(held, 0.4, 0.5), c[4] + ': no gate, no release');
  }
});

test('pitch: every chip lands within 1.5 cents of the note at 110, 440 and 1760 Hz, and at three sample rates', () => {
  for (const c of CHIPS) {
    const L = sineLayer(c);
    for (const f of [110, 440, 1760]) {
      const a = render(L, 0.5, { f }), got = zc(a, 4800, a.length), cents = Math.abs(1200 * Math.log2(got / f));
      assert.ok(cents < 1.5, `${c[4]} ${f} Hz: ${got.toFixed(2)} Hz, ${cents.toFixed(2)} cents`);
    }
    for (const sr of [44100, 96000]) { const a = render(L, 0.5, { f: 440, sr }), got = zc(a, Math.round(sr * 0.1), a.length, sr); assert.ok(Math.abs(1200 * Math.log2(got / 440)) < 1.5, c[4] + ' at ' + sr + ': ' + got); }
  }
  // a pitch bend rewrites the frequency registers
  const L = sineLayer(CHIPS[5]), a = render(L, 0.6, { fAt: t => (t < 0.3 ? 220 : 440) });
  assert.ok(Math.abs(zc(a, 2400, 12000) / 220 - 1) < 0.01 && Math.abs(zc(a, 18000, 28000) / 440 - 1) < 0.01);
});

test('OPLL: the 15 built-in instruments all sound, all differ, the custom instrument 0 sounds too', () => {
  const sigs = [];
  for (let i = 0; i <= 15; i++) {
    const L = layerOf(CHIPS[3], { a: i / 15 });
    const a = render(L, 0.5);
    assert.ok(finite(a) && win(a, 0.05, 0.4) > 0.02, 'instrument ' + i + ' rms ' + win(a, 0.05, 0.4));
    sigs.push(Array.from(a.subarray(4800, 5100)));
    assert.equal(E.ymInst(i / 15), i);
  }
  for (let i = 0; i < 16; i++) for (let j = i + 1; j < 16; j++) assert.notDeepEqual(sigs[i], sigs[j], i + ' vs ' + j);
  assert.equal(E.YM_OPLL_NAMES.length, 16); assert.match(E.YM_OPLL_NAMES[0], /^Custom/);
  assert.deepEqual(plain(E.YM_OPLL_NAMES.slice(1, 4)), ['Violin', 'Guitar', 'Piano']);
  // the custom instrument follows the FM OPL fields: a different modulator level changes the sound
  const x = render(layerOf(CHIPS[3], { a: 0, o1L: 10 }), 0.3), y = render(layerOf(CHIPS[3], { a: 0, o1L: 40 }), 0.3);
  assert.notDeepEqual(Array.from(x.subarray(3000, 3300)), Array.from(y.subarray(3000, 3300)));
  // the ROM instruments are the layer's macro: the fields of the FM OPL section do not change them
  const r1 = render(layerOf(CHIPS[3], { a: 3 / 15, o1L: 10 }), 0.3), r2 = render(layerOf(CHIPS[3], { a: 3 / 15, o1L: 40 }), 0.3);
  assert.deepEqual(Array.from(r1.subarray(3000, 3300)), Array.from(r2.subarray(3000, 3300)));
});

test('register mapping, one patch per family', () => {
  // OPL2: waves cut to 4, the waveform-select enable, no OPL3 registers; a 4-op connection plays as 2-op
  const o = layerOf(CHIPS[1], { a: 0, b: 3 / 7, o1M: 2, o1W: 5, o1L: 20, o1K: 1, o1A: 15, o1D: 4, o1S: 3, o1R: 6, o1E: 1, o1Q: 0, o1T: 1, o1V: 0, o2M: 1, o2W: 2, o2L: 0, o2K: 0, o2A: 14, o2D: 5, o2S: 2, o2R: 7, o2E: 0, o2Q: 1, o2T: 0, o2V: 1 });
  const r = plain(E.ymoRegs(o, 1)), get = k => (r.find(q => q[0] === k) || [])[1];
  assert.deepEqual(r[0], [0x01, 0x20]);
  for (const k of [0x105, 0x104, 0xC3]) assert.equal(get(k), undefined, 'no ' + k.toString(16));
  assert.equal(get(0x20), 0x80 | 0x20 | 2); assert.equal(get(0x40), (1 << 6) | 20); assert.equal(get(0x60), (15 << 4) | 4); assert.equal(get(0x80), (3 << 4) | 6); assert.equal(get(0xE0), 1, 'wave 5 & 3');
  assert.equal(get(0x23), 0x40 | 0x10 | 1); assert.equal(get(0x43), 0); assert.equal(get(0x63), (14 << 4) | 5); assert.equal(get(0x83), (2 << 4) | 7); assert.equal(get(0xE3), 2);
  assert.equal(get(0xC0), 0x30 | (3 << 1) | 0);
  const o4 = plain(E.ymoRegs(layerOf(CHIPS[1], { a: 4 / 5 }), 1)); assert.equal(o4.find(q => q[0] === 0xC0)[1] & 1, 0, 'a 4-op type plays as 2-op FM');
  assert.equal(plain(E.ymoRegs(layerOf(CHIPS[0], { o1W: 3, o2W: 6 }), 0)).filter(q => q[0] === 0xE0 || q[0] === 0xE3).every(q => q[1] === 0), true, 'OPL: sine only');
  const o3 = plain(E.ymoRegs(layerOf(CHIPS[2], { a: 4 / 5, o1W: 7 }), 2)); assert.deepEqual(o3[0], [0x105, 1]); assert.ok(o3.some(q => q[0] === 0x104 && q[1] === 1) && o3.some(q => q[0] === 0xC3)); assert.equal(o3.find(q => q[0] === 0xE0)[1], 7);
  // OPLL custom instrument: operator 1 = modulator, operator 2 = carrier
  const l = layerOf(CHIPS[3], { a: 0, b: 5 / 7, o1M: 3, o1L: 17, o1K: 2, o1A: 12, o1D: 6, o1S: 4, o1R: 5, o1E: 1, o1Q: 1, o1T: 0, o1V: 1, o1W: 1, o2M: 1, o2L: 9, o2K: 1, o2A: 15, o2D: 3, o2S: 2, o2R: 8, o2E: 0, o2Q: 0, o2T: 1, o2V: 0, o2W: 0 });
  assert.deepEqual(plain(E.ymlRegs(l)), [[0, 0x40 | 0x20 | 0x10 | 3], [1, 0x80 | 1], [2, (2 << 6) | 17], [3, (1 << 6) | (0 << 4) | (1 << 3) | 5], [4, (12 << 4) | 6], [5, (15 << 4) | 3], [6, (4 << 4) | 5], [7, (2 << 4) | 8], [0x30, (0 << 4) | 2]],
    'Level 9 of Op 2 = volume 2 (3 dB steps)');
  assert.deepEqual(plain(E.ymlRegs(layerOf(CHIPS[3], { a: 7 / 15 }))).slice(-1), [[0x30, 7 << 4]], 'a ROM instrument: its number, volume 0');
  // OPNB: the YM2610 voice is on FM channel 1 (the chip has channels 1, 2, 4, 5), no LFO / AMS / FMS for the YM2203
  const n = layerOf(CHIPS[6], { a: 5 / 7, b: 2 / 7, nLfo: 3, nAms: 2, nFms: 4, n1M: 3, n1D: -2, n1L: 25, n1K: 1, n1A: 31, n1R: 10, n1S: 4, n1E: 5, n1Q: 6, n1T: 1, n1G: 3 });
  const rn = plain(E.ymnRegs(n, 2)), gn = k => (rn.find(q => q[0] === k) || [])[1];
  assert.equal(gn(0x22), 0x08 | 2); assert.equal(gn(0x31), (6 << 4) | 3); assert.equal(gn(0x41), 25); assert.equal(gn(0x51), (1 << 6) | 31); assert.equal(gn(0x61), (1 << 7) | 10); assert.equal(gn(0x71), 4); assert.equal(gn(0x81), (5 << 4) | 6); assert.equal(gn(0x91), 0x08 | 2);
  assert.equal(gn(0xB1), (2 << 3) | 5); assert.equal(gn(0xB5), 0xC0 | (2 << 4) | 4);
  const n0 = plain(E.ymnRegs(layerOf(CHIPS[4], { nLfo: 3 }), 0)); assert.equal(n0.some(q => q[0] === 0x22 || q[0] === 0xB4), false, 'the YM2203 has no LFO or pan registers');
  // OPM (channel 8 = index 7) and OPZ: pan bit, channel volume, waveform per operator
  const m = layerOf(CHIPS[9], { a: 5 / 7, b: 6 / 7, m1M: 3, m1D: -2, m1E: 1, m1L: 25 });
  const rm = plain(E.ymmRegs(m, 0)), gm = k => (rm.find(q => q[0] === k) || [])[1];
  assert.equal(gm(0x47), (6 << 4) | 3); assert.equal(gm(0x67), 25); assert.equal(gm(0xC7), (1 << 6) | 0); assert.equal(gm(0x27), 0xC0 | (6 << 3) | 5);
  const z = layerOf(CHIPS[10], { a: 5 / 7, b: 6 / 7, m1W: 4, m2W: 7, m3W: 0, m4W: 2 });
  const rz = plain(E.ymmRegs(z, 1)), gz = k => (rz.find(q => q[0] === k) || [])[1];
  assert.deepEqual(rz[0], [7, 0]); assert.equal(gz(0x27), 0x80 | (6 << 3) | 5, 'OPZ: pan right bit 7, bit 6 is the key');
  assert.equal(gz(0x47 + 0), 0x80 | (4 << 4)); assert.equal(gz(0x47 + 16), 0x80 | (7 << 4)); assert.equal(gz(0x47 + 24), 0x80 | (2 << 4));
  // pitch registers
  assert.deepEqual(plain(E.ymFnum(440, E.YM_RATES[1], 10, 20)), { b: 4, fn: 0x2d4 > 1023 ? 0 : Math.round(440 * (1 << 16) / E.YM_RATES[1]) });
  assert.ok(E.ymFnum(12000, E.YM_RATES[3], 9, 19).fn <= 511);
  assert.ok(E.ymnPitch(440, E.YM_RATES[5]).fn <= 2047);
});

test('the chips\' limits: OPL has the sine only, OPL2 four waves (wave 4 = wave 0), OPL3 eight; 2-op chips play a 4-op connection as 2-op FM', () => {
  const W = (chip, w) => render(layerOf(CHIPS[chip], { a: 0, b: 0, o1W: w, o2W: 0, o1L: 8, o1M: 3 }), 0.3);
  const same = (x, y) => { for (let i = 3000; i < 3400; i++) if (Math.abs(x[i] - y[i]) > 1e-6) return false; return true; };
  for (const w of [1, 2, 3, 5, 7]) assert.ok(same(W(0, w), W(0, 0)), 'OPL wave ' + w + ' = sine');
  for (const w of [1, 2, 3]) assert.ok(!same(W(1, w), W(1, 0)), 'OPL2 wave ' + w + ' differs');
  assert.ok(same(W(1, 4), W(1, 0)) && same(W(1, 5), W(1, 1)), 'OPL2 wave 4 = 0, 5 = 1');
  for (const w of [1, 2, 3, 4, 5, 6, 7]) assert.ok(!same(W(2, w), W(2, 0)), 'OPL3 wave ' + w + ' differs');
  for (const chip of [0, 1]) { const a = render(layerOf(CHIPS[chip], { a: 3 / 5, o3L: 0, o4L: 0 }), 0.3), b = render(layerOf(CHIPS[chip], { a: 0, o3L: 0, o4L: 0 }), 0.3); assert.ok(same(a, b), 'chip ' + chip + ' plays a 4-op type as 2-op FM'); }
  const a4 = render(layerOf(CHIPS[2], { a: 3 / 5 }), 0.3), a2 = render(layerOf(CHIPS[2], { a: 0 }), 0.3); assert.ok(!same(a4, a2), 'OPL3 has the 4-op types');
  // how the UI says it
  const sh = L => { E.setCur(null); return L; };
  const html = read('index.html');
  assert.match(html, /OPL3 only: plays 2-op FM/); assert.match(html, /OPL2 and up: plays sine/); assert.match(html, /OPL3 only: plays/);
  assert.match(html, /P\.o\d?W|\[p \+ 'W'\] = \{l:nm \+ 'Wave', min:0, max:7, c:'int', d:d\[1\], f:v => ymoWaveName\(Math\.round\(v\)\)/);
  assert.equal(E.TYPES.find(t => t.id === 'ymopl').fa(0), '2-op FM'); assert.equal(E.ymoWaveName(6), 'Square (OPL3)');
  assert.ok(sh);
});

test('DAC: the floating-point DAC equals ymfm\'s own roundtrip on every 16-bit value; the DAC row changes the sound on loud notes (OPL, OPL2, OPL3, OPN, OPNA, OPNB, OPM, OPZ) and does nothing on OPLL, OPN2, YM3438', () => {
  const x = inst.exports;
  for (let v = -32768; v < 32768; v++) if (x.nk_dacq(v) !== x.nk_ref(v)) assert.fail('value ' + v + ': ' + x.nk_dacq(v) + ' vs ' + x.nk_ref(v));
  assert.deepEqual([511, 512, 513, -513, 1025, 32767, -32768].map(x.nk_dacq), [511, 512, 512, -514, 1024, 32704, -32768]);
  const dacField = { ymopl: 'oDac', ymopn: 'ynD', ymopm: 'mDac' };
  for (const c of CHIPS) {
    const L0 = layerOf(c), a = render(Object.assign({}, L0, dacField[c[1]] ? { [dacField[c[1]]]: 0 } : {}), 0.4), b = render(Object.assign({}, L0, dacField[c[1]] ? { [dacField[c[1]]]: 1 } : {}), 0.4);
    let d = 0; for (let i = 0; i < a.length; i++) d = Math.max(d, Math.abs(a[i] - b[i]));
    const hasDac = ![3, 7, 8].includes(c[0]);
    if (hasDac) { assert.ok(d > 0, c[4] + ': the DAC row changes the sound'); assert.ok(d < 0.05 * peak(a), c[4] + ': by a little: ' + d + ' of ' + peak(a)); }
    else assert.equal(d, 0, c[4] + ': no DAC switch');
    console.log(`# DAC ${c[4]}: max difference float DAC vs Clean ${d.toExponential(2)} (peak ${peak(a).toFixed(3)})`);
  }
  // the DAC drops low bits only above 512 of 32768: a quiet signal is the same in both modes
  x.nk_init(9); x.nk_dac(0); const q0 = x.nk_dacq(300), q1 = x.nk_dacq(-300); assert.equal(q0, 300); assert.equal(q1, -300);
});

test('ymfm OPL3 vs Nuked OPL3 on the same patch: same pitch, similar level; the difference is reported', () => {
  const nuked = new WebAssembly.Instance(load('nuked-opl3/nuked-opl3.wasm'), {}); E.nkAttach(nuked);
  const patches = { 'default e-piano': {}, 'AdLib bass': plain(E.oplPatch(E.OPL_PRESETS[0][1])), 'organ': plain(E.oplPatch(E.OPL_PRESETS[1][1])), 'bell': plain(E.oplPatch(E.OPL_PRESETS[4][1])), '4-op lead': plain(E.oplPatch(E.OPL_PRESETS[5][1])) };
  const out = [];
  for (const name in patches) {
    const base = Object.assign({ a: 0, b: 0 }, patches[name]);
    const Ln = Object.assign({}, base, { type: 'nkopl', oDac: 1 }), Ly = Object.assign({}, base, { type: 'ymopl', yoC: 2, oDac: 1 }); E.ymoEnsure(Ly);
    const wn = E.nkOsc(Ln, SR, Ln.a, Ln.b, Infinity), n = SR, an = new Float32Array(n), ay = render(Ly, 1);
    for (let i = 0; i < n; i++) { if ((i & 15) === 0) wn.blk(i / SR, 1, 220 / SR); an[i] = wn.s(); }
    const fn = acf(an, 9600, 28800, 220), fy = acf(ay, 9600, 28800, 220), cents = 1200 * Math.log2(fy / fn);
    assert.ok(Math.abs(cents) < 3, name + ': pitch differs by ' + cents.toFixed(2) + ' cents');
    const rn = win(an, 0.1, 0.5), ry = win(ay, 0.1, 0.5);
    assert.ok(ry / rn > 0.5 && ry / rn < 2, name + ': rms ratio ' + (ry / rn).toFixed(2));
    // RMS of the difference after unit-rms normalisation and the best lag (0..300 samples)
    let best = 9, seg = 4800, len = 19200;
    for (let lag = -300; lag <= 300; lag++) { let s = 0; for (let i = 0; i < len; i++) { const d = an[seg + i] / rn - ay[seg + i + lag] / ry; s += d * d; } best = Math.min(best, Math.sqrt(s / len)); }
    out.push(`${name}: pitch ${cents.toFixed(2)} c, rms ratio ymfm/Nuked ${(ry / rn).toFixed(2)}, normalised waveform difference ${best.toFixed(3)} (0 = identical, ~1.4 = unrelated)`);
  }
  console.log('# ymfm OPL3 vs Nuked OPL3: ' + out.join(' | '));
  E.nkAttach(null);
});

test('ymfm OPM / OPN2 vs the Nuked layers: same note, similar level (logged)', () => {
  E.nkmAttach(new WebAssembly.Instance(load('nuked-opm/nuked-opm.wasm'), {})); E.nkoAttach(new WebAssembly.Instance(load('nuked-opn2/nuked-opn2.wasm'), {}));
  const run = (osc, L) => { const w = osc(L, SR, L.a, L.b, Infinity), o = new Float32Array(SR); for (let i = 0; i < SR; i++) { if ((i & 15) === 0) w.blk(i / SR, 1, 220 / SR); o[i] = w.s(); } return o; };
  const m = E.nkmPatch(E.OPM_PRESETS[0][1]), y = Object.assign({}, m, { type: 'ymopm' }); E.ymmEnsure(y);
  const am = run(E.nkmOsc, m), ay = run(E.ymOsc, y); assert.ok(Math.abs(1200 * Math.log2(zc(ay, 4800, SR) / zc(am, 4800, SR))) < 8, 'OPM pitch');
  const n = E.nkoPatch(E.OPN_PRESETS[0][1]), z = Object.assign({}, n, { type: 'ymopn', ynC: 3 }); E.ymnEnsure(z);
  const an = run(E.nkoOsc, n), az = run(E.ymOsc, z); assert.ok(Math.abs(1200 * Math.log2(zc(az, 4800, SR) / zc(an, 4800, SR))) < 8, 'OPN2 pitch');
  console.log(`# OPM bass ymfm/Nuked rms ratio ${(win(ay, 0.1, 0.5) / win(am, 0.1, 0.5)).toFixed(2)}; OPN2 bass ${(win(az, 0.1, 0.5) / win(an, 0.1, 0.5)).toFixed(2)}`);
  E.nkmAttach(null); E.nkoAttach(null);
});

test('the OPN family\'s chips differ from each other; OPN has no LFO, OPNA / OPNB / OPN2 do; OPZ waves change the sound, OPM ignores them', () => {
  const sig = (c, ex) => Array.from(render(layerOf(c, ex), 0.3).subarray(3000, 3300));
  const s = [4, 5, 6, 7, 8].map(i => sig(CHIPS[i]));
  assert.notDeepEqual(s[1], s[3]); assert.notDeepEqual(s[3], s[4], 'YM2612 (discontinuity) vs YM3438');
  const lfo = (c, on) => { const L = layerOf(c, { a: 7 / 7, nLfo: on ? 7 : 0, nFms: 7, nAms: 3, n1T: 1, n2T: 1, n3T: 1, n4T: 1 }); return render(L, 1.2, { f: 440 }); };
  const dev = a => { let mn = 9, mx = 0; for (let t = 0.1; t < 1.1; t += 0.05) { const f = zc(a, Math.round(t * SR), Math.round((t + 0.05) * SR)); mn = Math.min(mn, f); mx = Math.max(mx, f); } return mx - mn; };
  { const p = lfo(CHIPS[4], true), q = lfo(CHIPS[4], false); let same = true; for (let i = 0; i < p.length; i++) if (p[i] !== q[i]) { same = false; break; } assert.equal(same, true, 'OPN: no LFO'); }
  for (const i of [5, 6, 7]) { const p = lfo(CHIPS[i], true), q = lfo(CHIPS[i], false); let same = true; for (let k = 0; k < p.length; k++) if (p[k] !== q[k]) { same = false; break; } assert.equal(same, false, CHIPS[i][4] + ': the LFO moves the sound'); }
  const w = (c, wv) => Array.from(render(layerOf(c, { m1W: wv, m4W: wv }), 0.3).subarray(3000, 3300));
  assert.notDeepEqual(w(CHIPS[10], 0), w(CHIPS[10], 2)); assert.notDeepEqual(w(CHIPS[10], 0), w(CHIPS[10], 6)); assert.deepEqual(w(CHIPS[9], 0), w(CHIPS[9], 2), 'OPM has no waves');
  assert.ok(dev);
});

test('layer presets: OPL2 / OPLL / OPNA / OPZ (ymfm) groups of own patches all sound, drums are one-shots', () => {
  const groups = G.engine().fvp().filter(([g]) => /\(ymfm\)$/.test(g));
  assert.deepEqual(plain(groups.map(([g]) => g)), ['OPL2 (ymfm)', 'OPLL (ymfm)', 'OPNA (ymfm)', 'OPZ (ymfm)']);
  for (const [g, list] of groups) {
    assert.ok(g === 'OPLL (ymfm)' ? list.length === 15 : list.length >= 4 && list.length <= 6, g + ': ' + list.length);
    for (const [name, make] of list) {
      E.setCur(null);
      const v = make(), L = v.layers[0];
      assert.ok(E.YM_TYPES.includes(L.type), name);
      const a = render(L, 0.5, { gate: L.mode === 'AHD' ? undefined : 0.3 });
      assert.ok(finite(a) && win(a, 0.02, 0.25) > 0.01, g + ' / ' + name + ' rms ' + win(a, 0.02, 0.25));
      assert.ok(peak(a) < 1.5, name + ' peak ' + peak(a));
    }
  }
  const opll = groups[1][1].map(([n]) => n); assert.ok(opll.includes('OPLL piano') && opll.includes('OPLL electric guitar'));
  const lp = E.flp().filter(([g]) => /\(ymfm\)/.test(g)).map(([g]) => g); assert.ok(lp.includes('OPL2 (ymfm) layers') && lp.includes('OPNA (ymfm) drum layers') && lp.includes('OPZ (ymfm) layers') && lp.includes('OPLL (ymfm) layers'));
});

test('fields appear only on a ymfm layer (ymEnsure), the chip rows, no new fields on other layers', () => {
  const html = read('index.html');
  const o = { type: 'ymopl' }; E.ymEnsure(o); assert.equal(o.yoC, 2); assert.equal(o.oDac, 0); assert.ok('o4V' in o && 'oAmD' in o);
  const n = { type: 'ymopn' }; E.ymEnsure(n); assert.equal(n.ynC, 1); assert.equal(n.ynD, 0); assert.ok('n4G' in n && 'nLfo' in n);
  const m = { type: 'ymopm' }; E.ymEnsure(m); assert.equal(m.ymC, 0); assert.ok('m4T' in m && 'mNfq' in m && m.m1W === 0 && m.m4W === 0);
  const l = { type: 'ymopll' }; E.ymEnsure(l); assert.ok('o2V' in l);
  assert.equal(E.freshLayer().yoC, undefined); assert.equal(E.freshLayer().ynC, undefined);
  for (const [id, name, a] of [['ymopl', 'OPL family (ymfm)', 'Connection'], ['ymopll', 'OPLL (ymfm)', 'Instrument'], ['ymopn', 'OPN family (ymfm)', 'Algorithm'], ['ymopm', 'OPM family (ymfm)', 'Algorithm']]) {
    const t = E.TYPES.find(x => x.id === id); assert.ok(t && t.name === name && t.fam === 'fm' && t.a === a && t.b === 'Feedback', id);
  }
  assert.equal(E.TYPES.find(t => t.id === 'ymopll').fa(3 / 15), '3 Piano');
  assert.match(html, /section\('FM OPL', \['yoC', 'oAmD', 'oVbD', 'oDac'\]/); assert.match(html, /section\('FM OPN', \['ynC', 'nLfo', 'nAms', 'nFms', 'nDac', 'ynD'\]/); assert.match(html, /section\('FM OPM', \['mChp', 'ymC', 'mDac'/);
  assert.match(html, /P\.yoC = \{l:'Chip'/); assert.match(html, /P\.ynC = \{l:'Chip'/); assert.match(html, /P\.ymC = \{l:'Chip'/);
  assert.equal(E.ymNoteText({ type: 'ymopll' }, false, true).match(/silent/) !== null, true);
  assert.match(E.ymNoteText({ type: 'ymopl', yoC: 0 }, true, false), /sine wave only/); assert.match(E.ymNoteText({ type: 'ymopl', yoC: 1 }, true, false), /OPL2/);
  assert.match(E.ymNoteText({ type: 'ymopn', ynC: 0 }, true, false), /no LFO/); assert.match(E.ymNoteText({ type: 'ymopn', ynC: 3 }, true, false), /no DAC switch/);
  assert.match(E.ymNoteText({ type: 'ymopm', ymC: 1 }, true, false), /eight waves per operator/);
});

test('without the module the layers are silent and nothing throws', () => {
  E.ymAttach(null);
  try { for (const c of CHIPS) assert.equal(peak(render(layerOf(c), 0.1)), 0); } finally { E.ymAttach(inst); }
});

test('registered: shortcuts with init, credit, notices, cache list, Worker hand-off, one BUILD, the same build in sw.js, the IF-SOLD note', () => {
  const html = read('index.html');
  const SC = [['ym-opl', 'ymopl', 'yoC:0', 'OPL (ymfm)'], ['ym-opl2', 'ymopl', 'yoC:1', 'OPL2 (ymfm)'], ['ym-opl3', 'ymopl', 'yoC:2', 'OPL3 (ymfm)'], ['ym-opll', 'ymopll', null, 'OPLL (ymfm)'], ['ym-opn', 'ymopn', 'ynC:0', 'OPN (ymfm)'], ['ym-opna', 'ymopn', 'ynC:1', 'OPNA (ymfm)'],
    ['ym-opnb', 'ymopn', 'ynC:2', 'OPNB / Neo Geo (ymfm)'], ['ym-opn2', 'ymopn', 'ynC:3', 'OPN2 / Genesis (ymfm)'], ['ym-opm', 'ymopm', 'ymC:0', 'OPM (ymfm)'], ['ym-opz', 'ymopm', 'ymC:1', 'OPZ / TX81Z (ymfm)']];
  for (const [k, t, init, name] of SC) {
    assert.ok(html.includes("'L:" + k + "':{type:'" + t + "'"), k); assert.ok(html.includes("name:chipName('" + name.split(' ')[0] + "', 'ymfm', 'render')"), name);   // (build 853: labels are built by chipName, words pinned in chip-labels.test.js)
    if (init) assert.ok(html.includes('init:{' + init + '}'), k + ' init');
  }
  for (const t of ['ymopl', 'ymopll', 'ymopn', 'ymopm']) assert.match(html, new RegExp(t + ":'OPL?[A-Z]* ?[a-z]*:? ?(family: )?based on ymfm by Aaron Giles \\(BSD-3-Clause\\)'|" + t + ":'[^']*based on ymfm by Aaron Giles \\(BSD-3-Clause\\)'"));
  assert.match(html, /ymAttach\(await WebAssembly\.instantiate\(m\.ymf, \{\}\)\)/); assert.match(html, /ymf:ymfMod \|\| null/); assert.match(html, /YMFM_WASM = 'ymfm\/ymfm\.wasm\?v=1'/);
  assert.match(html, /!\(YMF && !PW\.ymf && v\.layers\.some\(l => l\.on && YM_TYPES\.includes\(l\.type\)\)\)/);
  assert.match(read('sw.js'), /OPTIONAL = \[[^\]]*'\.\/ymfm\/ymfm\.wasm\?v=1'/);
  const tp = read('THIRD_PARTY_NOTICES.md');
  assert.match(tp, /## ymfm/); assert.match(tp, /BSD 3-Clause License/); assert.match(tp, /Aaron Giles/); assert.match(tp, /github\.com\/aaronsgiles\/ymfm/); assert.match(tp, /Redistributions of source code must retain/); assert.match(tp, /THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS/);
  const ho = read('HANDOVER.md'); assert.match(ho, /ymfm is the permissive replacement for the Nuked chips \(OPL3 \/ OPN2 \/ OPM\)/);
  assert.equal((html.match(/^const BUILD = \d+;/gm) || []).length, 1, 'exactly one const BUILD line');
  const b = html.match(/^const BUILD = (\d+);/m)[1];
  assert.match(read('sw.js'), new RegExp("const CACHE = 'thunderplus-v" + b + "'")); assert.match(read('sw.js'), new RegExp('seq-core\\.js\\?v=' + b + '-'));
  assert.match(html, /\[\d+, '17 Dec', \['New layer engines from ymfm/);
  assert.match(read('tools/engine-golden.js'), /ymopl, ymopll, ymopn, ymopm/);
});

test('CPU: ms of CPU per voice-second, per chip (the chip clocked once per frame, the DAC and the sinc resampler)', () => {
  const lines = [];
  for (const c of CHIPS) {
    const L = layerOf(c); render(L, 0.3);   // warm up
    const t0 = process.hrtime.bigint(); render(L, 10); const ms = Number(process.hrtime.bigint() - t0) / 1e6;
    lines.push(`${c[4]} ${(ms / 10).toFixed(1)}`);
    assert.ok(ms / 10 < 2000, c[4] + ' under 2 s per voice-second (only catches a runaway; CI runners share cores): ' + ms / 10);
  }
  console.log('# CPU ms per voice-second (Node, 48 kHz, default patch): ' + lines.join(', '));
});

// ---- the real page (opt-in: TP_BROWSER_TESTS=1): the shortcuts, the sections with the Chip row, the module loaded and sounding ----
const PWJ = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skipB = !process.env.TP_BROWSER_TESTS || !PWJ ? 'opt-in: TP_BROWSER_TESTS=1' : false;
for (const [name, w, h, touch, storage, shot] of [['843x543 touch Flat grip', 843, 543, true, { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' }, true], ['1280x800 desktop', 1280, 800, false, {}, false]]) {
  test(name + ': ymfm shortcuts pick the chip, the sections show the Chip row and the chip\'s limits, the module loaded, a note sounds', { skip: skipB, timeout: 240000 }, async () => {
    process.env.PLAYWRIGHT = PWJ;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
    const ev = s => app(B.page, s);
    const state = async () => JSON.parse(await ev("JSON.stringify({on: V().layers.filter(l => l.on).map(l => [l.type, l.yoC, l.ynC, l.ymC]), key: engineKeyOf(V()), opl: !oplSec.hidden, opn: !opnSec.hidden, opm: !opmSec.hidden, "
      + "notes: [ymoNote, ymnNote, ymmNote].map(n => n.hidden ? '' : n.textContent), rows: [...document.querySelectorAll('.row')].filter(r => r.offsetParent && /^(Chip|DAC|Connection|Instrument)/.test(r.textContent.trim())).map(r => r.textContent.trim().slice(0, 40))})"));
    try {
      await ev("setView('synth'); 0"); await B.page.waitForTimeout(1500);
      for (const [key, type, chip, sec, noteRe, noteIx] of [['L:ym-opl2', 'ymopl', 1, 'opl', /OPL2 \(YM3812, AdLib\)/, 0], ['L:ym-opll', 'ymopll', null, 'opl', /YM2413/, 0], ['L:ym-opna', 'ymopn', 1, 'opn', /OPNA \(YM2608/, 1], ['L:ym-opnb', 'ymopn', 2, 'opn', /OPNB \(YM2610/, 1],
        ['L:ym-opm', 'ymopm', 0, 'opm', /OPM \(YM2151\)/, 2], ['L:ym-opz', 'ymopm', 1, 'opm', /OPZ \(YM2414/, 2]]) {
        await ev("setEngine('" + key + "'); 0"); await B.page.waitForTimeout(400);
        const s = await state();
        assert.equal(s.on.length, 1, key); assert.equal(s.on[0][0], type, key); assert.equal(s.key, key, 'the picker shows the shortcut it was opened from');
        if (type === 'ymopl') assert.equal(s.on[0][1], chip); if (type === 'ymopn') assert.equal(s.on[0][2], chip); if (type === 'ymopm') assert.equal(s.on[0][3], chip);
        assert.equal(s[sec], true, key + ' section'); assert.match(s.notes[noteIx], noteRe, key + ' note: ' + s.notes[noteIx]); assert.match(s.notes[noteIx], /ymfm by Aaron Giles/, 'the module loaded in the page');
        if (type !== 'ymopll') assert.ok(s.rows.some(r => /^Chip/.test(r)), key + ' has a Chip row: ' + s.rows.join(' | '));
        else assert.ok(s.rows.some(r => /^Instrument/.test(r)) && !s.rows.some(r => /^Chip/.test(r)), 'OPLL: Instrument, no Chip row');
        const pk = JSON.parse(await ev("JSON.stringify((() => { const L = V().layers.find(l => l.on), o = ymOsc(L, 48000, L.a, L.b, Infinity); let m = 0, ok = true; for (let i = 0; i < 24000; i++){ if ((i & 15) === 0) o.blk(i / 48000, 1, 220 / 48000); const x = o.s(); if (!isFinite(x)) ok = false; m = Math.max(m, Math.abs(x)); } return {m, ok}; })())"));
        assert.ok(pk.ok && pk.m > 0.1 && pk.m < 1.5, key + ' peak ' + pk.m);
        if (shot && key === 'L:ym-opz') await B.page.screenshot({ path: '/tmp/ymfm-opz-' + w + 'x' + h + '.png' });
        if (shot && key === 'L:ym-opl2') await B.page.screenshot({ path: '/tmp/ymfm-opl2-' + w + 'x' + h + '.png' });
        if (shot && key === 'L:ym-opll') await B.page.screenshot({ path: '/tmp/ymfm-opll-' + w + 'x' + h + '.png' });
      }
      // the chip switch is a field of the layer: OPL3 -> the key follows, a 4-op connection label says what the chip does
      await ev("setEngine('L:ym-opl3'); 0"); await B.page.waitForTimeout(300);
      assert.equal(await ev("engineKeyOf(V())"), 'L:ym-opl3');
      await ev("V().layers.find(l => l.on).yoC = 1; refreshLayer(); 0"); assert.equal(await ev("engineKeyOf(V())"), 'L:ym-opl2', 'the chip switch moves the picker\'s current row');
      assert.equal(await ev("engineStep(1), engineKeyOf(V()) !== 'L:ym-opl2'"), true);
      const errs = B.errors.filter(e => !/MIDI|AudioContext|favicon|Failed to load/i.test(e)); assert.deepEqual(errs, []);
    } finally { await B.close(); }
  });
}
