// ONE PATCH MODULE ON THE PAGE (code-quality audit B2, build 862). The cable-graph answers (bus plan, Mixer CHN row, Arrange dock) and the edit ops of …chains
// (patchOp) and …waves (wvLiveMod) are recorded in tests/fixtures/patch-core-before-862.json as they were before the shared functions: they must stay the same,
// Map and Set order included. A rule changed on purpose changes this file: see tests/fixtures/make-patch-core-before-862.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), K = require('./helpers/patch-core-cases');
const OLD = JSON.parse(H.read('tests/fixtures/patch-core-before-862.json'));
const page = K.host(K.source());

test('graph rules: every recorded patch gives the same edges, bus plan, targets, sources, dock modules, order and feed', () => {
  const L = K.GRAPHS(); assert.deepEqual(L.map(c => c[0]), Object.keys(OLD.want.graph));
  for (const [name, song] of L) assert.deepEqual(K.graph(page, song), OLD.want.graph[name], name);
});

test('edit ops: patchOp and wvLiveMod leave the same patch, forward the same messages and refuse the same ones', () => {
  const L = [...K.OPLISTS(), ...K.EMPTY()]; assert.deepEqual(L.map(c => c[0]), Object.keys(OLD.want.ops));
  for (const [name, list, start] of L) assert.deepEqual(K.ops(page, list, start), OLD.want.ops[name], name);
});

test('800 random patches and 800 random op lists: the same answers as the old source', () => {
  const old = K.host(OLD.source.join('\n')); let buses = 0, loops = 0, pairs = 0;
  for (let i = 1; i <= 800; i++){ const s = K.randomSong(i), a = K.graph(old, s); assert.deepEqual(K.graph(page, s), a, 'song ' + i); buses += a.plan.feeds.map.length > 0; loops += a.plan.loop; pairs += a.sr.length > 0; }
  assert.ok(buses > 200 && loops > 10 && pairs > 50, `the songs reach the rules: ${buses} with a bus, ${loops} with a loop, ${pairs} with a Send / Receive pair`);
  for (let i = 1; i <= 800; i++){ const l = K.randomOps(i); assert.deepEqual(K.ops(page, l), K.ops(old, l), 'ops ' + i); }
});

// ----- what build 862 changed on purpose -----
const X = require('./helpers/extract'), vm = require('vm');
// window.thunderChains itself, over a song and two playing chains nodes (what each was sent, and the record of it: _sent)
function editorHost(patch){
  const f = X.parse('index.html'), st = f.asts.flatMap(a => a.ast.body.flatMap(n => (n.type === 'ExpressionStatement' && n.expression.type === 'CallExpression' && n.expression.callee.body ? n.expression.callee.body.body : [n])).map(n => ({ n, src: a.src })))
    .find(({ n }) => n.type === 'ExpressionStatement' && n.expression.type === 'AssignmentExpression' && n.expression.left.property && n.expression.left.property.name === 'thunderChains');
  assert.ok(st, 'window.thunderChains is assigned at the top level');
  const node = () => { const sent = []; return { chn: { sent, _send: m => sent.push(JSON.parse(JSON.stringify(m))), _sent: JSON.parse(JSON.stringify(patch)) } }; };
  const c = vm.createContext({ window: {}, S: { chainPatch: JSON.parse(JSON.stringify(patch)), chainOn: [] }, CH: {}, rt: { pl: { buses: [node(), null, node()] } }, undoStep(){}, undo: {}, idleFadeWake(){}, saveSong(){}, chainsPush(){}, chainsAutoOn(){}, NCON: () => false, view: 'chains', draw(){}, toast(){} });
  vm.runInContext(X.closure('index.html', ['patchOp', 'macroKnob', 'chnDiff', 'chnClone', 'chainsAutoTracks', 'chainsAutoPairs', 'chainsTracks'], { stop: ['S'] }) + '\n' + st.src.slice(st.n.start, st.n.end), c);
  return { c, TC: c.window.thunderChains, S: c.S, nodes: [c.rt.pl.buses[0].chn, c.rt.pl.buses[2].chn] };
}
const start = () => ({ format: 'chains.patch', modules: [{ id: 'i', type: 'trackIn', params: { track: 1 }, pos: [0, 0] }], cables: [] });
const objects = (v, out = new Set()) => { if (v && typeof v === 'object'){ out.add(v); Object.values(v).forEach(x => objects(x, out)); } return out; };

test('862: the song, each node\'s record and the editor share no object after an edit, so a later change of a new module is seen and sent', () => {
  const { c, TC, S, nodes } = editorHost(start()), own = { id: 'd', type: 'delay', params: { mix: .2 }, pos: [5, 5] }, a = ['i', 'out'], b = ['d', 'in'];   // (the editor passes its own objects)
  const add = { op: 'add', id: 'd', type: 'delay', params: own.params, pos: own.pos }, con = { op: 'connect', a, b };
  TC.mod(add); TC.mod(con);
  const docs = [S.chainPatch, nodes[0]._sent, nodes[1]._sent, add, con].map(d => objects(d));
  for (let i = 0; i < docs.length; i++) for (let j = 0; j < i; j++) assert.equal([...docs[i]].filter(o => docs[j].has(o)).length, 0, `copies ${j} and ${i} share an object`);
  own.params.mix = .7; assert.equal(S.chainPatch.modules[1].params.mix, .2, 'the editor turning its own copy is no edit of the song until it says so');
  // a value changed in the song only (a hand-off, unBus, a panel): the next push finds it
  S.chainPatch.modules[1].params.mix = .9;
  for (const n of nodes) assert.deepEqual(K.plain(c.chnDiff(n._sent, S.chainPatch)), [{ op: 'param', id: 'd', name: 'mix', value: .9 }]);
});

test('862: thunderChains.param changes the song, tells each node once and keeps its record in step, through the same applier', () => {
  const { TC, S, nodes } = editorHost(start()), list = [1, 2];
  TC.param('i', 'pre', 1); TC.param('i', 'list', list); TC.param('nobody', 'x', 1);
  assert.deepEqual(K.plain(S.chainPatch.modules), [{ id: 'i', type: 'trackIn', params: { track: 1, pre: 1, list: [1, 2] }, pos: [0, 0] }]);
  for (const n of nodes){ assert.equal(n.sent.length, 3); assert.deepEqual(n.sent[0], { target: 'chains-host', op: 'param', id: 'i', name: 'pre', value: 1 }); assert.deepEqual(K.plain(n._sent), K.plain(S.chainPatch)); assert.notEqual(n._sent.modules[0].params.list, S.chainPatch.modules[0].params.list, 'a copy each'); }
  assert.notEqual(S.chainPatch.modules[0].params.list, list);
  nodes[0]._sent = null; TC.param('i', 'pre', 0); assert.equal(S.chainPatch.modules[0].params.pre, 0, 'a node that has nothing yet is no trouble');
});
