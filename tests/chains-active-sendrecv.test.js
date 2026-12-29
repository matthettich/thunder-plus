// M2: in the app each track's node runs only part of the patch (focus). A Receive -> Sidechain Out island fed by a Send was skipped
// (the send was silent), and a Resample tapped off a chain (outputs not cabled on) never ran. Real engine, focused as the host does.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const B = 128;
const mod = (id, type, params) => ({ id, type, scope: 'mono', params: params || {} });
const cab = (a, pa, b, pb) => ({ from: [a, pa], to: [b, pb] });
function engine(doc, focus = 0){
  const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'chains/chains-worklet.js');
  const E = new ctx.ChainsDSP.ChainsEngine(48000, { focus, quality: 'full', transport: { tempo: 120, lpb: 4, ticks: 6, playing: true } });
  E.loadPatch(doc); return E;
}
/* track k's input is a steady .5 - .1*(k-1) */
function run(E, blocks = 4){
  const L = new Float32Array(16 * B); for (let k = 0; k < 4; k++) L.fill(.5 - .1 * k, k * B, (k + 1) * B);
  for (let b = 0; b < blocks; b++){ E.setTrackInputs(L, L); E.process(B); }
  return Math.max(...E.sendOut.subarray(0, B));
}
const act = E => [...E._active()].sort();
const main = [mod('ti', 'trackIn', { track: 1 }), mod('co', 'chainOut', { track: 1 })], mainC = [cab('ti', 'out', 'co', 'in')];
const pair = { modules: [...main, mod('s', 'send', { lab: 1 }), mod('r', 'recv', { lab: 1 }), mod('so', 'scout', { snd: 1 })], cables: [...mainC, cab('ti', 'out', 's', 'in'), cab('r', 'out', 'so', 'in')] };
const wired = { modules: [...main, mod('so', 'scout', { snd: 1 })], cables: [...mainC, cab('ti', 'out', 'so', 'in')] };

test('a Sidechain Out fed through Send / Receive sends what a cable would', () => {
  const want = run(engine(wired));
  assert.equal(want, .5);
  assert.equal(run(engine(pair)), want);
  assert.ok(act(engine(pair)).includes('so'));
});
test('... in the sending track\'s node only, and a label change drops it again', () => {
  assert.equal(run(engine(pair, 1)), 0);
  const E = engine(pair); assert.equal(run(E), .5);
  E.handleMessage({ op: 'param', id: 'r', name: 'lab', value: 2 }); assert.equal(run(E), 0);
});
test('a Sidechain Out whose drawn cables already reach a Chain Out keeps its node, pair or no pair', () => {
  // Track In 2 -> Chain Out 2 and Sidechain Out, which also takes (second port) a Receive fed from track 1
  const doc = { modules: [...main, mod('t2', 'trackIn', { track: 2 }), mod('c2', 'chainOut', { track: 2 }), mod('s', 'send', { lab: 1 }), mod('r', 'recv', { lab: 1 }), mod('so', 'scout', { snd: 1 })],
    cables: [...mainC, cab('t2', 'out', 'c2', 'in'), cab('t2', 'out', 'so', 'in'), cab('ti', 'out', 's', 'in'), cab('r', 'out', 'so', 'inR')] };
  assert.ok(!act(engine(doc, 0)).includes('so'));
  assert.ok(act(engine(doc, 1)).includes('so'));
});
test('a drawn-cable component through an unmatched Send stays as it was', () => {
  const doc = { modules: [...main, mod('x', 'atten', { offset: .25 }), mod('s', 'send', { lab: 5 }), mod('so', 'scout', { snd: 1 })],
    cables: [...mainC, cab('ti', 'out', 's', 'in'), cab('x', 'out', 's', 'inR'), cab('x', 'out', 'so', 'in')] };
  assert.equal(run(engine(doc)), .25);
});

const take = E => { let got = null; E.onResample = v => { got = v; }; const n = 2 * 96000 / B + 10; run(E, n); return got; };
const tap = (extra = [], cables = [cab('ti', 'out', 'rs', 'in')]) => ({ modules: [...main, mod('rs', 'resample', { rec: 1, bars: 0 }), ...extra], cables: [...mainC, ...cables] });
test('a Resample tapped off the chain records', () => {
  const got = take(engine(tap()));
  assert.ok(got, 'a take'); assert.equal(got.L[100], .5);
});
test('... also behind an effect of its own, or fed through Send / Receive', () => {
  const E = engine(tap([mod('g', 'atten', { amount: .5 })], [cab('ti', 'out', 'g', 'in'), cab('g', 'out', 'rs', 'in')]));
  assert.ok(act(E).includes('g'));
  assert.equal(take(E).L[100], .25);
  assert.equal(take(engine(tap([mod('s', 'send', { lab: 1 }), mod('r', 'recv', { lab: 1 })], [cab('ti', 'out', 's', 'in'), cab('r', 'out', 'rs', 'in')]))).L[100], .5);
});
test('a Resample fed by nothing this node runs stays off', () => {
  assert.ok(!act(engine(tap([], []))).includes('rs'), 'unpatched');
  const other = tap([mod('t2', 'trackIn', { track: 2 }), mod('c2', 'chainOut', { track: 2 })], [cab('t2', 'out', 'c2', 'in'), cab('t2', 'out', 'rs', 'in')]);
  assert.ok(!act(engine(other, 0)).includes('rs'), 'track 2\'s tap in track 1\'s node');
  assert.ok(act(engine(other, 1)).includes('rs'));
});
