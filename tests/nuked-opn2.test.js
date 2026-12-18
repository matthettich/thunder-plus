// OPN2 (Nuked): the layer type "nkopn2" (index.html: nkoOsc, nkoRegs, nkoPitch) driving Nuked OPN2 v1.0.9 as its own WebAssembly module
// (nuked-opn2/nuked-opn2.wasm, built from dsp/nuked-opn2/). Loaded the way tests/nuked-opl3.test.js loads OPL3 (Nuked); the module is read and
// attached here (nkoAttach), as the page and the render Worker do. Writes no files and calls no git.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const G = require('../tools/engine-golden');
const E = G.engine();
const ROOT = path.resolve(__dirname, '..');
const SR = 48000;
const mod = new WebAssembly.Module(fs.readFileSync(path.join(ROOT, 'nuked-opn2/nuked-opn2.wasm')));
const inst = new WebAssembly.Instance(mod, {});
const plain = x => JSON.parse(JSON.stringify(x));
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');
E.nkoAttach(inst);

// ops = [mul, dt, tl, ks, ar, d1r, d2r, d1l, rr, am, ssg]
const op = (o = {}) => Object.assign([1, 0, 0, 0, 31, 0, 0, 0, 7, 0, 0], o);
const mute = [1, 0, 127, 0, 31, 0, 0, 0, 7, 0, 0];
const layer = (p, extra) => Object.assign(E.nkoPatch(p), extra || {});
function render(L, secs, o = {}) {
  const f = o.f || 220, sr = o.sr || SR, out = new Float32Array(Math.round(secs * sr));
  const w = E.nkoOsc(L, sr, L.a, L.b, o.gate == null ? Infinity : o.gate);
  for (let i = 0; i < out.length; i++) { if ((i & 15) === 0) w.blk(i / sr, 1, (o.fAt ? o.fAt(i / sr) : f) / sr); out[i] = w.s(); }
  return out;
}
const rms = (a, i0, i1) => { let s = 0; for (let i = i0; i < i1; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, i1 - i0)); };
const win = (a, t0, t1, sr = SR) => rms(a, Math.round(t0 * sr), Math.round(t1 * sr));
const peak = a => { let m = 0; for (const x of a) m = Math.max(m, Math.abs(x)); return m; };
const finite = a => { for (const x of a) if (!Number.isFinite(x)) return false; return true; };
const sineAll = (alg, extra) => ({ a: alg, fb: 0, ops: [op(), op(), op(), op()], ...extra });

test('the module is its own file: no imports, only the nk_* calls and its memory; small', () => {
  assert.deepEqual(WebAssembly.Module.imports(mod), []);
  assert.deepEqual(WebAssembly.Module.exports(mod).map(e => e.name).sort(), ['memory', 'nk_chip', 'nk_chip_out', 'nk_dac', 'nk_flush', 'nk_init', 'nk_kernel', 'nk_out', 'nk_render', 'nk_rs_block', 'nk_rs_in', 'nk_step', 'nk_write']);
  assert.ok(fs.statSync(path.join(ROOT, 'nuked-opn2/nuked-opn2.wasm')).size < 64 * 1024);
});

test('Nuked OPN2 is vendored unchanged, with its licence; its build script is its own and nothing else builds it', () => {
  const h = f => crypto.createHash('sha256').update(fs.readFileSync(path.join(ROOT, 'dsp/nuked-opn2', f))).digest('hex');
  // sha256 of Nuked-OPN2 v1.0.9 as cloned (335747d): update these when the library is re-vendored
  assert.equal(h('ym3438.c'), '8fa385546f0f2d1c975d097002af00cd729ae2ae097c068e9c883ce08ddf3a76');
  assert.equal(h('ym3438.h'), '8e60e35f77049d0e600ad1a47bfc3dfc8b832483e614104473a83c1f33cd7189');
  assert.equal(h('LICENSE'), '20c17d8b8c48a600800dfd14f95d5cb9ff47066a9641ddeab48dc54aec96e331');
  assert.match(read('dsp/nuked-opn2/LICENSE'), /GNU LESSER GENERAL PUBLIC LICENSE\s+Version 2\.1/);
  assert.match(read('dsp/nuked-opn2/ym3438.h'), /version: 1\.0\.9/);
  assert.match(read('dsp/nuked-opn2/build.sh'), /nuked-opn2\.wasm/);
  for (const f of ['dsp/build.sh', 'lxr/build.sh', 'dsp/tfx/build.sh', 'dsp/nuked-opl3/build.sh']) assert.doesNotMatch(read(f), /opn2|ym3438/i, f);
  assert.doesNotMatch(read('dsp/nuked-opn2/build.sh'), /opl3/i);
});

