// MACROS M1, the page (docs/plans/MACROS-DESIGN.md 3.6 and 3.11). The hosts of the two editors, window.thunderChains.mod and wvLiveMod, take {op:'batch', list} and
// {op:'rename', from, to} through the page's one patch module (patchApply / patchBatch): the patch is changed, saved once, and ONE message goes to each engine. And the
// audio-thread core is sent only the part of the chains patch its bus plan reads (corePatch), so a knob in the patch sends it nothing.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers'), X = require('./helpers/extract'), K = require('./helpers/patch-core-cases');
const OLD = JSON.parse(H.read('tests/fixtures/patch-core-before-862.json'));
const copy = v => JSON.parse(JSON.stringify(v));
const page = K.host(K.source());
const rng = s => () => { s = (s + 0x6D2B79F5) | 0; let t = Math.imul(s ^ (s >>> 15), 1 | s); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };

// ----- the edit ops -----
// K.randomOps with renames among them (onto free ids, taken ids, from nobody, malformed)
function opsWithRenames(seed){
  const r = rng(seed * 31 + 7), L = K.randomOps(seed), pick = l => l[Math.floor(r() * l.length)], out = [];
  for (const o of L){ out.push(o); if (r() < .35) out.push(pick([() => ({ op: 'rename', from: pick(['a', 'b', 'c', 'n']), to: 'x' + seed + '/c' + out.length }), () => ({ op: 'rename', from: pick(['a', 'b']), to: pick(['a', 'b', 'c']) }),
    () => ({ op: 'rename', from: 'nobody', to: 'q' }), () => ({ op: 'rename', from: 'a', to: pick([5, '', null, undefined]) }), () => ({ op: 'rename', from: 3, to: 'k' })])()); }
  return out;
}
const startDoc = () => Object.assign(K.doc(), { deck: [{ id: 'a', p: 'cut' }, { id: 'b', p: 'k1' }], groups: [{ name: 'g', modules: ['a', 'b'] }] });

test('rename in the patch: the module keeps its place and values, its cables their order and marks; its bottom-panel controls and its group follow', () => {
  const d = startDoc(); d.cables[0].fb = true;
  page.f.patchOp(d, { op: 'rename', from: 'a', to: 'xA/c0' });
  assert.deepEqual(K.plain(d.modules.map(m => m.id)), ['xA/c0', 'b', 'c']); assert.deepEqual(K.plain(d.modules[0]), { id: 'xA/c0', type: 'filter', params: { cut: .5 }, pos: [1, 2] });
  assert.deepEqual(K.plain(d.cables), [{ from: ['xA/c0', 'out'], to: ['b', 'in'], bend: .4, pts: [[1, 1]], fb: true }, { from: ['b', 'out'], to: ['c', 'in'] }]);
  assert.deepEqual(K.plain(d.deck), [{ id: 'xA/c0', p: 'cut' }, { id: 'b', p: 'k1' }]); assert.deepEqual(K.plain(d.groups), [{ name: 'g', modules: ['xA/c0', 'b'] }]);
  const was = JSON.stringify(d);
  for (const op of [{ op: 'rename', from: 'b', to: 'c' }, { op: 'rename', from: 'nobody', to: 'z' }, { op: 'rename', from: 'b', to: '' }, { op: 'rename', from: 'b', to: 9 }, { op: 'rename', from: 'b' }, { op: 'rename', from: 'b', to: 'b' }]) page.f.patchOp(d, op);
  assert.equal(JSON.stringify(d), was, 'refused: a taken id, a module that is not there, no name, itself');
});

