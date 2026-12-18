// OPM (Nuked): the layer type "nkopm" (index.html: nkmOsc, nkmRegs, nkmPitch) driving Nuked OPM v1.0 (YM2151 / YM2164) as its own WebAssembly module
// (nuked-opm/nuked-opm.wasm, built from dsp/nuked-opm/). Loaded the way tests/nuked-opn2.test.js loads OPN2 (Nuked); the module is read and attached here
// (nkmAttach), as the page and the render Worker do. Writes no files and calls no git.
// OPNB (Nuked) is NOT part of this build: upstream Nuked-OPNB has no sound output yet (see HANDOVER, "build 850"); the last test records that.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const G = require('../tools/engine-golden');
const E = G.engine();
const ROOT = path.resolve(__dirname, '..');
const SR = 48000;
const mod = new WebAssembly.Module(fs.readFileSync(path.join(ROOT, 'nuked-opm/nuked-opm.wasm')));
const inst = new WebAssembly.Instance(mod, {});
const plain = x => JSON.parse(JSON.stringify(x));
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');
E.nkmAttach(inst);

// ops = [mul, dt1, dt2, tl, ks, ar, d1r, d2r, d1l, rr, am]
const op = (o = {}) => Object.assign([1, 0, 0, 0, 0, 31, 0, 0, 0, 7, 0], o);
const mute = [1, 0, 0, 127, 0, 31, 0, 0, 0, 7, 0];
const layer = (p, extra) => Object.assign(E.nkmPatch(p), extra || {});
function render(L, secs, o = {}) {
  const f = o.f || 220, sr = o.sr || SR, out = new Float32Array(Math.round(secs * sr));
  const w = E.nkmOsc(L, sr, L.a, L.b, o.gate == null ? Infinity : o.gate);
  for (let i = 0; i < out.length; i++) { if ((i & 15) === 0) w.blk(i / sr, 1, (o.fAt ? o.fAt(i / sr) : f) / sr); out[i] = w.s(); }
  return out;
}
const rms = (a, i0, i1) => { let s = 0; for (let i = i0; i < i1; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, i1 - i0)); };
const win = (a, t0, t1, sr = SR) => rms(a, Math.round(t0 * sr), Math.round(t1 * sr));
const peak = a => { let m = 0; for (const x of a) m = Math.max(m, Math.abs(x)); return m; };
const finite = a => { for (const x of a) if (!Number.isFinite(x)) return false; return true; };
const sineAll = (alg, extra) => ({ a: alg, fb: 0, ops: [op(), op(), op(), op()], ...extra });
const zc = (s, i0, i1, sr = SR) => { let n = 0, first = -1, last = -1; for (let i = i0 + 1; i < i1; i++) if (s[i - 1] <= 0 && s[i] > 0) { n++; if (first < 0) first = i; last = i; } return (n - 1) * sr / (last - first); };

test('the module is its own file: no imports, only the nk_* calls and its memory; small', () => {
  assert.deepEqual(WebAssembly.Module.imports(mod), []);
  assert.deepEqual(WebAssembly.Module.exports(mod).map(e => e.name).sort(), ['memory', 'nk_chip', 'nk_chip_out', 'nk_dac', 'nk_dacq', 'nk_flush', 'nk_init', 'nk_kernel', 'nk_out', 'nk_render', 'nk_rs_block', 'nk_rs_in', 'nk_step', 'nk_write']);
  assert.ok(fs.statSync(path.join(ROOT, 'nuked-opm/nuked-opm.wasm')).size < 64 * 1024);
});

test('Nuked OPM is vendored unchanged, with its licence; its build script is its own and nothing else builds it', () => {
  const h = f => crypto.createHash('sha256').update(fs.readFileSync(path.join(ROOT, 'dsp/nuked-opm', f))).digest('hex');
  // sha256 of Nuked-OPM as cloned (f209e6e, "version: 1.0"): update these when the library is re-vendored
  assert.equal(h('opm.c'), '983beecc471aebd8884fcc3aa48c50b1a26d4280ddbf1025b5196b540cf24188');
  assert.equal(h('opm.h'), '186e042d1cd80c8fdf2e1a07d7c123bbe9a0d42e39518c50889db140a9ec4c39');
  assert.equal(h('LICENSE'), '20c17d8b8c48a600800dfd14f95d5cb9ff47066a9641ddeab48dc54aec96e331');
  assert.match(read('dsp/nuked-opm/LICENSE'), /GNU LESSER GENERAL PUBLIC LICENSE\s+Version 2\.1/);
  assert.match(read('dsp/nuked-opm/opm.h'), /version: 1\.0/);
  assert.match(read('dsp/nuked-opm/build.sh'), /nuked-opm\.wasm/);
  for (const f of ['dsp/build.sh', 'lxr/build.sh', 'dsp/tfx/build.sh', 'dsp/nuked-opl3/build.sh', 'dsp/nuked-opn2/build.sh']) assert.doesNotMatch(read(f), /nuked-opm|opm\.c/i, f);
  assert.doesNotMatch(read('dsp/nuked-opm/build.sh'), /opl3|ym3438/i);
});

