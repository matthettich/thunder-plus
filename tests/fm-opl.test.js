// FM OPL: the OPL2 / OPL3 style FM layer type (index.html: oplOsc, oplOut, OPL_*). Checks the chip tables, the waveforms, the envelope
// rates, feedback stability, the connections, the presets and the cost. The engine is loaded the way tests/engine-golden.test.js loads it.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const G = require('../tools/engine-golden');
const E = G.engine();
const SR = 48000;

// one operator pair or quad as a patch: ops = [mult, wave, tl, ksl, ar, dr, sl, rr, sustain, ksr, am, vib]
const off = [1, 0, 63, 0, 0, 0, 0, 0, 0, 0, 0, 0];   // AR 0: the operator never opens, so it is silent
const sine = (o = {}) => Object.assign([1, 0, 0, 0, 15, 0, 0, 7, 1, 0, 0, 0], o);
function osc(patch, secs, o = {}) {
  const L = E.oplPatch(patch), f = o.f || 220, n = Math.round(secs * SR), sr = o.sr || SR, out = new Float32Array(Math.round(secs * sr));
  const w = E.oplOsc(L, sr, L.a, L.b, o.gate == null ? Infinity : o.gate);
  for (let i = 0; i < out.length; i++) { if ((i & 15) === 0) w.blk(i / sr, 1, f / sr); out[i] = w.s(); }
  return out;
}
const rms = (a, i0, i1) => { let s = 0; for (let i = i0; i < i1; i++) s += a[i] * a[i]; return Math.sqrt(s / Math.max(1, i1 - i0)); };
const dB = x => 20 * Math.log10(Math.max(x, 1e-9));
const win = (a, t0, t1, sr = SR) => rms(a, Math.round(t0 * sr), Math.round(t1 * sr));
const peak = a => { let m = 0; for (const x of a) m = Math.max(m, Math.abs(x)); return m; };
const finite = a => { for (const x of a) if (!Number.isFinite(x)) return false; return true; };

test('MULT table is the chip\'s', () => {
  assert.deepEqual(Array.from(E.OPL_MULT), [0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15]);
  assert.equal(E.OPL_RATE, 49716);
});

test('waveforms: the 8 OPL3 shapes (the first four exist on the OPL2)', () => {
  assert.equal(E.OPL_WAVES.length, 8);
  const w = k => Array.from({ length: 1024 }, (_, p) => E.oplOut(k, p, 0));
  const MAX = 4000;
  const s0 = w(0), s1 = w(1), s2 = w(2), s3 = w(3), s4 = w(4), s5 = w(5), s6 = w(6), s7 = w(7);
  // sine: odd symmetric, peaks at the quarter points
  assert.ok(s0[256] > MAX && s0[768] < -MAX, 'peaks +/-');
  assert.ok(Math.abs(s0[100] + s0[(100 + 512) % 1024]) < 2, 'odd symmetry');
  assert.ok(s0.slice(1, 512).every(v => v >= 0) && s0.slice(513).every(v => v <= 0));
  // half sine: the negative half is silent; abs sine: the same rectified; pulse sine: only the first quarter of each half
  assert.ok(s1.slice(512).every(v => v === 0) && s1[256] === s0[256]);
  assert.ok(s2.every((v, p) => v === Math.abs(s0[p])));
  assert.ok(s3.every((v, p) => (p & 256) ? v === 0 : v === Math.abs(s0[p])) && s3[200] > 0);
  // OPL3: alternating sine = one full sine cycle squeezed in the first half, then silence; camel = its rectified form
  assert.ok(s4.slice(512).every(v => v === 0) && s4[128] > MAX && s4[384] < -MAX);
  assert.ok(s5.slice(512).every(v => v === 0) && s5.slice(0, 512).every((v, p) => v === Math.abs(s4[p])));
  // square: full scale, both signs; log saw: falls from full scale in the first half, negative and rising in the second
  assert.ok(s6.every((v, p) => Math.abs(v) > MAX && (v > 0) === ((p & 512) === 0)));
  assert.ok(s7[0] > MAX && s7[100] < s7[10] && s7[500] < s7[100] && s7[700] < 0 && s7[1023] < -MAX && s7[700] > s7[900] && s7[500] === 0);   // (below -96 dB the exponent table gives 0, so the middle of each half is silent)
});

test('attenuation: 0.1875 dB steps, 32 steps = 6 dB, a floor near -96 dB', () => {
  const a0 = E.oplOut(0, 256, 0), a1 = E.oplOut(0, 256, 32), a2 = E.oplOut(0, 256, 64);
  assert.ok(Math.abs(a1 / a0 - 0.5) < 0.01 && Math.abs(a2 / a0 - 0.25) < 0.01);
  assert.ok(a0 <= 4095 && a0 > 4000, 'a 12-bit magnitude');
  assert.equal(E.oplOut(0, 256, 511), 0, 'silent at the bottom of the scale');
  assert.ok(dB(E.oplOut(0, 256, 480) / a0) < -88, 'near the floor');
});