test('400 random op lists with renames: a batch leaves the same patch as the edits one by one, on the song\'s side and on the kit\'s; one message is forwarded, holding the edits that were taken', () => {
  let malformed = 0, renamed = 0;
  for (let i = 1; i <= 400; i++){
    const list = opsWithRenames(i), start = startDoc();
    // …chains: patchOp
    const a = copy(start), b = copy(start);
    // (a batch also takes 'params', which a lone patchOp has always ignored: the same values one at a time here; and it leaves out a cable edit with no ends)
    for (const o of list) if (o && o.op === 'params'){ if (Array.isArray(o.list)) for (const q of o.list) if (Array.isArray(q)) page.f.patchOp(a, copy({ op: 'param', id: q[0], name: q[1], value: q[2] })); }
      else if (!(o && (o.op === 'connect' || o.op === 'disconnect') && !(Array.isArray(o.a) && Array.isArray(o.b)))) page.f.patchOp(a, copy(o));
    page.f.patchOp(b, { op: 'batch', list: copy(list) });
    assert.equal(JSON.stringify(b), JSON.stringify(a), 'chains, list ' + i);
    // …waves: wvLiveMod (strict: a malformed edit is neither applied nor forwarded)
    const run = l => { page.WV.doc = copy(start); page.WV.live = page.WV.liveOf = null; page.sent.length = page.docs.length = page.nat.length = 0; for (const o of l) page.f.wvLiveMod(copy(o)); return { doc: JSON.stringify(page.WV.live), sent: page.sent.map(s => JSON.parse(s)), nat: [...page.nat] }; };
    const one = run(list), bat = run([{ op: 'batch', list }]);
    assert.equal(bat.doc, one.doc, 'waves, list ' + i);
    assert.equal(bat.sent.length, one.sent.length ? 1 : 0, 'one message'); assert.deepEqual(bat.nat, one.sent.length ? ['batch'] : []);
    if (one.sent.length){ assert.equal(bat.sent[0].op, 'batch'); assert.deepEqual(bat.sent[0].list, one.sent, 'the batch that goes on holds exactly the edits that go on one by one, list ' + i); }
    malformed += one.sent.length < list.length; renamed += JSON.stringify(one.doc).includes('/c');
  }
  assert.ok(malformed > 100 && renamed > 100, `the lists reach malformed edits (${malformed}) and renames that happen (${renamed})`);
});

test('a batch is not a way round the rules: no batch in a batch, nothing that is no patch edit, a list that is no list; an empty batch sends nothing', () => {
  const go = m => { page.WV.doc = startDoc(); page.WV.live = page.WV.liveOf = null; page.sent.length = page.nat.length = 0; page.f.wvLiveMod(m); return { doc: K.plain(page.WV.live), sent: page.sent.map(s => JSON.parse(s)) }; };
  const inner = { op: 'batch', list: [{ op: 'remove', id: 'a' }] };
  for (const m of [{ op: 'batch' }, { op: 'batch', list: 5 }, { op: 'batch', list: [] }, { op: 'batch', list: [null, 5, 'x', {}, { op: 'patch', value: {} }, { op: 'transport', value: {} }, inner, { op: 'add', id: 5, type: 'delay' }] }]){
    const r = go(m); assert.deepEqual(r.sent, [], JSON.stringify(m)); assert.ok(!r.doc || r.doc.modules.length === 3); }
  const r = go({ op: 'batch', list: [inner, { op: 'remove', id: 'b' }, { op: 'noteOn', pitch: 60 }] });
  assert.deepEqual(r.sent, [{ op: 'batch', list: [{ op: 'remove', id: 'b' }] }]); assert.deepEqual(r.doc.modules.map(m => m.id), ['a', 'c']);
  const d = startDoc(); page.f.patchOp(d, { op: 'batch', list: [inner, { op: 'batch', list: 5 }, { op: 'patch', value: { modules: [] } }, { op: 'remove', id: 'b' }] }); assert.deepEqual(K.plain(d.modules.map(m => m.id)), ['a', 'c']);
});

test('thunderChains.params with a malformed entry (review of #980): the others are taken, by the song and by each engine', () => {
  const e = editorHost(CHAIN()); e.TC.params([null, ['d', 'mix', .2]]);
  for (const n of e.nodes){ assert.deepEqual(n.sent.map(m => m.list), [[['d', 'mix', .2]]]); assert.equal(JSON.stringify(n._sent), JSON.stringify(e.S.chainPatch)); }
});
test('rename to an id with a # in it is refused, as in the engines (…waves keeps a voice\'s state under id#voice)', () => {
  const d = startDoc(), was = JSON.stringify(d); page.f.patchOp(d, { op: 'rename', from: 'a', to: 'z#x' }); assert.equal(JSON.stringify(d), was);
});

