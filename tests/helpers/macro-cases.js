// MACROS M2: the cases the three macros-m2 tests share. Each is a SOURCE patch (ordinary modules + patch.macro) and, written out by hand, the generated modules and
// cables its expansion must be (docs/plans/MACROS-DESIGN.md, test plan 10 A1). The same sources are packed for the frozen goldens (tests/golden/macros-xv1.json),
// rendered by both engines, and sent through the recorded build 857 (tests/fixtures/macros-857.json).
'use strict';
const fs = require('fs'), path = require('path');
const H = require('../helpers.js');
const TM = require('../../core/patch-macro.js');
const copy = v => JSON.parse(JSON.stringify(v));
const bytes = rel => new Uint8Array(fs.readFileSync(path.join(H.ROOT, rel)));
const TRANSPORT = () => ({ tempo: 120, lpb: 4, ticks: 6, playing: true });
const SIG = H.testSignal(128 * 400);

/* One engine of each kind in its own scope, as tests/macros-m1-engine.test.js makes them. `text`: another build's worklet source (the 857 fixture maker). */
const KINDS = {
  chains: {
    format: 'chains.patch', file: 'chains/chains-worklet.js',
    make(text){ const ctx = H.freezeClock(H.workletScope()); if (text) require('vm').runInContext(text, ctx); else H.load(ctx, this.file); ctx.ChainsDSP.wasmInit({ tfxBytes: bytes('chains/dsp/tfx.wasm') });
      const E = new ctx.ChainsDSP.ChainsEngine(48000, { focus: -1, quality: 'full', transport: TRANSPORT() }); E._n = 0; return { ctx, E, D: ctx.ChainsDSP }; },
    io: () => [{ id: 'i', type: 'trackIn', scope: 'mono', pos: [0, 0], collapsed: false, params: { track: 1 } }, { id: 'o', type: 'chainOut', scope: 'mono', pos: [900, 0], collapsed: false, params: { track: 1, level: 1 } }],
    pre: () => [], srcR: 'i.outR',
    block(E){ const s = SIG.subarray((E._n % 400) * 128, (E._n % 400 + 1) * 128); E._n++; E.setTrackInputs(s, s); E.process(128); E.quality = 'full'; },
  },
  waves: {
    format: 'waves.patch', file: 'waves/waves-worklet.js',
    make(text){ const ctx = H.freezeClock(H.pageScope()); if (text) require('vm').runInContext(text, ctx); else H.load(ctx, this.file); ctx.WavesDSP.wasmInit({ dspBytes: bytes('waves/dsp/thunder-dsp.wasm'), tfxBytes: bytes('waves/dsp/tfx.wasm') });
      const E = new ctx.WavesDSP.WavesEngine(48000, { hosted: false, maxVoices: 4, transport: TRANSPORT() }); E._n = 0; return { ctx, E, D: ctx.WavesDSP }; },
    io: () => [{ id: 'h', type: 'hostIn', scope: 'mono', pos: [0, 0], collapsed: false, params: {} }, { id: 'i', type: 'vco', scope: 'poly', pos: [100, 0], collapsed: false, params: {} }, { id: 'o', type: 'out', scope: 'mono', pos: [900, 0], collapsed: false, params: { slot: 1, level: 1 } }],
    pre: () => [{ from: ['h', 'pitch'], to: ['i', 'pitch'], bend: 0 }], srcR: 'i.out',
    block(E){ if (E._n === 0){ E.noteOn(60, 1); E.noteOn(67, .8); } E._n++; E.process(128); E.quality = 'full'; },
  },
};
/* Render a stored patch: `blocks` blocks of bus 1, as one hash per block (bit for bit) and the samples of the whole run. `during(E, block)` may edit while it plays. */
function render(kind, doc, blocks = 60, o = {}){
  const K = KINDS[kind], { E } = K.make(o.text); E.handleMessage({ op: 'patch', value: copy(doc) });
  const hashes = [], L = new Float32Array(blocks * 128), R = new Float32Array(blocks * 128);
  for (let b = 0; b < blocks; b++){ if (o.during) o.during(E, b); K.block(E); hashes.push(H.hashFloats([E.bus(1), E.busR(1)])); L.set(E.bus(1), b * 128); R.set(E.busR(1), b * 128); }
  return { hashes, L, R, E };
}

