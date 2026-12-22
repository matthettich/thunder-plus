// The cases of tests/patch-core.test.js: chains patches for the cable-graph rules and op lists for the two edit-op callers. Used by the test and by
// tests/fixtures/make-patch-core-before-862.js, which recorded what index.html answered before the shared patch functions (build 862).
'use strict';
const vm = require('vm'), X = require('./extract'), H = require('../helpers.js');
const GRAPH = ['srEdges', 'busPlan', 'busOwnCheck', 'chainOutTargetsOf', 'chainInSourcesOf', 'chainMods', 'chainReach', 'chainOrder', 'chainFeed', 'chainsAutoTracks', 'chnTx', 'chainsTracks'];
const OPS = ['patchOp', 'wvLiveDoc', 'wvLiveMod', 'chnDiff', 'chnClone'];
const STOP = ['S', 'WV', 'rt', 'toast', 'ncWavesEdit'];
const FROM = 'index.html';
const source = (rel = FROM) => X.closure(rel, [...GRAPH, ...OPS], { stop: STOP });
// The page's functions in a vm, from `src` (source())
function host(src){
  const c = vm.createContext({ S: null, WV: { doc: null }, said: [], sent: [], docs: [], nat: [] });
  vm.runInContext('const toast = t => { said.push(t); }, rt = {pl:{wlEd:m => { sent.push(JSON.stringify(m)); }, wlDoc:() => { docs.push(1); }}}, ncWavesEdit = m => { nat.push(m.op); };\n' + src
    + '\n;globalThis.f = {' + [...GRAPH, ...OPS].join(',') + '};', c);
  return c;
}
// Maps and Sets with their ORDER: bus colours, the Arrange dock and chainFeed's path depend on it
const flat = v => v instanceof Map || Object.prototype.toString.call(v) === '[object Map]' ? { map: Array.from(v, ([k, x]) => [flat(k), flat(x)]) } : Object.prototype.toString.call(v) === '[object Set]' ? { set: Array.from(v, flat) }
  : Array.isArray(v) ? v.map(flat) : v && typeof v === 'object' ? Object.fromEntries(Object.entries(v).map(([k, x]) => [k, flat(x)])) : v === undefined ? null : v;
