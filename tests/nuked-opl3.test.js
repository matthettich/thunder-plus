// OPL3 (Nuked): the layer type "nkopl" (index.html: nkOsc, nkRegs, nkPitch) driving Nuked OPL3 v1.8 as its own WebAssembly module
// (nuked-opl3/nuked-opl3.wasm, built from dsp/nuked-opl3/). The engine is loaded the way tests/fm-opl.test.js loads it; the module is read and
// attached here (nkAttach), as the page and the render Worker do. Writes no files and calls no git.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const G = require('../tools/engine-golden');
const E = G.engine();
const ROOT = path.resolve(__dirname, '..');
const SR = 48000;
const mod = new WebAssembly.Module(fs.readFileSync(path.join(ROOT, 'nuked-opl3/nuked-opl3.wasm')));
const inst = new WebAssembly.Instance(mod, {});
const plain = x => JSON.parse(JSON.stringify(x));   // the engine runs in a vm context: compare plain copies
const html0 = () => fs.readFileSync(path.join(ROOT, 'index.html'), 'utf8');
const read = f => fs.readFileSync(path.join(ROOT, f), 'utf8');

// a patch as the layer holds it: ops = [mult, wave, tl, ksl, ar, dr, sl, rr, sustain, ksr, am, vib]
const sine = (o = {}) => Object.assign([1, 0, 0, 0, 15, 0, 0, 7, 1, 0, 0, 0], o);
const closed = [1, 0, 63, 0, 0, 0, 0, 0, 0, 0, 0, 0];   // AR 0: never opens
const layer = patch => Object.assign(E.oplPatch(patch), { type: 'nkopl' });
function render(L, secs, o = {}) {
  const f = o.f || 220, sr = o.sr || SR, out = new Float32Array(Math.round(secs * sr));
  const w = E.nkOsc(L, sr, L.a, L.b, o.gate == null ? Infinity : o.gate);
  for (let i = 0; i < out.length; i++) { if ((i & 15) === 0) w.blk(i / sr, 1, (o.fAt ? o.fAt(i / sr) : f) / sr); out[i] = w.s(); }
  return out;
}
const rms = (a, i0, i1) => { let s = 0; for (let i = i0; i < i1; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, i1 - i0)); };
const win = (a, t0, t1, sr = SR) => rms(a, Math.round(t0 * sr), Math.round(t1 * sr));
const peak = a => { let m = 0; for (const x of a) m = Math.max(m, Math.abs(x)); return m; };
const finite = a => { for (const x of a) if (!Number.isFinite(x)) return false; return true; };
E.nkAttach(inst);

test('the module is its own file: no imports, only the nk_* calls and its memory', () => {
  assert.deepEqual(WebAssembly.Module.imports(mod), []);
  assert.deepEqual(WebAssembly.Module.exports(mod).map(e => e.name).sort(), ['memory', 'nk_chip', 'nk_chip_out', 'nk_dac', 'nk_dacq', 'nk_init', 'nk_kernel', 'nk_out', 'nk_render', 'nk_rs_block', 'nk_rs_in', 'nk_step', 'nk_write']);
  assert.ok(fs.statSync(path.join(ROOT, 'nuked-opl3/nuked-opl3.wasm')).size < 64 * 1024);
  const x = inst.exports; x.nk_init(49716); assert.equal(typeof x.nk_out(), 'number'); x.nk_chip(8);
});

