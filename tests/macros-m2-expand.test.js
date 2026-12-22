// MACROS M2, the expander (docs/plans/MACROS-DESIGN.md sections 2 and 3, test plan 10 A). core/patch-macro.js turns a patch's macros (the source in patch.macro) into
// ordinary modules and cables with '/' in their ids, which is all the engines and older builds ever see.
//   A1  the expansion of each case equals the flat patch written out by hand in tests/helpers/macro-cases.js
//   A2  both engines play the packed patch bit for bit like the same patch built by hand with no macros in it
//   A3  a knob with a cable: straight to the slider it is exactly a hand-drawn cable; through a Scale or Expression helper it is the mapping, within 1e-6 of the range
//   A4  two instances with the same inner Send / Receive label do not hear each other; marked open, they do
//   A5  a macro in itself, a missing definition, an id that is too long, too many modules: refused whole, the patch unchanged
//   A6  frozen goldens for xv 1 (tests/golden/macros-xv1.json): what the expander makes for a source may never change within one xv
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers'), X = require('./helpers/extract');
const K = require('./helpers/macro-cases'), { TM, copy, C, M, def, port, inst } = K;
const GOLD = path.join(H.ROOT, 'tests/golden/macros-xv1.json');

test('A1: each case expands to the flat patch written by hand, modules and cables in order, in …chains and in …waves', () => {
  for (const { kind, c, key } of K.pairs()){
    const src = K.source(kind, c), r = TM.pack(src); assert.ok(r.ok, key + ': ' + JSON.stringify(r.errs));
    const want = { m: c.flat.m, c: c.flat.c.map(s => s.replace('@R', K.KINDS[kind].srcR)) };
    assert.deepEqual(K.lean(r.doc), want, key);
    // the ordinary part is the source's, first and untouched; every generated id has a '/', and no ordinary one has
    assert.deepEqual(r.doc.modules.slice(0, src.modules.length), src.modules, key); assert.ok(r.doc.modules.slice(src.modules.length).every(m => TM.isGen(m.id) && m.collapsed === true));
    assert.deepEqual(r.doc.cables.slice(0, src.cables.length).map(x => [x.from, x.to]), src.cables.map(x => [x.from, x.to]), key);
    assert.deepEqual(r.doc.macro, src.macro, key + ': the source is stored as it is');
    // one group per instance for older editors: marked gen, collapsed, holding exactly that instance's modules
    const gs = r.doc.groups.filter(g => g.gen === 1); assert.deepEqual(gs.map(g => g.id), c.inst.map(I => 'g' + I.id), key);
    for (const g of gs){ assert.deepEqual(g.modules, r.doc.modules.filter(m => m.id.startsWith(g.id.slice(1) + '/')).map(m => m.id)); assert.equal(g.collapsed, true); assert.equal(g.bounds.length, 4); assert.equal(g.name, c.defs.find(d => d.id === c.inst.find(I => 'g' + I.id === g.id).ref).name); }
    assert.equal(TM.verify(r.doc, K.table(kind)).ok, true, key + ': a packed patch verifies');
  }
});

test('A1: expansion is a pure function of the source: twice the same, the source untouched, no module table asked for', () => {
  for (const { kind, c, key } of K.pairs()){ const src = K.source(kind, c), was = JSON.stringify(src), a = TM.expand(src.macro), b = TM.expand(src.macro);
    assert.equal(JSON.stringify([a.modules, a.cables, a.groups]), JSON.stringify([b.modules, b.cables, b.groups]), key); assert.equal(JSON.stringify(src), was, key); }
});

test('A2: both engines play the packed patch bit for bit like the patch built by hand without macros (plain ids, no macro section)', () => {
  for (const { kind, c, key } of K.pairs()){
    const doc = K.packed(kind, c), a = K.render(kind, doc, 50), b = K.render(kind, K.byHand(doc), 50);
    assert.deepEqual(a.hashes, b.hashes, key);
    assert.ok(a.L.some(v => v !== 0), key + ': it makes sound');
  }
});