test('a patch makes sound: finite, a sensible level, deterministic (the chip is re-initialised per voice); both chips', () => {
  const P = { a: 4, fb: 5, ops: [op({ 3: 30, 6: 8 }), op({ 6: 6 }), op({ 3: 30, 6: 8 }), op({ 6: 6 })] };
  for (const chip of [0, 1]) {
    const L = layer(P, { mChp: chip }), a = render(L, 1), b = render(L, 1);
    assert.ok(finite(a) && peak(a) > 0.2 && peak(a) <= 1.3, 'chip ' + chip + ' peak ' + peak(a));
    assert.deepEqual(Array.from(a.subarray(0, 4000)), Array.from(b.subarray(0, 4000)));
    assert.ok(win(a, 0.05, 0.3) > 0.02);
  }
  const a = render(layer(P, { mChp: 0 }), 0.5), b = render(layer(P, { mChp: 1 }), 0.5);
  assert.ok(finite(b) && peak(b) > 0.2);   // YM2164 is a different chip model: same patch, near-same note
  assert.ok(Math.abs(win(a, 0.1, 0.4) / win(b, 0.1, 0.4) - 1) < 0.3, 'the two chips are about as loud');
});

test('key-off at the pad\'s Gate releases the note; a one-shot (no gate) never releases', () => {
  const L = layer({ a: 7, fb: 0, ops: [op({ 9: 8 }), mute, mute, mute] });   // one carrier, release rate 8
  const held = render(L, 1.2), rel = render(L, 1.2, { gate: 0.5 });
  assert.ok(win(held, 0.9, 1.1) > 0.3 && win(rel, 0.4, 0.5) > 0.3, 'sustained before the gate');
  assert.ok(win(rel, 1.0, 1.2) < 0.01 * win(rel, 0.4, 0.5), 'silent after the release: ' + win(rel, 1.0, 1.2));
  assert.ok(win(held, 1.0, 1.2) > 0.9 * win(held, 0.4, 0.5), 'no gate: no release');
  assert.ok(win(rel, 0.45, 0.499) > 0.3 && win(rel, 0.55, 0.65) < 0.5 * win(rel, 0.4, 0.5));
});

test('all 8 algorithms are non-silent, differ from each other and stay in range; on both chips', () => {
  for (const chip of [0, 1]) {
    const rm = [];
    for (let alg = 0; alg < 8; alg++) {
      const a = render(layer(sineAll(alg, { fb: 2, ops: [op({ 3: 20 }), op({ 0: 2, 3: 10 }), op({ 0: 3, 3: 10 }), op({ 3: 0 })] }), { mChp: chip }), 0.4);
      assert.ok(finite(a) && win(a, 0.05, 0.35) > 0.03, 'chip ' + chip + ' algorithm ' + alg + ' rms ' + win(a, 0.05, 0.35));
      rm.push(Array.from(a.subarray(2400, 2600)));
    }
    for (let i = 0; i < 8; i++) for (let j = i + 1; j < 8; j++) assert.notDeepEqual(rm[i], rm[j], i + ' vs ' + j);
    for (let alg = 0; alg < 8; alg++) { const a = render(layer(sineAll(alg), { mChp: chip }), 0.3); assert.ok(peak(a) < 2.0 && peak(a) > 0.2,   // up to 4 x 0.9 / 2 = 1.8: four full carriers in phase
       'chip ' + chip + ' algorithm ' + alg + ' peak ' + peak(a)); }
  }
});