test('Nuked is vendored unchanged, with its licence, and the wrapper sits next to it', () => {
  const h = f => crypto.createHash('sha256').update(fs.readFileSync(path.join(ROOT, 'dsp/nuked-opl3', f))).digest('hex');
  // sha256 of Nuked-OPL3 v1.8 as cloned (267ec689): update these when the library is re-vendored
  assert.equal(h('opl3.c'), 'bb8b987c31760efe1a2d9da4a8815f1a66ef4567749d320f2bca0259ee5ff454');
  assert.equal(h('opl3.h'), 'a84266b8d71a4929f15f573afbe407fd24310b77757d855835dacabf68763679');
  assert.equal(h('LICENSE'), '20c17d8b8c48a600800dfd14f95d5cb9ff47066a9641ddeab48dc54aec96e331');
  assert.match(read('dsp/nuked-opl3/LICENSE'), /GNU LESSER GENERAL PUBLIC LICENSE\s+Version 2\.1/);
  assert.match(read('dsp/nuked-opl3/opl3.h'), /version: 1\.8/);
  assert.match(read('dsp/nuked-opl3/build.sh'), /nuked-opl3\.wasm/);
  // not linked into the other modules: the other build scripts never mention it
  for (const f of ['dsp/build.sh', 'lxr/build.sh', 'dsp/tfx/build.sh']) assert.doesNotMatch(read(f), /nuked|opl3/i, f);
});

test('a 2-op voice makes sound; finite; level close to FM OPL\'s for the same patch', () => {
  const p = { a: 0, fb: 3, ops: [sine({ 2: 20 }), sine({ 8: 1 })] };
  const a = render(layer(p), 1), w = E.oplOsc(E.oplPatch(p), SR, 0, 3 / 7, Infinity), b = new Float32Array(SR);
  for (let i = 0; i < SR; i++) { if ((i & 15) === 0) w.blk(i / SR, 1, 220 / SR); b[i] = w.s(); }
  assert.ok(finite(a) && peak(a) > 0.3 && peak(a) <= 1.2, 'peak ' + peak(a));
  const r = win(a, 0.1, 0.9) / win(b, 0.1, 0.9);
  assert.ok(r > 0.6 && r < 1.6, 'rms vs FM OPL ' + r.toFixed(3));
  // deterministic (the chip is re-initialised for each voice)
  assert.deepEqual(Array.from(render(layer(p), 0.2)), Array.from(render(layer(p), 0.2)));
  // 44.1 kHz works too
  const c = render(layer(p), 0.5, { sr: 44100 }); assert.ok(finite(c) && peak(c) > 0.3);
});

test('key-off at the gate releases; a one-shot (no gate) never releases', () => {
  const L = layer({ a: 0, fb: 0, ops: [sine({ 7: 12 }), sine({ 7: 12 })] });   // sustaining, RR 12 (about 0.3 s from full level to silence... quick)
  const held = render(L, 1.2), gated = render(L, 1.2, { gate: 0.5 });
  assert.ok(win(held, 0.8, 1.2) > 0.2, 'sustains with no key-off');
  assert.ok(win(gated, 0.3, 0.45) > 0.2, 'sounds before the gate');
  assert.ok(win(gated, 1.0, 1.2) < win(gated, 0.3, 0.45) * 0.02, 'released: ' + win(gated, 1.0, 1.2));
  // a release rate of 0 holds the note after key-off
  const L0 = layer({ a: 0, fb: 0, ops: [sine({ 7: 0 }), sine({ 7: 0 })] });
  assert.ok(win(render(L0, 1.2, { gate: 0.5 }), 1.0, 1.2) > 0.2);
});

test('percussive operators decay on their own (EG type 0) while sustaining ones hold', () => {
  const dec = [1, 0, 0, 0, 15, 8, 0, 8, 0, 0, 0, 0], sus = [1, 0, 0, 0, 15, 8, 0, 8, 1, 0, 0, 0];   // SL 0, RR 8
  const a = render(layer({ a: 0, fb: 0, ops: [closed, dec] }), 1.5), b = render(layer({ a: 0, fb: 0, ops: [closed, sus] }), 1.5);
  assert.ok(win(a, 1.2, 1.5) < win(a, 0.02, 0.1) * 0.05, 'AM-less percussive decays');
  assert.ok(win(b, 1.2, 1.5) > win(b, 0.02, 0.1) * 0.5, 'sustaining operator holds at its sustain level');
});