const plain = v => JSON.parse(JSON.stringify(flat(v)));
const TR = 12, tracks = [...Array(TR).keys(), 31, -1, 32];
// Every graph answer for one song
function graph(c, song){
  const S = c.S = JSON.parse(JSON.stringify(song)), f = c.f, d = S.chainPatch, o = {}; c.said.length = 0;
  const P = f.busPlan(), ct = f.chainsTracks(), per = fn => Object.fromEntries(tracks.map(t => [t, plain(fn(t))]).filter(([, v]) => v != null && JSON.stringify(v) !== '{"set":[]}' && JSON.stringify(v) !== '[]' && JSON.stringify(v) !== '{"src":[],"own":false}'));
  o.sr = plain(f.srEdges(d && d.modules, d && d.cables)); o.plan = plain(P); f.busOwnCheck(); o.said = plain(c.said);
  o.outs = per(f.chainOutTargetsOf); o.srcs = per(f.chainInSourcesOf); o.mods = per(f.chainMods); o.feed = per(f.chainFeed);
  o.order = per(t => { const act = f.chainMods(t); return f.chainOrder(t, act).map(m => m.id); });
  // (the whole patch in order, and every module's own reach)
  if (d && Array.isArray(d.modules)){ const all = new Set(d.modules.filter(m => m).map(m => m.id)); o.all = plain(f.chainOrder(0, all).map(m => m.id)); o.reach = [...all, 'nobody'].map(id => [plain(id), plain(f.chainReach(d, [id]))]); }
  o.auto = plain(f.chainsAutoTracks()); o.pairs = plain(f.chainsAutoTracks().pairs); o.chn = tracks.slice(0, TR).map(t => f.chnTx(t, P, ct)).join(' ');
  return o;
}
const M = (id, type, track, more) => ({ id, type, params: Object.assign(track === undefined ? {} : { track }, more || {}) });
const C = (a, b, more) => { const [x, p] = a.split('.'), [y, q] = b.split('.'); return Object.assign({ from: [x, p || 'out'], to: [y, q || 'in'] }, more || {}); };
const song = (modules, cables, on, more) => ({ chainPatch: Object.assign({ format: 'chains.patch', modules, cables }, more || {}), chainOn: Array.from({ length: 32 }, (_, t) => on.includes(t + 1)) });
const at = (m, x, y) => Object.assign(m, { pos: [x, y] }), lab = (id, type, l, text) => { const m = { id, type, params: l === undefined ? {} : { lab: l } }; if (text !== undefined) m.text = text; return m; };
const sr = (l1, l2, t1, t2, c1 = 's', c2 = 'r') => song([M('i', 'trackIn', 1), lab('s', 'send', l1, t1), lab('r', 'recv', l2, t2), M('o', 'chainOut', 3)], [C('i', c1), C(c2, 'o')], [1, 3]);
const files = ['ELECTRO', 'BETA-TESTING-ELECTRO'].map(n => { const s = JSON.parse(H.read('sounds/' + n + '.thunder')).song; return [n, { chainPatch: s.chainPatch, chainOn: s.chainOn }]; });
const bus3 = () => [M('i1', 'trackIn', 1), M('i2', 'trackIn', 2), M('x', 'mixer'), M('o4', 'chainOut', 4)];
const GRAPHS = () => [
  ...files,
  ...JSON.parse(H.read('tests/fixtures/bus-into-bus-native.json')).filter(c => /^(owner|chain 1|send|loop|owner, CHN)/.test(c.id) && !/solo|mute|notes/.test(c.id)).map(c => ['native: ' + c.id, { chainPatch: c.S.chainPatch, chainOn: c.S.chainOn }]),
  ['no patch', { chainPatch: null, chainOn: [] }], ['another format', song(bus3(), [C('i1', 'x')], [1], { format: 'waves.patch' })], ['empty', song([], [], [1])], ['no cables key', { chainPatch: { format: 'chains.patch', modules: bus3() }, chainOn: [true] }],
  ['control cable into the way', song([M('i1', 'trackIn', 1), M('v', 'envfol'), M('g', 'vca'), M('i2', 'trackIn', 2), M('o', 'chainOut', 2)], [C('i1', 'v'), C('v.env', 'g.p:gain'), C('i2', 'g'), C('g', 'o')], [1, 2])],
  ['feedback cable', song([at(M('i1', 'trackIn', 1), 0, 0), at(M('d', 'delay'), 400, 0), at(M('f', 'filter'), 200, 0), at(M('o', 'chainOut', 1), 600, 0)], [C('i1', 'd'), C('d', 'f', { fb: true }), C('f', 'd'), C('d', 'o')], [1])],
  ['feedback cable is the only way to the bus', song([M('i1', 'trackIn', 1), M('x', 'mixer'), M('o', 'chainOut', 2)], [C('i1', 'x', { fb: true }), C('x', 'o')], [1, 2])],
  ['loop without a mark', song([at(M('a', 'filter'), 9, 0), at(M('b', 'delay'), 5, 0), at(M('i', 'trackIn', 1), 20, 0), at(M('o', 'chainOut', 1), 1, 0)], [C('a', 'b'), C('b', 'a'), C('i', 'a'), C('b', 'o'), C('a', 'a')], [1])],
  ['double cables and inR', song(bus3(), [C('i1', 'x'), C('i1.outR', 'x.inR'), C('i1', 'x'), C('x', 'o4'), C('x.outR', 'o4.inR')], [1, 2, 4])],
  ['send A, receive A', sr(1, 1)], ['send A, receive B', sr(1, 2)], ['text labels', sr(0, 0, ' Rev ', 'rev')], ['text against A', sr(1, 0, undefined, 'A')], ['empty text', sr(0, 0, '', '')],
  ['no lab on both', sr(undefined, undefined)], ['no lab on the send', sr(undefined, 1)], ['no lab, with text', sr(undefined, undefined, 'v', 'V')], ['lab out of range', sr(9, 9)], ['lab a fraction', sr(1.4, .6)],
  ['receive right only', sr(1, 1, undefined, undefined, 's', 'r.outR')], ['send right, receive left', sr(1, 1, undefined, undefined, 's.inR', 'r')],
  ['two receives, two sends', song([M('i1', 'trackIn', 1), M('i2', 'trackIn', 2), lab('s1', 'send', 3), lab('s2', 'send', 3), lab('r1', 'recv', 3), lab('r2', 'recv', 3), M('o3', 'chainOut', 3), M('o4', 'chainOut', 4)], [C('i1', 's1'), C('i2', 's2'), C('r1', 'o3'), C('r2', 'o4')], [1, 2, 3, 4])],
  ['a send pair closes a loop', song([M('i', 'trackIn', 1), M('x', 'mixer'), lab('s', 'send', 1), lab('r', 'recv', 1), M('o', 'chainOut', 1)], [C('i', 'x'), C('x', 's'), C('r', 'x'), C('x', 'o')], [1])],
  ['Track In without a track', song([M('i', 'trackIn'), M('o', 'chainOut', 3)], [C('i', 'o')], [1, 3])], ['Chain Out without a track', song([M('i', 'trackIn', 2), M('o', 'chainOut')], [C('i', 'o')], [1, 2])],
  ['no params at all', song([{ id: 'i', type: 'trackIn' }, { id: 'o', type: 'chainOut' }, { id: 'p', type: 'chainOut', params: { track: 2 } }], [C('i', 'o'), C('i', 'p')], [1, 2])],
  ['tracks 0, 33 and 99', song([M('a', 'trackIn', 0), M('b', 'trackIn', 33), M('i', 'trackIn', 1), M('z', 'chainOut', 99), M('y', 'chainOut', 0), M('o', 'chainOut', 2)], [C('a', 'o'), C('b', 'o'), C('i', 'z'), C('i', 'y'), C('i', 'o')], [1, 2, 32])],
  ['tracks as text and fractions', song([M('a', 'trackIn', '3'), M('b', 'trackIn', 2.6), M('i', 'trackIn', 1), M('o', 'chainOut', '2')], [C('a', 'o'), C('b', 'o'), C('i', 'o')], [1, 2, 3])],
  ['cables through an id that is not in the patch', song([M('i', 'trackIn', 1), M('o', 'chainOut', 2)], [C('i', 'ghost'), C('ghost', 'o')], [1, 2])],
  ['an unknown module type in the way', song([M('i', 'trackIn', 1), M('u', 'future1'), M('o', 'chainOut', 2)], [C('i', 'u'), C('u', 'o')], [1, 2])],
  ['null entries and half cables', song([null, M('i', 'trackIn', 1), { type: 'trackIn', params: { track: 2 } }, M('o', 'chainOut', 2)], [null, {}, { from: ['i', 'out'] }, { to: ['o', 'in'] }, C('i', 'o')], [1, 2])],
  ['one id twice', song([M('i', 'trackIn', 1), M('i', 'trackIn', 3), M('o', 'chainOut', 2), M('o', 'chainOut', 4)], [C('i', 'o')], [1, 2, 3, 4])],
  ['CHN off on the bus', song(bus3(), [C('i1', 'x'), C('i2', 'x'), C('x', 'o4')], [1, 2])], ['CHN off on a source', song(bus3(), [C('i1', 'x'), C('i2', 'x'), C('x', 'o4')], [2, 4])],
  ['bus into bus, pre', song([M('i5', 'trackIn', 5), M('i1', 'trackIn', 1, { pre: 1 }), M('o5', 'chainOut', 5), M('o7', 'chainOut', 7)], [C('i5', 'o7'), C('i1', 'o5')], [1, 5, 7])],
  ['three buses in a ring', song([M('c', 'trackIn', 3), M('oa', 'chainOut', 1), M('b', 'trackIn', 2), M('oc', 'chainOut', 3), M('a', 'trackIn', 1), M('ob', 'chainOut', 2)], [C('c', 'oa'), C('b', 'oc'), C('a', 'ob')], [1, 2, 3])],
  ['a bus with its own Track In back on it', song([...bus3(), M('i4', 'trackIn', 4)], [C('i1', 'x'), C('i2', 'x'), C('i4', 'x'), C('x', 'o4')], [1, 2, 4])],
  ['two buses, made in the other order', song([M('i2', 'trackIn', 2), M('i1', 'trackIn', 1), M('o9', 'chainOut', 9), M('o8', 'chainOut', 8)], [C('i2', 'o9'), C('i2', 'o8'), C('i1', 'o8')], [1, 2, 8, 9])]
];
const doc = () => ({ modules: [{ id: 'a', type: 'filter', params: { cut: .5 }, pos: [1, 2] }, { id: 'b', type: 'expr', params: { k1: 1 }, pos: [3, 4], text: 'a*2' }, { id: 'c', type: 'out', pos: [5, 6] }],
  cables: [{ from: ['a', 'out'], to: ['b', 'in'], bend: .4, pts: [[1, 1]] }, { from: ['b', 'out'], to: ['c', 'in'] }] });
