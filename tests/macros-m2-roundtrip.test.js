// MACROS M2, keeping source and flat copy in step (docs/plans/MACROS-DESIGN.md 2.6, 2.7, 3.4; test plan 10 B). core/patch-macro.js and where the page uses it.
//   B1  pack(unpack(d)) is d, for every patch in the test songs and for random macro patches
//   B2  a patch WITHOUT macros goes through load, edit and save with no new key and nothing moved
//   B3  export, import into a new song, render: the same samples
//   B4  verify accepts a packed patch after a module type has gained a parameter
//   and: verify is strict (an outside edit detaches exactly the instance it touched, the sound keeps the change, the others stay linked), a later build's macros
//   are left alone, a knob move is one 'params' edit that agrees with a fresh pack, diff is the page's chnDiff plus a change of type, BYP numbers survive.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers'), X = require('./helpers/extract');
const K = require('./helpers/macro-cases'), { TM, copy, M, def, port, inst } = K;
const S = v => JSON.stringify(v);
const songs = () => fs.readdirSync(path.join(H.ROOT, 'sounds')).filter(f => f.endsWith('.thunder')).map(f => [f, JSON.parse(H.read('sounds/' + f))]);
const patchesOf = j => [['chainPatch', (j.song || j).chainPatch], ['kit.waves', j.kit && j.kit.waves]].filter(([, d]) => d && Array.isArray(d.modules));
const T = () => K.table('chains');
// The page's own functions, with the macro file as the page has it
function page(){
  const toasts = [], logs = [];
  const ctx = X.runClosure('index.html', ['normSong', 'freshSong', 'songOut', 'macroLoad', 'patchOp', 'chnDiff', 'corePatch'], { console, setTimeout: f => { if (typeof f === 'function') f(); }, clearTimeout() {}, Float32Array, ThunderMacro: TM,
    localStorage: { getItem: () => null, setItem() {} }, tpLog: (...a) => logs.push(a.join(' ')), toast: m => toasts.push(m), document: { addEventListener() {} } }, { stop: ['S', 'localStorage', 'tpLog', 'toast'] });
  ctx.toasts = toasts; ctx.logs = logs; return ctx;
}
const P = page();

test('B1: pack(unpack(d)) is d, byte for byte: every patch in the test songs (none has macros), every case, 300 random macro patches; and unpack gives the source back', () => {
  let n = 0;
  for (const [f, j] of songs()) for (const [where, d] of patchesOf(j)){ n++; const was = S(d), u = TM.unpack(d), r = TM.pack(u, d);
    assert.equal(S(u), was, f + ' ' + where + ': unpack'); assert.equal(r.ok, true); assert.equal(S(r.doc), was, f + ' ' + where + ': pack'); assert.equal(S(d), was); assert.equal(TM.migrate(d), null); assert.equal(TM.status(d), 'none'); }
  assert.ok(n >= 3, 'the test songs hold patches (' + n + ')');
  for (const { kind, c, key } of K.pairs()){ const src = K.source(kind, c), d = K.packed(kind, c), was = S(d);
    assert.equal(S(TM.unpack(d)), S(src), key + ': unpack gives the source'); assert.equal(S(TM.pack(TM.unpack(d), d).doc), was, key); assert.equal(S(d), was, key + ': nothing is shared or touched'); }
  let big = 0, fb = 0;
  for (let s = 1; s <= 300; s++){ const src = K.randomSource(s), r = TM.pack(src); assert.ok(r.ok, s + ': ' + S(r.errs)); const d = r.doc, was = S(d);
    assert.equal(S(TM.unpack(d)), S(src), 'random ' + s); assert.equal(S(TM.pack(TM.unpack(d), d).doc), was, 'random ' + s);
    assert.equal(S(TM.pack(TM.unpack(d)).doc), was, 'random ' + s + ': the marks do not depend on having the patch from before');
    const v = TM.verify(d, T()); assert.equal(v.ok, true, 'random ' + s + ' ' + S(v)); assert.deepEqual(v.unsure, []); assert.equal(TM.verify(d).ok, true);
    const m = TM.migrate(d, T()); assert.equal(m.changed, false); assert.equal(S(d), was, 'random ' + s + ': a load changes nothing');
    big += d.modules.length > 20; fb += d.cables.some(c => c.fb === true && TM.isGen(c.from[0])); }
  assert.ok(big > 30 && fb > 20, `the random patches are not trivial (${big} over 20 modules, ${fb} with a feedback mark on a generated cable)`);
});