test('4-op connections: each of the four OPL3 types sounds; an operator heard on its own is a carrier exactly as FM OPL\'s table says', () => {
  for (let mode = 0; mode < 6; mode++) {
    const n = E.OPL_MODES[mode].startsWith('4') ? 4 : 2, C = [[0, 1], [1, 1], [0, 0, 0, 1], [1, 0, 0, 1], [0, 1, 0, 1], [1, 0, 1, 1]][mode];
    const full = render(layer({ a: mode, fb: 0, ops: Array.from({ length: n }, (_, k) => sine({ 2: k < n - 1 && mode !== 1 ? 16 : 0 })) }), 0.4);
    assert.ok(finite(full) && win(full, 0.1, 0.4) > 0.03, E.OPL_MODES[mode] + ' sounds');
    for (let k = 0; k < n; k++) {
      const ops = Array.from({ length: n }, (_, j) => (j === k ? sine() : closed));
      const alone = win(render(layer({ a: mode, fb: 0, ops }), 0.4), 0.1, 0.4);
      assert.equal(alone > 0.05, !!C[k], `${E.OPL_MODES[mode]}: operator ${k + 1} alone ${alone.toFixed(4)}`);
    }
  }
  // and a 4-op voice differs from a 2-op one with the same first two operators
  const ops = [sine({ 2: 10 }), sine({ 2: 10 }), sine({ 2: 10 }), sine()];
  const four = render(layer({ a: 2, fb: 0, ops }), 0.3), two = render(layer({ a: 0, fb: 0, ops: ops.slice(0, 2) }), 0.3);
  assert.ok(rms(four.map((v, i) => v - two[i]), 4800, 14400) > 0.02);
});

test('register mapping: a known 2-op patch (AdLib bass) becomes the chip registers, then pitch and key-on', () => {
  const bass = E.OPL_PRESETS.find(p => p[0] === 'OPL AdLib bass')[1];
  const L = layer(bass);
  assert.deepEqual(plain(E.nkRegs(L)).map(([r, v]) => [r.toString(16), v.toString(16)]), [
    ['105', '1'], ['bd', '0'],
    ['20', '1'], ['40', '14'], ['60', 'f6'], ['80', '55'], ['e0', '0'],       // op 1: MULT 1, TL 20, AR 15 / DR 6, SL 5 / RR 5, wave 0
    ['23', '21'], ['43', '0'], ['63', 'f5'], ['83', '36'], ['e3', '0'],       // op 2: sustaining (EGT bit 0x20), AR 15 / DR 5, SL 3 / RR 6
    ['c0', '3a']]);                                                           // feedback 5 (<< 1), connection 0, left + right (0x30)
  // what a render writes to the chip: the patch in that order, then F-number / block with the key-on bit at 220 Hz, then the key-off at the gate
  const log = [], real = inst.exports, spy = { exports: Object.assign({}, real, { nk_write: (r, v) => { log.push([r, v]); real.nk_write(r, v); } }) };
  E.nkAttach(spy);
  try { render(L, 0.5, { f: 220, gate: 0.2 }); } finally { E.nkAttach(inst); }
  const regs = E.nkRegs(L);
  assert.deepEqual(log.slice(0, regs.length), plain(regs));
  assert.deepEqual(log.slice(regs.length, regs.length + 2), [[0xa0, 0x44], [0xb0, 0x2e]], 'F-number 580 = 0x244, block 3, key on');
  assert.deepEqual(log.slice(regs.length + 2), [[0xa0, 0x44], [0xb0, 0x0e]], 'key-off at the gate: the same F-number and block, key bit clear');
});