test('A2: a macro that is not bypassed plays exactly as with no Switch at all; bypassed, exactly its input (the Switch copies when it is settled)', () => {
  const c = K.CASES.find(q => q.name === 'bypass');
  // …waves: with a per-voice inside. (A shared module inside a macro whose input is per voice is NOT exact there: the Switch then runs per voice and gets the shared
  // module a block late and split between the voices. See the status note in the design, 3.7: M4 must not offer Bypass for that case.)
  const wv = { name: 'bypass, per voice', defs: [def('d13', 'Bypassable', [M('c0', 'onepole', { freq: 400 })], [], [port('in', 'c0.in')], [port('out', 'c0.lp')], { byp: true })], inst: c.inst, drawn: ['i.out>xA.in', 'xA.out>xB.in', 'xB.out>o.in'] };
  for (const [kind, q, thru] of [['chains', c, ['i.out>xA.in', '@R>xA.inR', 'xA.out>o.in', 'xA.outR>o.inR']], ['waves', wv, ['i.out>xA.in', 'xA.out>o.in']]]){
    const noSwitch = x => ({ ...x, defs: [{ ...x.defs[0], byp: false }] }), both = { ...q, inst: [inst('xA', 'd13'), inst('xB', 'd13')] };
    assert.deepEqual(K.render(kind, K.packed(kind, both), 50).hashes, K.render(kind, K.packed(kind, noSwitch(both)), 50).hashes, kind + ': not bypassed');
    const a = K.render(kind, K.packed(kind, q), 50);   // the case itself: xA plays, xB is bypassed
    assert.deepEqual(a.hashes, K.render(kind, K.packed(kind, noSwitch({ ...q, inst: [inst('xA', 'd13')], drawn: thru })), 50).hashes, kind + ': bypassed is its input'); assert.ok(a.L.some(v => v !== 0));
    // the switch itself: bypass() changes the source and the flat copy together and gives the one 'params' edit; sent while playing it is heard, and back again
    const doc = K.packed(kind, both), list = TM.bypass(doc, 'xB', 1); assert.deepEqual(list, doc.modules.filter(m => /^xB\/_b[LR]$/.test(m.id)).map(m => [m.id, 'pick', 1]));
    assert.equal(JSON.stringify(doc), JSON.stringify(K.packed(kind, q)), kind + ': the patch is the one packed with byp 1'); assert.equal(TM.verify(doc, K.table(kind)).ok, true);
    const live = K.render(kind, K.packed(kind, both), 50, { during(E, blk){ if (blk === 10) E.handleMessage({ op: 'params', list }); } });
    assert.deepEqual(live.hashes.slice(0, 10), K.render(kind, K.packed(kind, both), 10).hashes); assert.deepEqual(live.hashes.slice(14), a.hashes.slice(14), kind + ': after the 5 ms fade it is the bypassed patch');
  }
});