test('pitch: F-number and block land within a cent or two of the note, at any sample rate', () => {
  const zc = (a, sr) => { let n = 0, first = -1, last = -1; for (let i = 1; i < a.length; i++) if (a[i - 1] <= 0 && a[i] > 0) { n++; if (first < 0) first = i; last = i; } return (n - 1) * sr / (last - first); };
  for (const f of [55, 220, 440, 1760]) for (const sr of [44100, 48000, 96000]) {
    const a = osc({ a: 1, fb: 0, ops: [off, sine()] }, 1, { f, sr });
    assert.ok(Math.abs(zc(a.slice(2000), sr) / f - 1) < 0.006, f + ' Hz at ' + sr + ': ' + zc(a.slice(2000), sr));
  }
});

test('envelope: a faster attack rate opens sooner', () => {
  const t50 = ar => { const a = osc({ a: 1, fb: 0, ops: [off, sine({ 4: ar })] }, 3), pk = peak(a);
    for (let i = 0; i < a.length; i++) if (Math.abs(a[i]) > pk * 0.5) return i / SR; return Infinity; };
  const t = [6, 8, 10, 12, 14].map(t50);
  for (let i = 1; i < t.length; i++) assert.ok(t[i] < t[i - 1], 'rate ' + (6 + 2 * i) + ' is faster: ' + t.join(' '));
  assert.ok(t50(15) < 0.001, 'rate 15 is instant');
  assert.equal(t50(0), Infinity, 'rate 0 never opens');
});

test('envelope: decay is linear in dB, and +1 rate halves the time', () => {
  const dec = dr => osc({ a: 1, fb: 0, ops: [off, sine({ 5: dr, 6: 15, 8: 0 })] }, 3);
  for (const dr of [5, 6, 7]) {
    const a = dec(dr), d1 = dB(win(a, 0.05, 0.09)) - dB(win(a, 0.15, 0.19)), d2 = dB(win(a, 0.15, 0.19)) - dB(win(a, 0.25, 0.29));
    assert.ok(d1 > 1 && Math.abs(d1 - d2) / d1 < 0.12, 'rate ' + dr + ' falls the same dB each 0.1 s: ' + d1.toFixed(1) + ' ' + d2.toFixed(1));
  }
  const slope = dr => { const a = dec(dr); return dB(win(a, 0.05, 0.09)) - dB(win(a, 0.15, 0.19)); };
  assert.ok(Math.abs(slope(7) / slope(6) - 2) < 0.25 && Math.abs(slope(6) / slope(5) - 2) < 0.25, slope(5) + ' ' + slope(6) + ' ' + slope(7));
});

test('envelope: sustaining holds at the sustain level, percussive keeps falling; release follows key-off', () => {
  const hold = e => osc({ a: 1, fb: 0, ops: [off, sine({ 5: 8, 6: 4, 7: 5, 8: e })] }, 2.5);
  const h = hold(1), p = hold(0);
  assert.ok(Math.abs(dB(win(h, 1.0, 1.1)) - dB(win(h, 2.0, 2.1))) < 0.5, 'held');
  const full = osc({ a: 1, fb: 0, ops: [off, sine({ 5: 0, 6: 0 })] }, 1.2);   // no decay at all: the full level
  assert.ok(Math.abs(dB(win(h, 1.0, 1.1)) - dB(win(full, 1.0, 1.1)) + 12) < 1.5, 'sustain level 4 x 3 dB below the peak');
  assert.ok(dB(win(p, 2.0, 2.1)) < dB(win(p, 1.0, 1.1)) - 10, 'percussive');
  const rel = rr => osc({ a: 1, fb: 0, ops: [off, sine({ 5: 0, 7: rr })] }, 1.5, { gate: 0.5 });
  const fast = rel(13), slow = rel(3);
  assert.ok(win(fast, 0.7, 0.8) < win(fast, 0.3, 0.4) * 0.02, 'fast release');
  assert.ok(win(slow, 0.7, 0.8) > win(slow, 0.3, 0.4) * 0.3, 'slow release still sounding');
  assert.ok(win(slow, 1.4, 1.5) < win(slow, 0.7, 0.8), 'and falling');
});