test('register mapping: 4-op types, tremolo / vibrato depth, KSL / KSR / AM / VIB / waves per operator', () => {
  const o = [[2, 5, 9, 3, 15, 4, 3, 6, 1, 1, 1, 1], [3, 6, 0, 2, 14, 5, 2, 7, 0, 0, 0, 1], [4, 7, 33, 1, 12, 6, 1, 8, 1, 0, 1, 0], [5, 4, 63, 0, 11, 7, 0, 9, 0, 1, 0, 0]];
  const m = L => Object.fromEntries(E.nkRegs(L).map(([r, v]) => [r, v]));
  const a = m(layer({ a: 2, fb: 6, am: 1, vb: 1, ops: o }));
  assert.equal(a[0x104], 1); assert.equal(a[0x105], 1); assert.equal(a[0xbd], 0xc0);
  assert.equal(a[0x20], 0x80 | 0x40 | 0x20 | 0x10 | 2, 'AM, VIB, sustaining, KSR, MULT 2');
  assert.equal(a[0x40], (3 << 6) | 9); assert.equal(a[0x60], 0xf4); assert.equal(a[0x80], 0x36); assert.equal(a[0xe0], 5);
  assert.equal(a[0x23], 0x40 | 3); assert.equal(a[0x43], 2 << 6); assert.equal(a[0xe3], 6);
  assert.equal(a[0x28], 0x80 | 0x20 | 4); assert.equal(a[0x48], (1 << 6) | 33); assert.equal(a[0xe8], 7, 'op 3 sits at slot 0x08');
  assert.equal(a[0x2b], 0x10 | 5); assert.equal(a[0x4b], 63); assert.equal(a[0x6b], 0xb7); assert.equal(a[0x8b], 0x09); assert.equal(a[0xeb], 4, 'op 4 sits at slot 0x0b');
  // Connection bits: channel 0 (0xC0, with the feedback) and channel 3 (0xC3): 1>2>3>4 = 0 / 0, 1+(2>3>4) = 1 / 0, (1>2)+(3>4) = 0 / 1, 1+(2>3)+4 = 1 / 1
  const c = [2, 3, 4, 5].map(mode => { const r = m(layer({ a: mode, fb: 6, ops: o })); return [r[0xc0], r[0xc3]]; });
  assert.deepEqual(c, [[0x30 | 12, 0x30], [0x30 | 12 | 1, 0x30], [0x30 | 12, 0x31], [0x30 | 12 | 1, 0x31]]);
  // 2-op AM sets the connection bit of channel 0 only and never enables 4-op mode
  const am = m(layer({ a: 1, fb: 0, ops: o.slice(0, 2) })); assert.equal(am[0xc0], 0x31); assert.equal(am[0x104], undefined); assert.equal(am[0x28], undefined);
  // missing fields fall back to the FM OPL defaults, like oplOsc
  assert.equal(E.nkRegs(E.freshLayer({ type: 'nkopl', a: 0, b: 0 })).length, E.nkRegs(layer({ a: 0, fb: 0, ops: [sine(), sine()] })).length);
});

test('stereo: the chip\'s left / right enable bits steer its two outputs; the layer writes both on and is mono', () => {
  const x = inst.exports, play = bits => {
    x.nk_init(49716); const w = (r, v) => x.nk_write(r, v);
    w(0x105, 1); w(0x20, 0x21); w(0x23, 0x21); w(0x40, 0x10); w(0x43, 0); w(0x60, 0xf4); w(0x63, 0xf4); w(0x80, 0x24); w(0x83, 0x24); w(0xc0, bits); w(0xa0, 0x41); w(0xb0, 0x32);
    x.nk_chip(2048); const v = new Int16Array(x.memory.buffer, x.nk_chip_out(), 4096); let l = 0, r = 0;
    for (let i = 0; i < 2048; i++) { l = Math.max(l, Math.abs(v[2 * i])); r = Math.max(r, Math.abs(v[2 * i + 1])); } return [l, r];
  };
  const both = play(0x31), left = play(0x11), right = play(0x21), none = play(0x01);
  assert.ok(both[0] > 1000 && both[1] > 1000 && Math.abs(both[0] - both[1]) < both[0] * 0.05, 'both: ' + both);
  assert.ok(left[0] > 1000 && left[1] === 0, 'left only: ' + left);
  assert.ok(right[1] > 1000 && right[0] === 0, 'right only: ' + right);
  assert.deepEqual(none, [0, 0]);
  for (const mode of [0, 1, 2, 5]) assert.equal(E.nkRegs(layer({ a: mode, fb: 2, ops: [sine(), sine(), sine(), sine()] })).find(([r]) => r === 0xc0)[1] & 0x30, 0x30);
});

