// MACROS M1, the engines (docs/plans/MACROS-DESIGN.md 3.6, tests 10 D1 and D7). {op:'batch', list} applies many edits with ONE compile, and {op:'rename', from, to}
// moves a module (state, cables, place in the patch) to a new id. Both engines, …chains and …waves, through their real handleMessage:
//   - a batch leaves the same graph and plays the same samples as the same edits sent one by one;
//   - a rename is not heard: a ringing reverb tail goes on bit for bit;
//   - a hostile batch never leaves the graph held, or changed without a compile;
//   - the run order is the one the old compile gave (it decides the last bits of a sum);
//   - a 25-module insert into 200 modules is one compile (timed, with a ceiling loose enough for CI).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const bytes = rel => new Uint8Array(fs.readFileSync(path.join(H.ROOT, rel)));
const TFX_C = bytes('chains/dsp/tfx.wasm'), TFX_W = bytes('waves/dsp/tfx.wasm'), DSP_W = bytes('waves/dsp/thunder-dsp.wasm');
const TRANSPORT = () => ({ tempo: 120, lpb: 4, ticks: 6, playing: true });
const SIG = H.testSignal(128 * 400);

/* One engine of each kind, in its own scope (its own clock and random numbers, so two engines given the same work make the same samples). */
const KINDS = {
  chains: {
    make(){ const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'chains/chains-worklet.js', ['srResolve']); ctx.ChainsDSP.wasmInit({ tfxBytes: TFX_C });
      const E = new ctx.ChainsDSP.ChainsEngine(48000, { focus: -1, quality: 'full', transport: TRANSPORT() }); E._n = 0; return { ctx, E, D: ctx.ChainsDSP }; },
    io: [{ id: 'i', type: 'trackIn', params: { track: 1 } }, { id: 'o', type: 'chainOut', params: { track: 1, level: 1 } }], src: ['i', 'out'], sink: ['o', 'in'],
    block(E){ const s = SIG.subarray((E._n % 400) * 128, (E._n % 400 + 1) * 128); E._n++; E.setTrackInputs(s, s); E.process(128); E.quality = 'full'; },
  },
  waves: {
    make(){ const ctx = H.freezeClock(H.pageScope()); H.load(ctx, 'waves/waves-worklet.js', ['srResolve']); ctx.WavesDSP.wasmInit({ dspBytes: DSP_W, tfxBytes: TFX_W });
      const E = new ctx.WavesDSP.WavesEngine(48000, { hosted: false, maxVoices: 4, transport: TRANSPORT() }); E._n = 0; return { ctx, E, D: ctx.WavesDSP }; },
    io: [{ id: 'h', type: 'hostIn', params: {} }, { id: 'i', type: 'vco', params: {} }, { id: 'o', type: 'out', params: { slot: 1, level: 1 } }], src: ['i', 'out'], sink: ['o', 'in'],
    pre: [{ from: ['h', 'pitch'], to: ['i', 'pitch'] }],
    block(E){ if (E._n === 0){ E.noteOn(60, 1); E.noteOn(67, .8); } E._n++; E.process(128); E.quality = 'full'; },
    /* …waves works out which modules run once per voice in run order, from what feeds them. In a loop with no feedback mark a module is read before it is worked out, so
       the answer there depends on the compiles that came before (as it did before M1): one compile and twenty need not agree. The random …waves patches therefore have
       no such loop (a plain cable only runs forward in the patch, and no Send / Receive pair, which is a cable the patch does not show); …chains has both. */
    dag: true,
  },
};
const POOL = ['delay', 'filter', 'lverb', 'utility', 'drive', 'math', 'scale', 'lfo', 'vca', 'mixer', 'onepole', 'send', 'recv', 'const', 'tremolo', 'expr'];
const rnd = seed => { let s = seed >>> 0 || 1; return () => { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; return s / 4294967296; }; };
const pool = kind => KINDS[kind].dag ? POOL.filter(t => t !== 'send' && t !== 'recv') : POOL;
const pick = (r, a) => a[Math.floor(r() * a.length)];
const copy = v => JSON.parse(JSON.stringify(v));