// ----- notation -----
const M = (id, type, params = {}, more = {}) => Object.assign({ id, type, scope: 'mono', pos: [0, 0], params }, more);
const C = s => { const fb = / fb$/.test(s), [a, b] = s.replace(/ fb$/, '').split('>'), e = x => { const k = x.indexOf('.'); return [x.slice(0, k), x.slice(k + 1)]; }; return Object.assign({ from: e(a), to: e(b), bend: 0 }, fb ? { fb: true } : {}); };
const port = (id, ...to) => ({ id, n: id, kind: 'audio', to: to.map(t => C('x.x>' + t).to) });
const def = (id, name, modules, cables, ins, outs, more = {}) => Object.assign({ id, uid: 'u-' + id, rev: 1, name, color: '#8a73c9', w: 250, byp: false, next: 9, modules, cables: cables.map(C), groups: [], notes: [], view: { x: 0, y: 0, zoom: 1, ui: 2 },
  ports: { in: ins, out: outs }, knobs: [], panel: null }, more);
const inst = (id, ref, more = {}) => Object.assign({ id, ref, pos: [300, 0], collapsed: false }, more);
/* The source patch of a case for one product: its ordinary in and out modules ('i', 'o'; …waves: a host In and an oscillator as 'i'), then the case's own. '@R' in a
   cable is the right-hand source of the product ('i.outR' in …chains, the oscillator again in …waves). */
function source(kind, c){
  const K = KINDS[kind], fix = s => s.replace('@R', K.srcR);
  return { format: K.format, version: 2, st2: 1, ti2: 1, meta: { name: c.name }, transport: { tempo: 120, lpb: 4, ticks: 6, swing: 0 },
    modules: K.io().concat(copy(c.modules || [])), cables: K.pre().concat((c.cables || []).map(fix).map(C)), groups: [], custom: [], view: { x: 0, y: 0, zoom: 1, ui: 2 },
    macro: { v: 1, xv: 1, defs: copy(c.defs), inst: copy(c.inst), cables: c.drawn.map(fix).map(C) } };
}
// What a test compares by hand: the generated modules as [id, type, params, text?] and the generated cables as 'a.out>b.in', in order
const lean = doc => ({ m: doc.modules.filter(m => TM.isGen(m.id)).map(m => typeof m.text === 'string' ? [m.id, m.type, m.params, m.text] : [m.id, m.type, m.params]),
  c: doc.cables.filter(c => TM.isGen(c.from[0]) || TM.isGen(c.to[0])).map(c => c.from.join('.') + '>' + c.to.join('.') + (c.fb === true ? ' fb' : '')) });