test('pitch: F-number and block land within a few cents of the note from 55 Hz to 1760 Hz at three sample rates; the chip tops out at block 7 / F-number 1023', () => {
  const zc = (a, sr) => { let n = 0, first = -1, last = -1; for (let i = 1; i < a.length; i++) if (a[i - 1] <= 0 && a[i] > 0) { n++; if (first < 0) first = i; last = i; } return (n - 1) * sr / (last - first); };
  const L = layer({ a: 1, fb: 0, ops: [sine(), closed] });
  for (const f of [55, 110, 220, 440, 880, 1760]) for (const sr of [44100, 48000, 96000]) {
    const a = render(L, 0.5, { f, sr }), got = zc(a.subarray(Math.round(sr * 0.05)), sr), cents = Math.abs(1200 * Math.log2(got / f));
    assert.ok(cents < 3, `${f} Hz at ${sr}: ${got.toFixed(2)} Hz, ${cents.toFixed(2)} cents`);
  }
  assert.deepEqual(plain(E.nkPitch(220)), { b: 3, fn: 580 });
  assert.ok(Math.abs(E.NK_RATE - 14318180 / 288) < 1e-9 && Math.abs(E.NK_RATE - 49715.9) < 0.01, 'the chip\'s real clock');
  const top = E.nkPitch(12000); assert.equal(top.b, 7); assert.equal(top.fn, 1023);   // above ~6.2 kHz the pitch stops rising (the register range)
  assert.ok(Math.abs(1200 * Math.log2(E.nkPitch(5000).fn * E.NK_RATE / (1 << (20 - E.nkPitch(5000).b)) / 5000)) < 3);
});

test('a pitch bend moves the chip\'s pitch while the note plays (blk called with a new increment)', () => {
  const L = layer({ a: 1, fb: 0, ops: [sine(), closed] }), a = render(L, 0.6, { fAt: t => (t < 0.3 ? 220 : 440) });
  const zc = (s, e) => { let n = 0; for (let i = Math.round(s * SR) + 1; i < Math.round(e * SR); i++) if (a[i - 1] <= 0 && a[i] > 0) n++; return n / (e - s); };
  assert.ok(Math.abs(zc(0.1, 0.28) - 220) < 6 && Math.abs(zc(0.35, 0.58) - 440) < 8, zc(0.1, 0.28) + ' / ' + zc(0.35, 0.58));
});

test('without the module the layer is silent and nothing throws (the page logs the failed load)', () => {
  E.nkAttach(null);
  try { const a = render(layer({ a: 0, fb: 0, ops: [sine(), sine()] }), 0.1); assert.equal(peak(a), 0); } finally { E.nkAttach(inst); }
});

test('through the whole voice renderer: an OPL3 (Nuked) layer renders, releases at the pad\'s Gate, and is not silent', () => {
  const L = Object.assign({ mode: 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 }, layer({ a: 0, fb: 2, ops: [sine({ 2: 20 }), sine({ 7: 10 })] }));
  const v = E.PS('nk', [L], { len: 3, gate: 500 }), a = E.renderVoice(v, SR, null, 0);
  assert.ok(finite(a) && peak(a) > 0.1 && peak(a) <= 1);
  const secs = a.length / SR;   // the renderer trims the silent tail: the chip's own release (RR 10) ends the note shortly after the gate
  assert.ok(win(a, 0.3, 0.45) > 0.1 && secs > 0.5 && secs < 0.8 && win(a, secs - 0.004, secs) < 0.02, 'gate at 0.5 s then the release: ' + secs);
});