test('a patch makes sound: finite, a sensible level, deterministic (the chip is re-initialised per voice)', () => {
  const L = layer({ a: 4, fb: 5, ops: [op({ 2: 30, 5: 8 }), op({ 5: 6 }), op({ 2: 30, 5: 8 }), op({ 5: 6 })] });
  const a = render(L, 1), b = render(L, 1);
  assert.ok(finite(a) && peak(a) > 0.2 && peak(a) <= 1.3, 'peak ' + peak(a));
  assert.deepEqual(Array.from(a.subarray(0, 4000)), Array.from(b.subarray(0, 4000)));
  assert.ok(win(a, 0.05, 0.3) > 0.02);
});

test('key-off at the pad\'s Gate releases the note; a one-shot (no gate) never releases', () => {
  const L = layer({ a: 7, fb: 0, ops: [op({ 8: 8 }), mute, mute, mute] });   // one carrier, release rate 8 (about 0.1 s)
  const held = render(L, 1.2), rel = render(L, 1.2, { gate: 0.5 });
  assert.ok(win(held, 0.9, 1.1) > 0.3 && win(rel, 0.4, 0.5) > 0.3, 'sustained before the gate');
  assert.ok(win(rel, 1.0, 1.2) < 0.01 * win(rel, 0.4, 0.5), 'silent after the release: ' + win(rel, 1.0, 1.2));
  assert.ok(win(held, 1.0, 1.2) > 0.9 * win(held, 0.4, 0.5), 'no gate: no release');
  // the release starts at the gate, not before and not much after
  assert.ok(win(rel, 0.45, 0.499) > 0.3 && win(rel, 0.55, 0.65) < 0.5 * win(rel, 0.4, 0.5));
});

test('all 8 algorithms are non-silent and differ from each other', () => {
  const rm = [];
  for (let alg = 0; alg < 8; alg++) {
    const a = render(layer(sineAll(alg, { fb: 2, ops: [op({ 2: 20 }), op({ 0: 2, 2: 10 }), op({ 0: 3, 2: 10 }), op({ 2: 0 })] })), 0.4);
    assert.ok(finite(a) && win(a, 0.05, 0.35) > 0.03, 'algorithm ' + alg + ' rms ' + win(a, 0.05, 0.35));
    rm.push(Array.from(a.subarray(2400, 2600)));
  }
  for (let i = 0; i < 8; i++) for (let j = i + 1; j < 8; j++) assert.notDeepEqual(rm[i], rm[j], i + ' vs ' + j);
  // carriers: algorithms 0..3 one, 4 two, 5 / 6 three, 7 four: with every operator at TL 0 the more carriers, the louder the chip, but the layer's 1 / sqrt(n) keeps them comparable
  assert.deepEqual(plain(E.NKO_CARRIERS), [1, 1, 1, 1, 2, 3, 3, 4]);
  for (let alg = 0; alg < 8; alg++) { const a = render(layer(sineAll(alg)), 0.3); assert.ok(peak(a) < 1.6, 'algorithm ' + alg + ' peak ' + peak(a)); }
});