/* A random patch of n pool modules: a spine source -> … -> sink so sound gets through, plus random cables (some to parameters, some marked feedback). */
function randomDoc(kind, D, seed, n){
  const K = KINDS[kind], r = rnd(seed), M = D.MODULES, mods = copy(K.io), cables = copy(K.pre || []), ids = [];
  for (let k = 0; k < n; k++){ const type = pick(r, pool(kind)), m = { id: 'm' + k, type, params: {} }; if (type === 'send' || type === 'recv') m.params.lab = 1 + Math.floor(r() * 3); if (type === 'expr') m.text = 'a * .5 + b'; mods.push(m); ids.push(m); }
  const outOf = m => Object.keys(M[m.type].outputs || {}), inOf = m => Object.keys(M[m.type].inputs || {});
  let at = K.src;
  for (const m of ids.filter(m => inOf(m).length && outOf(m).length).slice(0, Math.max(1, n >> 1))){ cables.push({ from: at, to: [m.id, inOf(m)[0]] }); at = [m.id, outOf(m)[0]]; }
  cables.push({ from: at, to: K.sink });
  for (let k = 0; k < n; k++){ const c = randomCable(r, M, mods, K.dag); if (c && !cables.some(x => String([x.from, x.to]) === String([c.from, c.to]))) cables.push(c); }
  return { modules: mods, cables };
}
function randomCable(r, M, mods, dag){
  const a = pick(r, mods), b = pick(r, mods), outs = Object.keys(M[a.type].outputs || {}), ins = Object.keys(M[b.type].inputs || {}), ps = Object.keys(M[b.type].params || {}).filter(k => k !== 'lab' && k !== 'track' && k !== 'slot');
  if (!outs.length) return null;
  const to = r() < .3 && ps.length ? 'p:' + pick(r, ps) : ins.length ? pick(r, ins) : null; if (!to) return null;
  const c = { from: [a.id, pick(r, outs)], to: [b.id, to] }; if (a.id === b.id || r() < .25 || (dag && mods.indexOf(a) > mods.indexOf(b) && Object.keys(M[b.type].outputs || {}).length)) c.fb = true; return c;
}
/* A random list of edits against the patch as it stands (kept in step in `doc`), renames and useless edits included. */
function randomOps(kind, D, seed, doc, count){
  const r = rnd(seed * 7919 + 13), M = D.MODULES, ops = []; doc = copy(doc); let fresh = 0;
  const keep = new Set(KINDS[kind].io.map(m => m.id));
  for (let k = 0; k < count; k++){
    const x = r(), free = doc.modules.filter(m => !keep.has(m.id));
    if (x < .25){ const type = pick(r, pool(kind)), id = 'n' + seed + '_' + fresh++, op = { op: 'add', id, type, params: {} }; if (type === 'send' || type === 'recv') op.params.lab = 1 + Math.floor(r() * 3); ops.push(op); doc.modules.push({ id, type, params: op.params }); }
    else if (x < .35 && free.length){ const m = pick(r, free); ops.push({ op: 'remove', id: m.id }); doc.modules = doc.modules.filter(q => q !== m); doc.cables = doc.cables.filter(c => c.from[0] !== m.id && c.to[0] !== m.id); }
    else if (x < .6){ const c = randomCable(r, M, doc.modules, KINDS[kind].dag); if (!c) continue; ops.push(c.fb ? { op: 'connect', a: c.from, b: c.to, fb: true } : { op: 'connect', a: c.from, b: c.to }); if (!doc.cables.some(q => String([q.from, q.to]) === String([c.from, c.to]))) doc.cables.push(c); }
    else if (x < .72 && doc.cables.length){ const c = pick(r, doc.cables); ops.push({ op: 'disconnect', a: c.from, b: c.to }); doc.cables = doc.cables.filter(q => q !== c); }
    else if (x < .8 && free.length){ const m = pick(r, free), ps = Object.entries(M[m.type].params || {}).filter(([n]) => n !== 'lab'); if (!ps.length) continue; const [name, d] = pick(r, ps); ops.push({ op: 'param', id: m.id, name, value: d[1] + (d[2] - d[1]) * .5 }); }
    else if (x < .84){ const m = doc.modules.find(q => q.type === 'send' || q.type === 'recv'); if (m) ops.push({ op: 'param', id: m.id, name: 'lab', value: 1 + Math.floor(r() * 3) }); }
    else if (x < .95 && doc.modules.length){   // a rename: mostly a good one, sometimes onto a taken id, a missing module or itself
      const m = pick(r, doc.modules), y = r(), to = y < .1 ? pick(r, doc.modules).id : 'x' + seed + '/c' + fresh++, from = y > .92 ? 'nobody' : m.id;
      ops.push({ op: 'rename', from, to });
      if (from === m.id && !doc.modules.some(q => q.id === to)){ for (const c of doc.cables){ if (c.from[0] === m.id) c.from = [to, c.from[1]]; if (c.to[0] === m.id) c.to = [to, c.to[1]]; } if (keep.has(m.id)){ keep.delete(m.id); keep.add(to); } m.id = to; }
    }
    else ops.push(pick(r, [{ op: 'remove', id: 'nobody' }, { op: 'connect', a: ['nobody', 'out'], b: ['o', 'in'] }, { op: 'add', id: 'q' + k, type: 'no such type' }, { op: 'text', id: 'nobody', value: 'a' }]));
  }
  return ops;
}
/* What the engine will run: the modules in patch order, the cables in order, the run order, each module's incoming cables, and which modules hold state. */
function shape(E){
  const g = E.graph, cab = c => [c.a[0], c.a[1], c.b[0], c.b[1], c.fb === true];
  return copy({ mods: [...g.mods.values()].map(m => [m.id, m.def.type, m.poly === true]), ids: [...g.mods.keys()], cables: g.cables.map(cab), order: g.order.slice(),
    inc: [...g.inc].map(([k, l]) => [k, l.map(cab)]), states: [...E._states.keys()].sort(), ios: [...E._ios.keys()].sort(), hold: !!g.hold });   // (a copy: the engine's arrays are another realm's)
}
const every = E => { const o = []; for (const [k, io] of E._ios) for (const p in io.out) o.push([k + '.' + p, io.out[p]]); return o.sort((a, b) => a[0] < b[0] ? -1 : 1); };
function sameSound(K, A, B, blocks, what){
  for (let b = 0; b < blocks; b++){
    K.block(A); K.block(B); const x = every(A), y = every(B);
    assert.deepEqual(x.map(q => q[0]), y.map(q => q[0]), what + ': the same buffers, block ' + b);
    for (let k = 0; k < x.length; k++) assert.equal(H.hashFloats([x[k][1]]), H.hashFloats([y[k][1]]), `${what}: ${x[k][0]} differs in block ${b} after the edit`);
    assert.equal(H.hashFloats([A.bus(1), A.busR(1)]), H.hashFloats([B.bus(1), B.busR(1)]), what + ': bus 1, block ' + b);
  }
}
const loud = E => { let e = 0; for (const v of E.bus(1)) e += v * v; return e; };