// window.thunderChains itself, over a song and two playing chains nodes (as tests/patch-core.test.js does)
function editorHost(patch){
  const f = X.parse('index.html'), st = f.asts.flatMap(a => a.ast.body.flatMap(n => (n.type === 'ExpressionStatement' && n.expression.type === 'CallExpression' && n.expression.callee.body ? n.expression.callee.body.body : [n])).map(n => ({ n, src: a.src })))
    .find(({ n }) => n.type === 'ExpressionStatement' && n.expression.type === 'AssignmentExpression' && n.expression.left.property && n.expression.left.property.name === 'thunderChains');
  assert.ok(st, 'window.thunderChains is assigned at the top level');
  const node = () => { const sent = []; return { chn: { sent, _send: m => sent.push(copy(m)), _sent: copy(patch) } }; };
  const c = vm.createContext({ window: {}, saves: 0, S: { chainPatch: copy(patch), chainOn: [] }, CH: {}, rt: { pl: { buses: [node(), null, node()] } }, undoStep(){}, undo: {}, idleFadeWake(){}, chainsPush(){}, chainsAutoOn(){}, NCON: () => false, view: 'chains', draw(){}, toast(){} });
  vm.runInContext('function saveSong(){ saves++; }\n' + X.closure('index.html', ['patchOp', 'patchBatch', 'chnDiff', 'chnClone', 'chainsAutoTracks', 'chainsAutoPairs', 'chainsTracks'], { stop: ['S', 'saveSong'] }) + '\n' + st.src.slice(st.n.start, st.n.end), c);
  return { c, TC: c.window.thunderChains, S: c.S, nodes: [c.rt.pl.buses[0].chn, c.rt.pl.buses[2].chn] };
}
const CHAIN = () => ({ format: 'chains.patch', st2: true, ti2: true, modules: [{ id: 'i', type: 'trackIn', params: { track: 1 }, pos: [0, 0] }, { id: 'm5', type: 'lverb', params: {}, pos: [1, 0] }, { id: 'd', type: 'delay', params: { mix: .5 }, pos: [2, 0] }, { id: 'o', type: 'chainOut', params: { track: 1, level: 1 }, pos: [3, 0] }],
  cables: [{ from: ['i', 'out'], to: ['m5', 'in'] }, { from: ['m5', 'out'], to: ['d', 'in'] }, { from: ['d', 'out'], to: ['o', 'in'] }, { from: ['m5', 'outR'], to: ['o', 'inR'] }] });
// what "Make macro" will send (M3): the modules get their macro ids, a helper is added and wired, one cable goes
const MACRO = () => [{ op: 'rename', from: 'm5', to: 'xA/c0' }, { op: 'rename', from: 'd', to: 'xA/c1' }, { op: 'add', id: 'xA/k0', type: 'scale', params: {}, pos: [9, 9] }, { op: 'connect', a: ['xA/c0', 'out'], b: ['xA/k0', 'in'] },
  { op: 'connect', a: ['xA/k0', 'out'], b: ['xA/c1', 'p:mix'] }, { op: 'disconnect', a: ['xA/c0', 'outR'], b: ['o', 'inR'] }, { op: 'param', id: 'xA/c1', name: 'mix', value: .25 }];

test('thunderChains.mod with a batch: the song is changed and saved ONCE, each node gets ONE message, and its record stays in step with the song (no shared object)', () => {
  const { c, TC, S, nodes } = editorHost(CHAIN()), list = MACRO(), ref = editorHost(CHAIN());
  TC.mod({ op: 'batch', list });
  for (const o of MACRO()) ref.TC.mod(o);
  assert.equal(JSON.stringify(S.chainPatch), JSON.stringify(ref.S.chainPatch), 'the same patch as the edits one by one');
  assert.equal(c.saves, 1, 'saved once'); assert.equal(ref.c.saves, MACRO().length);
  assert.deepEqual(K.plain(S.chainPatch.modules.map(m => m.id)), ['i', 'xA/c0', 'xA/c1', 'o', 'xA/k0']);
  for (const n of nodes){
    assert.equal(n.sent.length, 1); assert.deepEqual(n.sent[0], { target: 'chains-host', op: 'batch', list: MACRO() });
    assert.equal(JSON.stringify(n._sent), JSON.stringify(S.chainPatch)); assert.deepEqual(K.plain(c.chnDiff(n._sent, S.chainPatch)), [], 'the next push finds nothing to send');
    const mine = new Set(), walk = v => { if (v && typeof v === 'object'){ mine.add(v); Object.values(v).forEach(walk); } }; walk(n._sent);
    const hit = []; const look = v => { if (v && typeof v === 'object'){ if (mine.has(v)) hit.push(v); Object.values(v).forEach(look); } }; look(S.chainPatch); look(list); assert.equal(hit.length, 0, 'a copy each');
  }
  // nothing in it: nothing saved, nothing sent
  const e = editorHost(CHAIN()); e.TC.mod({ op: 'batch', list: [] }); e.TC.mod({ op: 'batch', list: [{ op: 'batch', list: MACRO() }, null] }); e.TC.mod({ op: 'batch' });
  assert.equal(e.c.saves, 0); assert.equal(e.nodes[0].sent.length, 0); assert.equal(JSON.stringify(e.S.chainPatch), JSON.stringify(CHAIN()));
});