test('register mapping for a known patch: the YM2151 channel-8 registers', () => {
  const L = layer({ a: 5, fb: 6, lfr: 0xC8, lfw: 3, pmd: 33, amd: 21, pms: 4, ams: 2, noi: 1, nfq: 9, ops: [
    [3, -2, 1, 25, 1, 31, 10, 4, 5, 6, 1],   // dt1 -2 -> register value 4 + 2 = 6
    [1, 3, 0, 127, 3, 20, 0, 0, 15, 15, 0],
    [15, 0, 3, 0, 0, 1, 31, 31, 0, 0, 0],
    [0, -3, 2, 64, 2, 17, 12, 9, 7, 3, 1]] });
  const c = 7;
  assert.deepEqual(plain(E.nkmRegs(L)), [
    [0x0F, 0x80 | 9], [0x18, 0xC8], [0x19, 21], [0x19, 0x80 | 33], [0x1B, 3],
    [0x40 + c, (6 << 4) | 3], [0x60 + c, 25], [0x80 + c, (1 << 6) | 31], [0xA0 + c, (1 << 7) | 10], [0xC0 + c, (1 << 6) | 4], [0xE0 + c, (5 << 4) | 6],
    [0x50 + c, (3 << 4) | 1], [0x70 + c, 127], [0x90 + c, (3 << 6) | 20], [0xB0 + c, 0], [0xD0 + c, 0], [0xF0 + c, (15 << 4) | 15],
    [0x48 + c, 15], [0x68 + c, 0], [0x88 + c, 1], [0xA8 + c, 31], [0xC8 + c, (3 << 6) | 31], [0xE8 + c, 0],
    [0x58 + c, (7 << 4) | 0], [0x78 + c, 64], [0x98 + c, (2 << 6) | 17], [0xB8 + c, (1 << 7) | 12], [0xD8 + c, (2 << 6) | 9], [0xF8 + c, (7 << 4) | 3],
    [0x20 + c, 0xC0 | (6 << 3) | 5], [0x38 + c, (4 << 4) | 2]]);
  // pitch: KC = octave << 4 | note code (C#, D, D#, E, F, F#, G, G#, A, A#, B, C = 0 1 2 4 5 6 8 9 10 12 13 14), KF = 1/64 semitone; A4 = 0x4A
  assert.deepEqual(plain(E.nkmPitch(440)), { kc: 0x4A, kf: 0 });
  assert.deepEqual(plain(E.nkmPitch(523.2511)), { kc: 0x4E, kf: 0 });   // C5: note code 14 of octave 4
  assert.deepEqual(plain(E.nkmPitch(261.6256)), { kc: 0x3E, kf: 0 });   // C4
  assert.equal(E.nkmPitch(440 * 2 ** (1 / 24)).kf, 32);   // a quarter tone up = half a semitone = 32/64
  assert.ok(Math.abs(E.NKM_RATE - 3579545 / 64) < 1e-9 && Math.abs(E.NKM_RATE - 55930.39) < 0.01);
  // LFO: LFRQ -> Hz, as measured on the chip (see the LFO test)
  assert.ok(Math.abs(E.nkmLfoHz(0xFF) - 52.9) < 0.1 && Math.abs(E.nkmLfoHz(0xC0) - 3.41) < 0.02);
});

test('pitch: KC + KF land within 2 cents of the note from 55 Hz to 3520 Hz at three sample rates, and a bend moves it', () => {
  const L = layer({ a: 7, fb: 0, ops: [op(), mute, mute, mute] });
  for (const f of [55, 220, 880, 3520]) for (const sr of [44100, 48000, 96000]) {
    const a = render(L, 0.5, { f, sr }), got = zc(a, Math.round(sr * 0.05), a.length, sr), cents = Math.abs(1200 * Math.log2(got / f));
    assert.ok(cents < 2, `${f} Hz at ${sr}: ${got.toFixed(2)} Hz, ${cents.toFixed(2)} cents`);
  }
  const a = render(L, 0.6, { fAt: t => (t < 0.3 ? 220 : 440) });
  assert.ok(Math.abs(zc(a, 4800, 13000) - 220) < 6 && Math.abs(zc(a, 17000, 27000) - 440) < 8, 'a bend moves the pitch');
});