test('A3: a knob with a cable. Straight to the slider it is exactly a cable drawn to the slider by hand; a helper gives the mapping within 1e-6 of the range', () => {
  for (const kind of ['chains', 'waves']){
    const T = K.table(kind);
    // case 1: Res has its slider's own range. The macro against an ordinary filter with the LFO cabled to its Res jack
    const one = { name: 'res', modules: [M('l', 'lfo', { rate: 3, depth: .5 })], defs: [def('d', 'F', [M('c0', 'filter', { cutoff: 900, res: .4 })], [], [port('in', 'c0.in')], [port('out', 'c0.out')], { knobs: [{ id: 'k1', n: 'Res', r: [0, 1, .01], dv: .2, to: [{ id: 'c0', p: 'res', same: 1, t: [0, 1, .01] }] }] })],
      inst: [inst('xA', 'd', { k: { k1: .3 } })], drawn: ['i.out>xA.in', 'xA.out>o.in', 'l.out>xA.p:k1'] };
    const hand = K.source(kind, { name: 'hand', modules: [M('l', 'lfo', { rate: 3, depth: .5 }), M('f', 'filter', { cutoff: 900, res: .3 })], cables: ['i.out>f.in', 'f.out>o.in', 'l.out>f.p:res'], defs: [], inst: [], drawn: [] }); delete hand.macro;
    assert.deepEqual(K.render(kind, K.packed(kind, one), 80).hashes, K.render(kind, hand, 80).hashes, kind + ': case 1 is a direct cable, bit for bit');
    // cases 2 and 3: what reaches the slider. The knob at x0, an LFO on its jack; the target's value each block must be lo + (hi - lo) * clamp(x0 + lfo, 0, 1) ^ c
    for (const [c, lo, hi] of [[1, 200, 8000], [1, 9000, 300], [2, 200, 8000], [.5, 100, 4000]]) for (const x0 of [0, .35, 1]){
      const mk = def('d', 'F', [M('c0', 'filter', { cutoff: 900 })], [], [port('in', 'c0.in')], [port('out', 'c0.out')], { knobs: [{ id: 'k1', n: 'Tone', r: [0, 1, .01], dv: .5, to: [{ id: 'c0', p: 'cutoff', lo, hi, c, t: [20, 20000, 0] }] }] });   // (t's step 0: this test reads the value before the slider's own rounding to whole Hz)
      const doc = K.packed(kind, { name: 'tone', modules: [M('l', 'lfo', { rate: 7, depth: 1 })], defs: [mk], inst: [inst('xA', 'd', { k: { k1: x0 } })], drawn: ['i.out>xA.in', 'xA.out>o.in', 'l.out>xA.p:k1'] });
      const helper = doc.modules.find(m => m.id === 'xA/_k1_0'); assert.equal(helper.type, c === 1 ? 'scale' : 'expr'); assert.equal(doc.modules.find(m => m.id === 'xA/c0').params.cutoff, 20, 'the slider itself sits at its minimum');
      let worst = 0, moved = 0, last = null;
      K.render(kind, doc, 60, { during(E, b){ if (!b) return;   // (after each block: what the helper put out, and what the LFO did, first sample: a slider's jack is read once a block)
        const bufs = id => kind === 'waves' ? E._bufs(E.graph.mods.get(id), -1) : E._bufs(E.graph.mods.get(id)), out = bufs('xA/_k1_0').out.out[0], lfo = bufs('l').out.out[0];
        const x = Math.min(1, Math.max(0, x0 + lfo)), want = (lo + (hi - lo) * Math.pow(x, c) - 20) / 19980; worst = Math.max(worst, Math.abs(out - want)); if (last !== null && out !== last) moved++; last = out; } });
      assert.ok(worst <= 1e-6, `${kind} c ${c} ${lo}..${hi} at ${x0}: off by ${worst} of the range`); assert.ok(moved > 20, 'the LFO moves it');
    }
    assert.ok(T.scale && T.expr && T.switch && T.knob, kind + ' has the helper modules');
  }
});

test('A3: a knob that follows KN: the Knob module carries the knob\'s place, and with no KN set by the song the sound is that of the knob set by hand', () => {
  const kn = K.CASES.find(q => q.name === 'a knob that follows KN'), by = { ...kn, inst: [inst('xA', 'd11', { k: { k1: .35, k3: .3 } })] };
  const a = K.render('chains', K.packed('chains', kn), 60), b = K.render('chains', K.packed('chains', by), 60);
  let worst = 0; for (let i = 128 * 4; i < a.L.length; i++) worst = Math.max(worst, Math.abs(a.L[i] - b.L[i]));   // (a slider's jack and a helper: float rounding, and whole Hz on the cutoff)
  assert.ok(worst < 2e-3, 'off by ' + worst); assert.ok(a.L.some(v => v !== 0));
  // the song sets KN3: the Tone knob follows it
  const c = K.render('chains', K.packed('chains', kn), 60, { during(E, blk){ if (blk === 0) E.knobs[3] = .9; } });
  assert.notDeepEqual(c.hashes.slice(10), a.hashes.slice(10), 'KN3 is heard');
});