test('register mapping for a known patch: the YM2612 port-0 channel-1 registers', () => {
  const L = layer({ a: 5, fb: 6, lfo: 3, ams: 2, fms: 4, ops: [
    [3, -2, 25, 1, 31, 10, 4, 5, 6, 1, 0],   // dt -2 -> register value 4 + 2 = 6
    [1, 3, 127, 3, 20, 0, 0, 15, 15, 0, 5],  // ssg-eg mode 4 -> 0x08 | 4
    [15, 0, 0, 0, 1, 31, 31, 0, 0, 0, 1],
    [0, -3, 64, 2, 17, 12, 9, 7, 3, 1, 8]] });
  assert.deepEqual(plain(E.nkoRegs(L)), [
    [0x22, 0x08 | 2],
    [0x30, (6 << 4) | 3], [0x40, 25], [0x50, (1 << 6) | 31], [0x60, (1 << 7) | 10], [0x70, 4], [0x80, (5 << 4) | 6], [0x90, 0],
    [0x38, (3 << 4) | 1], [0x48, 127], [0x58, (3 << 6) | 20], [0x68, 0], [0x78, 0], [0x88, (15 << 4) | 15], [0x98, 0x08 | 4],
    [0x34, 15], [0x44, 0], [0x54, 1], [0x64, 31], [0x74, 31], [0x84, 0], [0x94, 0x08 | 0],
    [0x3C, (7 << 4) | 0], [0x4C, 64], [0x5C, (2 << 6) | 17], [0x6C, (1 << 7) | 12], [0x7C, 9], [0x8C, (7 << 4) | 3], [0x9C, 0x08 | 7],
    [0xB0, (6 << 3) | 5], [0xB4, 0xC0 | (2 << 4) | 4]]);
  // LFO off writes 0 to 0x22
  assert.deepEqual(plain(E.nkoRegs(layer({ a: 0, fb: 0, ops: [op(), op(), op(), op()] })))[0], [0x22, 0]);
  // pitch: block + 11-bit F-number, f = fn * 53267.04 / 2^(21 - block)
  assert.deepEqual(plain(E.nkoPitch(440)), { b: 4, fn: 1083 });
  for (const f of [30, 110, 440, 1760, 5000]) { const p = E.nkoPitch(f); assert.ok(p.fn >= 1 && p.fn <= 2047 && Math.abs(1200 * Math.log2(p.fn * E.NKO_RATE / 2 ** (21 - p.b) / f)) < 3, f + ' Hz'); }
  assert.ok(Math.abs(E.NKO_RATE - 53693175 / 7 / 144) < 1e-9 && Math.abs(E.NKO_RATE - 53267.04) < 0.01);
  assert.deepEqual(plain(E.nkoPitch(12000)), { b: 7, fn: 2047 });
});

test('the registers reach the chip: LFO + FMS / AMS change the sound, detune changes the pitch, TL and SSG-EG change the level', () => {
  const base = { a: 7, fb: 0, ops: [op(), mute, mute, mute] };
  const a = render(layer(base), 0.6), v = render(layer({ ...base, lfo: 8, fms: 7 }), 0.6), t = render(layer({ ...base, lfo: 8, ams: 3, ops: [op({ 9: 1 }), mute, mute, mute] }), 0.6);
  const jit = s => { const d = []; let last = -1; for (let i = 4801; i < 28800; i++) if (s[i - 1] <= 0 && s[i] > 0) { if (last >= 0) d.push(i - last); last = i; } const m = d.reduce((x, y) => x + y, 0) / d.length; return Math.sqrt(d.reduce((x, y) => x + (y - m) ** 2, 0) / d.length) / m; };
  assert.ok(jit(v) > 0.01 && jit(a) < 0.002, 'vibrato: the period moves with the LFO ' + jit(v).toFixed(4) + ' vs ' + jit(a).toFixed(4));
  const e = (s) => { const r = []; for (let i = 0; i < 100; i++) r.push(win(s, 0.1 + i * 0.001, 0.105 + i * 0.001)); return Math.max(...r) / Math.min(...r); };   // 5 ms windows (a period of the 220 Hz tone), the LFO (69 Hz) is 14.5 ms
  assert.ok(e(t) > 1.5 && e(a) < 1.2, 'tremolo: the level moves with the LFO ' + e(t).toFixed(2) + ' vs ' + e(a).toFixed(2));
  const g0 = render(layer({ ...base, ops: [op({ 5: 16, 7: 15 }), mute, mute, mute] }), 0.6), g1 = render(layer({ ...base, ops: [op({ 5: 16, 7: 15, 10: 1 }), mute, mute, mute] }), 0.6);   // SSG-EG mode 0 (repeating down saw) vs off
  assert.ok(rms(g0.map((x, i) => x - g1[i]), 4800, 28000) > 0.05, 'SSG-EG reaches the chip');
  const q = render(layer({ ...base, ops: [op({ 2: 40 }), mute, mute, mute] }), 0.3);
  assert.ok(win(q, 0.05, 0.25) < 0.2 * win(a, 0.05, 0.25) && win(q, 0.05, 0.25) > 0.01, 'TL 40 is about -30 dB');
  const zc = (s) => { let n = 0; for (let i = 4801; i < 28800; i++) if (s[i - 1] <= 0 && s[i] > 0) n++; return n / 0.5; };
  const d = render(layer({ ...base, ops: [op({ 1: 3, 0: 8 }), mute, mute, mute] }), 0.6);
  assert.ok(zc(d) > 8 * 220 * 0.99 && zc(d) < 8 * 220 * 1.03, 'MUL 8 is 8 x: ' + zc(d));
});