test('the registers reach the chip: PMD + PMS vibrato, AMD + AMS tremolo, LFO rate and wave, DT2, TL, MUL, noise', () => {
  const base = { a: 7, fb: 0, ops: [op(), mute, mute, mute] };
  const a = render(layer(base), 0.6);
  const jit = s => { const d = []; let last = -1; for (let i = 4801; i < 28800; i++) if (s[i - 1] <= 0 && s[i] > 0) { if (last >= 0) d.push(i - last); last = i; } const m = d.reduce((x, y) => x + y, 0) / d.length; return Math.sqrt(d.reduce((x, y) => x + (y - m) ** 2, 0) / d.length); };
  const v = render(layer({ ...base, lfr: 0xFF, pmd: 127, pms: 7 }), 0.6);
  assert.ok(jit(v) > 5 && jit(a) < 1, 'vibrato: the period moves with the LFO ' + jit(v).toFixed(4) + ' vs ' + jit(a).toFixed(4));
  const e = s => { const r = []; for (let i = 0; i < 200; i++) r.push(win(s, 0.1 + i * 0.001, 0.105 + i * 0.001)); return Math.max(...r) / Math.min(...r); };
  const t = render(layer({ ...base, lfr: 0xFF, amd: 127, ams: 3, ops: [op({ 10: 1 }), mute, mute, mute] }), 0.6);
  assert.ok(e(t) > 1.5 && e(a) < 1.2, 'tremolo: the level moves with the LFO ' + e(t).toFixed(2) + ' vs ' + e(a).toFixed(2));
  // without depth the LFO does nothing; the wave shapes it (a square wave sounds two pitches, not a glide)
  const off = render(layer({ ...base, lfr: 0xFF, pmd: 0, pms: 7 }), 0.6); assert.ok(jit(off) < 1, 'no PMD, no vibrato');
  const sq = render(layer({ ...base, lfr: 0xE0, lfw: 1, pmd: 127, pms: 5 }), 0.6), tri = render(layer({ ...base, lfr: 0xE0, lfw: 2, pmd: 127, pms: 5 }), 0.6);
  assert.notDeepEqual(Array.from(sq.subarray(9000, 9200)), Array.from(tri.subarray(9000, 9200)), 'LFO wave');
  // LFO rate: measured on the tremolo envelope (5 ms windows) at LFRQ 0xF0: nkmLfoHz says 27.3 Hz
  const lt = render(layer({ ...base, lfr: 0xF0, lfw: 2, amd: 127, ams: 3, ops: [op({ 10: 1 }), mute, mute, mute] }), 1.2), env = [];
  for (let i = 0; i < 230; i++) env.push(win(lt, 0.1 + i * 0.004, 0.104 + i * 0.004));
  const mean = env.reduce((x, y) => x + y) / env.length; let up = 0, f0 = -1, l0 = -1; for (let i = 1; i < env.length; i++) if (env[i - 1] < mean && env[i] >= mean) { up++; if (f0 < 0) f0 = i; l0 = i; }
  const hz = (up - 1) / ((l0 - f0) * 0.004); assert.ok(Math.abs(hz / E.nkmLfoHz(0xF0) - 1) < 0.1, 'LFO ' + hz.toFixed(1) + ' Hz vs ' + E.nkmLfoHz(0xF0).toFixed(1));
  // TL 24 is -18 dB; MUL 8 is 8 x; DT2 3 detunes about +950 cents
  const q = render(layer({ ...base, ops: [op({ 3: 24 }), mute, mute, mute] }), 0.3), r = win(q, 0.05, 0.25) / win(a, 0.05, 0.25);
  assert.ok(r > 0.1 && r < 0.16, 'TL 24 is -18 dB (x0.126): ' + r.toFixed(3));
  const d = render(layer({ ...base, ops: [op({ 0: 8 }), mute, mute, mute] }), 0.6); assert.ok(Math.abs(zc(d, 4800, d.length) / (8 * 220) - 1) < 0.01, 'MUL 8 is 8 x');
  const d2 = render(layer({ ...base, ops: [op({ 2: 3 }), mute, mute, mute] }), 0.6), cents = 1200 * Math.log2(zc(d2, 4800, d2.length) / 220); assert.ok(cents > 800 && cents < 1100, 'DT2 3 about +950 c: ' + cents.toFixed(0));
  // noise: operator 4 becomes the noise generator (alg 7: a carrier): the signal is not a steady tone any more, and Noise frequency changes it
  const nz = (f, on) => render(layer({ a: 7, fb: 0, noi: on, nfq: f, ops: [mute, mute, mute, op()] }), 0.3);
  const n0 = nz(0, 0), n1 = nz(31, 1), n2 = nz(4, 1);
  assert.ok(win(n1, 0.05, 0.25) > 0.05 && win(n2, 0.05, 0.25) > 0.05, 'noise sounds');
  const z = s => { let c = 0; for (let i = 3000; i < 12000; i++) if (s[i - 1] <= 0 && s[i] > 0) c++; return c; };
  assert.ok(z(n1) > 1.5 * z(n0), 'noise has far more crossings than the 220 Hz tone: ' + z(n1) + ' vs ' + z(n0));
  assert.ok(z(n1) !== z(n2) && Math.abs(z(n1) - z(n2)) > 0.1 * z(n1), 'Noise frequency changes the noise: ' + z(n1) + ' vs ' + z(n2));
});

