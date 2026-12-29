// …waves modules are free-running (owner, 29 Dec 2026, against audit M5): a song start does not restart them. A sequence
// restarts one instead: a Knob module cabled into its Reset input, and KN1–KN8 stepped 00 → FF on the track.
// Proved here on the engine (module outputs) and end to end: song rows → makeSeq → Thunder Core → thunder-wlive node.
// Reset is edge-triggered (rising to 0.5). The Knob glides over one block, so the edge is mid-block: sample 63 of 0–127
// for a module that tests >= 0.5, sample 64 for one that tests > 0.5.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');

const SR = 48000, B = 128, EDGE = 64;   // EDGE: for the > 0.5 modules
const m = (id, type, params) => ({ id, type, params: params || {} });
const cable = (a, ap, b, bp) => ({ from: [a, ap], to: [b, bp] });
/* Knob K1 (Value 0, Min 0, Max 1: the defaults) into the Reset of one module `x`, whose `out` is heard on bus 1. */
const patch = (type, params, out) => ({ format: 'waves.patch', version: 1,
  modules: [m('k', 'knob', { n: 1 }), m('x', type, params), m('o', 'out', { slot: 1, level: 1 })],
  cables: [cable('k', 'out', 'x', 'reset'), cable('x', out, 'o', 'in')] });

const page = H.freezeClock(H.pageScope()); H.load(page, 'waves/waves-worklet.js');
const W = page.WavesDSP;

function engine(doc){
  const e = new W.WavesEngine(SR, { transport: { tempo: 120, playing: true } });
  e.knobs = new Float32Array(9).fill(-1);   // as the live node gives it
  e.loadPatch(doc);
  return e;
}
/* n blocks of the given outputs of module x, each joined into one array. `before(b)` runs ahead of block b. */
function run(e, outs, n, before){
  const got = Object.fromEntries(outs.map(k => [k, new Float32Array(n * B)]));
  for (let b = 0; b < n; b++){
    if (before) before(b);
    e.process(B);
    for (const k of outs) got[k].set(e._ios.get('x').out[k].subarray(0, B), b * B);
  }
  return got;
}
const same = (a, b, msg) => {
  assert.equal(a.length, b.length, msg);
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) assert.fail(`${msg}: sample ${i} is ${a[i]}, expected ${b[i]}`);
};
const differs = (a, b) => a.some((v, i) => v !== b[i]);

/* The modules whose Reset puts them exactly back to a fresh start. Rates that don't divide into the test's block
   counts, so none of them is at its start by chance when the knob moves. */
const EXACT = [
  { type: 'lfo', params: { rate: 1.7, shape: 2 }, outs: ['out'] },
  { type: 'clock', params: { div: 6, swing: .5 }, outs: ['gate', 'ramp', 'bar'] },
  { type: 'steps', params: { div: 3, s1: -1, s2: -.5, s3: 0, s4: .25, s5: .5, s6: .75, s7: 1, s8: -.25 }, outs: ['out', 'gate'] },
  { type: 'euclid', params: {}, outs: ['gate', 'accent'], edge: 63 },
];
const MID = 301, TAIL = 400;   // blocks before the knob moves (mid-cycle); blocks compared after it

for (const { type, params, outs, edge = EDGE } of EXACT) test(`Knob → ${type} Reset: 00 → FF restarts it as a fresh copy, holding FF lets it run, the next 00 → FF restarts it again`, () => {
  const doc = patch(type, params, outs[0]);
  const fresh = run(engine(doc), outs, MID + TAIL);                 // never reset: what a new copy puts out
  // knob: KN 00 from the start, FF at block MID, held; 00 again at A2; FF again at R2
  const A2 = MID + TAIL, R2 = A2 + 57, END = R2 + TAIL;
  const e = engine(doc);
  const got = run(e, outs, END, b => { e.knobs[1] = b < MID ? 0 : b < A2 ? 1 : b < R2 ? 0 : 1; });
  const free = run(engine(doc), outs, END);
  const at = MID * B + edge, at2 = R2 * B + edge;
  for (const k of outs){
    same(got[k].subarray(0, at), free[k].subarray(0, at), `${type}.${k}: free-running up to the edge`);
    // sample for sample a fresh start, through the whole time FF is held, the drop to 00 and up to the next edge
    same(got[k].subarray(at, at2), fresh[k].subarray(0, at2 - at), `${type}.${k}: restarted at the first FF, and only there`);
    same(got[k].subarray(at2), fresh[k].subarray(0, END * B - at2), `${type}.${k}: restarted again at the second FF`);
  }
  assert.ok(outs.some(k => differs(got[k].subarray(at, A2 * B), free[k].subarray(at, A2 * B))), 'the restart can be told from free-running');
});