for (const kind of Object.keys(KINDS)){
  const K = KINDS[kind];

  test(`${kind}: a batch equals the same edits one by one, in the graph and in every module's samples after the edit (30 random patches)`, () => {
    const a = K.make(), b = K.make(); let renames = 0, heard = 0, kept = 0;
    for (let seed = 1; seed <= 30; seed++){
      const doc = randomDoc(kind, a.D, seed, 6 + seed % 9), ops = randomOps(kind, a.D, seed, doc, 4 + seed % 23);
      a.E.loadPatch(copy(doc)); b.E.loadPatch(copy(doc)); a.E._n = b.E._n = 0;
      for (let k = 0; k < 12; k++){ K.block(a.E); K.block(b.E); }   // (state to keep: delay lines, tails, phases)
      const v0 = b.E.graph.ver;
      for (const op of copy(ops)) a.E.handleMessage(op);
      b.E.handleMessage({ op: 'batch', list: copy(ops) });
      const sa = shape(a.E), sb = shape(b.E), st = x => [x.states, x.ios], less = (x, y) => x.every(k => y.includes(k));
      /* One difference is meant, and only …waves can show it: one by one, a module that is per-voice for a moment between two of the edits (or stops being for a moment)
         loses its state at that moment; the batch only looks at the patch it ends with, so it keeps the state. Such a case keeps MORE, and its sound is not compared. */
      const more = JSON.stringify(st(sa)) !== JSON.stringify(st(sb)); if (more){ assert.ok(less(sa.states, sb.states) && less(sa.ios, sb.ios), 'the batch never keeps less, seed ' + seed); kept++; sa.states = sb.states; sa.ios = sb.ios; }
      assert.deepEqual(sb, sa, 'graph, seed ' + seed);
      assert.ok(b.E.graph.ver - v0 <= 1, `one compile for the batch (seed ${seed}: ${b.E.graph.ver - v0})`);
      if (!more) sameSound(K, a.E, b.E, 10, 'seed ' + seed);
      renames += ops.filter(o => o.op === 'rename').length; heard += loud(a.E) > 0;
    }
    assert.ok(renames > 20 && heard > 10, `the cases reach renames (${renames}) and patches that sound (${heard})`);
    assert.ok(kind === 'waves' ? kept < 8 : kept === 0, `${kept} cases where the batch kept more state`);
  });

  test(`${kind}: a rename keeps the module's state objects, its cables and its place; a ringing reverb tail goes on bit for bit`, () => {
    const a = K.make(), b = K.make();
    const doc = { modules: [...copy(K.io), { id: 'm5', type: 'lverb', params: {} }, { id: 'd', type: 'delay', params: {} }, { id: 'l', type: 'lfo', params: {} }],
      cables: [...copy(K.pre || []), { from: K.src, to: ['m5', 'in'] }, { from: ['m5', 'out'], to: ['d', 'in'] }, { from: ['d', 'out'], to: K.sink }, { from: ['m5', 'outR'], to: [K.sink[0], 'inR'] }, { from: ['l', 'out'], to: ['d', 'p:mix'] }, { from: ['d', 'out'], to: ['m5', 'inR'], fb: true }] };
    a.E.loadPatch(copy(doc)); b.E.loadPatch(copy(doc));
    for (let k = 0; k < 60; k++){ K.block(a.E); K.block(b.E); }
    assert.ok(loud(a.E) > 0, 'the reverb is ringing');
    const keys = [...b.E._states.keys()].filter(k => k.split('#')[0] === 'm5'), st = keys.map(k => b.E._states.get(k).st), io = keys.map(k => b.E._ios.get(k)); assert.ok(st.length > 0);
    b.E.handleMessage({ op: 'batch', list: [{ op: 'rename', from: 'm5', to: 'xA/c0' }, { op: 'rename', from: 'd', to: 'xA/c1' }] });
    const S = shape(b.E), want = shape(a.E), nm = id => id === 'm5' ? 'xA/c0' : id === 'd' ? 'xA/c1' : id;
    assert.deepEqual(S.ids, want.ids.map(nm), 'the same place in the patch'); assert.deepEqual(S.order, want.order.map(nm), 'the same run order');
    assert.deepEqual(S.cables, want.cables.map(c => [nm(c[0]), c[1], nm(c[2]), c[3], c[4]]), 'the cables follow, in their order');
    keys.forEach((k, n) => { const to = k.replace('m5', 'xA/c0'); assert.equal(b.E._states.get(to).st, st[n], 'the same state object under ' + to); assert.equal(b.E._ios.get(to), io[n], 'the same buffers'); assert.ok(!b.E._states.has(k) && !b.E._ios.has(k)); });
    assert.equal(b.E.graph.mods.get('xA/c0').id, 'xA/c0');
    for (let k = 0; k < 150; k++){   // the tail, bit for bit against the engine that was left alone
      K.block(a.E); K.block(b.E);
      assert.equal(H.hashFloats([b.E.bus(1), b.E.busR(1)]), H.hashFloats([a.E.bus(1), a.E.busR(1)]), 'block ' + k + ' after the rename');
    }
    assert.ok(loud(a.E) > 0, 'still ringing at the end');
    // refused: onto an id that is taken, from a module that is not there, to something that is no id. Nothing changes.
    const was = shape(b.E);
    for (const op of [{ op: 'rename', from: 'xA/c0', to: 'xA/c1' }, { op: 'rename', from: 'nobody', to: 'z' }, { op: 'rename', from: 'xA/c0', to: '' }, { op: 'rename', from: 'xA/c0', to: 7 }, { op: 'rename', from: 'xA/c0' }, { op: 'rename', from: 'xA/c0', to: 'xA/c0' }, { op: 'rename', from: 'xA/c0', to: 'z#x' }]) b.E.handleMessage(op);
    assert.deepEqual(shape(b.E), was);
    // (review of #980) a params entry that is no list is left out; the ones after it are set, alone and in a batch
    for (const [v, wrap] of [[.31, o => o], [.62, o => ({ op: 'batch', list: [o] })]]){ b.E.handleMessage(wrap({ op: 'params', list: [null, 5, ['xA/c1', 'mix', v]] })); assert.equal(b.E.graph.mods.get('xA/c1').inst.params.mix, v); }
  });

  // Found on the way (it made a rename audible): the block after ANY cable or module edit, a modulated parameter got its cable's values twice (this block's added onto the
  // last block's, in a buffer that was taken up again without being cleared). An edit somewhere else in the patch must not be heard at all.
  test(`${kind}: an edit elsewhere in the patch is not heard on a modulated parameter (no block of doubled modulation)`, () => {
    const a = K.make(), b = K.make();
    const doc = { modules: [...copy(K.io), { id: 'd', type: 'delay', params: {} }, { id: 'l', type: 'lfo', params: { rate: 8 } }, { id: 'u', type: 'utility', params: {} }],
      cables: [...copy(K.pre || []), { from: K.src, to: ['d', 'in'] }, { from: ['d', 'out'], to: K.sink }, { from: ['l', 'out'], to: ['d', 'p:mix'] }, { from: ['l', 'out'], to: ['d', 'p:time'] }] };
    a.E.loadPatch(copy(doc)); b.E.loadPatch(copy(doc));
    for (let k = 0; k < 40; k++){ K.block(a.E); K.block(b.E); }
    const edits = [{ op: 'add', id: 'z', type: 'utility', params: {} }, { op: 'connect', a: ['z', 'out'], b: ['u', 'in'] }, { op: 'batch', list: [{ op: 'disconnect', a: ['z', 'out'], b: ['u', 'in'] }, { op: 'remove', id: 'z' }] }, { op: 'rename', from: 'u', to: 'u2' }];
    for (const ed of edits){
      b.E.handleMessage(copy(ed));
      for (let k = 0; k < 6; k++){ K.block(a.E); K.block(b.E);
        assert.equal(H.hashFloats([b.E._ios.get('d').mo.mix, b.E._ios.get('d').mo.time]), H.hashFloats([a.E._ios.get('d').mo.mix, a.E._ios.get('d').mo.time]), `the modulation itself, block ${k} after ${ed.op}`);
        assert.equal(H.hashFloats([b.E.bus(1), b.E.busR(1)]), H.hashFloats([a.E.bus(1), a.E.busR(1)]), `block ${k} after ${ed.op}`); }
    }
    assert.ok(loud(a.E) > 0);
  });

  test(`${kind}: a batch that only turns knobs compiles nothing, and an empty or useless one changes nothing`, () => {
    const { E, D } = K.make(), doc = randomDoc(kind, D, 5, 8); E.loadPatch(copy(doc)); for (let k = 0; k < 4; k++) K.block(E);
    const v = E.graph.ver, was = shape(E);
    E.handleMessage({ op: 'batch', list: [{ op: 'param', id: 'o', name: 'level', value: .5 }, { op: 'params', list: [['o', 'level', .25]] }] });
    E.handleMessage({ op: 'batch', list: [] }); E.handleMessage({ op: 'batch', list: [{ op: 'text', id: 'nobody', value: 'a' }, { op: 'rename', from: 'nobody', to: 'z' }, { op: 'connect', a: ['nobody', 'out'], b: ['o', 'in'] }] });
    assert.equal(E.graph.mods.get('o').inst.params.level, .25); assert.equal(E.graph.ver, v, 'no compile'); assert.deepEqual(shape(E), was);
    E.handleMessage({ op: 'batch', list: [{ op: 'remove', id: 'nobody' }] }); assert.deepEqual(shape(E), was);
  });

  test(`${kind}: a hostile batch is never left held or half-applied without a compile; the good entries around a bad one still apply`, () => {
    const { E, D } = K.make(), doc = randomDoc(kind, D, 3, 6);
    const ok = E => { const g = E.graph; assert.ok(!g.hold, 'not held'); assert.deepEqual([...g.order].sort(), [...g.mods.keys()].sort(), 'the run order is of the modules that are there'); assert.deepEqual([...g.inc.keys()].sort(), [...g.mods.keys()].sort());
      for (const k of E._states.keys()) assert.ok(g.mods.has(k.split('#')[0]), 'no state of a module that is gone: ' + k); for (let k = 0; k < 3; k++) K.block(E); };
    const bomb = { get op(){ throw new Error('boom'); } };
    const LISTS = [undefined, null, 7, 'add', {}, { length: 3 }, [null], [undefined, 5, 'x', [], {}], [bomb],
      [{ op: 'connect' }], [{ op: 'connect', a: 1, b: 2 }], [{ op: 'connect', a: [], b: [] }], [{ op: 'disconnect' }], [{ op: 'disconnect', a: null, b: ['o', 'in'] }],
      [{ op: 'params', list: 5 }], [{ op: 'params', list: [null] }], [{ op: 'add' }], [{ op: 'add', id: 'z', type: '__proto__' }], [{ op: 'add', id: 'z', type: 'constructor' }], [{ op: 'remove' }],
      [{ op: 'rename' }], [{ op: 'rename', from: 'o', to: {} }], [{ op: 'rename', from: {}, to: 'o' }],
      [{ op: 'batch', list: [{ op: 'remove', id: 'o' }] }], [{ op: 'patch', value: { modules: [], cables: [] } }], [{ op: 'patch' }], [{ op: 'transport', value: { tempo: 999 } }], [{ op: 'noteOn', pitch: 60, vel: 1 }], [{ op: 'quality', value: 'draft' }]];
    for (const list of LISTS){
      E.loadPatch(copy(doc)); K.block(E); const n = E.graph.mods.size, tempo = E.transport.tempo;
      const full = Array.isArray(list) ? [{ op: 'add', id: 'before', type: 'delay' }, ...list, { op: 'add', id: 'after', type: 'delay' }, { op: 'connect', a: ['before', 'out'], b: ['after', 'in'] }] : list;
      try { E.handleMessage({ op: 'batch', list: full }); } catch (e){}
      ok(E);
      if (Array.isArray(list)){ assert.equal(E.graph.mods.size, n + 2 + (list[0] && list[0].id === 'z' && E.graph.mods.has('z') ? 1 : 0), 'the entries around the bad one applied: ' + JSON.stringify(list[0] === bomb ? 'bomb' : list)); assert.equal(E.graph.cables.filter(c => c.a[0] === 'before' && c.b[0] === 'after').length, 1); assert.ok(E.graph.order.includes('after')); }
      else assert.equal(E.graph.mods.size, n);
      assert.ok(E.graph.mods.has('o'), 'a batch inside a batch, or a whole patch inside one, is not run'); assert.equal(E.transport.tempo, tempo, 'only patch edits run in a batch'); assert.equal(E.quality, 'full');
      // and the engine still takes single edits, each compiled
      const v = E.graph.ver; E.handleMessage({ op: 'add', id: 'single', type: 'delay' }); assert.equal(E.graph.ver, v + 1); assert.ok(E.graph.order.includes('single'));
    }
    // an entry that throws is reported once the batch is whole (the processor posts it to the page, as for a single edit)
    E.loadPatch(copy(doc));
    assert.throws(() => E.handleMessage({ op: 'batch', list: [{ op: 'add', id: 'before', type: 'delay' }, bomb, { op: 'add', id: 'after', type: 'delay' }] }), /boom/); ok(E); assert.ok(E.graph.order.includes('after'));
  });

  test(`${kind}: the run order and the cables are the ones the old compile and the old connect gave (random patches, loaded and edited)`, () => {
    const { E, D, ctx } = K.make();
    const oldOrder = g => {   // the compile before M1, word for word, with its order.includes
      const indeg = new Map([...g.mods.keys()].map(k => [k, 0])), adj = new Map([...g.mods.keys()].map(k => [k, []]));
      for (const c of ctx.srResolve(g.mods, g.cables)){ if (!adj.has(c.a[0]) || !adj.has(c.b[0])) continue; if (c.fb) continue; adj.get(c.a[0]).push(c.b[0]); indeg.set(c.b[0], indeg.get(c.b[0]) + 1); }
      const q = [...indeg].filter(([, d]) => d === 0).map(([k]) => k), order = [];
      while (q.length){ const k = q.shift(); order.push(k); for (const n of adj.get(k)){ indeg.set(n, indeg.get(n) - 1); if (indeg.get(n) === 0) q.push(n); } }
      for (const k of g.mods.keys()) if (!order.includes(k)) order.push(k);
      return order;
    };
    const oldCables = (doc, ids) => { const l = []; for (const c of doc.cables){ if (!ids.has(c.from[0]) || !ids.has(c.to[0])) continue; const o = l.find(q => String([q[0], q[1], q[2], q[3]]) === String([c.from[0], c.from[1], c.to[0], c.to[1]])); if (o) o[4] = c.fb === true; else l.push([c.from[0], c.from[1], c.to[0], c.to[1], c.fb === true]); } return l; };
    let loops = 0;
    for (let seed = 1; seed <= 60; seed++){
      const doc = randomDoc(kind, D, seed + 100, 4 + seed % 30); doc.st2 = doc.ti2 = true;   // (st2, ti2: a patch of today, the engine adds no right-side cables of its own)
      // feedback loops with no mark (the modules the sort cannot place: the old tail rule), and the same cable twice with another mark
      if (seed % 3 === 0 && doc.cables.length > 2 && !K.dag){ const c = doc.cables[1]; doc.cables.push({ from: [c.to[0], Object.keys(D.MODULES[doc.modules.find(m => m.id === c.to[0]).type].outputs || { out: 1 })[0] || 'out'], to: [c.from[0], 'in'] }); loops++; }
      if (seed % 4 === 0) doc.cables.push(Object.assign(copy(doc.cables[0]), { fb: !doc.cables[0].fb }));
      E.loadPatch(copy(doc));
      assert.deepEqual([...E.graph.order], [...oldOrder(E.graph)], 'order after a load, seed ' + seed);
      assert.deepEqual(shape(E).cables, oldCables(doc, new Set(doc.modules.filter(m => D.MODULES[m.type]).map(m => m.id))), 'cables after a load, seed ' + seed);
      E.handleMessage({ op: 'batch', list: randomOps(kind, D, seed, doc, 12) });
      assert.deepEqual([...E.graph.order], [...oldOrder(E.graph)], 'order after a batch, seed ' + seed);
    }
    assert.ok(K.dag || loops > 10);
  });

  test(`${kind}: a 25-module insert into 50 and 200 modules is one compile, and much faster than one by one`, () => {
    const { E, D } = K.make(), line = [];
    const big = n => { const doc = { modules: copy(K.io), cables: copy(K.pre || []) }; let at = K.src;
      for (let k = 0; k < n - K.io.length; k++){ const id = 'b' + k; doc.modules.push({ id, type: k % 5 === 4 ? 'lfo' : 'utility', params: {} }); if (k % 5 !== 4){ doc.cables.push({ from: at, to: [id, 'in'] }); at = [id, 'out']; } else doc.cables.push({ from: [id, 'out'], to: [at[0], 'p:' + Object.keys(D.MODULES[k ? 'utility' : K.io[1].type].params)[0]] }); }
      doc.cables.push({ from: at, to: K.sink }); return doc; };
    const insert = () => { const ops = [{ op: 'disconnect', a: ['b0', 'out'], b: ['b1', 'in'] }]; let at = ['b0', 'out'];   // 57 edits, as in the design's measurement: 25 modules, 31 cables, one cable taken away
      for (let k = 0; k < 25; k++){ const id = 'xA/c' + k; ops.push({ op: 'add', id, type: 'utility', params: {} }); ops.push({ op: 'connect', a: at, b: [id, 'in'] }); at = [id, 'out']; }
      ops.push({ op: 'connect', a: at, b: ['b1', 'in'] }); for (let k = 0; k < 5; k++) ops.push({ op: 'connect', a: ['xA/c' + k, 'out'], b: ['xA/c' + (k + 10), 'inR'] }); return ops; };
    const ms = f => { let best = 1e9; for (let k = 0; k < 5; k++){ const t = process.hrtime.bigint(); f(); best = Math.min(best, Number(process.hrtime.bigint() - t) / 1e6); } return best; };
    for (const n of [50, 200]){
      const doc = big(n), ops = insert(); assert.equal(ops.length, 57);
      let one = 1e9, bat = 1e9;
      for (let k = 0; k < 4; k++){
        E.loadPatch(copy(doc)); const o1 = copy(ops); one = Math.min(one, ms1(() => { for (const op of o1) E.handleMessage(op); })); const a = shape(E);
        E.loadPatch(copy(doc)); const o2 = { op: 'batch', list: copy(ops) }, v = E.graph.ver; bat = Math.min(bat, ms1(() => E.handleMessage(o2))); assert.equal(E.graph.ver, v + 1, 'one compile');
        assert.deepEqual(shape(E), a); assert.equal(E.graph.mods.size, n + 25);
      }
      const load = ms(() => E.loadPatch(doc));
      line.push(`${n} modules: one by one ${one.toFixed(2)} ms, batch ${bat.toFixed(2)} ms, whole patch load ${load.toFixed(2)} ms`);
      assert.ok(bat < one / 2, `the batch is at least twice as fast into ${n} modules (${bat.toFixed(2)} against ${one.toFixed(2)} ms)`);
      assert.ok(bat < 60, `a loose ceiling for CI: ${bat.toFixed(2)} ms`);
    }
    console.log(`  [macros M1 timing, ${kind}] ` + line.join('; '));
  });
}
function ms1(f){ const t = process.hrtime.bigint(); f(); return Number(process.hrtime.bigint() - t) / 1e6; }