// ---- the DAC stage ----
test('DAC: YM3012 is the floating-point DAC (10-bit mantissa, exponent shift 0..6, floor), Clean is the 18-bit sum clamped to 16 bits; the shared float-DAC function matches the chip', () => {
  const x = inst.exports;
  // dacq: exact below 512, one more LSB dropped per doubling, floor (two's complement)
  const q = [0, 1, 511, -511, 512, 513, 1023, 1024, 1025, 2047, 4095, 8191, 16383, 16384, 32767, -1, -513, -16385].map(v => x.nk_dacq(v));
  assert.deepEqual(q, [0, 1, 511, -511, 512, 512, 1022, 1024, 1024, 2044, 4088, 8176, 16352, 16384, 32704, -1, -514, -16448]);
  // the chip's own YM3012 output equals the float DAC applied to the clean sum, two / one frames later (so the wrapper's YM3012 mode is the chip's)
  const run = dac => { x.nk_init(0); x.nk_dac(dac); const P = { a: 4, fb: 6, ops: [op({ 3: 10, 6: 10 }), op(), op({ 3: 10, 6: 10 }), op()] };
    for (const [r, v] of E.nkmRegs(layer(P))) x.nk_write(r, v);
    const p = E.nkmPitch(440); x.nk_write(0x28 + 7, p.kc); x.nk_write(0x30 + 7, p.kf << 2); x.nk_flush(); x.nk_write(0x08, 0x78 | 7); x.nk_flush();
    x.nk_chip(1500); return Int16Array.from(new Int16Array(x.memory.buffer, x.nk_chip_out(), 3000)); };
  const clean = run(1), dacd = run(0);   // nk_dac(0) is the YM3012 mode
  let exact = 0, n = 0; for (let i = 600; i < 1400; i++) { n++; if (dacd[2 * (i + 2)] === x.nk_dacq(clean[2 * i]) && dacd[2 * (i + 1) + 1] === x.nk_dacq(clean[2 * i + 1])) exact++; }   // the chip's DAC output comes two frames (left) and one frame (right) after the sum: the two channels' sums end half a frame apart
  assert.equal(exact, n, 'YM3012 == float DAC of the clean sum');
  let diff = 0; for (let i = 600; i < 1400; i++) if (dacd[2 * i] !== clean[2 * i]) diff++;
  assert.ok(diff > 0.3 * n, 'the two modes differ: ' + diff + ' of ' + n);
});
test('the DAC switch is read from the layer (default YM3012) and set per render; Clean differs a little on a loud note, not on a quiet tail', () => {
  const P = { a: 7, fb: 0, ops: [op({ 3: 4 }), mute, mute, mute] };
  const L = layer(P); assert.equal(L.mDac, undefined, 'a layer without the field is YM3012');
  const a = render(L, 0.3, { f: 55 }), b = render(layer(P, { mDac: 1 }), 0.3, { f: 55 }), a2 = render(L, 0.3, { f: 55 });
  assert.deepEqual(Array.from(a.subarray(2000, 2200)), Array.from(a2.subarray(2000, 2200)), 'a Clean layer between does not change the YM3012 one');
  assert.notDeepEqual(Array.from(a.subarray(2000, 2200)), Array.from(b.subarray(2000, 2200)));
  // the float DAC is exact below 512 of 32768 and loses one more LSB per doubling: its error is a constant fraction (about 1/512) of a loud note, nothing on a quiet tail
  const d = rms(a.map((v, i) => v - b[i]), 4800, 14400) / rms(b, 4800, 14400);
  assert.ok(d > 1e-4 && d < 0.03, 'the truncation is a small, measurable share of a loud note (the chip’s DAC also comes two frames after the sum): ' + d.toExponential(2));
  assert.ok(Math.abs(rms(a, 4800, 14400) / rms(b, 4800, 14400) - 1) < 0.02, 'as loud');
  const Qq = { a: 7, fb: 0, ops: [op({ 3: 60 }), mute, mute, mute] }, qa = render(layer(Qq), 0.3, { f: 55 }), qb = render(layer(Qq, { mDac: 1 }), 0.3, { f: 55 });
  assert.ok(rms(qb, 4800, 14400) > 1e-5 && rms(qa.map((v, i) => v - qb[i]), 4800, 14400) < 0.03 * rms(qb, 4800, 14400), 'a quiet tail is below the DAC steps: the same in both');
});