test('thunderChains.mod with a batch (review, 22 Dec): params entries are taken, a malformed entry stops nothing, a Track In\'s pre re-routes the bus', () => {
  const e = editorHost(CHAIN()); let bus = 0; e.c.rt.pl.busSync = () => { bus++; };
  e.TC.mod({ op: 'batch', list: [{ op: 'params', list: [['d', 'mix', .1], ['o', 'level', .2]] }] });
  assert.equal(e.S.chainPatch.modules[2].params.mix, .1); assert.equal(e.S.chainPatch.modules[3].params.level, .2); assert.equal(e.c.saves, 1); assert.equal(bus, 0);
  for (const n of e.nodes){ assert.equal(n.sent.length, 1); assert.equal(JSON.stringify(n._sent), JSON.stringify(e.S.chainPatch)); }
  const good1 = { op: 'param', id: 'd', name: 'mix', value: .7 }, good2 = { op: 'param', id: 'i', name: 'pre', value: 1 };
  e.TC.mod({ op: 'batch', list: [good1, { op: 'connect', a: null, b: ['o', 'in'] }, { op: 'disconnect', a: ['i', 'out'] }, good2] });
  assert.equal(e.S.chainPatch.modules[2].params.mix, .7); assert.equal(e.S.chainPatch.modules[0].params.pre, 1); assert.equal(e.c.saves, 2); assert.equal(bus, 1);
  assert.equal(e.S.chainPatch.cables.length, CHAIN().cables.length);
  for (const n of e.nodes){ assert.deepEqual(n.sent[1].list, [good1, good2]); assert.equal(JSON.stringify(n._sent), JSON.stringify(e.S.chainPatch)); }
});

// ----- the page and the engines agree -----
const bytes = rel => new Uint8Array(fs.readFileSync(path.join(H.ROOT, rel)));
const shape = E => copy({ ids: [...E.graph.mods.keys()], types: [...E.graph.mods.values()].map(m => m.def.type), params: [...E.graph.mods.values()].map(m => m.inst.params), cables: E.graph.cables.map(c => [c.a, c.b, c.fb === true]), order: E.graph.order });

test('the message the chains host forwards, given to a real engine that plays the old patch, leaves it as an engine that loaded the new patch (and the reverb kept its state)', () => {
  const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'chains/chains-worklet.js'); ctx.ChainsDSP.wasmInit({ tfxBytes: bytes('chains/dsp/tfx.wasm') });
  const mk = () => new ctx.ChainsDSP.ChainsEngine(48000, { focus: -1, quality: 'full', transport: { tempo: 120, lpb: 4, ticks: 6, playing: true } });
  const { TC, S, nodes } = editorHost(CHAIN()), live = mk(), fresh = mk();
  live.loadPatch(CHAIN()); const sig = H.testSignal(128); for (let k = 0; k < 8; k++){ live.setTrackInputs(sig, sig); live.process(128); }
  const st = live._states.get('m5').st; assert.ok(st);
  TC.mod({ op: 'batch', list: MACRO() });
  live.handleMessage(nodes[0].sent[0]); fresh.loadPatch(copy(S.chainPatch));
  assert.deepEqual(shape(live), shape(fresh)); assert.equal(live._states.get('xA/c0').st, st, 'the same reverb, under its new id');
});