test('pitch: block + F-number land within a few cents of the note from 55 Hz to 1760 Hz at three sample rates', () => {
  const zc = (a, sr) => { let n = 0, first = -1, last = -1; for (let i = 1; i < a.length; i++) if (a[i - 1] <= 0 && a[i] > 0) { n++; if (first < 0) first = i; last = i; } return (n - 1) * sr / (last - first); };
  const L = layer({ a: 7, fb: 0, ops: [op(), mute, mute, mute] });
  for (const f of [55, 220, 880, 1760]) for (const sr of [44100, 48000, 96000]) {
    const a = render(L, 0.5, { f, sr }), got = zc(a.subarray(Math.round(sr * 0.05)), sr), cents = Math.abs(1200 * Math.log2(got / f));
    assert.ok(cents < 3, `${f} Hz at ${sr}: ${got.toFixed(2)} Hz, ${cents.toFixed(2)} cents`);
  }
  const a = render(L, 0.6, { fAt: t => (t < 0.3 ? 220 : 440) });
  const z = (s, e) => { let n = 0; for (let i = Math.round(s * SR) + 1; i < Math.round(e * SR); i++) if (a[i - 1] <= 0 && a[i] > 0) n++; return n / (e - s); };
  assert.ok(Math.abs(z(0.1, 0.28) - 220) < 6 && Math.abs(z(0.35, 0.58) - 440) < 8, 'a bend moves the pitch');
});