test('registered: FM family, "OPL3 (Nuked)", the same Connection / Feedback rows, a credit, the notice, the cache list and the Worker hand-off', () => {
  const t = E.TYPES.find(x => x.id === 'nkopl'), o = E.TYPES.find(x => x.id === 'opl');
  assert.ok(t && t.name === 'OPL3 (Nuked)' && t.fam === 'fm' && t.a === 'Connection' && t.b === 'Feedback');
  assert.equal(t.fa(0.4), o.fa(0.4)); assert.equal(t.fb(1), 'FB 7');
  assert.match(html0(), /P\.oDac = \{l:'DAC'/);
  const html = read('index.html');
  assert.match(html, /nkopl:'OPL3: Nuked OPL3 by Nuke\.YKT \(LGPL-2\.1\+\), a separate replaceable module'/);
  assert.match(html, /nkAttach\(await WebAssembly\.instantiate\(m\.nk, \{\}\)\)/, 'the Worker instantiates the module');
  assert.match(html, /nk:nkMod \|\| null/, 'the page hands the compiled module to the Worker');
  assert.match(html, /const NUKED_WASM = 'nuked-opl3\/nuked-opl3\.wasm\?v=1'/);
  assert.match(read('sw.js'), /'\.\/nuked-opl3\/nuked-opl3\.wasm\?v=1'/);
  const tp = read('THIRD_PARTY_NOTICES.md');
  assert.match(tp, /Nuked OPL3/); assert.match(tp, /LGPL-2\.1/); assert.match(tp, /github\.com\/nukeykt\/Nuked-OPL3/); assert.match(tp, /replaceable/i);
  // the layer's own pad render must not run in a Worker that has no module while the page has one
  assert.match(html, /!\(NK && !PW\.nk && v\.layers\.some\(l => l\.on && l\.type === 'nkopl'\)\)/);
});

test('cost: 2 s of a 4-op voice renders in well under real time', () => {
  const t0 = process.hrtime.bigint();
  render(layer({ a: 2, fb: 4, ops: [sine({ 2: 10 }), sine({ 2: 10 }), sine({ 2: 10 }), sine()] }), 2);
  assert.ok(Number(process.hrtime.bigint() - t0) / 1e6 < 600, 'under 600 ms');
});

// ---- the DAC stage and the resampler (build 845, owner's sound requirements) ----
test('YAC512 DAC: |x| < 512 exact, each doubling above drops one more LSB (max shift 6 from 16384), truncated in two\'s complement', () => {
  const q = inst.exports.nk_dacq;
  for (const [x, y] of [[511, 511], [513, 512], [1025, 1024], [-513, -514], [16385, 16384], [32767, 32704], [0, 0], [-1, -1], [-512, -512], [511, 511], [-511, -511], [1023, 1022], [2047, 2044], [4095, 4088], [8191, 8176], [-16385, -16448], [-32768, -32768], [-1025, -1028]]) assert.equal(q(x), y, `${x} -> ${y}`);
  // floor, never toward zero: a quantised value is never above the input and is less than one step (64 at most) below it
  for (let x = -32768; x <= 32767; x += 7) { const y = q(x); assert.ok(y <= x && x - y < 64, String(x)); if (Math.abs(x) < 512) assert.equal(y, x); }
});
test('the DAC switch: YAC512 (default) adds the chip\'s quantisation noise, Clean does not; both finite and the same note', () => {
  const p = { a: 0, fb: 3, ops: [sine({ 2: 20 }), sine({ 8: 1 })] }, y = layer(p), c = Object.assign(layer(p), { oDac: 1 });
  assert.equal(y.oDac, undefined, 'a layer without the field is YAC512');
  const a = render(y, 0.5), b = render(c, 0.5), d = a.map((v, i) => v - b[i]);
  assert.ok(finite(a) && finite(b) && peak(a) > 0.3 && peak(b) > 0.3);
  const n = rms(d, 4800, 24000), s = rms(b, 4800, 24000);
  assert.ok(n > 1e-4 && n < 0.05 * s, 'noise ' + n + ' vs ' + s);   // audible grit, but well below the tone
  // below |x| = 512 (of 32768) the DAC is exact, so a quiet note (carrier TL 40 = -30 dB: about 130) is the same in both modes
  const mk = o => Object.assign(layer({ a: 1, fb: 0, ops: [sine({ 2: 40 }), closed] }), o), qa = render(mk({}), 0.3), qb = render(mk({ oDac: 1 }), 0.3);
  assert.ok(rms(qb, 4800, 14400) > 0.005 && rms(qa.map((v, i) => v - qb[i]), 4800, 14400) < 1e-6, 'a quiet note is exact in the floating-point DAC');
});
test('the module\'s resampler: passband flat to 20 kHz within 0.1 dB and 80 dB down at the chip\'s Nyquist (48 kHz out, where its image folds to 23.2 kHz); also at 44.1 and 96 kHz', () => {
  const x = inst.exports, N = 2048, rate = E.NK_RATE;
  const gainAt = (f, outRate, nOut) => {   // a sine at f (Hz) sampled at the chip's rate through the module's resampler -> amplitude ratio out / in (the tone may have folded)
    E.nkSetupForTest = null; const mem = x.memory;
    const tab = new Float32Array(mem.buffer, x.nk_kernel(), 257 * 96); E.nkKernel(tab, outRate);
    x.nk_init(49716); x.nk_step(rate / outRate);
    const inp = new Float32Array(mem.buffer, x.nk_rs_in(), N * 2), out = new Float32Array(mem.buffer, x.nk_out(), N * 2);
    let sIn = 0, sOut = 0, cnt = 0, t = 0, ph = 0;
    for (let blk = 0; blk < 6; blk++) {
      for (let i = 0; i < N; i++) { const v = Math.sin(2 * Math.PI * f * (t++) / rate); inp[2 * i] = v; inp[2 * i + 1] = v; }
      const n = x.nk_rs_block(N, 2048);   // room for every input frame (it returns when the input runs out)
      if (blk >= 2) { for (let i = 0; i < n; i++) { sOut += out[2 * i] * out[2 * i]; cnt++; } }
      if (blk >= 2) for (let i = 0; i < N; i++) sIn += inp[2 * i] * inp[2 * i];
    }
    return Math.sqrt((sOut / cnt)) / Math.sqrt(sIn / (4 * N));
  };
  const db = g => 20 * Math.log10(Math.max(g, 1e-12));
  // 48 kHz
  for (const f of [50, 440, 1000, 5000, 10000, 15000, 18000, 19000, 20000]) assert.ok(Math.abs(db(gainAt(f, 48000))) < 0.1, `48k pass ${f}: ${db(gainAt(f, 48000)).toFixed(3)} dB`);
  const nyq = gainAt(rate / 2 - 20, 48000); assert.ok(db(nyq) < -80, 'chip Nyquist: ' + db(nyq).toFixed(1) + ' dB');
  for (const f of [24000, 24400]) assert.ok(db(gainAt(f, 48000)) < -80, f + ' Hz: ' + db(gainAt(f, 48000)).toFixed(1));
  // 44.1 kHz: flat to 17 kHz, the stopband starts at its Nyquist (22.05 kHz)
  for (const f of [440, 5000, 12000, 17000]) assert.ok(Math.abs(db(gainAt(f, 44100))) < 0.1, `44.1k pass ${f}`);
  for (const f of [22600, 23500]) assert.ok(db(gainAt(f, 44100)) < -60, `44.1k stop ${f}: ${db(gainAt(f, 44100)).toFixed(1)}`);
  // 96 kHz (upsampling): flat to 20 kHz
  for (const f of [440, 10000, 20000]) assert.ok(Math.abs(db(gainAt(f, 96000))) < 0.1, `96k pass ${f}`);
});
test('CPU: seconds of 4-op voice per second of CPU (the chip, the DAC and the sinc resampler)', () => {
  const L = layer({ a: 2, fb: 4, ops: [sine({ 2: 10 }), sine({ 2: 10 }), sine({ 2: 10 }), sine()] });
  render(L, 0.5);   // warm up
  const t0 = process.hrtime.bigint(); render(L, 10); const ms = Number(process.hrtime.bigint() - t0) / 1e6;
  console.log(`# nkopl 4-op: ${ms.toFixed(0)} ms CPU per voice-second at 48 kHz (${(ms / 10).toFixed(1)} ms per second of sound)`);
  assert.ok(ms / 10 < 2000, 'under 2 s per voice-second (only catches a runaway; CI runners share cores): ' + ms / 10);
});