test('A4: two instances with the same Send / Receive label inside do not hear each other; marked open ("Shared with the patch") they do', () => {
  const priv = K.render('chains', K.packed('chains', K.CASES.find(q => q.name === 'Send and Receive, private')), 30), open = K.render('chains', K.packed('chains', K.CASES.find(q => q.name === 'Send and Receive, shared with the patch')), 30);
  assert.ok(priv.L.some(v => v !== 0), 'xA hears its own Send'); assert.ok(priv.R.every(v => Math.abs(v) < 1e-12), 'xB, which is fed nothing, hears nothing of xA');   // (not 0: the Drive adds its guard against denormals)
  assert.ok(open.L.some(v => v !== 0)); assert.ok(open.R.some(v => Math.abs(v) > 1e-3), 'open: xB\'s Receive gets xA\'s Send');
  // the page's bus plan pairs them by the same rule as the engine
  const { srEdges } = X.run('index.html', ['srEdges'], {}), doc = K.packed('chains', K.CASES.find(q => q.name === 'Send and Receive, private'));
  assert.deepEqual(JSON.parse(JSON.stringify(srEdges(doc.modules, doc.cables))), [['xA/c0', 'xA/c1']]);
});

test('A5: refused whole, the patch unchanged: a macro inside itself, a missing definition, nested too deep, an id too long, too many modules, a malformed definition', () => {
  const base = K.CASES[0], src = (defs, insts, more) => K.source('chains', Object.assign({ name: 'bad', defs, inst: insts, drawn: ['i.out>xA.in', 'xA.out>o.in'] }, more));
  const self = def('s', 'Self', [M('c0', 'drive'), { id: 'c1', type: 'macro', ref: 's' }], [], [port('in', 'c0.in')], [port('out', 'c0.out')]);
  const a = def('a', 'A', [{ id: 'c0', type: 'macro', ref: 'b' }], [], [port('in', 'c0.in')], [port('out', 'c0.out')]), b = def('b', 'B', [M('c0', 'drive'), { id: 'c1', type: 'macro', ref: 'a' }], [], [port('in', 'c0.in')], [port('out', 'c0.out')]);
  const deep = [0, 1, 2, 3, 4].map(k => def('n' + k, 'N' + k, k < 4 ? [M('c0', 'drive'), { id: 'c1', type: 'macro', ref: 'n' + (k + 1) }] : [M('c0', 'drive')], [], [port('in', 'c0.in')], [port('out', 'c0.out')]));
  const big = def('big', 'Big', Array.from({ length: 200 }, (_, k) => M('c' + k, 'drive')), [], [port('in', 'c0.in')], [port('out', 'c0.out')]);
  const long = def('l', 'Long', [M('a_module_with_a_longer_name_of_its_own', 'drive')], [], [], []);
  const twoPorts = def('p', 'P', [M('c0', 'drive')], [], [port('in', 'c0.in'), port('p1', 'c0.in')], [port('out', 'c0.out')]);
  const many = def('m', 'M', [M('c0', 'drive')], [], [port('in', 'c0.in')], [port('out', 'c0.out')], { knobs: Array.from({ length: 17 }, (_, k) => ({ id: 'k' + k, r: [0, 1, .01], dv: 0, to: [] })) });
  const cases = [['cycle', src([self], [inst('xA', 's')])], ['cycle', src([a, b], [inst('xA', 'a')])], ['ref', src([], [inst('xA', 'nobody')])], ['ref', src([def('h', 'H', [{ id: 'c0', type: 'macro', ref: 'gone' }], [], [], [])], [inst('xA', 'h')])],
    ['depth', src(deep, [inst('xA', 'n0')])], ['count', src([big], [inst('xA', 'big'), inst('xB', 'big'), inst('xC', 'big')])], ['idlen', src([long], [inst('x234567890', 'l')], { drawn: [] })],
    ['def', src([{ id: 'q', modules: [M('has/slash', 'drive')] }], [inst('xA', 'q')])], ['def', src([{ id: 'q', modules: [M('_helper', 'drive')] }], [inst('xA', 'q')])], ['def', src([{ id: 'q', modules: [M('c0', 'drive'), M('C0', 'drive')] }], [inst('xA', 'q')])],
    ['dup', src(base.defs, [inst('xA', 'd1'), inst('xa', 'd1')])], ['dup', src(base.defs, [inst('i', 'd1')])], ['name', src(base.defs, [inst('x/A', 'd1')])], ['jack', src([twoPorts], [inst('xA', 'p')])], ['knobs', src([many], [inst('xA', 'm')])],
    ['cable', src(base.defs, [inst('xA', 'd1')], { drawn: ['i.out>o.in'] })], ['slash', Object.assign(src(base.defs, [inst('xA', 'd1')]), { modules: K.KINDS.chains.io().concat([M('stray/id', 'drive')]) })]];
  for (const [code, s] of cases){ const was = JSON.stringify(s), r = TM.pack(s);
    assert.equal(r.ok, false, code); assert.equal(r.doc, undefined, 'no half-made patch'); assert.ok(r.errs.some(e => e.code === code), code + ': ' + JSON.stringify(r.errs)); assert.equal(JSON.stringify(s), was, code + ': the source is untouched');
    assert.deepEqual(TM.check(s).map(e => e.code), r.errs.map(e => e.code)); }
  // 47 bytes is the longest id made (native live edits refuse longer ones); a nesting of exactly 4 is allowed
  const d47 = def('l', 'L', [M('c'.repeat(47 - 'x234567890/'.length), 'drive')], [], [], []); assert.equal(TM.pack(src([d47], [inst('x234567890', 'l')], { drawn: [] })).ok, true);
  assert.equal(TM.pack(src([Object.assign(copy(d47), { modules: [M('c'.repeat(48 - 'x234567890/'.length), 'drive')] })], [inst('x234567890', 'l')], { drawn: [] })).ok, false);
  assert.equal(TM.pack(src(deep.slice(1), [inst('xA', 'n1')])).ok, true);
  // On load nothing is refused: an instance that cannot be expanded gives no modules, the rest still does (2.5), and the expander cannot be made to run away
  const mixed = src([self].concat(base.defs), [inst('xA', 's'), inst('xB', 'd1'), inst('xC', 'nobody')], { drawn: ['i.out>xB.in', 'xB.out>o.in', 'xA.out>xB.in'] }), L = TM.pack(mixed, null, { lenient: true });
  assert.equal(L.ok, true); assert.deepEqual(K.lean(L.doc).m.map(m => m[0]), ['xB/c0', 'xB/c1']); assert.deepEqual(L.doc.macro.inst.map(I => I.id), ['xA', 'xB', 'xC'], 'they stay in the source');
  const bomb = [0, 1, 2, 3].map(k => def('b' + k, 'B', k < 3 ? Array.from({ length: 16 }, (_, j) => ({ id: 'c' + j, type: 'macro', ref: 'b' + (k + 1) })) : Array.from({ length: 16 }, (_, j) => M('c' + j, 'drive')), [], [], []));
  const E = TM.expand({ v: 1, xv: 1, defs: bomb, inst: [inst('xA', 'b0')], cables: [] }); assert.equal(E.modules.length, 0); assert.deepEqual(E.bad, [{ inst: 'xA', code: 'huge' }]);
  // more than 256 modules packs, with a warning
  const w = TM.pack(src([big], [inst('xA', 'big'), inst('xB', 'big')], { drawn: [] })); assert.equal(w.ok, true); assert.deepEqual(w.warn.map(x => x.code), ['large']);
});