test('thunder-wlive {ed}: a batch and a rename are applied in place (no reload), the renamed module keeps its state, and the page\'s copy matches the node', () => {
  const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'waves/waves-worklet.js'); const C = ctx.__registered['thunder-wlive'];
  const m = (id, type, params) => ({ id, type, params: params || {} });
  const doc = { format: 'waves.patch', version: 1, modules: [m('h', 'hostIn'), m('v', 'vco'), m('r', 'lverb'), m('o', 'out', { slot: 1, level: 1 })], cables: [{ from: ['h', 'pitch'], to: ['v', 'pitch'] }, { from: ['v', 'out'], to: ['r', 'in'] }, { from: ['r', 'out'], to: ['o', 'in'] }] };
  const p = new C({ processorOptions: { dspBytes: bytes('waves/dsp/thunder-dsp.wasm'), tfxBytes: bytes('waves/dsp/tfx.wasm'), doc: copy(doc), p: { bus: 1, level: 0, drive: 0 } } });
  const PARAMS = () => { const q = { bpm: [120] }; for (let k = 1; k <= 8; k++) q['k' + k] = [-1]; for (let j = 0; j < 4; j++){ q['t' + j] = [0]; q['g' + j] = [j === 0 ? 1 : 0]; q['l' + j] = [0]; q['r' + j] = [1]; q['v' + j] = [100]; } return q; };
  const run = n => { let e = 0; for (let b = 0; b < n; b++){ p.quiet = 0; const out = [[new Float32Array(128), new Float32Array(128)]]; p.process([[]], out, PARAMS()); for (const v of out[0][0]) e += v * v; } return e; };
  assert.ok(run(30) > 0, 'a held note sounds'); const g0 = p.e.graph, st = p.e._states.get('r').st; assert.ok(st);
  // through the page: wvLiveMod's forwarded message is what the node gets
  page.WV.doc = copy(doc); page.WV.live = page.WV.liveOf = null; page.sent.length = 0;
  page.f.wvLiveMod({ op: 'batch', list: [{ op: 'rename', from: 'r', to: 'xA/c0' }, { op: 'add', id: 'xA/c1', type: 'utility', params: {} }, { op: 'disconnect', a: ['xA/c0', 'out'], b: ['o', 'in'] }, { op: 'connect', a: ['xA/c0', 'out'], b: ['xA/c1', 'in'] }, { op: 'connect', a: ['xA/c1', 'out'], b: ['o', 'in'] }] });
  page.f.wvLiveMod({ op: 'rename', from: 'v', to: 'osc' });
  assert.equal(page.sent.length, 2); for (const s of page.sent) p.port.onmessage({ data: { ed: JSON.parse(s) } });
  assert.equal(p.e.graph, g0, 'no reload'); assert.equal(p.e._states.get('xA/c0').st, st, 'the reverb kept its state'); assert.ok(!p.e.graph.hold);
  assert.deepEqual(copy([...p.e.graph.mods.keys()]), copy(page.WV.live.modules.map(q => q.id))); assert.deepEqual(copy(p.e.graph.cables.map(c => [c.a, c.b])).sort(), copy(page.WV.live.cables.map(c => [c.from, c.to])).sort());
  assert.ok(p.e.graph.order.includes('xA/c1') && p.e.graph.order.includes('osc')); assert.ok(run(10) > 0, 'and it plays on');
});

// ----- the smaller patch for the audio-thread core (3.11) -----
const CP = vm.runInNewContext(X.extract('index.html', ['corePatch']) + '\ncorePatch');
const corePatch = d => CP(d);
// busPlan and chainsTracks as each side has them: today's page, today's core file, and the page's rules from before build 862 (a core an old cache may still serve)
function planSide(src){
  const c = vm.createContext({ S: null }); vm.runInContext(src + '\n;globalThis.f = { busPlan, chainsTracks };', c);
  return song => { c.S = copy(song); vm.runInContext('busPlanH = null; busPlanVal = null;', c); return K.plain({ plan: c.f.busPlan(), tracks: c.f.chainsTracks(), feeds: Array.from({ length: 34 }, (_, t) => vm.runInContext('chainsFeed', c)(t - 1)) }); };
}
const SIDES = { 'the page': planSide(X.closure('index.html', ['busPlan', 'chainsTracks', 'chainsFeed'], { stop: ['S'] })), 'the core (core/seq-core.js)': planSide(X.closure('core/seq-core.js', ['busPlan', 'chainsTracks', 'chainsFeed'], { stop: ['S'] })),
  'a stale core (the plan rules before build 862)': (() => { const h = K.host(OLD.source.join('\n')); return song => { h.S = copy(song); return K.plain({ plan: h.f.busPlan(), tracks: h.f.chainsTracks() }); }; })() };