// ---- the DAC stage ----
// DAC test mode: register 0x2B bit 7 plays the DAC byte (0x2A) on channel 6 (pan 0xB6). The byte is (data ^ 0x80) << 1 as a signed 9-bit value,
// so 0x7F is -2, 0x80 is 0 and 0x81 is +2: the chip's output right across zero.
function dacFrame(mode, byte) {
  const x = inst.exports; x.nk_init(); x.nk_dac(mode);
  x.nk_write(0x2B, 0x80); x.nk_write(0xB6, 0xC0); x.nk_write(0x2A, byte);
  x.nk_flush(); x.nk_chip(1); x.nk_chip(1);
  const v = new Int16Array(x.memory.buffer, x.nk_chip_out(), 2); return v[0];
}
test('YM2612 ladder: the DAC output steps by a known extra amount where the signal crosses zero; the YM3438 stays linear', () => {
  const s = (mode, b) => dacFrame(mode, b);
  // YM3438 (chip type 0): the output is 3 x the 9-bit value (three of every four slot cycles carry it): +2 per byte step is +6
  const lin = [0x7D, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0x83].map(b => s(1, b));
  for (let i = 1; i < lin.length; i++) assert.equal(lin[i] - lin[i - 1], 6, 'YM3438 linear at ' + i);
  // YM2612: x3 on the one cycle that carries the value, and +-1 (x3, three cycles) on the others by the sign: out >= 0 reads 3 (out + 1) + 9, out < 0 reads 3 out - 9
  const lad = [0x7D, 0x7E, 0x7F, 0x80, 0x81, 0x82, 0x83].map(b => s(0, b));
  assert.equal(lad[4] - lad[3], 6); assert.equal(lad[3] - lad[2], 6 + 21, 'the crossover step is 21 more than the linear 6 (27)');
  assert.equal(lad[2] - lad[1], 6); assert.equal(lad[5] - lad[4], 6);
  // the same signal in the two modes differs on a loud passage too (full chip rendering, layer fields)
  const P = { a: 4, fb: 6, ops: [op({ 2: 10, 5: 10 }), op(), op({ 2: 10, 5: 10 }), op()] };
  const y = render(layer(P, { nDac: 0 }), 0.4), c = render(layer(P, { nDac: 1 }), 0.4), k = render(layer(P, { nDac: 2 }), 0.4);
  assert.ok(finite(y) && finite(c) && finite(k) && peak(c) > 0.3);
  const d = y.map((v, i) => v - c[i]);
  assert.ok(rms(d, 4800, 19200) > 1e-3, 'YM2612 differs from YM3438: ' + rms(d, 4800, 19200));
  assert.ok(rms(d, 4800, 19200) < 0.1 * rms(c, 4800, 19200), 'but it is the same note');
  assert.notDeepEqual(Array.from(k.subarray(4800, 5000)), Array.from(c.subarray(4800, 5000)), 'Clean is not the YM3438 either');
  assert.ok(Math.abs(rms(k, 4800, 19200) / rms(c, 4800, 19200) - 1) < 0.02, 'but is as loud');
});
test('the DAC switch is read from the layer (default YM2612) and set before every render (the chip type is global in Nuked)', () => {
  const P = { a: 7, fb: 0, ops: [op({ 2: 30 }), mute, mute, mute] };
  const L = layer(P); assert.equal(L.nDac, undefined, 'a layer without the field is YM2612');
  const a = render(L, 0.3), b = render(layer(P, { nDac: 1 }), 0.3), a2 = render(L, 0.3);
  assert.deepEqual(Array.from(a.subarray(2000, 2200)), Array.from(a2.subarray(2000, 2200)), 'rendering a YM3438 layer between does not change the YM2612 one');
  assert.notDeepEqual(Array.from(a.subarray(2000, 2200)), Array.from(b.subarray(2000, 2200)));
  // a quiet tail: the ladder is a constant step around zero, a larger share of a quiet signal
  const q = { a: 7, fb: 0, ops: [op({ 2: 100 }), mute, mute, mute] }, qa = render(layer(q, { nDac: 0 }), 0.3), qb = render(layer(q, { nDac: 1 }), 0.3);
  assert.ok(rms(qb, 4800, 14400) > 1e-4 && rms(qa.map((v, i) => v - qb[i]), 4800, 14400) > 0.2 * rms(qb, 4800, 14400), 'on a quiet tail the ladder is a large share of the signal');
});