test('feedback marks: this file\'s fbFix gives the editors\' answers on 300 random cable lists, and a packed patch is left alone by an editor\'s fbFix on load', () => {
  const eds = ['chains/index.html', 'waves/index.html'].map(f => X.run(f, ['fbOk', 'fbReach', 'fbCyclic', 'fbFix'], {}).fbFix), r = K.rng(77);
  let marked = 0, unsettled = 0;
  for (let n = 0; n < 300; n++){
    const ids = Array.from({ length: 2 + Math.floor(r() * 6) }, (_, k) => 'm' + k), L = Array.from({ length: 1 + Math.floor(r() * 12) }, () => { const c = { from: [ids[Math.floor(r() * ids.length)], 'out'], to: [ids[Math.floor(r() * ids.length)], 'in' + Math.floor(r() * 3)] }; if (r() < .25) c.fb = true; return c; });
    if (r() < .1) L.push(null, { from: 'x' });
    const mine = copy(L), ch = TM.fbFix(mine);
    for (const f of eds){ const theirs = copy(L), tc = f(theirs); assert.deepEqual(JSON.parse(JSON.stringify(theirs)), mine, 'list ' + n); assert.equal(tc.length, ch.length); }
    marked += mine.some(c => c && c.fb === true); const again = copy(mine); if (TM.fbFix(again).length) unsettled++;
    const rest = copy(L); TM.fbSettle(rest); const once = copy(rest); assert.equal(eds[0](once).length, 0, 'settled: an editor\'s load changes no mark, list ' + n);
  }
  assert.ok(marked > 100); assert.ok(unsettled > 0, 'the editors\' rule is not its own fixed point on some lists (' + unsettled + '): why pack runs it until it rests');
  for (const { kind, c, key } of K.pairs()){ const doc = K.packed(kind, c), was = JSON.stringify(doc.cables); assert.equal(eds[0](doc.cables).length, 0, key); assert.equal(JSON.stringify(doc.cables), was); }
});