const slim = song => Object.assign({}, song, { chainPatch: corePatch(song.chainPatch) });
// a real song's patch around the random one: knobs, text, positions, a deck, the things the plan does not read
const dress = (song, i) => { const d = song.chainPatch; if (!d || !Array.isArray(d.modules)) return song; d.meta = { name: 'x' }; d.transport = { tempo: 99 }; d.deck = [{ id: 'm1', p: 'mix' }]; d.view = { x: i, y: 2, zoom: 1 };
  for (const m of d.modules) if (m){ m.pos = [i, i]; m.collapsed = false; if (m.params){ m.params.mix = i / 7; m.params._byp = i & 1; } if (m.type !== 'send' && m.type !== 'recv' && i % 5 === 0) m.text = 'a * k1'; } for (const c of d.cables || []) if (c && c.from){ c.bend = .3; c.pts = [[1, 2]]; } return song; };

test('the patch the core is sent gives the same bus plan as the whole patch: every recorded patch and 1200 random ones, on the page, in the core and in a stale core', () => {
  const songs = [...K.GRAPHS().map(([n, s]) => [n, s]), ...Array.from({ length: 1200 }, (_, i) => ['random ' + (i + 1), dress(K.randomSong(i + 1), i)])]; let buses = 0, smaller = 0;
  for (const [name, song] of songs){
    const s = slim(copy(song));
    for (const [side, f] of Object.entries(SIDES)) assert.deepEqual(f(s), f(song), `${name}, ${side}`);
    assert.deepEqual(SIDES['the core (core/seq-core.js)'](s), SIDES['the page'](song), `${name}: the core with its part against the page with the whole patch`);
    buses += SIDES['the page'](song).plan.feeds.map.length > 0; smaller += JSON.stringify(s.chainPatch || 0).length < JSON.stringify(song.chainPatch || 0).length;
    assert.equal(JSON.stringify(corePatch(s.chainPatch)), JSON.stringify(s.chainPatch), 'taking the part of the part changes nothing');
  }
  assert.ok(buses > 300 && smaller > 1200, `the songs reach the rules (${buses} with a bus) and the part is smaller (${smaller})`);
});

test('the part holds what the plan reads and nothing else, shares nothing with the song, and passes a patch the plan refuses as it is', () => {
  const d = { format: 'chains.patch', version: 3, meta: { name: 'n' }, transport: { tempo: 140 }, deck: [{ id: 'f', p: 'cut' }], groups: [], view: { x: 1 },
    modules: [{ id: 'i', type: 'trackIn', params: { track: 2, pre: 1, gain: .5 }, pos: [1, 2] }, { id: 'f', type: 'filter', params: { cut: .3 }, pos: [3, 4], text: 'x' }, null, { id: 's', type: 'send', params: { lab: 0, level: 1 }, text: ' Rev ' }, { id: 'r', type: 'recv', params: { lab: 2 } },
      { id: 'o', type: 'chainOut', params: { track: 5, level: .8 } }, { id: 'np', type: 'chainOut' }],
    cables: [{ from: ['i', 'out'], to: ['f', 'in'], bend: .4, pts: [[1, 1]] }, { from: ['f', 'out', 9], to: ['o', 'in'], fb: true }, null] };
  const was = JSON.stringify(d), p = corePatch(d);
  assert.deepEqual(K.plain(p), { format: 'chains.patch', modules: [{ id: 'i', type: 'trackIn', params: { track: 2, pre: 1 } }, { id: 'f' }, null, { id: 's', type: 'send', params: { lab: 0 }, text: ' Rev ' }, { id: 'r', type: 'recv', params: { lab: 2 } }, { id: 'o', type: 'chainOut', params: { track: 5 } }, { id: 'np', type: 'chainOut' }],
    cables: [{ from: ['i', 'out'], to: ['f', 'in'] }, { from: ['f', 'out'], to: ['o', 'in'] }, null] });
  assert.equal(JSON.stringify(d), was, 'the song is not touched');
  const seen = new Set(); const walk = v => { if (v && typeof v === 'object'){ seen.add(v); Object.values(v).forEach(walk); } }; walk(d); let shared = 0; const look = v => { if (v && typeof v === 'object'){ if (seen.has(v)) shared++; Object.values(v).forEach(look); } }; look(p); assert.equal(shared, 0);
  for (const odd of [null, undefined, 5, 'x', { format: 'chains.patch' }, { format: 'chains.patch', modules: 'abc' }, { format: 'chains.patch', modules: [], cables: 'zz' }]) assert.equal(corePatch(odd), odd);
});