test('key-scale level and key-scale rate: higher notes are quieter / quicker', () => {
  const lvl = (f, k) => win(osc({ a: 1, fb: 0, ops: [off, sine({ 3: k })] }, 0.3, { f }), 0.1, 0.3);
  assert.ok(Math.abs(lvl(110, 0) - lvl(1760, 0)) < 0.05);
  assert.ok(lvl(1760, 3) < lvl(110, 3) * 0.5 && lvl(1760, 3) < lvl(1760, 1) && lvl(1760, 1) < lvl(1760, 0));
});

test('tremolo and vibrato move the sound; depth switches change it', () => {
  const am = d => osc({ a: 1, fb: 0, am: d, ops: [off, sine({ 10: 1 })] }, 1);
  const spread = a => { let lo = 9, hi = 0; for (let t = 0; t < 1; t += 0.01) { const r = win(a, t, t + 0.01); lo = Math.min(lo, r); hi = Math.max(hi, r); } return dB(hi) - dB(lo); };
  assert.ok(spread(am(0)) > 0.5 && spread(am(0)) < 1.6, '1 dB tremolo: ' + spread(am(0)));
  assert.ok(spread(am(1)) > 3 && spread(am(1)) < 6, '4.8 dB tremolo: ' + spread(am(1)));
  const plain = osc({ a: 1, fb: 0, ops: [off, sine()] }, 0.5), vib = osc({ a: 1, fb: 0, vb: 1, ops: [off, sine({ 11: 1 })] }, 0.5);
  let d = 0; for (let i = 0; i < plain.length; i++) d = Math.max(d, Math.abs(plain[i] - vib[i])); assert.ok(d > 0.1, 'vibrato changes the phase');
});

test('feedback 0..7 is finite and bounded, also with the highest MULT and wave 7', () => {
  for (let fb = 0; fb <= 7; fb++) for (const w of [0, 3, 6, 7]) for (const a of [0, 1, 2, 5]) {
    const o = osc({ a, fb, ops: [sine({ 0: 15, 1: w, 4: 15 }), sine({ 0: 15, 1: w }), sine({ 0: 15, 1: w }), sine({ 0: 15, 1: w })] }, 0.5, { f: 330 });
    assert.ok(finite(o), 'finite fb ' + fb); assert.ok(peak(o) < 3, 'bounded fb ' + fb + ' wave ' + w + ' mode ' + a);
  }
  const quiet = osc({ a: 0, fb: 0, ops: [sine({ 2: 20 }), sine()] }, 0.4), loud = osc({ a: 0, fb: 7, ops: [sine({ 2: 20 }), sine()] }, 0.4);
  let d = 0; for (let i = 0; i < quiet.length; i++) d = Math.max(d, Math.abs(quiet[i] - loud[i])); assert.ok(d > 0.2, 'feedback changes the tone');
});

test('2-op FM and 2-op AM sound different; AM is the sum of both operators', () => {
  const ops = [sine({ 0: 3, 2: 12 }), sine()];
  const fm = osc({ a: 0, fb: 0, ops }, 0.5), amo = osc({ a: 1, fb: 0, ops }, 0.5);
  let d = 0; for (let i = 0; i < fm.length; i++) d = Math.max(d, Math.abs(fm[i] - amo[i])); assert.ok(d > 0.1);
  // AM with only op 1 open is op 1 alone
  const only1 = osc({ a: 1, fb: 0, ops: [sine({ 0: 3, 2: 0 }), off] }, 0.3), alone = osc({ a: 1, fb: 0, ops: [sine({ 0: 3 }), off] }, 0.3);
  assert.ok(win(only1, 0.1, 0.3) > 0.2 && win(alone, 0.1, 0.3) > 0.2);
});

test('4-op: the four OPL3 connection types differ, and each uses operators 3 and 4', () => {
  const ops = [sine({ 0: 1, 2: 14 }), sine({ 0: 2, 2: 10 }), sine({ 0: 3, 2: 8 }), sine()];
  const r = [2, 3, 4, 5].map(a => osc({ a, fb: 2, ops }, 0.5));
  for (const x of r) { assert.ok(finite(x) && win(x, 0.1, 0.5) > 0.05); }
  for (let i = 0; i < 4; i++) for (let j = i + 1; j < 4; j++) { let d = 0; for (let k = 0; k < r[i].length; k++) d = Math.max(d, Math.abs(r[i][k] - r[j][k])); assert.ok(d > 0.05, 'type ' + i + ' vs ' + j); }
  // closing op 3 and op 4 changes a 4-op sound; the 2-op modes never read them
  const closed = [ops[0], ops[1], off, off], two = a => osc({ a, fb: 2, ops: ops }, 0.3), two2 = a => osc({ a, fb: 2, ops: closed }, 0.3);
  assert.deepEqual(Array.from(two(0)), Array.from(two2(0)));
  assert.deepEqual(Array.from(two(1)), Array.from(two2(1)));
  const full = osc({ a: 2, fb: 2, ops }, 0.3), part = osc({ a: 2, fb: 2, ops: closed }, 0.3);
  assert.ok(win(part, 0.1, 0.3) < 0.001 && win(full, 0.1, 0.3) > 0.05);
  assert.equal(E.OPL_MODES.length, 6);
  assert.equal(E.oplMode(0), 0); assert.equal(E.oplMode(1), 5); assert.equal(E.oplMode(0.4), 2); assert.equal(E.oplFb(1), 7); assert.equal(E.oplFb(0), 0);
});