test('A6: frozen goldens, xv 1. The packed patch of every case and of 6 random sources, byte for byte', () => {
  const now = {}; for (const { kind, c, key } of K.pairs()) now[key] = K.packed(kind, c);
  for (let s = 1; s <= 6; s++){ const r = TM.pack(K.randomSource(s)); assert.ok(r.ok, JSON.stringify(r.errs)); now['random ' + s] = r.doc; }
  if (process.env.MACROS_XV1_FREEZE === 'write' && !fs.existsSync(GOLD)){ fs.writeFileSync(GOLD, '{\n' + Object.keys(now).map(k => JSON.stringify(k) + ': ' + JSON.stringify(now[k])).join(',\n') + '\n}\n'); }
  const want = JSON.parse(fs.readFileSync(GOLD, 'utf8'));
  assert.deepEqual(Object.keys(now), Object.keys(want), 'the cases themselves are frozen too: add new ones under a new name, never change one');
  for (const k in want) assert.equal(JSON.stringify(now[k]), JSON.stringify(want[k]), k + ': the expander\'s output changed. Within xv 1 it never may: every saved macro would look edited and be detached. A new algorithm is a new xv, with expand1 kept.');
  assert.equal(TM.XV, 1); for (const k in want) assert.equal(want[k].macro.xv, 1);
  // and from the goldens alone, with no case code: the stored source still expands to the stored flat copy
  for (const k in want){ assert.equal(JSON.stringify(TM.pack(TM.unpack(want[k]), want[k], { lenient: true }).doc), JSON.stringify(want[k]), k); assert.equal(TM.verify(want[k]).ok, true, k); }
});