// coreDiff and the first load, over a song (the page's own functions; `core` and corePost are the test's)
function coreHost(S){
  const c = vm.createContext({ S, core: { ready: true }, posts: [], vtrk: 0, NSLOT: 16 });
  vm.runInContext('const corePost = m => { posts.push(JSON.parse(JSON.stringify(m))); }, coreVars = () => ({}), coreKit = () => {}, coreBuf = () => {}, coreLead = () => {}, coreVarGone = () => {}, nslots = () => 0, lxp = {st:0};\n'
    + X.closure('index.html', ['coreDiff', 'coreSyncAll', 'coreOps', 'coreS'], { stop: ['S', 'core', 'corePost', 'coreVars', 'coreKit', 'coreBuf', 'coreLead', 'coreVarGone', 'nslots', 'lxp', 'vtrk', 'NSLOT'] }) + '\n;globalThis.f = { coreDiff, coreSyncAll };', c);
  return c;
}
test('a knob in the chains patch sends the core nothing; a Track In moved, a cable or a label sends the part; the first load carries the part too', () => {
  const S = { bpm: 120, chainOn: [true, true], chainPatch: CHAIN() }, c = coreHost(S);
  c.f.coreSyncAll();
  assert.equal(c.posts[0].op, 'load'); assert.deepEqual(copy(c.posts[0].S.chainPatch), copy(corePatch(S.chainPatch)), 'the load holds the part'); assert.equal(c.posts[0].S.bpm, 120); assert.ok(S.chainPatch.modules[2].params.mix === .5, 'the song keeps the whole patch');
  assert.deepEqual(K.plain(c.f.coreDiff()), [], 'nothing differs after the load');
  // a knob drag, a formula, a module moved on the sheet, the editor's view: nothing for the core
  S.chainPatch.modules[2].params.mix = .9; S.chainPatch.modules[1].pos = [50, 60]; S.chainPatch.modules[2].text = 'a'; S.chainPatch.view = { x: 9 }; S.chainPatch.cables[0].bend = .2; S.chainPatch.cables[1].fb = true; S.chainPatch.deck = [{ id: 'd', p: 'mix' }];
  assert.deepEqual(K.plain(c.f.coreDiff()), []);
  S.bpm = 130; assert.deepEqual(K.plain(c.f.coreDiff()), [['bpm', null, 130]], 'the rest of the song goes as before');
  // what the plan reads: sent, as the part
  const sends = [() => { S.chainPatch.modules[0].params.track = 2; }, () => { S.chainPatch.modules[0].params.pre = 1; }, () => { S.chainPatch.cables.pop(); }, () => { S.chainPatch.modules.push({ id: 's', type: 'send', params: { lab: 1, level: 1 } }); }, () => { S.chainPatch.modules[4].params.lab = 2; },
    () => { S.chainPatch.modules[4].text = 'rev'; }, () => { S.chainPatch.modules[1].id = 'xA/c0'; }, () => { S.chainPatch.modules.splice(2, 1); }, () => { S.chainPatch = null; }];
  for (const change of sends){ change(); const ops = K.plain(c.f.coreDiff()); assert.deepEqual(ops, [['chainPatch', null, copy(corePatch(S.chainPatch))]], String(change)); assert.deepEqual(K.plain(c.f.coreDiff()), []); }
  delete S.chainPatch; assert.deepEqual(K.plain(c.f.coreDiff()), [['chainPatch', 'del']]);
  // a song with no chains patch key at all is loaded as it is
  const S2 = { bpm: 100 }, c2 = coreHost(S2); c2.f.coreSyncAll(); assert.deepEqual(copy(c2.posts[0].S), { bpm: 100 });
});

test('the generated core did not change: core/seq-core.js is what tools/make-core.mjs makes from index.html, and CORE_REV names it (so no cache serves another under this name)', () => {
  const r = require('child_process').spawnSync(process.execPath, [path.join(H.ROOT, 'tools/make-core.mjs'), '--check'], { cwd: H.ROOT, encoding: 'utf8' });
  assert.equal(r.status, 0, r.stdout + r.stderr);
  assert.ok(!/corePatch|patchBatch|patchApply/.test(H.read('core/seq-core.js')), 'the core holds none of the page-only patch functions: it reads the part with the plan code it had');
});