const add = (id, more) => Object.assign({ op: 'add', id, type: 'delay', params: { mix: .3 }, pos: [7, 8] }, more), con = (a, b, more) => Object.assign({ op: 'connect', a: [a, 'out'], b: [b, 'in'] }, more), dis = (a, b) => ({ op: 'disconnect', a: [a, 'out'], b: [b, 'in'] });
const OPLISTS = () => [
  ['add', [add('n')]], ['add, nothing but id and type', [{ op: 'add', id: 'n', type: 'delay' }]], ['add with text', [add('n', { text: 'a+b' })]], ['add with a long text', [add('n', { text: 'x'.repeat(230) })]], ['add with a text that is a number', [add('n', { text: 5 })]],
  ['add an id that is there', [add('a')]], ['add with a bad id', [add(5)]], ['add without a type', [{ op: 'add', id: 'n' }]], ['add with three-long pos', [add('n', { pos: [1, 2, 3] })]], ['add, params of several kinds', [add('n', { params: { a: 1, s: 'x', z: null, l: [1, 2] } })]],
  ['remove', [{ op: 'remove', id: 'b' }]], ['remove nobody', [{ op: 'remove', id: 'q' }]],
  ['connect', [con('a', 'c')]], ['connect, marked', [con('c', 'a', { fb: true })]], ['connect again', [con('a', 'b')]], ['connect again, marked', [con('a', 'b', { fb: true })]], ['mark on and off', [con('a', 'b', { fb: true }), con('a', 'b')]], ['connect to an id that is not there', [con('a', 'zz')]], ['connect without an end', [{ op: 'connect', a: ['a', 'out'] }]],
  ['disconnect', [dis('a', 'b')]], ['disconnect what is not there', [dis('a', 'c')]], ['disconnect without an end', [{ op: 'disconnect', a: 'x' }]],
  ['param', [{ op: 'param', id: 'a', name: 'cut', value: .9 }]], ['param, no params yet', [{ op: 'param', id: 'c', name: 'level', value: 1 }]], ['param, nobody', [{ op: 'param', id: 'q', name: 'cut', value: 1 }]], ['param as text', [{ op: 'param', id: 'a', name: 'cut', value: 'x' }]], ['param null', [{ op: 'param', id: 'a', name: 'cut', value: null }]], ['param, no name', [{ op: 'param', id: 'a', value: 3 }]],
  ['params', [{ op: 'params', list: [['a', 'cut', .1], ['b', 'k1', 4], ['q', 'x', 1], ['a', 'res', 'no'], null, 5] }]], ['params without a list', [{ op: 'params' }]],
  ['text', [{ op: 'text', id: 'b', value: 'sin(a)' }]], ['a long text', [{ op: 'text', id: 'b', value: 'y'.repeat(230) }]], ['text a number', [{ op: 'text', id: 'b', value: 4 }]], ['text, nobody', [{ op: 'text', id: 'q', value: 'a' }]],
  ['not an edit', [null, {}, { op: 5 }, { op: 'patch', value: {} }, { op: 'noteOn', pitch: 60 }]],
  ['a new module, wired, turned and taken out', [add('n'), con('b', 'n'), con('n', 'c'), dis('b', 'c'), { op: 'param', id: 'n', name: 'mix', value: .8 }, { op: 'remove', id: 'a' }]]
];
const attempt = fn => { try { fn(); return undefined; } catch (e) { return 'throws'; } };
// One op list on the song's side (patchOp) and on the kit's side (wvLiveMod): the patch after it, what went to the live nodes, what threw
function ops(c, list, start = doc()){
  const d = JSON.parse(JSON.stringify(start)), a = list.map(o => attempt(() => c.f.patchOp(d, o && JSON.parse(JSON.stringify(o)))));
  c.WV.doc = JSON.parse(JSON.stringify(start)); c.WV.live = c.WV.liveOf = null; c.sent.length = c.docs.length = c.nat.length = 0;
  const b = list.map(o => attempt(() => c.f.wvLiveMod(o && JSON.parse(JSON.stringify(o)))));
  return { chains: plain(d), chainsText: JSON.stringify(d), waves: plain(c.WV.live), forwarded: [...c.sent], docs: c.docs.length, native: [...c.nat], threw: plain([a, b]) };
}
const EMPTY = () => [['no modules and no cables', {}], ['modules only', { modules: [] }]].flatMap(([n, d]) => [['add', [add('n')]], ['connect', [con('a', 'b')]], ['remove', [{ op: 'remove', id: 'a' }]], ['param', [{ op: 'param', id: 'a', name: 'x', value: 1 }]]].map(([k, l]) => [n + ': ' + k, l, d]));
const record = c => ({ graph: Object.fromEntries(GRAPHS().map(([n, s]) => [n, graph(c, s)])), ops: Object.fromEntries([...OPLISTS(), ...EMPTY()].map(([n, l, d]) => [n, ops(c, l, d)])) });
// Seeded random songs and op lists: the old source and the page's own must answer the same
const rng = s => () => { s = (s + 0x6D2B79F5) | 0; let t = Math.imul(s ^ (s >>> 15), 1 | s); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
function randomSong(seed){
  const r = rng(seed), pick = L => L[Math.floor(r() * L.length)], n = 3 + Math.floor(r() * 14), modules = [], ids = [], kind = seed % 3;   // 0: a mix; 1: tracks fed into each other's Chain Outs (rings of buses); 2: mostly Send / Receive
  for (let i = 0; i < n; i++){ const type = pick([['trackIn', 'trackIn', 'chainOut', 'chainOut', 'send', 'recv', 'mixer', 'filter', 'future1'], ['trackIn', 'chainOut'], ['trackIn', 'chainOut', 'send', 'recv']][kind]), id = r() < .04 && ids.length ? pick(ids) : 'm' + i, m = { id, type, params: {}, pos: [Math.floor(r() * 5) * 100, Math.floor(r() * 3) * 100] };
    if (type === 'trackIn' || type === 'chainOut'){ if (r() < .93) m.params.track = r() < .92 ? 1 + Math.floor(r() * 5) : pick([0, 33, '4', 2.6, null, 32, -1]); if (r() < .2) m.params.pre = 1; }
    if (type === 'send' || type === 'recv'){ if (r() < .85) m.params.lab = pick([0, 1, 1, 2, 9]); if (r() < .5) m.text = pick(['v', ' V', '', 'w']); }
    if (r() < .03) delete m.params; ids.push(id); modules.push(m); if (r() < .02) modules.push(null); }
  // (mostly from something with an output to something with an input, so sounds get somewhere; now and then anything to anything)
  const cables = [], all = [...ids, 'ghost'], ty = k => modules.filter(m => m && !k.includes(m.type)).map(m => m.id), src = [...ty(['chainOut', 'send']), 'ghost'], dst = [...ty(['trackIn', 'recv']), 'ghost'];
  for (let i = 0, k = Math.floor(r() * n * [2.5, .2, 2][kind]); i < k; i++){ const any = r() < .1, c = { from: [pick(any ? all : src), pick(['out', 'out', 'outR', 'env'])], to: [pick(any ? all : dst), pick(['in', 'in', 'inR', 'p:mix'])] }; if (r() < .15) c.fb = true; cables.push(c); if (r() < .02) cables.push(pick([null, {}, { from: ['m1', 'out'] }])); }
  if (kind === 1){ const N = 3 + Math.floor(r() * 5), L = []; for (let t = 1; t <= N; t++) L.push(M('i' + t, 'trackIn', t), M('o' + t, 'chainOut', t)); L.sort(() => r() - .5); modules.push(...L);
    for (let t = 1; t <= N; t++) if (r() < .85) cables.push(C('i' + t, 'o' + (1 + Math.floor(r() * N)))); }
  return { chainPatch: { format: 'chains.patch', modules, cables }, chainOn: Array.from({ length: 32 }, () => r() < .85) };
}
function randomOps(seed){
  const r = rng(seed), pick = L => L[Math.floor(r() * L.length)], id = () => pick(['a', 'b', 'c', 'n', 'o', 'zz']), end = p => [id(), p], out = [];
  for (let i = 0; i < 12; i++) out.push(pick([() => ({ op: 'add', id: id(), type: 'delay', params: { mix: r() }, pos: [i, i] }), () => ({ op: 'add', id: id(), type: 'expr', text: 't' + i }), () => ({ op: 'remove', id: id() }), () => ({ op: 'connect', a: end('out'), b: end('in') }), () => ({ op: 'connect', a: end('out'), b: end('in'), fb: r() < .7 }),
    () => ({ op: 'disconnect', a: end('out'), b: end('in') }), () => ({ op: 'param', id: id(), name: pick(['mix', 'cut', 'lab']), value: pick([1, .5, 'x', null]) }), () => ({ op: 'params', list: [[id(), 'mix', r()], [id(), 'cut', 2]] }), () => ({ op: 'text', id: id(), value: pick(['a', 'z'.repeat(210), 3]) })])());
  return out;
}
module.exports = { source, host, graph, ops, record, GRAPHS, OPLISTS, EMPTY, randomSong, randomOps, doc, plain, GRAPH, OPS };