test('B2: a patch without macros goes through load, edit and save on the page with no new key and nothing moved; unpack and pack are the identity', () => {
  for (const [f, j] of songs()){
    const out = P.songOut(P.normSong(copy(j.song || j))), before = (j.song || j).chainPatch; if (!before) continue;
    assert.equal(S(Object.keys(out.chainPatch)), S(Object.keys(before)), f + ': the same keys in the same order'); assert.ok(!('macro' in out.chainPatch));
    assert.equal(S(out.chainPatch.modules.map(m => m.id)), S(before.modules.map(m => m.id)), f); assert.equal(S(out.chainPatch.cables), S(before.cables), f);
    // an edit, as the editor sends it, then the save
    const d = copy(out.chainPatch); P.patchOp(d, { op: 'add', id: 'mNew', type: 'delay', params: { mix: .3 }, pos: [1, 2] }); P.patchOp(d, { op: 'connect', a: [d.modules[0].id, 'out'], b: ['mNew', 'in'] }); P.patchOp(d, { op: 'param', id: 'mNew', name: 'mix', value: .5 });
    const kept = P.macroLoad(copy(d)); assert.equal(S(kept), S(d)); assert.ok(!('macro' in d)); assert.equal(S(Object.keys(d)), S(Object.keys(out.chainPatch)));
    assert.equal(S(TM.pack(TM.unpack(d), d).doc), S(d), f + ': after the edit');
  }
  // a patch whose ids happen to hold '/' but which has no macro section is an ordinary patch: nothing is taken for generated
  const odd = { format: 'chains.patch', modules: [M('a/b', 'drive'), M('c', 'drive')], cables: [{ from: ['a/b', 'out'], to: ['c', 'in'] }] }, was = S(odd);
  assert.equal(S(TM.unpack(odd)), was); assert.equal(S(TM.pack(odd).doc), was); assert.equal(TM.migrate(odd), null); assert.equal(S(P.macroLoad(odd)), was);
  // the last macro deleted: the empty section goes, and the patch is an ordinary one again
  const gone = TM.unpack(K.packed('chains', K.CASES[0])); gone.macro.inst = []; gone.macro.defs = []; gone.macro.cables = []; const r = TM.pack(gone); assert.ok(r.ok && !('macro' in r.doc)); assert.deepEqual(r.doc.modules.map(m => m.id), ['i', 'o']); assert.deepEqual(r.doc.groups, []);
});

test('the page keeps macros: a song with them loads, saves, loads again and is undone with `macro` and the flat copy as they were; so does a kit\'s …waves patch', () => {
  const d = K.packed('chains', K.CASES.find(c => c.name === 'knobs with a cable: straight to the slider, a Scale helper, an Expression helper')), was = S(d);
  const song = Object.assign(copy(P.freshSong()), { chainPatch: copy(d) });
  const a = P.songOut(P.normSong(copy(song))); assert.equal(S(a.chainPatch), was, 'load and save');
  const b = P.songOut(P.normSong(JSON.parse(S(a)))); assert.equal(S(b.chainPatch), was, 'the saved song loaded again (undo and redo load the song\'s text the same way)');
  assert.deepEqual(P.toasts, [], 'nothing to say'); assert.deepEqual(P.logs.filter(l => /macro/.test(l)), []);
  // the audio-thread core is sent the part the bus plan reads: the flat copy's ids and cables, and no macro source
  const cp = P.corePatch(a.chainPatch); assert.ok(!('macro' in cp)); assert.deepEqual(cp.modules.map(m => m.id), d.modules.map(m => m.id));
  // the kit: kitFromJSON hands its waves patch to the same check
  const kit = X.run('index.html', ['macroLoad'], { ThunderMacro: TM, setTimeout: f => f(), toast() {}, tpLog() {} }), w = K.packed('waves', K.CASES[0]);
  assert.equal(S(kit.macroLoad(copy(w))), S(w)); assert.match(X.extract('index.html', ['kitFromJSON']), /macroLoad\(j\.waves\)/);
  // without the file (it failed to load) or with a patch it cannot read, the patch is played as stored and nothing throws
  const bare = X.run('index.html', ['macroLoad'], { setTimeout() {}, toast() {}, tpLog() {} }); assert.equal(S(bare.macroLoad(copy(d))), was);
  const logs = [], broke = X.run('index.html', ['macroLoad'], { ThunderMacro: { migrate(){ throw new Error('x'); }, say: () => '' }, setTimeout() {}, toast() {}, tpLog: (...a) => logs.push(a) }); assert.equal(S(broke.macroLoad(copy(d))), was); assert.equal(logs.length, 1);
  for (const v of [null, undefined, 5, 'x', [], { macro: 5 }, { macro: {} }, { macro: { inst: 'no' }, modules: 'no' }, { macro: { inst: [null, 5, {}], defs: [null, 5, {}], cables: [null, 5, {}] }, modules: [null, 5, {}], cables: [null, 5, {}] }]) assert.doesNotThrow(() => P.macroLoad(v));
});