/* The same patch as a person would have built it before macros: no macro section, no generated groups, plain ids ('/' becomes '_'). */
function byHand(doc){
  const d = copy(doc), nm = id => id.replace(/\//g, '_'); delete d.macro; d.groups = (d.groups || []).filter(g => g.gen !== 1);
  for (const m of d.modules) m.id = nm(m.id); for (const c of d.cables){ c.from[0] = nm(c.from[0]); c.to[0] = nm(c.to[0]); }
  return d;
}

// ----- the definitions -----
const dPlain = def('d1', 'Tone', [M('c0', 'filter', { cutoff: 900, res: .4 }), M('c1', 'drive', { drive: .3 }, { pos: [330, 0] })], ['c0.out>c1.in'], [port('in', 'c0.in')], [port('out', 'c1.out')]);
const dStereo = def('d2', 'Echo', [M('c0', 'delay', { time: .11, regen: .5, mix: .5 })], [], [port('in', 'c0.in'), port('inR', 'c0.inR')], [port('out', 'c0.out'), port('outR', 'c0.outR')]);
// nested to depth 4: n1 holds n2 holds n3 holds n4
const dN4 = def('n4', 'Deep 4', [M('c0', 'onepole', { freq: 700 })], [], [port('in', 'c0.in')], [port('out', 'c0.lp')]);
const dN3 = def('n3', 'Deep 3', [M('c0', 'vca', { gain: .9 }), M('c1', 'macro', undefined, { ref: 'n4', pos: [100, 40] })], ['c0.out>c1.in'], [port('in', 'c0.in')], [port('out', 'c1.out')]);
const dN2 = def('n2', 'Deep 2', [M('c1', 'macro', undefined, { ref: 'n3', pos: [50, 20] }), M('c0', 'drive', { drive: .2 })], ['c1.out>c0.in'], [port('in', 'c1.in')], [port('out', 'c0.out')]);
const dN1 = def('n1', 'Deep 1', [M('c0', 'filter', { cutoff: 3000 }), M('c1', 'macro', undefined, { ref: 'n2', pos: [10, 10] })], ['c0.out>c1.in'], [port('in', 'c0.in')], [port('out', 'c1.out')]);
for (const d of [dN3, dN2, dN1]) for (const m of d.modules) if (m.type === 'macro') delete m.params;
const dFan = def('d4', 'Split', [M('c0', 'filter', { cutoff: 500 }), M('c1', 'drive', { drive: .6 }), M('c2', 'mixer', { chans: 2 })], ['c0.out>c2.in1', 'c1.out>c2.in2'], [port('in', 'c0.in', 'c1.in')], [port('out', 'c2.out')]);
const dSum = def('d5', 'Sum', [M('c0', 'filter', { cutoff: 500 }), M('c1', 'drive', { drive: .6 })], [], [port('in', 'c0.in', 'c1.in')], [port('out', 'c0.out', 'c1.out')]);
const dLoop = def('d6', 'Loop', [M('c0', 'dline', { time: 30, fb: 0 }), M('c1', 'vca', { gain: .5 })], ['c0.out>c1.in', 'c1.out>c0.in'], [port('in', 'c0.in')], [port('out', 'c0.out')]);
// two separate paths: In -> filter -> Out, and P1 -> drive -> P1 out. Its own Out back into its P1 is NOT a loop (3.3)
const dTwo = def('d7', 'Two paths', [M('c0', 'filter', { cutoff: 1500 }), M('c1', 'drive', { drive: .4 })], [], [port('in', 'c0.in'), port('p1', 'c1.in')], [port('out', 'c0.out'), port('p1o', 'c1.out')]);
const dSend = def('d8', 'Throw', [M('c0', 'send', { lab: 1 }), M('c1', 'recv', { lab: 1 }), M('c2', 'drive', { drive: .5 })], ['c1.out>c2.in'], [port('in', 'c0.in')], [port('out', 'c2.out')]);
const dSendOpen = def('d9', 'Shared throw', [M('c0', 'send', { lab: 2 }, { open: 1 }), M('c1', 'recv', { lab: 2 }, { open: 1 }), M('c2', 'drive', { drive: .5 })], ['c1.out>c2.in'], [port('in', 'c0.in')], [port('out', 'c2.out')]);
const dSendText = def('d10', 'Named', [M('c0', 'send', { lab: 0 }, { text: ' Verb ' }), M('c1', 'recv', { lab: 0 }, { text: 'verb' }), M('c2', 'recv', { lab: 0 }, { text: '' })], [], [port('in', 'c0.in')], [port('out', 'c1.out', 'c2.out')]);
const KNOBS = [
  { id: 'k1', n: 'Tone', r: [0, 1, .01], dv: .5, fk: 'pct', to: [{ id: 'c0', p: 'cutoff', lo: 200, hi: 8000, c: 2, t: [20, 20000, 1] }, { id: 'c1', p: 'drive', lo: .9, hi: .1, c: 1, t: [0, 1, .01] }] },
  { id: 'k2', n: 'Mode', r: [0, 3, 1], dv: 1, o: [[0, 'LP'], [1, 'HP'], [2, 'BP'], [3, 'Notch']], to: [{ id: 'c0', p: 'mode', same: 1, t: [0, 3, 1] }] },
  { id: 'k3', n: 'Res', r: [0, 1, .01], dv: .2, to: [{ id: 'c0', p: 'res', same: 1, t: [0, 1, .01] }] }];
const dKnob = def('d11', 'Knobs', [M('c0', 'filter', { cutoff: 900, res: .4, mode: 0 }), M('c1', 'drive', { drive: .3 })], ['c0.out>c1.in'], [port('in', 'c0.in')], [port('out', 'c1.out')], { knobs: KNOBS });
// an outer knob drives a nested macro's knob, and a port reaches the nested knob's jack
const dOuter = def('d12', 'Outer', [M('c0', 'vca', { gain: 1 }), M('c1', 'macro', undefined, { ref: 'd11', k: { k1: .25, k3: .6 } })], ['c0.out>c1.in'], [port('in', 'c0.in'), port('p1', 'c1.p:k3')], [port('out', 'c1.out')],
  { knobs: [{ id: 'k1', n: 'Amount', r: [0, 10, .1], dv: 5, to: [{ id: 'c1', p: 'k1', lo: 0, hi: 1, c: 1 }, { id: 'c0', p: 'gain', lo: 0, hi: 2, c: 1, t: [0, 4, .01] }] }] });
delete dOuter.modules[1].params;
const dByp = def('d13', 'Bypassable', [M('c0', 'delay', { time: .09, regen: .3, mix: .6 })], [], [port('in', 'c0.in'), port('inR', 'c0.inR')], [port('out', 'c0.out'), port('outR', 'c0.outR')], { byp: true });
const LFO = M('l', 'lfo', { rate: 3, depth: .5 }, { pos: [0, 200] });

/* name, the case's own ordinary modules and cables, definitions, instances, drawn cables, and the expansion BY HAND. kinds: where it runs (both unless said). */
const CASES = [
  { name: 'plain', defs: [dPlain], inst: [inst('xA', 'd1')], drawn: ['i.out>xA.in', 'xA.out>o.in'],
    flat: { m: [['xA/c0', 'filter', { cutoff: 900, res: .4 }], ['xA/c1', 'drive', { drive: .3 }]], c: ['xA/c0.out>xA/c1.in', 'i.out>xA/c0.in', 'xA/c1.out>o.in'] } },
  { name: 'stereo, two in a row', defs: [dStereo], inst: [inst('xA', 'd2'), inst('xB', 'd2', { pos: [600, 0] })], drawn: ['i.out>xA.in', '@R>xA.inR', 'xA.out>xB.in', 'xA.outR>xB.inR', 'xB.out>o.in', 'xB.outR>o.inR'],
    flat: { m: [['xA/c0', 'delay', { time: .11, regen: .5, mix: .5 }], ['xB/c0', 'delay', { time: .11, regen: .5, mix: .5 }]],
      c: ['i.out>xA/c0.in', '@R>xA/c0.inR', 'xA/c0.out>xB/c0.in', 'xA/c0.outR>xB/c0.inR', 'xB/c0.out>o.in', 'xB/c0.outR>o.inR'] } },
  { name: 'nested to depth 4', defs: [dN1, dN2, dN3, dN4], inst: [inst('xA', 'n1')], drawn: ['i.out>xA.in', 'xA.out>o.in'],
    flat: { m: [['xA/c0', 'filter', { cutoff: 3000 }], ['xA/c1/c1/c0', 'vca', { gain: .9 }], ['xA/c1/c1/c1/c0', 'onepole', { freq: 700 }], ['xA/c1/c0', 'drive', { drive: .2 }]],
      c: ['xA/c0.out>xA/c1/c1/c0.in', 'xA/c1/c1/c1/c0.lp>xA/c1/c0.in', 'xA/c1/c1/c0.out>xA/c1/c1/c1/c0.in', 'i.out>xA/c0.in', 'xA/c1/c0.out>o.in'] } },
  { name: 'a port that fans out', defs: [dFan], inst: [inst('xA', 'd4')], drawn: ['i.out>xA.in', 'xA.out>o.in'],
    flat: { m: [['xA/c0', 'filter', { cutoff: 500 }], ['xA/c1', 'drive', { drive: .6 }], ['xA/c2', 'mixer', { chans: 2 }]], c: ['xA/c0.out>xA/c2.in1', 'xA/c1.out>xA/c2.in2', 'i.out>xA/c0.in', 'i.out>xA/c1.in', 'xA/c2.out>o.in'] } },
  { name: 'a port that sums', defs: [dSum], inst: [inst('xA', 'd5')], drawn: ['i.out>xA.in', 'xA.out>o.in'],
    flat: { m: [['xA/c0', 'filter', { cutoff: 500 }], ['xA/c1', 'drive', { drive: .6 }]], c: ['i.out>xA/c0.in', 'i.out>xA/c1.in', 'xA/c0.out>o.in', 'xA/c1.out>o.in'] } },
  { name: 'feedback inside', defs: [dLoop], inst: [inst('xA', 'd6'), inst('xB', 'd6')], drawn: ['i.out>xA.in', 'xA.out>xB.in', 'xB.out>o.in'],
    flat: { m: [['xA/c0', 'dline', { time: 30, fb: 0 }], ['xA/c1', 'vca', { gain: .5 }], ['xB/c0', 'dline', { time: 30, fb: 0 }], ['xB/c1', 'vca', { gain: .5 }]],
      c: ['xA/c0.out>xA/c1.in', 'xA/c1.out>xA/c0.in fb', 'xB/c0.out>xB/c1.in', 'xB/c1.out>xB/c0.in fb', 'i.out>xA/c0.in', 'xA/c0.out>xB/c0.in', 'xB/c0.out>o.in'] } },
  { name: 'feedback across the boundary', modules: [M('d', 'dline', { time: 20 }, { pos: [300, 300] })], defs: [dTwo], inst: [inst('xA', 'd7'), inst('xB', 'd7')],
    // xA: its Out goes round through an ordinary delay into its own In (a real loop). xB: its Out goes into its own P1 (no loop: the two paths do not meet inside)
    drawn: ['i.out>xA.in', 'xA.out>d.in', 'd.out>xA.in', 'xA.out>xB.in', 'xB.out>xB.p1', 'xB.p1o>o.in'],
    flat: { m: [['xA/c0', 'filter', { cutoff: 1500 }], ['xA/c1', 'drive', { drive: .4 }], ['xB/c0', 'filter', { cutoff: 1500 }], ['xB/c1', 'drive', { drive: .4 }]],
      c: ['i.out>xA/c0.in', 'xA/c0.out>d.in', 'd.out>xA/c0.in fb', 'xA/c0.out>xB/c0.in', 'xB/c0.out>xB/c1.in', 'xB/c1.out>o.in'] } },
  { name: 'Send and Receive, private', kinds: ['chains'], defs: [dSend], inst: [inst('xA', 'd8'), inst('xB', 'd8')], drawn: ['i.out>xA.in', 'xA.out>o.in', 'xB.out>o.inR'],
    flat: { m: [['xA/c0', 'send', { lab: 0 }, 'xA/a'], ['xA/c1', 'recv', { lab: 0 }, 'xA/a'], ['xA/c2', 'drive', { drive: .5 }], ['xB/c0', 'send', { lab: 0 }, 'xB/a'], ['xB/c1', 'recv', { lab: 0 }, 'xB/a'], ['xB/c2', 'drive', { drive: .5 }]],
      c: ['xA/c1.out>xA/c2.in', 'xB/c1.out>xB/c2.in', 'i.out>xA/c0.in', 'xA/c2.out>o.in', 'xB/c2.out>o.inR'] } },
  { name: 'Send and Receive, shared with the patch', kinds: ['chains'], defs: [dSendOpen], inst: [inst('xA', 'd9'), inst('xB', 'd9')], drawn: ['i.out>xA.in', 'xA.out>o.in', 'xB.out>o.inR'],
    flat: { m: [['xA/c0', 'send', { lab: 2 }], ['xA/c1', 'recv', { lab: 2 }], ['xA/c2', 'drive', { drive: .5 }], ['xB/c0', 'send', { lab: 2 }], ['xB/c1', 'recv', { lab: 2 }], ['xB/c2', 'drive', { drive: .5 }]],
      c: ['xA/c1.out>xA/c2.in', 'xB/c1.out>xB/c2.in', 'i.out>xA/c0.in', 'xA/c2.out>o.in', 'xB/c2.out>o.inR'] } },
  { name: 'Send and Receive, named', kinds: ['chains'], defs: [dSendText], inst: [inst('xA', 'd10')], drawn: ['i.out>xA.in', 'xA.out>o.in'],
    flat: { m: [['xA/c0', 'send', { lab: 0 }, 'xA/~verb'], ['xA/c1', 'recv', { lab: 0 }, 'xA/~verb'], ['xA/c2', 'recv', { lab: 0 }, '']], c: ['i.out>xA/c0.in', 'xA/c1.out>o.in', 'xA/c2.out>o.in'] } },
  { name: 'knobs, set by hand', defs: [dKnob], inst: [inst('xA', 'd11', { k: { k1: .5, k2: 2 } }), inst('xB', 'd11', { k: { k1: 1, k3: .75 } })], drawn: ['i.out>xA.in', 'xA.out>xB.in', 'xB.out>o.in'],
    // k1 .5: cutoff 200 + 7800 * .5^2 = 2150; drive .9 - .8 * .5 = .5. xB k1 1: 8000 and .1 (as the arithmetic gives it); k2 not set: its default 1
    flat: { m: [['xA/c0', 'filter', { cutoff: 2150, res: .2, mode: 2 }], ['xA/c1', 'drive', { drive: .5 }], ['xB/c0', 'filter', { cutoff: 8000, res: .75, mode: 1 }], ['xB/c1', 'drive', { drive: .9 + (.1 - .9) * 1 }]],
      c: ['xA/c0.out>xA/c1.in', 'xB/c0.out>xB/c1.in', 'i.out>xA/c0.in', 'xA/c1.out>xB/c0.in', 'xB/c1.out>o.in'] } },
  { name: 'knobs with a cable: straight to the slider, a Scale helper, an Expression helper', modules: [LFO], defs: [dKnob], inst: [inst('xA', 'd11', { k: { k1: .35, k3: .3 } })],
    drawn: ['i.out>xA.in', 'xA.out>o.in', 'l.out>xA.p:k3', 'l.out>xA.p:k1'],
    // k3 has its slider's own range: the cable goes straight in (3.4 case 1). k1: cutoff is curved (an Expression: fractions of 20..20000), drive is straight (a Scale)
    flat: { m: [['xA/c0', 'filter', { cutoff: 20, res: .3, mode: 1 }], ['xA/c1', 'drive', { drive: 0 }],
        ['xA/_k1_0', 'expr', { k1: .35, k2: 0 }, '0.00900900901 + 0.39039039 * clip(a + k1, 0, 1) ^ 2'], ['xA/_k1_1', 'scale', { ilo: -.35, ihi: .65, olo: .9, ohi: .1, clip: 1 }]],
      c: ['xA/c0.out>xA/c1.in', 'i.out>xA/c0.in', 'xA/c1.out>o.in', 'l.out>xA/_k1_0.a', 'xA/_k1_0.out>xA/c0.p:cutoff', 'l.out>xA/_k1_1.in', 'xA/_k1_1.out>xA/c1.p:drive', 'l.out>xA/c0.p:res'] } },
  { name: 'a knob that follows KN', defs: [dKnob], inst: [inst('xA', 'd11', { k: { k1: .35, k3: .3 }, kn: { k1: 3, k3: 5 } })], drawn: ['i.out>xA.in', 'xA.out>o.in'],
    flat: { m: [['xA/c0', 'filter', { cutoff: 20, res: 0, mode: 1 }], ['xA/c1', 'drive', { drive: 0 }],
        ['xA/_k1_n', 'knob', { n: 3, value: .35, min: 0, max: 1 }], ['xA/_k1_0', 'expr', { k1: 0, k2: 0 }, '0.00900900901 + 0.39039039 * clip(a + k1, 0, 1) ^ 2'], ['xA/_k1_1', 'scale', { ilo: 0, ihi: 1, olo: .9, ohi: .1, clip: 1 }],
        ['xA/_k3_n', 'knob', { n: 5, value: .3, min: 0, max: 1 }]],
      c: ['xA/c0.out>xA/c1.in', 'i.out>xA/c0.in', 'xA/c1.out>o.in', 'xA/_k1_n.out>xA/_k1_0.a', 'xA/_k1_0.out>xA/c0.p:cutoff', 'xA/_k1_n.out>xA/_k1_1.in', 'xA/_k1_1.out>xA/c1.p:drive', 'xA/_k3_n.out>xA/c0.p:res'] } },
  { name: 'an outer knob on a nested macro', modules: [LFO], defs: [dOuter, dKnob], inst: [inst('xA', 'd12', { k: { k1: 2.5 } })], drawn: ['i.out>xA.in', 'xA.out>o.in', 'l.out>xA.p1'],
    // Amount 2.5 of 10: the nested Tone is .25 (cutoff 200 + 7800 * .0625 = 687.5, stepped to 688; drive .9 - .8 * .25 = .7), gain 0 + 2 * .25 = .5. The port P1 is the nested Res knob's jack
    flat: { m: [['xA/c0', 'vca', { gain: .5 }], ['xA/c1/c0', 'filter', { cutoff: 688, res: .6, mode: 1 }], ['xA/c1/c1', 'drive', { drive: .9 + (.1 - .9) * .25 }]],
      c: ['xA/c0.out>xA/c1/c0.in', 'xA/c1/c0.out>xA/c1/c1.in', 'i.out>xA/c0.in', 'xA/c1/c1.out>o.in', 'l.out>xA/c1/c0.p:res'] } },
  { name: 'bypass', defs: [dByp], inst: [inst('xA', 'd13'), inst('xB', 'd13', { byp: 1 })], drawn: ['i.out>xA.in', '@R>xA.inR', 'xA.out>xB.in', 'xA.outR>xB.inR', 'xB.out>o.in', 'xB.outR>o.inR'],
    flat: { m: [['xA/c0', 'delay', { time: .09, regen: .3, mix: .6 }], ['xA/_bL', 'switch', { pick: 0, fade: .005 }], ['xA/_bR', 'switch', { pick: 0, fade: .005 }],
        ['xB/c0', 'delay', { time: .09, regen: .3, mix: .6 }], ['xB/_bL', 'switch', { pick: 1, fade: .005 }], ['xB/_bR', 'switch', { pick: 1, fade: .005 }]],
      c: ['i.out>xA/c0.in', '@R>xA/c0.inR', 'xA/_bL.out>xB/c0.in', 'xA/_bR.out>xB/c0.inR', 'xB/_bL.out>o.in', 'xB/_bR.out>o.inR',
        'xA/c0.out>xA/_bL.a', 'i.out>xA/_bL.b', 'xA/c0.outR>xA/_bR.a', '@R>xA/_bR.b', 'xB/c0.out>xB/_bL.a', 'xA/_bL.out>xB/_bL.b', 'xB/c0.outR>xB/_bR.a', 'xA/_bR.out>xB/_bR.b'] } },
];
const kindsOf = c => c.kinds || ['chains', 'waves'];
const pairs = () => CASES.flatMap(c => kindsOf(c).map(kind => ({ kind, c, key: kind + ': ' + c.name })));
const packed = (kind, c) => { const r = TM.pack(source(kind, c)); if (!r.ok) throw new Error(c.name + ': pack refused ' + JSON.stringify(r.errs)); return r.doc; };
const table = kind => { const K = KINDS[kind]; if (!K._t) K._t = K.make().D.MODULES; return K._t; };

// ----- random macro patches (round trip, verify) -----
const rng = seed => { let s = seed >>> 0 || 1; return () => { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; return s / 4294967296; }; };
const POOL = ['delay', 'filter', 'drive', 'utility', 'vca', 'tremolo', 'lverb'];
/* A random source for …chains: 1-4 definitions of 1-4 effect modules in a row (sometimes a nested one, knobs, a private Send / Receive pair, a bypass), 1-5
   instances, drawn cables in a chain from the Track In to the Chain Out with some extra ones (to knob jacks, back round, between instances). */
function randomSource(seed){
  const r = rng(seed * 2654435761), pick = a => a[Math.floor(r() * a.length)], T = table('chains'), defs = [], nd = 1 + Math.floor(r() * 4);
  for (let k = 0; k < nd; k++){
    const n = 1 + Math.floor(r() * 4), mods = [], cab = [], knobs = [];
    for (let j = 0; j < n; j++){
      if (k > 0 && r() < .25){ const m = { id: 'c' + j, type: 'macro', ref: defs[Math.floor(r() * k)].id, pos: [j * 300, 0] }; if (r() < .5) m.k = { k1: +r().toFixed(2) }; mods.push(m); }
      else { const type = pick(POOL), ps = Object.entries(T[type].params).filter(([, v]) => v[3] < 1), params = {}; for (const [p, v] of ps) if (r() < .6) params[p] = +(v[1] + (v[2] - v[1]) * r()).toFixed(3); mods.push({ id: 'c' + j, type, scope: 'mono', pos: [j * 300, 0], params }); }
      if (j) cab.push('c' + (j - 1) + '.out>c' + j + '.in');
    }
    if (r() < .3){ mods.push({ id: 'c8', type: 'send', pos: [0, 200], params: { lab: 1 + Math.floor(r() * 2) } }, { id: 'c9', type: 'recv', pos: [0, 300], params: { lab: 1 + Math.floor(r() * 2) } }); cab.push('c0.out>c8.in', 'c9.out>c' + (n - 1) + '.in'); }
    const plain = mods.filter(m => T[m.type] && Object.keys(T[m.type].params).some(p => T[m.type].params[p][3] < 1));
    if (plain.length) for (let q = 0; q < 2; q++) if (r() < .7){ const m = pick(plain), ps = Object.entries(T[m.type].params).filter(([, v]) => v[3] < 1), [p, v] = pick(ps);
      if (knobs.some(K => K.to.some(t => t.id === m.id && t.p === p))) continue;
      knobs.push(r() < .4 ? { id: 'k' + (q + 1), n: 'K', r: [v[1], v[2], v[3]], dv: v[0], to: [{ id: m.id, p, same: 1, t: v.slice(1) }] }
        : { id: 'k' + (q + 1), n: 'K', r: [0, 1, .01], dv: +r().toFixed(2), to: [{ id: m.id, p, lo: v[1], hi: v[1] + (v[2] - v[1]) * r(), c: pick([1, 1, 2, .5]), t: v.slice(1) }] }); }
    defs.push(Object.assign(def('d' + k, 'Macro ' + k, mods, cab, [port('in', 'c0.in')], [port('out', 'c' + (n - 1) + '.out')]), { knobs, byp: r() < .3 }));
  }
  const ni = 1 + Math.floor(r() * 5), insts = [], drawn = []; let at = 'i.out';
  for (let k = 0; k < ni; k++){ const d = pick(defs), I = inst('x' + seed.toString(36) + 'q' + k, d.id, { pos: [300 + k * 400, 0] }); if (d.knobs.length && r() < .6) I.k = { [d.knobs[0].id]: +(d.knobs[0].r[0] + (d.knobs[0].r[1] - d.knobs[0].r[0]) * r()).toFixed(3) };
    if (d.byp && r() < .5) I.byp = 1; if (d.knobs.length && r() < .15) I.kn = { [d.knobs[0].id]: 1 + Math.floor(r() * 8) };
    insts.push(I); drawn.push(at + '>' + I.id + '.in'); at = I.id + '.out';
    if (d.knobs.length && r() < .4) drawn.push('l.out>' + I.id + '.p:' + pick(d.knobs).id);
    if (r() < .2) drawn.push(I.id + '.out>' + pick(insts).id + '.in'); }
  drawn.push(at + '>o.in');
  const extra = [LFO, M('e', 'drive', { drive: .2 })], own = r() < .5 ? ['i.outR>e.in', 'e.out>o.inR'] : ['i.outR>e.in', 'e.out>e.in fb', 'e.out>o.inR'];
  return source('chains', { name: 'random ' + seed, modules: extra, cables: own, defs, inst: insts, drawn: [...new Set(drawn)] });
}

/* The host's bottom panel for patch controls (deckChains in index.html), run against a stand-in page: `source` is the function's text (today's, or build 857's
   from the fixture), `patch` the song's chains patch. Returns the texts it set and how many control rows it made; the patch is the caller's to compare. */
function deckRun(source, patch){
  const vm = require('vm'), texts = {}, any = () => new Proxy(function () {}, { get: (t, k) => k === Symbol.toPrimitive ? () => '' : k === 'length' ? 0 : k === Symbol.iterator ? [][Symbol.iterator].bind([]) : any(), apply: () => any(), construct: () => any(), set: () => true });
  const scope = { S: { chainPatch: patch }, deck: { chn: true, fxbar: false }, deckShown: () => true, dkSec: () => ({ hidden: false }), dkTrack: () => 0, deckChnFold() {}, chainMods: () => new Set(patch.modules.map(m => m.id)), chainFeed: () => null,
    $: id => ({ id, replaceChildren() {}, classList: { toggle() {} }, append() {} }), setText: (e, t) => { texts[e.id] = t; }, d2: n => String(n).padStart(2, '0'), dkChnSig: '', dkChnT: 0, dkChnRows: [] };
  const ctx = vm.createContext(new Proxy(scope, { has: () => true, get: (t, k) => k in t ? t[k] : k === Symbol.unscopables ? undefined : (k in globalThis ? globalThis[k] : any()) }));
  vm.runInContext(source + '\ndeckChains();', ctx);
  return { texts, rows: scope.dkChnRows.length };
}

module.exports = { deckRun, TM, KINDS, CASES, pairs, kindsOf, source, packed, lean, byHand, render, table, randomSource, copy, C, M, def, port, inst, rng };