for (const { type, params, outs } of EXACT) test(`${type}: a transport stop and start alone does not restart it (free-running)`, () => {
  const doc = patch(type, params, outs[0]);
  const e = engine(doc), free = run(engine(doc), outs, MID + TAIL);
  const got = run(e, outs, MID + TAIL, b => {
    if (b === MID) e.setTransport({ playing: false });
    if (b === MID + 40) e.setTransport({ playing: true });
  });
  for (const k of outs) same(got[k], free[k], `${type}.${k}`);
});

// The Sequencer's Reset rewinds the pattern only: its own step clock keeps running, so it is not a fresh copy.
test('Knob → Sequencer Reset: the next step played is step 1, on the same step grid (the step clock is not restarted)', () => {
  const steps = { s1: -12, s2: -9, s3: -6, s4: -3, s5: 0, s6: 3, s7: 6, s8: 9 };
  const doc = patch('seq', Object.assign({ rate: 3 }, steps), 'gate');
  const AT = 100 * 6 + 5, N = AT + 400;   // mid-pattern
  const e = engine(doc);
  const got = run(e, ['pitch', 'clock'], N, b => { e.knobs[1] = b < AT ? 0 : 1; });
  const free = run(engine(doc), ['pitch', 'clock'], N);
  same(got.clock, free.clock, 'the step pulses keep their times');
  const starts = got.clock.reduce((a, v, i) => (v && !got.clock[i - 1] ? a.concat(i) : a), []);
  const played = a => starts.filter(i => i > AT * B + EDGE).slice(0, 3).map(i => a.pitch[i]);   // Pitch out here: the step's semitones
  assert.deepEqual(played(got), [-12, -9, -6], 'steps 1, 2, 3 after the edge');
  assert.notEqual(played(free)[0], -12, 'free-running it would have played another step');
});

/* ── the track's rows → the knob → the module, through the real sequencer, core and live node ────────────────── */
const NT = 32, TRACK = 1, LINES = 32, LINE = .125;   // 120 BPM, 4 lines a beat
function audioScope(){
  const C = H.freezeClock(H.workletScope({ __tcNodes: new Map() }));
  H.load(C, 'waves/waves-worklet.js'); H.load(C, 'core/seq-core.js'); vm.runInContext('TFX = {};', C);
  return C;
}
/* one phrase on track 1; cmds: [[line, command, value]] */
function song(C, cmds){
  const fxi = n => vm.runInContext(`FXC.indexOf('${n}')`, C);
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: LINES, plen: [LINES], tune: new Array(12).fill(0), insts: [{ pad: 0, pan: 128 }], parts: [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [[[0, 0]]], mix: [], tfx: [], mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} },
    phrases: [Array.from({ length: LINES }, () => [-1, -1, -1, -1, 0, -1, -1, 0, -1, 0, -1, 0])] };
  for (const [line, c, v] of cmds){ assert.ok(fxi(c) >= 0, c); S.phrases[0][line][6] = fxi(c); S.phrases[0][line][7] = v; }
  S.song[0][TRACK] = 0;
  return S;
}
function sequence(C, cmds){
  C.__S = song(C, cmds); vm.runInContext('S = __S;', C);
  const sq = C.makeSeq(C.__S, 'song', { row: 0, once: true, sim: true }), evs = [];
  for (let i = 0; i < 200 && sq.alive(); i++) evs.push(...sq.step().evs.filter(e => e.type === 'chc'));
  return evs;
}
// 00 before each FF; line 12 writes FF again while the knob is still at FF
const ROWS = [[4, 'KN1', 0x00], [8, 'KN1', 0xFF], [12, 'KN1', 0xFF], [16, 'KN1', 0x00], [20, 'KN1', 0xFF]];