test('B3: export, import into a new song, render: the same samples', () => {
  for (const { kind, c, key } of K.pairs().filter((_, i) => i % 3 === 0)){
    const d = K.packed(kind, c), file = JSON.stringify(d, null, 2), back = P.macroLoad(JSON.parse(file));   // (exportChains writes it so; importChainsFile parses it and hands it to macroLoad)
    assert.equal(S(back), S(d), key); assert.deepEqual(K.render(kind, back, 30).hashes, K.render(kind, d, 30).hashes, key);
  }
  assert.match(X.extract('index.html', ['importChainsFile']), /S\.chainPatch = macroLoad\(/);
});

test('B4: verify accepts a packed patch after a module type has gained a parameter (an editor adds it, at its default, just by drawing the module)', () => {
  const d = K.packed('chains', K.CASES.find(c => c.name === 'knobs, set by hand')), T2 = Object.assign({}, T(), { drive: Object.assign({}, T().drive, { params: Object.assign({ tone: [.5, 0, 1, .01] }, T().drive.params) }) });
  const drawn = copy(d); for (const m of drawn.modules) if (m.type === 'drive') m.params.tone = .5;
  assert.deepEqual(TM.verify(drawn, T2), { status: 'ok', ok: true, edited: [], unsure: [], orphans: [], bad: [], dropped: [] });
  // the editor also fills in every parameter the definition left out, and writes _byp 0
  const full = copy(d); for (const m of full.modules) if (T()[m.type]){ for (const [k, v] of Object.entries(T()[m.type].params)) if (!(k in m.params)) m.params[k] = v[0]; m.params._byp = 0; }
  assert.equal(TM.verify(full, T()).ok, true); const was = S(full); assert.equal(TM.migrate(full, T()).changed, false); assert.equal(S(full), was);
  // not at its default: that is an edit
  const turned = copy(drawn); turned.modules.find(m => m.id === 'xB/c1').params.tone = .8;
  assert.deepEqual(TM.verify(turned, T2).edited, [{ inst: 'xB', name: 'Knobs', why: 'param' }]);
  // WITHOUT a module table (the page has none for …chains) a parameter the expander did not write cannot be judged: the instance is `unsure`, it is NOT detached,
  // and the patch is left exactly as stored. The editor, which has the table, decides before anything is expanded again.
  for (const x of [drawn, turned]){ const v = TM.verify(x); assert.equal(v.ok, true); assert.deepEqual(v.edited, []); assert.ok(v.unsure.length); const w = S(x); TM.migrate(x); assert.equal(S(x), w); }
  // and pack never carries a stray value over: after an editor's own pack the patch is the source's again
  assert.equal(S(TM.pack(TM.unpack(turned), turned, { table: T2 }).doc), S(d));
});

/* An edit as an older build would make it, on the stored patch. Returns the instances it touches (the ones that must be detached), or [] when macros must stay. */
const OUTSIDE = {
  'a value inside': (d, r) => { const m = gens(d).find(m => Object.keys(m.params).some(k => k[0] !== '_')); if (!m) return null; const k = Object.keys(m.params).find(k => k[0] !== '_'); m.params[k] += .0625; return [root(m.id)]; },
  'a module inside deleted': (d) => { const m = gens(d)[0]; d.modules = d.modules.filter(x => x !== m); d.cables = d.cables.filter(c => c.from[0] !== m.id && c.to[0] !== m.id); const o = new Set([root(m.id)]); return [...o]; },
  'a module added to the group': (d) => { const g = d.groups.find(g => g.gen === 1), id = g.id.slice(1) + '/zz'; d.modules.push(M(id, 'drive')); g.modules.push(id); return [g.id.slice(1)]; },
  'a cable inside removed': (d) => { const drawn = new Set(TM.expand(d.macro).drawn.flat().map(c => S([c.from, c.to])));   // (not one that stands for a cable drawn on the sheet, from an instance back into itself)
    const c = d.cables.find(c => TM.isGen(c.from[0]) && TM.isGen(c.to[0]) && root(c.from[0]) === root(c.to[0]) && !drawn.has(S([c.from, c.to]))); if (!c) return null; d.cables = d.cables.filter(x => x !== c); return [root(c.from[0])]; },
  'a cable drawn onto an inner module': (d) => { const m = gens(d).find(m => m.type !== 'send' && m.type !== 'recv' && m.type !== 'knob'); if (!m) return null; d.cables.push({ from: ['l', 'out'], to: [m.id, 'p:zz'], bend: 0 }); return [root(m.id)]; },
  'a cable between two instances removed': (d) => { const c = d.cables.find(c => TM.isGen(c.from[0]) && TM.isGen(c.to[0]) && root(c.from[0]) !== root(c.to[0])); if (!c) return null; d.cables = d.cables.filter(x => x !== c); d._to = root(c.to[0]); return [root(c.from[0])]; },   // (see below: nobody when the whole drawn cable is gone, else the one it came out of, and the other only when it no longer adds up)
  'a type changed': (d) => { const m = gens(d).find(m => m.type === 'drive'); if (!m) return null; m.type = 'utility'; return [root(m.id)]; },
  'a label changed': (d) => { const m = gens(d).find(m => m.type === 'send'); if (!m) return null; m.text = 'mine'; return [root(m.id)]; },
  'a module inside bypassed': (d) => { const m = gens(d).find(m => m.type === 'delay' || m.type === 'filter'); if (!m) return null; m.params._byp = 1; return [root(m.id)]; },
  // ---- these touch no macro ----
  'an ordinary module and cable added': (d) => { d.modules.push(M('mNew', 'drive', { drive: .1 })); d.cables.push({ from: ['i', 'outR'], to: ['mNew', 'in'], bend: 0 }); return []; },
  'an ordinary module removed': (d) => { d.modules = d.modules.filter(m => m.id !== 'e'); d.cables = d.cables.filter(c => c.from[0] !== 'e' && c.to[0] !== 'e'); return []; },
  'the group opened, its modules moved, the group deleted': (d) => { for (const m of gens(d)){ m.pos = [m.pos[0] + 13, 7]; m.collapsed = false; m.label = 'x'; } d.groups = d.groups.slice(1); return []; },
  'default values filled in by drawing': (d) => { for (const m of gens(d)) if (T()[m.type]) for (const [k, v] of Object.entries(T()[m.type].params)) if (!(k in m.params)) m.params[k] = v[0]; return []; },
};
const gens = d => d.modules.filter(m => TM.isGen(m.id)), root = id => id.slice(0, id.indexOf('/'));
const flatOf = (d, ren) => { const nm = id => ren && ren.get(id) || id; return { m: d.modules.map(m => [nm(m.id), m.type, m.params, m.text]), c: d.cables.map(c => [nm(c.from[0]), c.from[1], nm(c.to[0]), c.to[1], c.fb === true]) }; };

test('verify is strict: an edit made outside detaches exactly the instances it touched; values and cables stay as stored (the sound wins); the others stay linked', () => {
  const seen = {}; let renders = 0, two = 0, pulled = 0;
  for (let s = 1; s <= 120; s++) for (const [name, edit] of Object.entries(OUTSIDE)){
    const d = TM.pack(K.randomSource(s)).doc, was = copy(d), hit = edit(d); if (hit === null) continue;
    const other = d._to; delete d._to; const edited = copy(d), all = d.macro.inst.map(I => I.id), what = `random ${s}, ${name}`;
    const v = TM.verify(d, T());
    // (a cable between two instances: when nothing of the drawn cable is left in the flat copy, it was simply pulled out: it leaves the source and nobody is detached)
    if (other && v.dropped.length){ assert.deepEqual(v.edited, [], what); hit.length = 0; pulled++; }
    assert.deepEqual(v.edited.map(e => e.inst).sort(), [...new Set(hit)].sort(), what + ': ' + S(v));
    const rep = TM.migrate(d, T()); assert.equal(rep.changed, hit.length > 0 || rep.dropped > 0, what); seen[name] = (seen[name] || 0) + 1;
    // (the cable between two instances: when the one it went into has a bypass, that Switch still has its copy of the cable, so that instance does not add up either and goes too)
    const went = [...new Set(rep.detached.map(e => e.inst))].sort(); if (other && went.length > 1){ assert.deepEqual(went, [hit[0], other].sort(), what); hit.push(other); two++; } else assert.deepEqual(went, [...new Set(hit)].sort(), what);
    if (!hit.length){ const flat = x => S([x.modules, x.cables, x.groups, x.macro.defs, x.macro.inst]); assert.equal(flat(d), flat(edited), what + ': the patch is not touched'); assert.equal(d.macro.cables.length, edited.macro.cables.length - rep.dropped);
      assert.equal(rep.dropped > 0, !!other, what); assert.equal(TM.verify(d, T()).ok, true); const t = S(d); TM.migrate(d, T()); assert.equal(S(d), t); continue; }
    // only names changed: module for module and cable for cable the patch is the edited one, in the same order
    const ren = new Map(); edited.modules.forEach((m, i) => { if (m.id !== d.modules[i].id) ren.set(m.id, d.modules[i].id); });
    assert.deepEqual(flatOf(d), flatOf(edited, ren), what); for (const [a, b] of ren){ assert.ok(hit.includes(root(a)), what + ': only the edited instance is renamed'); assert.ok(!TM.isGen(b)); }
    assert.equal(new Set(d.modules.map(m => m.id)).size, d.modules.length, 'ids stay unique');
    assert.deepEqual(d.macro.inst.map(I => I.id), all.filter(id => !hit.includes(id)), what + ': the others are still instances'); assert.equal(S(d.macro.defs), S(was.macro.defs), 'every definition stays');
    assert.ok(!gens(d).some(m => hit.includes(root(m.id)))); assert.ok(d.groups.filter(g => g.gen === 1).every(g => !hit.includes(g.id.slice(1))));
    // settled: the next load finds nothing, and what is still linked expands to exactly the cables and values it has (so a later edit in the editor changes no sound)
    const after = S(d), v2 = TM.verify(d, T()); assert.equal(v2.ok, true, what + ': ' + S(v2)); assert.deepEqual(v2.unsure, []); TM.migrate(d, T()); assert.equal(S(d), after);
    const re = TM.pack(TM.unpack(d), d, { table: T(), lenient: true }); assert.ok(re.ok, what + S(re.errs));
    // (what was detached sits among the generated modules; pack puts ordinary modules first, and writes their BYP numbers down so that the move changes none)
    const noBn = p => { const q = Object.assign({}, p); delete q._bn; return q; }, set = x => [x.modules.map(m => S([m.id, m.type, TM.isGen(m.id) ? m.params : noBn(m.params), m.text])).sort(), x.cables.map(c => S([c.from, c.to, c.fb === true])).sort()];
    const opened = copy(d); TM.fbSettle(opened.cables);   // (as any editor does on load: an edit that cut a loop leaves a stale feedback mark until then)
    assert.deepEqual(set(re.doc), set(opened), what + ': packing again makes the same modules and cables');
    const now = TM.bnMap(re.doc, T()); for (const [id, n] of TM.bnMap(d, T())) if (!TM.isGen(id)) assert.equal(now.get(id), n, what + ': and no ordinary module\'s BYP number moves');
    if (s % 12 === 0 && renders < 40){ renders++; assert.deepEqual(K.render('chains', d, 12).hashes, K.render('chains', edited, 12).hashes, what + ': it sounds as the older build left it, bit for bit'); }
  }
  for (const name in OUTSIDE) assert.ok(seen[name] >= 15, name + ' was tried ' + (seen[name] || 0) + ' times'); assert.ok(renders >= 20); assert.ok(two > 0 && pulled > 0, `a cable between two instances: pulled out whole ${pulled} times, half of it left ${two} times`);
});

test('detach in words: the instance becomes a group of ordinary modules with the macro\'s name, its bottom-panel controls follow, a cable to an instance that stays is drawn again', () => {
  const c = K.CASES.find(q => q.name === 'bypass'), d = K.packed('chains', c); d.deck = [{ id: 'xA/c0', p: 'mix' }, { id: 'xB/c0', p: 'mix' }, { id: 'xA', p: 'k1' }];
  d.modules.find(m => m.id === 'xA/c0').params.mix = .9;
  const t = P.macroLoad(d); assert.equal(t, d); assert.deepEqual(P.toasts.splice(0), ['Bypassable was edited in an older version, so it is now ordinary modules.']);
  assert.deepEqual(d.modules.map(m => m.id), ['i', 'o', 'xA_c0', 'xA__bL', 'xA__bR', 'xB/c0', 'xB/_bL', 'xB/_bR']); assert.equal(d.modules[2].params.mix, .9);
  assert.deepEqual(d.deck, [{ id: 'xA_c0', p: 'mix' }, { id: 'xB/c0', p: 'mix' }, { id: 'xA', p: 'k1' }]);
  const g = d.groups.find(x => x.id === 'gxA'); assert.equal(g.gen, undefined); assert.equal(g.name, 'Bypassable'); assert.deepEqual(g.modules, ['xA_c0', 'xA__bL', 'xA__bR']); assert.equal(d.groups.find(x => x.id === 'gxB').gen, 1);
  assert.deepEqual(d.macro.inst.map(I => I.id), ['xB']); assert.deepEqual(d.macro.cables.map(x => x.from.join('.') + '>' + x.to.join('.')), ['xA__bL.out>xB.in', 'xA__bR.out>xB.inR', 'xB.out>o.in', 'xB.outR>o.inR']);
  assert.equal(TM.verify(d, T()).ok, true); assert.equal(TM.say({ detached: [] }), ''); assert.equal(TM.say(null), '');
  assert.equal(TM.say({ detached: [{ name: 'A' }, { name: 'B' }, { name: 'A' }] }), 'A, B were edited in an older version, so they are now ordinary modules.');
  // generated modules that belong to no instance (the source lost it) are kept as ordinary modules too; a patch whose macro section is broken still plays
  const o = K.packed('chains', K.CASES[0]); o.macro.inst = []; const mods = S(o.modules.map(m => [m.type, m.params])); P.macroLoad(o); assert.deepEqual(o.modules.map(m => m.id), ['i', 'o', 'xA_c0', 'xA_c1']); assert.equal(S(o.modules.map(m => [m.type, m.params])), mods);
  assert.deepEqual(o.cables.map(x => x.from[0] + '>' + x.to[0]), ['xA_c0>xA_c1', 'i>xA_c0', 'xA_c1>o']);
  const b = K.packed('chains', K.CASES[0]); b.macro = { v: 1, xv: 1, defs: 'gone' }; P.macroLoad(b); assert.deepEqual(b.modules.map(m => m.id), ['i', 'o', 'xA_c0', 'xA_c1']);
  // an id that is already taken is not taken twice
  const u = K.packed('chains', K.CASES[0]); u.modules.push(M('xA_c0', 'drive')); u.modules.find(m => m.id === 'xA/c0').params.cutoff = 5; TM.migrate(u, T()); assert.deepEqual(u.modules.map(m => m.id), ['i', 'o', 'xA_c0_2', 'xA_c1', 'xA_c0']);
});

test('a later build\'s macros (macro.v or macro.xv above this build\'s) are played from the flat copy and never verified, detached or expanded here', () => {
  for (const key of ['v', 'xv']){
    const d = K.packed('chains', K.CASES[0]); d.macro[key] = 2; d.modules.find(m => m.id === 'xA/c0').params.cutoff = 5; d.modules.push(M('xQ/c0', 'drive')); const was = S(d);
    assert.equal(TM.status(d), 'newer'); assert.deepEqual(TM.verify(d, T()), { status: 'newer', ok: true, edited: [], unsure: [], orphans: [], bad: [], dropped: [] });
    assert.equal(TM.migrate(d, T()).changed, false); P.macroLoad(d); assert.equal(S(d), was); assert.deepEqual(P.toasts, []);
    assert.deepEqual(TM.pack(TM.unpack(d), d), { ok: false, errs: [{ code: 'xv' }] }); assert.equal(TM.knob(d, 'xA', 'k1', 1), null); assert.equal(TM.bypass(d, 'xA', 1), null); assert.equal(S(d), was);
  }
});

test('a knob move (3.4): the source and the flat copy change in one call, the list is one `params` edit, and the patch is the one a fresh pack gives', () => {
  let moved = 0, helpers = 0;
  for (let s = 1; s <= 150; s++){
    const src = K.randomSource(s), d = TM.pack(src).doc, r = K.rng(s + 99);
    for (const I of src.macro.inst){ const D = src.macro.defs.find(x => x.id === I.ref); for (const k of D.knobs){
      const v = +(k.r[0] + (k.r[1] - k.r[0]) * r()).toFixed(3), was = S(d), dry = TM.fan(d, I.id, k.id, v); assert.equal(S(d), was, 'fan changes nothing');
      const list = TM.knob(d, I.id, k.id, v); assert.deepEqual(list, dry);
      const s2 = copy(TM.unpack(d)); assert.equal(s2.macro.inst.find(x => x.id === I.id).k[k.id], v);
      assert.equal(S(TM.pack(s2, d).doc), S(d), `random ${s}, ${I.id} ${k.id} = ${v}`); assert.ok(list.every(q => q[0].startsWith(I.id + '/') && typeof q[2] === 'number'));
      assert.ok(list.length <= 2 * TM.LIMITS.targets + 1); moved += list.length > 0; helpers += list.some(q => /\/_/.test(q[0])); } }
    assert.equal(TM.verify(d, T()).ok, true);
  }
  assert.ok(moved > 100 && helpers > 20, `${moved} moves, ${helpers} through a helper`);
  const d = K.packed('chains', K.CASES[0]); assert.equal(TM.knob(d, 'nobody', 'k1', 1), null); assert.equal(TM.knob(d, 'xA', 'nope', 1), null); assert.equal(TM.fan(d, 'xA', 'k1', NaN), null);
  // the engine, sent that one message while it plays, holds the values of the new patch
  const c = K.CASES.find(q => q.name === 'knobs with a cable: straight to the slider, a Scale helper, an Expression helper'), doc = K.packed('chains', c), list = TM.knob(doc, 'xA', 'k1', .8);
  assert.deepEqual(list, [['xA/_k1_0', 'k1', .8], ['xA/_k1_1', 'ilo', 0 - .8], ['xA/_k1_1', 'ihi', 1 - .8]]);
  const run = K.render('chains', K.packed('chains', c), 8, { during(E, b){ if (b === 4) E.handleMessage({ op: 'params', list }); } });
  for (const m of doc.modules) for (const k in m.params) assert.equal(run.E.graph.mods.get(m.id).inst.params[k], m.params[k], m.id + ' ' + k);
});

test('diff: a value that is gone from the next patch (a knob taken away) goes back to its default, as when that patch is loaded (review of #980)', () => {
  const mk = knobs => ({ format: 'chains.patch', version: 2, st2: true, ti2: true, modules: [{ id: 'i', type: 'trackIn', params: { track: 1 }, pos: [0, 0] }, { id: 'o', type: 'chainOut', params: { track: 1 }, pos: [9, 0] }], cables: [], groups: [],
    macro: { v: 1, xv: 1, inst: [{ id: 'xA', ref: 'd1' }], cables: [{ from: ['i', 'out'], to: ['xA', 'in'] }, { from: ['xA', 'out'], to: ['o', 'in'] }],
      defs: [{ id: 'd1', name: 'F', modules: [{ id: 'c0', type: 'filter', params: {} }], cables: [], ports: { in: [{ id: 'in', to: [['c0', 'in']] }], out: [{ id: 'out', to: [['c0', 'out']] }] }, knobs }] } });
  const a = TM.pack(mk([{ id: 'k1', n: 'Tone', r: [20, 20000, 1], dv: 500, to: [{ id: 'c0', p: 'cutoff', same: 1, t: [20, 20000, 1] }] }])).doc, b = TM.pack(mk([])).doc;
  assert.equal(a.modules[2].params.cutoff, 500); assert.ok(!('cutoff' in b.modules[2].params));
  assert.deepEqual(TM.diff(a, b, T()), [{ op: 'param', id: 'xA/c0', name: 'cutoff', value: T().filter.params.cutoff[0] }], 'one edit: the filter keeps its state');
  assert.deepEqual(TM.diff(a, b).map(o => o.op), ['remove', 'add', 'connect', 'connect'], 'no table: the module is made again');
  for (const t of [T(), undefined]){   // the engine, edited, holds what a fresh load of b holds
    const E = K.render('chains', a, 1).E; E.handleMessage({ op: 'batch', list: copy(TM.diff(a, b, t)) }); const F = K.render('chains', b, 1).E;
    assert.deepEqual(copy(E.graph.mods.get('xA/c0').inst.params), copy(F.graph.mods.get('xA/c0').inst.params)); assert.equal(E.graph.cables.length, F.graph.cables.length); }
  const c = copy(a); c.modules[2].params.cutoff = T().filter.params.cutoff[0]; assert.deepEqual(TM.diff(c, b, T()), [], 'it was the default: nothing to send');
  const u = copy(b); u.modules[2].params.nosuch = 3; assert.deepEqual(TM.diff(u, b, T()), [], 'a name the type does not have: no engine reads it');
});

test('diff: the page\'s chnDiff, edit for edit, whenever no module changes its type; a changed type is remove, add and its cables again (chnDiff sent nothing)', () => {
  let n = 0;
  for (let s = 1; s <= 200; s++){ const a = TM.pack(K.randomSource(s)).doc, b = TM.pack(K.randomSource(s + (s % 3 ? 1 : 0))).doc; if (s % 4 === 0) delete b.st2;
    assert.deepEqual(TM.diff(a, b), JSON.parse(S(P.chnDiff(a, b))), 'random ' + s); n += TM.diff(a, b).length; }
  assert.ok(n > 2000); assert.deepEqual(TM.diff(null, null), []); const one = TM.pack(K.randomSource(1)).doc; assert.deepEqual(TM.diff(null, one), [{ op: 'patch', value: one }]); assert.deepEqual(TM.diff(one, copy(one)), []);
  // an edit to a definition touches only what changed, in every instance: here one inner value, in both instances
  const c = K.CASES.find(q => q.name === 'feedback inside'), a = K.packed('chains', c), src = TM.unpack(a); src.macro.defs[0].modules[1].params.gain = .25; const b = TM.pack(src, a).doc;
  assert.deepEqual(TM.diff(a, b), [{ op: 'param', id: 'xA/c1', name: 'gain', value: .25 }, { op: 'param', id: 'xB/c1', name: 'gain', value: .25 }]);
  // a type changed inside a definition (a local id is never reused, but a file from elsewhere may do it)
  src.macro.defs[0].modules[1].type = 'utility'; src.macro.defs[0].modules[1].params = { gain: -6 }; const t = TM.pack(src, b).doc, ops = TM.diff(b, t);
  assert.deepEqual(ops.map(o => o.op + ' ' + (o.id || o.a.join('.') + '>' + o.b.join('.')) + (o.fb ? ' fb' : '')), ['remove xA/c1', 'remove xB/c1', 'add xA/c1', 'add xB/c1', 'connect xA/c0.out>xA/c1.in', 'connect xA/c1.out>xA/c0.in fb', 'connect xB/c0.out>xB/c1.in', 'connect xB/c1.out>xB/c0.in fb']);
  assert.deepEqual(P.chnDiff(b, t).filter(o => o.op !== 'param').length, 0, 'the page\'s chnDiff does not see a changed type (kept as it is: its callers never change one)');
  const live = K.render('chains', b, 6, { during(E, blk){ if (blk === 3) E.handleMessage({ op: 'batch', list: copy(ops) }); } }), fresh = K.render('chains', t, 1);
  const shape = E => [[...E.graph.mods.values()].map(m => S([m.id, m.def.type, m.inst.params])).sort(), E.graph.cables.map(q => S([q.a, q.b, !!q.fb])).sort()];
  assert.equal(S(shape(live.E)), S(shape(fresh.E)), 'the engine given the edits as one batch runs the new patch');
});

test('BYP numbers: bnMap is the engine\'s own numbering; pack puts ordinary modules first, and when they were not first it writes their numbers down so none changes', () => {
  for (let s = 1; s <= 40; s++){ const d = TM.pack(K.randomSource(s)).doc; if (s % 2) d.modules.filter(m => m.type === 'delay').forEach((m, i) => { m.params._bn = [3, 3, 16, 1][i % 4]; });
    const E = K.render('chains', d, 1).E; assert.deepEqual([...TM.bnMap(d, T())], [...E._bnMap()], 'random ' + s); }
  // an older build added a filter after the generated modules: it took number 3. In first place it would take 1 and renumber the macro's modules
  const d = K.packed('chains', K.CASES.find(q => q.name === 'stereo, two in a row')); d.modules.push(M('late', 'filter', { cutoff: 800 }));
  const was = TM.bnMap(d, T()); assert.deepEqual([...was], [['xA/c0', 1], ['xB/c0', 2], ['late', 3]]);
  const r = TM.pack(TM.unpack(d), d, { table: T() }); assert.equal(r.ok, true); assert.deepEqual(r.doc.modules.map(m => m.id), ['i', 'o', 'late', 'xA/c0', 'xB/c0']);
  assert.deepEqual(new Map(TM.bnMap(r.doc, T())), was); assert.equal(r.doc.modules[2].params._bn, 3);
  assert.deepEqual(TM.pack(TM.unpack(d), d).errs, [{ code: 'table' }], 'without the module table that cannot be done: refused, not guessed');
  // in the usual order nothing is written
  const u = K.packed('chains', K.CASES[0]), again = TM.pack(TM.unpack(u), u, { table: T() }).doc; assert.ok(again.modules.every(m => !('_bn' in m.params)));
  // an instance's own numbers (kept from before it was captured, 3.7) are written on its modules
  const src = K.source('chains', K.CASES[0]); src.macro.inst[0].bn = { c0: 7 }; const b = TM.pack(src).doc; assert.equal(b.modules.find(m => m.id === 'xA/c0').params._bn, 7); assert.equal(TM.bnMap(b, T()).get('xA/c0'), 7); assert.equal(TM.verify(b, T()).ok, true);
});

test('the file itself: one copy, loaded by the app and both editors with the same version, in the offline cache, and nothing in it reaches for a page or for audio', () => {
  const tag = f => { const m = H.read(f).match(/<script src="((?:\.\.\/)?core\/patch-macro\.js\?v=(\d+))"><\/script>/); assert.ok(m, f + ' loads core/patch-macro.js'); return m[2]; };
  const v = tag('index.html'); assert.equal(tag('chains/index.html'), v); assert.equal(tag('waves/index.html'), v);
  assert.ok(H.read('sw.js').includes("'./core/patch-macro.js?v=" + v + "'"), 'sw.js precaches the same URL');
  const src = H.read('core/patch-macro.js'); for (const w of ['document', 'window', 'AudioContext', 'localStorage', 'fetch(', 'postMessage', 'Date.now', 'Math.random']) assert.ok(!src.includes(w), 'core/patch-macro.js uses ' + w);
  // as a page loads it: a plain script that leaves exactly one global
  const ctx = require('vm').createContext({}); require('vm').runInContext(src, ctx); assert.deepEqual(Object.keys(ctx), ['ThunderMacro']); assert.equal(ctx.ThunderMacro.XV, 1);
  assert.equal(S(ctx.ThunderMacro.pack(K.source('chains', K.CASES[0])).doc), S(K.packed('chains', K.CASES[0])));
  // the worklets and the audio-thread core do not hold it
  for (const f of ['chains/chains-worklet.js', 'waves/waves-worklet.js', 'core/seq-core.js', 'core/core-processor.js']) assert.ok(!/ThunderMacro|patch-macro/.test(H.read(f)), f);
});