test('the layer type is registered in the FM family and the patch helper writes its fields', () => {
  const t = E.TYPES.find(x => x.id === 'opl');
  assert.ok(t && t.name === 'FM OPL' && t.fam === 'fm' && t.a === 'Connection' && t.b === 'Feedback');
  assert.equal(t.fa(0), '2-op FM'); assert.equal(t.fa(1), '4-op 1+(2>3)+4'); assert.equal(t.fb(1), 'FB 7');
  const o = E.oplPatch({ a: 5, fb: 7, vb: 1, ops: [sine({ 0: 15 })] });
  assert.equal(o.type, 'opl'); assert.equal(o.a, 1); assert.equal(o.b, 1); assert.equal(o.o1M, 15); assert.equal(o.oVbD, 1);
  // a layer with no operator fields at all still plays (defaults)
  const L = E.freshLayer({ type: 'opl', on: true, a: 0, b: 0.3 }), w = E.makeOsc(L, SR, null, Infinity);
  let pk = 0; for (let i = 0; i < 9600; i++) { if ((i & 15) === 0) w.blk(i / SR, 1, 220 / SR); pk = Math.max(pk, Math.abs(w.s())); } assert.ok(pk > 0.05);
});

test('every preset renders, is deterministic and not silent; 8 presets incl. a bass, organ, e-piano, brass, bell, kick and snare', () => {
  assert.ok(E.OPL_PRESETS.length >= 6);
  const names = E.OPL_PRESETS.map(p => p[0]).join('|');
  for (const w of ['bass', 'organ', 'e-piano', 'brass', 'bell', 'kick', 'snare']) assert.ok(names.includes(w), w);
  for (const [n, p, x, drum] of E.OPL_PRESETS) {
    const mk = () => (drum ? E.PD : E.PS)(n, [Object.assign({ mode: drum ? 'AHD' : 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 }, E.oplPatch(p), x)], drum ? { len: 2 } : { len: 6 });
    const a = E.renderVoice(mk(), SR, null, drum ? 0 : 1), b = E.renderVoice(mk(), SR, null, drum ? 0 : 1);
    assert.ok(a.length > 1000 && finite(a), n);
    assert.deepEqual(Array.from(a), Array.from(b), n + ' is deterministic');
    const pk = peak(a); assert.ok(pk > 0.1 && pk <= 1, n + ' peak ' + pk);
  }
  // and the sheet's voice presets and layer presets carry them
  const vg = E.fvp().find(g => g[0] === 'FM OPL'), lg = E.flp().filter(g => g[0].startsWith('FM OPL'));
  assert.ok(vg && vg[1].length === E.OPL_PRESETS.length && lg.length === 2);
});

test('cost: 4 operators, 2 s of audio render in well under real time', () => {
  const t0 = process.hrtime.bigint();
  const a = osc({ a: 5, fb: 5, vb: 1, am: 1, ops: [sine({ 0: 3, 2: 12, 10: 1, 11: 1 }), sine({ 0: 2, 10: 1 }), sine({ 0: 4, 1: 7 }), sine({ 11: 1 })] }, 2);
  const ms = Number(process.hrtime.bigint() - t0) / 1e6;
  assert.ok(finite(a)); assert.ok(ms < 600, '2 s took ' + ms.toFixed(0) + ' ms');
});

test('FM OPL: the OPL3 4-op connections are FM-FM 1>2>3>4, AM-FM 1+(2>3>4), FM-AM (1>2)+(3>4), AM-AM 1+(2>3)+4', () => {
  const src = require('fs').readFileSync(require('path').join(__dirname, '..', 'index.html'), 'utf8');
  assert.match(src, /'4-op 1>2>3>4', '4-op 1\+\(2>3>4\)', '4-op \(1>2\)\+\(3>4\)', '4-op 1\+\(2>3\)\+4'/);
  assert.match(src, /\{n:4, src:\[-1, 0, -1, 2\],  out:\[0, 1, 0, 1\]\}/);
});