// ---- the shared resampler ----
test('the resampler is shared: the OPM, OPN2 and OPL3 modules give identical output for the same kernel and input', () => {
  const ld = f => new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(ROOT, f))), {}).exports;
  const o3 = ld('nuked-opl3/nuked-opl3.wasm'), o2 = ld('nuked-opn2/nuked-opn2.wasm'), om = inst.exports, N = 1500;
  for (const f of ['opl3', 'opn2', 'opm']) assert.match(read('dsp/nuked-' + f + '/nuked_wasm.c'), /#include "chip_resample\.h"/);
  const run = x => {
    x.nk_init(0); E.nkSetup(x, SR, 55930.39);
    const inp = new Float32Array(x.memory.buffer, x.nk_rs_in(), N * 2), out = new Float32Array(x.memory.buffer, x.nk_out(), 2048 * 2);
    for (let i = 0; i < N; i++) { const v = Math.sin(i * 0.3) * 0.5 + Math.sin(i * 1.7) * 0.2; inp[2 * i] = v; inp[2 * i + 1] = -v; }
    const n = x.nk_rs_block(N, 1400); return [n, Array.from(out.subarray(0, 2 * n))];
  };
  const [n3, a3] = run(o3), [n2, a2] = run(o2), [nm, am] = run(om);
  assert.equal(nm, n3); assert.equal(n2, n3); assert.ok(nm > 1000); assert.deepEqual(am, a3); assert.deepEqual(a2, a3);
  const tab = new Float32Array(257 * 96); E.nkKernel(tab, SR, E.NKM_RATE);
  for (let p = 0; p <= 256; p += 64) { let s = 0; for (let k = 0; k < 96; k++) s += tab[p * 96 + k]; assert.ok(Math.abs(s - 1) < 1e-5, 'unity at DC, row ' + p); }
});
test('the chip runs at 32 clocks per output frame: 55930 Hz', () => {
  // a pitch the chip makes at a known rate: raw frames (no resampling) of a 1 kHz tone have a period of 55930.39 / 1000 frames
  const x = inst.exports; x.nk_init(0); x.nk_dac(1);
  for (const [r, v] of E.nkmRegs(layer({ a: 7, fb: 0, ops: [op(), mute, mute, mute] }))) x.nk_write(r, v);
  const f = 1000, p = E.nkmPitch(f); x.nk_write(0x28 + 7, p.kc); x.nk_write(0x30 + 7, p.kf << 2); x.nk_flush(); x.nk_write(0x08, 0x78 | 7); x.nk_flush();
  x.nk_chip(2048); const v = new Int16Array(x.memory.buffer, x.nk_chip_out(), 4096); let n = 0, first = -1, last = -1;
  for (let i = 100; i < 2000; i++) if (v[2 * (i - 1)] <= 0 && v[2 * i] > 0) { n++; if (first < 0) first = i; last = i; }
  const hz = (n - 1) * E.NKM_RATE / (last - first); assert.ok(Math.abs(hz - 1000) < 12, 'raw chip frames at ' + E.NKM_RATE.toFixed(2) + ' Hz: ' + hz.toFixed(1));
});

