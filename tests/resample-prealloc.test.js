// M3: …chains Resample allocated its take (up to 32 s a side) inside process() on the downbeat. The buffers are now made by the
// message that arms it, between blocks; the take the host gets is the same length and samples as before.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), X = require('./helpers/extract');
const B = 128, SR = 48000;
const mod = (id, type, params) => ({ id, type, scope: 'mono', params: params || {} });
const cab = (a, pa, b, pb) => ({ from: [a, pa], to: [b, pb] });
const patch = (rs, extra = {}) => ({ modules: [mod('i', 'trackIn', { track: 1 }), mod('rs', 'resample', rs), mod('o', 'chainOut', { track: 1 }), ...(extra.mods || [])],
  cables: [cab('i', 'out', 'rs', 'in'), cab('rs', 'out', 'o', 'in'), ...(extra.cables || [])] });
/* The real Thunder host wrapper (one node per track), its port transferring what the worklet hands over, as the browser does. */
function node(doc, track = 0, tempo = 120){
  const ctx = H.freezeClock(H.workletScope()), takes = [], big = []; let inProc = false;
  ctx.AudioWorkletProcessor = class { constructor(){ this.port = { postMessage(m, t){ if (m.op === 'resample') takes.push(structuredClone(m.value, { transfer: t })); }, onmessage: null }; } };
  H.load(ctx, 'chains/chains-worklet.js');
  ctx.Float32Array = class extends Float32Array { constructor(...a){ super(...a); if (inProc && a.length === 1 && this.length > 4096) big.push(this.length); } };
  const n = new (ctx.__registered['thunder-chains'])({ processorOptions: { track, patch: doc, transport: { tempo, playing: true } } });
  let t = 0;   // samples since PLAY: the input is a ramp, so a take says where it began
  const run = blocks => { for (let b = 0; b < blocks; b++){ const x = Float32Array.from({ length: B }, (_, i) => ((t + i) % 997) / 1000);
    const outs = [[new Float32Array(B), new Float32Array(B)], Array.from({ length: 8 }, () => new Float32Array(B))];
    inProc = true; n.p1([[x, x]], outs, undefined); inProc = false; t += B; } };
  const set = (name, value) => n.port.onmessage({ data: { target: 'chains-host', op: 'param', id: 'rs', name, value } });
  return { n, run, set, takes, big, at: () => t, held: () => { const r = n.engine.graph.mods.get('rs').inst.rs; return r ? r.L.length + r.R.length : 0; } };
}
/* what the page makes of a take: resampleIn, with the pad work (resampleApply) caught */
function pageTake(v){
  let got = null, later = null; const env = { Math, Map, setTimeout: f => { later = f; }, resampleApply: x => { got = x; } };
  vm.createContext(env); vm.runInContext(X.extract('index.html', ['rsPend', 'resampleIn']), env); env.resampleIn(v); later(); return got;
}
const bar = tempo => Math.round(4 * 60 / tempo * SR);
function check(v, len, from){
  const got = pageTake(v); assert.equal(got.L.length, len); assert.equal(got.R.length, len);
  for (const i of [0, 1, 500, len >> 1, len - 1]){ const want = Math.fround(((from + i) % 997) / 1000); assert.equal(got.L[i], want, 'L ' + i); assert.equal(got.R[i], want, 'R ' + i); }
}

test('arming by a message: no large allocation in process(), and the take is 1 bar from the downbeat', () => {
  const N = node(patch({ rec: 0, bars: 0 }));
  N.run(10); assert.equal(N.held(), 0, 'nothing held while Off');
  N.set('rec', 1); N.run(2 * bar(120) / B + 10);
  assert.deepEqual(N.big, []);
  assert.equal(N.takes.length, 1); check(N.takes[0], bar(120), bar(120));
});
test('a second take after Off, Armed: no allocation in process() either; Off releases the buffers', () => {
  const N = node(patch({ rec: 0, bars: 0 }));
  N.set('rec', 1); N.run(2 * bar(120) / B + 10); N.set('rec', 0); N.run(4); assert.equal(N.held(), 0);
  N.set('rec', 1); N.run(2 * bar(120) / B + 10);
  assert.equal(N.takes.length, 2); assert.deepEqual(N.big, []);
  N.set('rec', 0); assert.equal(N.held(), 0);
});
test('tempo and Bars changed between arming and the downbeat: the take still has the new length', () => {
  const N = node(patch({ rec: 0, bars: 0 }), 0, 180);
  N.run(10); N.set('rec', 1); N.run(10);
  N.n.port.onmessage({ data: { target: 'chains-host', op: 'transport', value: { tempo: 90 } } }); N.set('bars', 2);
  N.run(5 * bar(90) / B + 10);
  assert.equal(N.takes.length, 1); assert.deepEqual(N.big, []);
  check(N.takes[0], 4 * bar(90), bar(90));
});
test('Armed in the loaded patch, or by a cable into Record: ready without allocating in process()', () => {
  for (const doc of [patch({ rec: 1, bars: 0 }), patch({ rec: 0, bars: 0 }, { mods: [mod('k', 'atten', { offset: 1 })], cables: [cab('k', 'out', 'rs', 'p:rec')] })]){
    const N = node(doc); N.run(2 * bar(120) / B + 10);
    assert.deepEqual(N.big, []); assert.equal(N.takes.length, 1); assert.equal(pageTake(N.takes[0]).L.length, bar(120));
  }
});
test('a node that does not run the module holds no buffer for it', () => {
  const N = node(patch({ rec: 0 }), 3);
  N.set('rec', 1); N.run(20); assert.equal(N.held(), 0);
});