// ---- the shared resampler ----
test('the resampler is shared: the OPN2 and OPL3 modules give identical output for the same kernel and input', () => {
  const o3 = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(ROOT, 'nuked-opl3/nuked-opl3.wasm'))), {}).exports, o2 = inst.exports, N = 1500;
  assert.match(read('dsp/nuked-opn2/nuked_wasm.c'), /#include "chip_resample\.h"/); assert.match(read('dsp/nuked-opl3/nuked_wasm.c'), /#include "chip_resample\.h"/);
  const run = x => {
    x.nk_init(49716); E.nkSetup(x, SR, 53267.04);
    const inp = new Float32Array(x.memory.buffer, x.nk_rs_in(), N * 2), out = new Float32Array(x.memory.buffer, x.nk_out(), 2048 * 2);
    for (let i = 0; i < N; i++) { const v = Math.sin(i * 0.3) * 0.5 + Math.sin(i * 1.7) * 0.2; inp[2 * i] = v; inp[2 * i + 1] = -v; }
    const n = x.nk_rs_block(N, 1400); return [n, Array.from(out.subarray(0, 2 * n))];
  };
  const [n3, a3] = run(o3), [n2, a2] = run(o2);
  assert.equal(n2, n3); assert.ok(n2 > 1000); assert.deepEqual(a2, a3);
  // one kernel designer for both: the design is for any chip rate
  assert.ok(typeof E.nkKernel === 'function' && typeof E.nkSetup === 'function' && typeof E.nkStream === 'function');
  const tab = new Float32Array(257 * 96); E.nkKernel(tab, SR, E.NKO_RATE);
  for (let p = 0; p <= 256; p += 64) { let s = 0; for (let k = 0; k < 96; k++) s += tab[p * 96 + k]; assert.ok(Math.abs(s - 1) < 1e-5, 'unity at DC, row ' + p); }
});
test('the chip runs at 24 clocks per output frame: 53267 Hz', () => {
  // a pitch the chip makes at a known rate: raw frames (no resampling) of a 1 kHz tone have a period of 53267.04 / 1000 frames
  const x = inst.exports; x.nk_init(); x.nk_dac(1);
  for (const [r, v] of E.nkoRegs(layer({ a: 7, fb: 0, ops: [op(), mute, mute, mute] }))) x.nk_write(r, v);
  const p = E.nkoPitch(1000); x.nk_write(0xA4, (p.b << 3) | (p.fn >> 8)); x.nk_write(0xA0, p.fn & 255); x.nk_flush(); x.nk_write(0x28, 0xF0); x.nk_flush();
  x.nk_chip(2048); const v = new Int16Array(x.memory.buffer, x.nk_chip_out(), 4096), c = []; let n = 0, first = -1, last = -1;
  for (let i = 100; i < 2000; i++) if (v[2 * (i - 1)] <= 0 && v[2 * i] > 0) { n++; if (first < 0) first = i; last = i; }
  const hz = (n - 1) * E.NKO_RATE / (last - first); assert.ok(Math.abs(hz - 1000) < 10, 'raw chip frames at ' + E.NKO_RATE.toFixed(2) + ' Hz: ' + hz.toFixed(1));
});

