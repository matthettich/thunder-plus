// Audit wave 5 (audio thread): a module that produces NaN/Infinity is silenced and reset on its own; the bus output never carries a
// non-finite sample; a plucked string makes no per-note arrays and sounds exactly as before; the pump parameter view is cached.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path');
const H = require('./helpers');
const N = 128, SR = 48000;
const D = (() => { const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'chains/chains-worklet.js'); return ctx.ChainsDSP; })();
const m = (id, type, params) => ({ id, type, scope: 'mono', params });
const eng = () => new D.ChainsEngine(SR, { focus: 0, quality: 'full', transport: { tempo: 120, lpb: 4, ticks: 6, playing: true } });
const PATCH = { modules: [m('a', 'trackIn', { track: 1 }), m('s', 'slew', { up: .001, dn: .001 }), m('c', 'chainOut', { track: 1, level: 1 })],
  cables: [{ from: ['a', 'out'], to: ['s', 'in'] }, { from: ['s', 'out'], to: ['c', 'in'] }] };
const run = (E, v) => { const x = new Float32Array(N).fill(v); E.setTrackInputs(x, x); E.process(N); return E.bus(1); };

test('a module that goes NaN is zeroed and reset on its own; the next block with good input plays again', () => {
  const E = eng(); E.loadPatch(PATCH);
  for (let i = 0; i < 40; i++) run(E, .5);
  const ok = run(E, .5)[N - 1]; assert.ok(ok > .4 && ok <= .5, 'passes sound: ' + ok);
  assert.equal(E.nanScrubs, 0, 'nothing scrubbed in normal running');
  const b = run(E, NaN); for (let i = 0; i < N; i++) assert.ok(Number.isFinite(b[i]), 'bus sample ' + i + ' is finite');
  assert.ok(E.nanScrubs >= 1, 'counted'); assert.ok(E.telemetry().nanScrubs >= 1, 'reported in telemetry');
  for (let i = 0; i < 40; i++) run(E, .5);
  const after = run(E, .5)[N - 1]; assert.ok(after > .4 && after <= .5, 'recovered, not silent until reload: ' + after);
  const inf = run(E, Infinity); for (let i = 0; i < N; i++) assert.ok(Number.isFinite(inf[i]));
});
test('scrubOut turns non-finite output samples into 0, counted, and leaves finite ones exactly as they are', () => {
  const E = eng(), L = new Float32Array([.25, NaN, -3, Infinity]), R = new Float32Array([NaN, -.5, 7, 1]);
  E.scrubOut(L, R, 4); assert.deepEqual([...L], [.25, 0, -3, 0]); assert.deepEqual([...R], [0, -.5, 7, 1]); assert.equal(E.nanScrubs, 3);
});
test('KSString: a pluck makes no arrays and gives the same string as the old code', () => {
  const src = fs.readFileSync(path.join(__dirname, '..', 'waves/waves-worklet.js'), 'utf8');
  const a = src.indexOf('const KS_EX'), b = src.indexOf('/* String: a Karplus');
  assert.ok(a > 0 && b > a); const body = src.slice(a, b);
  assert.ok(!/\.slice\(\)/.test(body) && !/new Float32Array\(n\)/.test(body), 'no per-pluck allocation left');
  const KS = new Function(body + '; return KSString;')();
  class Old extends KS { pluck(P, bright, pos, amp, rnd){
    P = Math.max(2, Math.min(this.N - 4, P));
    const n = Math.ceil(P) + 2, k = 0.04 + 0.96 * bright * bright, ex = new Float32Array(n); let lp = 0, pk = 1e-9;
    for (let i = 0; i < n; i++){ lp += (rnd() * 2 - 1 - lp) * k; ex[i] = lp; }
    const d = Math.max(1, Math.round(pos * P));
    if (pos > 0.01){ const s = ex.slice(), L = Math.max(2, Math.round(P)); for (let i = 0; i < n; i++) ex[i] = s[i] - s[((i - d) % L + L) % L]; }
    let mm = 0; for (let i = 0; i < n; i++) mm += ex[i]; mm /= n;
    for (let i = 0; i < n; i++){ ex[i] -= mm; pk = Math.max(pk, Math.abs(ex[i])); }
    const g = amp / pk, B = this.b, NN = this.N;
    for (let i = 0; i < n; i++){ const j = (this.w - n + i + NN) % NN; B[j] += ex[i] * g; }
    this.on = true; } }
  const rng = s => () => (s = (s * 1664525 + 1013904223) >>> 0) / 4294967296;
  for (const [P, br, pos] of [[109.3, .6, .13], [4000, .9, .4], [30, .1, 0], [3.5, 1, .5]]) {
    const x = new KS(SR), y = new Old(SR), r1 = rng(7), r2 = rng(7); let o1 = 0, o2 = 0;
    for (let k = 0; k < 3; k++) { x.pluck(P, br, pos, .8, r1); y.pluck(P, br, pos, .8, r2); for (let i = 0; i < 2000; i++) { o1 = x.tick(P, 1, .8); o2 = y.tick(P, 1, .8); assert.equal(o1, o2); } }
  }
});
test('the pump parameter view is made once, not per changed parameter per block', () => {
  const src = fs.readFileSync(path.join(__dirname, '..', 'chains/chains-worklet.js'), 'utf8');
  assert.ok(!/V = new Float32Array\(x\.memory\.buffer, x\.pump_values/.test(src)); assert.ok(/st\.vw = new Float32Array\(st\.vb, vp, d\.np\)/.test(src));
});