test('KN1 00 / FF rows become knob events for that track: k1 = 0 / 1 at the rows’ times', () => {
  const evs = sequence(audioScope(), ROWS);
  assert.deepEqual(evs.map(e => [e.track, e.p, e.v]), ROWS.map(([, , v]) => [TRACK, 'k1', v / 255]));
  const t0 = evs[0].t - ROWS[0][0] * LINE;
  evs.forEach((e, i) => assert.ok(Math.abs(e.t - t0 - ROWS[i][0] * LINE) < 1e-9, 'row ' + ROWS[i][0] + ' at ' + e.t));
});

function liveNode(C, doc){
  const Live = C.__registered['thunder-wlive'];
  const node = new Live({ processorOptions: { cid: TRACK + ':0:bass', doc, p: { bus: 1, level: 0, drive: 0 } } });
  const base = {}; for (const d of Live.parameterDescriptors) base[d.name] = [d.defaultValue];
  let block = 0;
  /* n blocks with one note held (lane 0) or released; returns what the node put out */
  node.play = (n, gate) => {
    const out = new Float32Array(n * B);
    for (let b = 0; b < n; b++, block++){
      C.currentTime = block * B / SR;
      const o = [[new Float32Array(B), new Float32Array(B)]];
      node.process([[]], o, Object.assign({}, base, { g0: [gate ? 1 : 0], t0: [gate ? 1 : 0] }));
      out.set(o[0][0], b * B);
    }
    return out;
  };
  return node;
}
const core = C => new C.__registered['thunder-core']();

test('end to end: the rows restart the patch’s LFO in the live node at each 00 → FF, sample for sample; a repeated FF does not', () => {
  const C = audioScope(), doc = patch('lfo', { rate: 1.7, shape: 2 }, 'out');
  const evs = sequence(C, ROWS);
  const N = Math.ceil(LINES * LINE * SR / B);
  // a fresh node that gets no knob: a new copy, free-running (both nodes made before the core has one to drive)
  const fresh = liveNode(audioScope(), doc).play(N, true);
  const node = liveNode(C, doc), tc = core(C);
  C.currentTime = 0;
  for (const ev of evs) assert.equal(tc.ev(ev), true, 'the core found the track’s waves node');
  const got = node.play(N, true);
  const edgeAt = ev => Math.ceil(ev.t * SR / B - 1e-6) * B + EDGE;   // the knob is read once a block
  const first = edgeAt(evs[1]), second = edgeAt(evs[4]);
  same(got.subarray(0, first), fresh.subarray(0, first), 'untouched before the first FF (KN1 00 changes nothing)');
  same(got.subarray(first, second), fresh.subarray(0, second - first), 'restarted at the first FF; the FF at line 12 and the 00 at line 16 do nothing');
  same(got.subarray(second), fresh.subarray(0, got.length - second), 'restarted again at the second 00 → FF');
  assert.ok(differs(got.subarray(first, second), fresh.subarray(first, second)), 'not the free-running sound');
});

for (const { type, params, outs } of EXACT) test(`live node: a song stop and a new start do not restart ${type}`, () => {
  const C = audioScope(), doc = patch(type, params, outs[0]);
  const node = liveNode(C, doc), tc = core(C), st = () => Object.assign({}, node.e._states.get('x').st);
  C.currentTime = 0;
  for (const ev of sequence(C, ROWS.slice(0, 2))) tc.ev(ev);       // the song leaves the knob at FF
  node.play(900, true);
  tc.stopAll(900 * B / SR);                                         // STOP: knob back to its Value (0), a falling edge
  node.play(1200, false);                                           // note released, long enough to idle
  const before = st();
  node.play(1, true);                                               // PLAY again, no KN yet
  const after = st();
  // one block on from where it was (mid-cycle), where a restart would have put it one block from the start
  const one = engine(doc); one.process(B);
  const key = type === 'lfo' ? 'phase' : 'ph', inc = one._states.get('x').st[key];   // (a fresh copy after one block)
  const moved = (after[key] - before[key] + 1) % 1;
  assert.ok(Math.abs(moved - inc) < 1e-9, `${key} moved on one block from ${before[key]} to ${after[key]}`);
  assert.ok(Math.abs(after[key] - inc) > 1e-3, 'not where a fresh copy is');
});