// ---- the app side ----
test('presets: seven OPN2 patches (bass, brass, e-piano, bell, lead, kick, snare), all sound, in the Synth presets menu and the layer presets', () => {
  const names = E.OPN_PRESETS.map(q => q[0]); assert.equal(names.length, 7);
  for (const w of ['bass', 'brass', 'e-piano', 'bell', 'lead', 'kick', 'snare']) assert.ok(names.some(n => n.includes(w)), w);
  for (const [n, p, x, drum] of E.OPN_PRESETS) {
    const L = Object.assign({ mode: drum ? 'AHD' : 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 }, E.nkoPatch(p), x), v = drum ? E.PD(n, [L], { len: 2 }) : E.PS(n, [L], { len: 3, gate: 500 });
    const a = E.renderVoice(v, SR, null, 0); assert.ok(finite(a) && peak(a) > 0.1 && peak(a) <= 1.2, n + ' peak ' + peak(a));
  }
  const html = read('index.html');
  assert.match(html, /\['OPN2', OPN_PRESETS\.map\(/); assert.match(html, /'OPN2 layers', OPN_PRESETS/); assert.match(html, /'OPN2 drum layers', OPN_PRESETS/);
});
test('through the whole voice renderer: an OPN2 layer renders, releases at the pad\'s Gate, and is not silent', () => {
  const L = Object.assign({ mode: 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 }, layer({ a: 7, fb: 0, ops: [op({ 8: 9 }), mute, mute, mute] }));
  const v = E.PS('nko', [L], { len: 3, gate: 500 }), a = E.renderVoice(v, SR, null, 0), secs = a.length / SR;
  assert.ok(finite(a) && peak(a) > 0.1 && peak(a) <= 1 && win(a, 0.3, 0.45) > 0.1 && secs > 0.5 && secs < 0.9, 'secs ' + secs);
});
test('without the module the layer is silent and nothing throws', () => {
  E.nkoAttach(null);
  try { assert.equal(peak(render(layer(sineAll(7)), 0.1)), 0); } finally { E.nkoAttach(inst); }
});
test('fields appear only on an OPN2 layer (nkoEnsure), one operator at a time in the UI, the section is "FM OPN"', () => {
  const html = read('index.html');
  const L = { type: 'nkopn2' }; E.nkoEnsure(L); assert.equal(Object.keys(L).length, 1 + 4 + 44);
  for (const k of ['n1M', 'n1D', 'n1L', 'n1K', 'n1A', 'n1R', 'n1S', 'n1E', 'n1Q', 'n1T', 'n1G', 'n4G', 'nLfo', 'nAms', 'nFms', 'nDac']) assert.ok(k in L, k);
  assert.equal(E.freshLayer().n1M, undefined, 'other layers do not grow');
  assert.match(html, /section\('FM OPN', \['ynC', 'nLfo', 'nAms', 'nFms', 'nDac', 'ynD'\]/);
  assert.match(html, /P\.nDac = \{l:'DAC'/);
  const t = E.TYPES.find(x => x.id === 'nkopn2'); assert.ok(t && t.name === 'OPN2 (Nuked)' && t.fam === 'fm' && t.a === 'Algorithm' && t.b === 'Feedback');
  assert.equal(t.fb(1), 'FB 7'); assert.match(t.fa(1), /^ALG 7/); assert.match(t.fa(0), /^ALG 0/);
  assert.match(html, /P\[p \+ 'D'\] = \{l:nm \+ 'Detune', min:-3, max:3/); assert.match(html, /P\[p \+ 'L'\] = \{l:nm \+ 'Level \(TL\)', min:0, max:127/); assert.match(html, /P\[p \+ 'G'\] = \{l:nm \+ 'SSG-EG', min:0, max:8/); assert.match(html, /P\.nLfo = \{l:'LFO', min:0, max:8/);
});
test('registered: shortcut, credit, notices, cache list, Worker hand-off, one BUILD, the same build in sw.js', () => {
  const html = read('index.html');
  assert.match(html, /'L:nkopn2':\{type:'nkopn2', name:chipName\('OPN2', 'Nuked', 'render'\), short:chipShort\('OPN2', 'Nuked', 'render'\), tab:'FM OPN', about:'real YM2612 \/ YM3438 chip emulation \(Nuked\) · Layers shortcut'\}/);
  assert.match(html, /nkopn2:'OPN2: Nuked OPN2 by Nuke\.YKT \(LGPL-2\.1\+\), a separate replaceable module'/);
  assert.match(html, /nkoAttach\(await WebAssembly\.instantiate\(m\.nko, \{\}\)\)/, 'the Worker instantiates the module');
  assert.match(html, /nko:nkoMod \|\| null/, 'the page hands the compiled module to the Worker');
  assert.match(html, /NUKED_OPN2_WASM = 'nuked-opn2\/nuked-opn2\.wasm\?v=1'/);
  assert.match(html, /!\(NKO && !PW\.nko && v\.layers\.some\(l => l\.on && l\.type === 'nkopn2'\)\)/);
  assert.match(read('sw.js'), /'\.\/nuked-opn2\/nuked-opn2\.wasm\?v=1'/);
  const tp = read('THIRD_PARTY_NOTICES.md');
  assert.match(tp, /Nuked OPN2/); assert.match(tp, /LGPL-2\.1/); assert.match(tp, /github\.com\/nukeykt\/Nuked-OPN2/); assert.match(tp, /replaceable/i);
  const ho = read('HANDOVER.md'); assert.match(ho, /LGPL obligations \(Nuked OPL3(?: and Nuked OPN2|, OPN2 and OPM)\)/); assert.match(ho, /Nuked OPN2/);
  assert.equal((html.match(/^const BUILD = \d+;/gm) || []).length, 1, 'exactly one const BUILD line');
  const b = html.match(/^const BUILD = (\d+);/m)[1];
  assert.match(read('sw.js'), new RegExp("const CACHE = 'thunderplus-v" + b + "'"));
  assert.match(read('sw.js'), new RegExp('seq-core\\.js\\?v=' + b + '-'));
});
test('the engine golden list names the type as covered here', () => {
  assert.ok(G.NOT_COVERED ? G.NOT_COVERED.some(x => /nkopn2/.test(x.what)) : /nkopn2/.test(read('tools/engine-golden.js')));
});
test('CPU: seconds of voice per second of CPU (the chip clocked 24 x per frame, the DAC and the sinc resampler)', () => {
  const L = layer({ a: 4, fb: 5, ops: [op({ 2: 10 }), op(), op({ 2: 10 }), op()] });
  render(L, 0.5);   // warm up
  const t0 = process.hrtime.bigint(); render(L, 10); const ms = Number(process.hrtime.bigint() - t0) / 1e6;
  console.log(`# nkopn2: ${ms.toFixed(0)} ms CPU for 10 voice-seconds at 48 kHz (${(ms / 10).toFixed(1)} ms per voice-second)`);
  assert.ok(ms / 10 < 2000, 'under 2 s per voice-second (only catches a runaway; CI runners share cores): ' + ms / 10);
});

// ---- the real page (opt-in: TP_BROWSER_TESTS=1): the shortcut, the FM OPN section, the module loaded and sounding ----
const PWJ = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skipB = !process.env.TP_BROWSER_TESTS || !PWJ ? 'opt-in: TP_BROWSER_TESTS=1' : false;
for (const [name, w, h, touch, storage] of [['843x543 touch Flat grip', 843, 543, true, { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' }], ['475x694 touch', 475, 694, true, { 'thunderplus-platform-v1': 'mobile' }], ['1280x800 desktop', 1280, 800, false, null]]) {
  test(name + ': OPN2 shortcut -> one nkopn2 layer, FM OPN section with one operator at a time, the module loaded, a note sounds', { skip: skipB, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PWJ;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
    const ev = s => app(B.page, s);
    try {
      await ev("setView('synth'); 0"); await B.page.waitForTimeout(1500);
      await ev("setEngine('L:nkopn2'); 0"); await B.page.waitForTimeout(400);
      const s = JSON.parse(await ev("JSON.stringify({on: V().layers.filter(l => l.on).map(l => l.type), key: engineKeyOf(V()), opn: !opnSec.hidden, opl: !oplSec.hidden, note: nkoNote.textContent})"));
      assert.deepEqual(s.on, ['nkopn2']); assert.equal(s.key, 'L:nkopn2'); assert.equal(s.opn, true); assert.equal(s.opl, false);
      assert.match(s.note, /Chip: Nuked OPN2 v1\.0\.9/, 'the module loaded in the page: ' + s.note);
      const hid = JSON.parse(await ev("JSON.stringify([1,2,3,4].map(k => { opnOp = k; opnUpd(); return [1,2,3,4].map(j => { const r = [...opnSec.querySelectorAll('.row')].find(x => x.textContent.startsWith('Op ' + j + ' Mult')); return r ? !r.hidden : null; }); }))"));
      for (let k = 0; k < 4; k++) assert.deepEqual(hid[k], [0, 1, 2, 3].map(j => j === k), 'operator ' + (k + 1) + ' only');
      // a preset layer through the page's own engine: not silent, finite
      const pk = JSON.parse(await ev("JSON.stringify((() => { const p = OPN_PRESETS[0], L = Object.assign({}, nkoPatch(p[1]), p[2]); const o = nkoOsc(L, 48000, L.a, L.b, Infinity); let m = 0, ok = true; for (let i = 0; i < 24000; i++){ if (!(i & 15)) o.blk(0, 1, 110 / 48000); const x = o.s(); if (!isFinite(x)) ok = false; m = Math.max(m, Math.abs(x)); } return {m, ok}; })())"));
      assert.ok(pk.ok && pk.m > 0.1 && pk.m < 1.3, 'peak ' + pk.m);
      // the worker route: the page's renderer can use it (the Worker got the module)
      assert.equal(await ev("!NKO || PW.nko === true || PW.w == null || PW.ready === false"), true);
      const errs = B.errors.filter(e => !/MIDI|AudioContext|favicon|Failed to load/i.test(e)); assert.deepEqual(errs, []);
    } finally { await B.close(); }
  });
}