test('a crafted file cannot hang the app: nested definitions are sized before anything is built, and jacks and cables are counted', () => {
  const t0 = Date.now(), nest = (w, inner) => { const d = [inner(w)]; for (let k = 1; k < 4; k++) d.push({ id: 'd' + k, name: 'x', cables: [], ports: { in: [{ id: 'in', to: Array.from({ length: w }, (_, i) => ['n' + i, 'in']) }], out: [{ id: 'out', to: Array.from({ length: w }, (_, i) => ['n' + i, 'out']) }] },
    modules: Array.from({ length: w }, (_, i) => ({ id: 'n' + i, type: 'macro', ref: 'd' + (k - 1) })) }); return d; };
  const leaf = w => ({ id: 'd0', name: 'x', cables: [], ports: { in: [{ id: 'in', to: [['m0', 'in']] }], out: [{ id: 'out', to: [['m0', 'out']] }] }, modules: Array.from({ length: w }, (_, i) => ({ id: 'm' + i, type: 'gain' })) });
  const big = TM.expand({ v: 1, xv: 1, defs: nest(200, leaf), inst: [{ id: 'xA', ref: 'd3' }], cables: [] });   // 1.6 thousand million modules, were they made
  assert.equal(big.modules.length, 0); assert.deepEqual(big.bad, [{ inst: 'xA', code: 'huge' }]);
  // few modules, but ports that repeat their jacks: the cables multiply instead
  const many = [{ id: 'd0', name: 'x', cables: [], ports: { in: [{ id: 'in', to: Array.from({ length: 300 }, () => ['m0', 'in']) }], out: [{ id: 'out', to: Array.from({ length: 300 }, () => ['m0', 'out']) }] }, modules: [{ id: 'm0', type: 'gain' }] }];
  for (let k = 1; k < 4; k++) many.push({ id: 'd' + k, name: 'x', cables: [], ports: { in: [{ id: 'in', to: Array.from({ length: 300 }, () => ['n', 'in']) }], out: [{ id: 'out', to: Array.from({ length: 300 }, () => ['n', 'out']) }] }, modules: [{ id: 'n', type: 'macro', ref: 'd' + (k - 1) }] });
  const doc = { format: 'chains.patch', version: 2, modules: [{ id: 'm9', type: 'gain', params: {} }, { id: 'xA/n_m0', type: 'gain', params: {} }], cables: [], groups: [],
    macro: { v: 1, xv: 1, defs: many, inst: [{ id: 'xA', ref: 'd3' }, { id: 'xB', ref: 'd3' }], cables: [{ from: ['xA', 'out'], to: ['xB', 'in'] }] } };
  const E = TM.expand(doc.macro); assert.equal(E.modules.length, 0); assert.ok(E.bad.length === 2 && E.bad.every(b => b.code === 'huge'));
  const r = TM.migrate(doc); assert.ok(r.changed); assert.ok(!doc.modules.some(m => m.id.includes('/')), 'the flat copy stays, as ordinary modules'); assert.equal(doc.modules.length, 2);
  assert.ok(Date.now() - t0 < 3000, 'quick');
});

test('a crafted file (review of #980): a chain of definitions of any length is refused as too deep, not a full stack; instances with nothing in them are counted before they are made', () => {
  const lim = TM.LIMITS.hard, I = [{ id: 'xA', ref: 'd0' }], empty = id => ({ id, name: 'x', modules: [], cables: [] }), nest = (id, ref, w) => ({ id, name: 'x', cables: [], modules: Array.from({ length: w }, (_, i) => ({ id: 'n' + i, type: 'macro', ref })) });
  const N = 20000, chain = Array.from({ length: N }, (_, i) => i < N - 1 ? nest('d' + i, 'd' + (i + 1), 1) : empty('d' + i)), src = { format: 'chains.patch', modules: [], cables: [], groups: [], macro: { v: 1, xv: 1, defs: chain, inst: I, cables: [] } };
  const r = TM.pack(src); assert.equal(r.ok, false); assert.deepEqual(r.errs.map(e => e.code), ['depth']); assert.deepEqual(TM.check(src).map(e => e.code), ['depth']); assert.equal(TM.verify(src).bad[0].code, 'depth');
  // the last of the chain nests the first: a circle, however long
  const ring = copy(chain); ring[N - 1] = nest('d' + (N - 1), 'd0', 1); assert.deepEqual(TM.expand({ v: 1, xv: 1, defs: ring, inst: I, cables: [] }).bad, [{ inst: 'xA', code: 'cycle' }]);
  // no module at all, 8 million instances
  const t0 = Date.now(), bomb = [nest('d0', 'd1', 200), nest('d1', 'd2', 200), nest('d2', 'd3', 200), empty('d3')];
  assert.deepEqual(TM.expand({ v: 1, xv: 1, defs: bomb, inst: I, cables: [] }).bad, [{ inst: 'xA', code: 'huge' }]);
  // and many instances of one that is just small enough
  const E = TM.expand({ v: 1, xv: 1, defs: [nest('d0', 'd1', lim - 2), empty('d1')], inst: Array.from({ length: 300 }, (_, i) => ({ id: 'x' + i, ref: 'd0' })), cables: [] });
  assert.equal(E.inst.size, 1); assert.equal(E.bad.length, 299); assert.ok(E.bad.every(b => b.code === 'huge')); assert.ok(Date.now() - t0 < 2000, 'quick');
});