// ---- the app side ----
test('presets: eight OPM patches (bass, brass, lead, bell, organ, kick, snare, hat), all sound, in the Synth presets menu and the layer presets', () => {
  const names = E.OPM_PRESETS.map(q => q[0]); assert.equal(names.length, 8);
  for (const w of ['bass', 'brass', 'lead', 'bell', 'organ', 'kick', 'snare', 'hat']) assert.ok(names.some(n => n.includes(w)), w);
  assert.equal(E.OPM_PRESETS.filter(q => q[3]).length, 3);
  for (const [n, p, x, drum] of E.OPM_PRESETS) {
    const L = Object.assign({ mode: drum ? 'AHD' : 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 }, E.nkmPatch(p), x), v = drum ? E.PD(n, [L], { len: 2 }) : E.PS(n, [L], { len: 3, gate: 500 });
    const a = E.renderVoice(v, SR, null, 0); assert.ok(finite(a) && peak(a) > 0.1 && peak(a) <= 1.2, n + ' peak ' + peak(a));
  }
  const html = read('index.html');
  assert.match(html, /\['OPM', OPM_PRESETS\.map\(/); assert.match(html, /'OPM layers', OPM_PRESETS/); assert.match(html, /'OPM drum layers', OPM_PRESETS/);
});
test('through the whole voice renderer: an OPM layer renders, releases at the pad\'s Gate, and is not silent', () => {
  const L = Object.assign({ mode: 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 }, layer({ a: 7, fb: 0, ops: [op({ 9: 9 }), mute, mute, mute] }));
  const v = E.PS('nkm', [L], { len: 3, gate: 500 }), a = E.renderVoice(v, SR, null, 0), secs = a.length / SR;
  assert.ok(finite(a) && peak(a) > 0.1 && peak(a) <= 1 && win(a, 0.3, 0.45) > 0.1 && secs > 0.5 && secs < 0.9, 'secs ' + secs);
});
test('without the module the layer is silent and nothing throws', () => {
  E.nkmAttach(null);
  try { assert.equal(peak(render(layer(sineAll(7)), 0.1)), 0); } finally { E.nkmAttach(inst); }
});
test('fields appear only on an OPM layer (nkmEnsure), one operator at a time in the UI, the section is "FM OPM"', () => {
  const html = read('index.html');
  const L = { type: 'nkopm' }; E.nkmEnsure(L); assert.equal(Object.keys(L).length, 1 + 10 + 44);
  for (const k of ['m1M', 'm1D', 'm1E', 'm1L', 'm1K', 'm1A', 'm1R', 'm1S', 'm1Y', 'm1Q', 'm1T', 'm4T', 'mChp', 'mDac', 'mLfr', 'mLfw', 'mPmd', 'mAmd', 'mPms', 'mAms', 'mNoi', 'mNfq']) assert.ok(k in L, k);
  assert.equal(E.freshLayer().m1M, undefined, 'other layers do not grow');
  assert.match(html, /section\('FM OPM', \['mChp', 'ymC', 'mDac', 'mLfr', 'mLfw', 'mPmd', 'mAmd', 'mPms', 'mAms', 'mNoi', 'mNfq'\]/);
  assert.match(html, /P\.mDac = \{l:'DAC'/); assert.match(html, /P\.mLfw = \{l:'LFO wave'/); assert.match(html, /P\.mNoi = \{l:'Noise \(op 4\)'/);
  const t = E.TYPES.find(x => x.id === 'nkopm'); assert.ok(t && t.name === 'OPM (Nuked)' && t.fam === 'fm' && t.a === 'Algorithm' && t.b === 'Feedback');
  assert.equal(t.fb(1), 'FB 7'); assert.match(t.fa(1), /^ALG 7/);
});
test('registered: shortcut, credit, notices, cache list, Worker hand-off, one BUILD, the same build in sw.js', () => {
  const html = read('index.html');
  assert.match(html, /'L:nkopm':\{type:'nkopm', name:chipName\('OPM', 'Nuked', 'render'\), short:chipShort\('OPM', 'Nuked', 'render'\), tab:'FM OPM', about:'real YM2151 chip emulation \(Nuked\) · Layers shortcut'\}/);
  assert.match(html, /nkopm:'OPM: Nuked OPM by Nuke\.YKT \(LGPL-2\.1\+\), a separate replaceable module'/);
  assert.match(html, /nkmAttach\(await WebAssembly\.instantiate\(m\.nkm, \{\}\)\)/, 'the Worker instantiates the module');
  assert.match(html, /nkm:nkmMod \|\| null/, 'the page hands the compiled module to the Worker');
  assert.match(html, /NUKED_OPM_WASM = 'nuked-opm\/nuked-opm\.wasm\?v=1'/);
  assert.match(html, /!\(NKM && !PW\.nkm && v\.layers\.some\(l => l\.on && l\.type === 'nkopm'\)\)/);
  assert.match(read('sw.js'), /'\.\/nuked-opm\/nuked-opm\.wasm\?v=1'/);
  const tp = read('THIRD_PARTY_NOTICES.md');
  assert.match(tp, /Nuked OPM/); assert.match(tp, /LGPL-2\.1/); assert.match(tp, /github\.com\/nukeykt\/Nuked-OPM/); assert.match(tp, /replaceable/i);
  const ho = read('HANDOVER.md'); assert.match(ho, /LGPL obligations \(Nuked OPL3, OPN2 and OPM\)/); assert.match(ho, /Nuked OPM \(build 850\)/);
  assert.equal((html.match(/^const BUILD = \d+;/gm) || []).length, 1, 'exactly one const BUILD line');
  const b = html.match(/^const BUILD = (\d+);/m)[1];
  assert.match(read('sw.js'), new RegExp("const CACHE = 'thunderplus-v" + b + "'"));
  assert.match(read('sw.js'), new RegExp('seq-core\\.js\\?v=' + b + '-'));
  assert.match(html, /\[850, '17 Dec', \['New layer engine OPM \(Nuked\)/);
});
test('OPNB (Nuked) is not shipped: upstream Nuked-OPNB cannot make sound yet, so there is no layer type, shortcut or module for it', () => {
  const html = read('index.html');
  assert.equal(E.TYPES.some(t => /opnb/i.test(t.id)), false);
  assert.doesNotMatch(html, /nkopnb/); assert.equal(fs.existsSync(path.join(ROOT, 'nuked-opnb')), false); assert.equal(fs.existsSync(path.join(ROOT, 'dsp/nuked-opnb')), false);
  assert.match(read('HANDOVER.md'), /Nuked-OPNB/);
});
test('the engine golden list names the type as covered here', () => {
  assert.ok(G.NOT_COVERED ? G.NOT_COVERED.some(x => /nkopm/.test(x.what)) : /nkopm/.test(read('tools/engine-golden.js')));
});
test('CPU: seconds of voice per second of CPU (the chip clocked 32 x per frame, the DAC and the sinc resampler)', () => {
  const L = layer({ a: 4, fb: 5, ops: [op({ 3: 10 }), op(), op({ 3: 10 }), op()] });
  render(L, 0.5);   // warm up
  const t0 = process.hrtime.bigint(); render(L, 10); const ms = Number(process.hrtime.bigint() - t0) / 1e6;
  console.log(`# nkopm: ${ms.toFixed(0)} ms CPU for 10 voice-seconds at 48 kHz (${(ms / 10).toFixed(1)} ms per voice-second)`);
  assert.ok(ms / 10 < 2000, 'under 2 s per voice-second (only catches a runaway; CI runners share cores): ' + ms / 10);
});

// ---- the real page (opt-in: TP_BROWSER_TESTS=1): the shortcut, the FM OPM section, the module loaded and sounding ----
const PWJ = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skipB = !process.env.TP_BROWSER_TESTS || !PWJ ? 'opt-in: TP_BROWSER_TESTS=1' : false;
for (const [name, w, h, touch, storage] of [['843x543 touch Flat grip', 843, 543, true, { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' }], ['1280x800 desktop', 1280, 800, false, {}]]) {
  test(name + ': OPM shortcut -> one nkopm layer, FM OPM section with one operator at a time, the module loaded, a note sounds', { skip: skipB, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PWJ;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
    const ev = s => app(B.page, s);
    try {
      await ev("setView('synth'); 0"); await B.page.waitForTimeout(1500);
      await ev("setEngine('L:nkopm'); 0"); await B.page.waitForTimeout(400);
      const s = JSON.parse(await ev("JSON.stringify({on: V().layers.filter(l => l.on).map(l => l.type), key: engineKeyOf(V()), opm: !opmSec.hidden, opn: !opnSec.hidden, note: nkmNote.textContent})"));
      assert.deepEqual(s.on, ['nkopm']); assert.equal(s.key, 'L:nkopm'); assert.equal(s.opm, true); assert.equal(s.opn, false);
      assert.match(s.note, /Chip: Nuked OPM v1\.0/, 'the module loaded in the page: ' + s.note);
      const hid = JSON.parse(await ev("JSON.stringify([1,2,3,4].map(k => { opmOp = k; opmUpd(); return [1,2,3,4].map(j => { const r = [...opmSec.querySelectorAll('.row')].find(x => x.textContent.startsWith('Op ' + j + ' Mult')); return r ? !r.hidden : null; }); }))"));
      for (let k = 0; k < 4; k++) assert.deepEqual(hid[k], [0, 1, 2, 3].map(j => j === k), 'operator ' + (k + 1) + ' only');
      const pk = JSON.parse(await ev("JSON.stringify((() => { const p = OPM_PRESETS[0], L = Object.assign({}, nkmPatch(p[1]), p[2]); const o = nkmOsc(L, 48000, L.a, L.b, Infinity); let m = 0, ok = true; for (let i = 0; i < 24000; i++){ if (!(i & 15)) o.blk(0, 1, 110 / 48000); const v = o.s(); if (!isFinite(v)) ok = false; m = Math.max(m, Math.abs(v)); } return {m, ok}; })())"));
      assert.ok(pk.ok && pk.m > 0.1 && pk.m < 1.3, 'peak ' + pk.m);
      assert.equal(await ev("!NKM || PW.nkm === true || PW.w == null || PW.ready === false"), true);
      const errs = B.errors.filter(e => !/MIDI|AudioContext|favicon|Failed to load/i.test(e)); assert.deepEqual(errs, []);
    } finally { await B.close(); }
  });
}
