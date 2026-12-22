// MACROS M2 and builds that never heard of macros (docs/plans/MACROS-DESIGN.md 2.7, test plan 10 C). tests/fixtures/macros-857.json holds what the REAL build 857
// did with the frozen macro patches (tests/golden/macros-xv1.json): its worklets' renders, what its two editors saved after opening them, and the same after an
// edit made with the old editor's own functions. Made by tests/fixtures/make-macros-857.js from commit 9d823b5d; when that commit is in the clone, the first test
// runs the old worklets again and checks the recording itself.
//   C1  the sound in 857 is the sound in this build, and `macro` survives 857's open and save
//   C2  a value changed inside a group in 857: that instance is detached here, the sound keeps the change, the others are still linked
//   C3  an ordinary module added or removed in 857: every macro stays
//   C4  857's bottom panel draws nothing for a macro knob's entry and keeps it
//   and this build's own editors (macro-unaware until M3) keep `macro` through open, edit, undo and save the same way.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), { execFileSync } = require('child_process');
const H = require('./helpers'), X = require('./helpers/extract'), { editorPage } = require('./helpers/editor-page.js');
const K = require('./helpers/macro-cases'), { TM, copy } = K;
const OLD = JSON.parse(H.read('tests/fixtures/macros-857.json')), GOLD = JSON.parse(H.read('tests/golden/macros-xv1.json'));
const S = v => JSON.stringify(v), kindOf = key => key.startsWith('waves') ? 'waves' : 'chains';
const gens = d => d.modules.filter(m => TM.isGen(m.id));

test('C1: build 857\'s worklets play every macro patch exactly as this build\'s do (the flat copy is all they read)', () => {
  assert.deepEqual(Object.keys(OLD.sound), Object.keys(GOLD), 'one recording per frozen golden');
  for (const key in GOLD){ const r = K.render(kindOf(key), GOLD[key], OLD.blocks); assert.equal(H.hashFloats([r.L, r.R]), OLD.sound[key], key); assert.ok(r.L.some(v => v !== 0), key); }
  // the recording itself, when the old build is at hand: its worklet, run again
  let have = true; try { execFileSync('git', ['cat-file', '-e', OLD.ref + '^{commit}'], { cwd: H.ROOT, stdio: 'ignore' }); } catch (e) { have = false; }
  if (have) for (const key of ['chains: plain', 'waves: bypass', 'random 2']){ const kind = kindOf(key), text = execFileSync('git', ['show', OLD.ref + ':' + K.KINDS[kind].file], { cwd: H.ROOT, maxBuffer: 1 << 27 }).toString();
    const r = K.render(kind, GOLD[key], OLD.blocks, { text }); assert.equal(H.hashFloats([r.L, r.R]), OLD.sound[key], key + ', from git'); }
});

test('C1: `macro` survives build 857\'s open and save untouched, every instance shows as its group, and this build then finds every macro intact', () => {
  assert.ok(Object.keys(OLD.saved).length >= 10);
  for (const key in OLD.saved){
    const was = GOLD[key], d = copy(OLD.saved[key]), kind = kindOf(key), T = K.table(kind);
    assert.equal(S(d.macro), S(was.macro), key + ': the source'); assert.deepEqual(d.modules.map(m => m.id), was.modules.map(m => m.id), key); assert.equal(S(d.cables), S(was.cables), key);
    assert.deepEqual(d.groups.filter(g => g.gen === 1).map(g => [g.id, g.modules]), was.groups.filter(g => g.gen === 1).map(g => [g.id, g.modules]), key + ': the generated groups');
    // what 857 did add: the values a definition left out, at their defaults (it writes them when it draws a module). That must not look like an edit
    const added = gens(d).reduce((n, m, i) => n + Object.keys(m.params).length - Object.keys(gens(was)[i].params).length, 0);
    const v = TM.verify(d, T); assert.deepEqual([v.ok, v.edited, v.unsure, v.orphans], [true, [], [], []], key + ': ' + S(v));
    const page = TM.verify(d); assert.equal(page.ok, true, key); assert.deepEqual(page.edited, []); if (added) assert.ok(page.unsure.length, key + ': without a table the page cannot judge the added values, and leaves the instance linked');
    const saved = S(d); assert.equal(TM.migrate(d, T).changed, false); TM.migrate(d); assert.equal(S(d), saved, key + ': loading it here changes nothing');
    assert.deepEqual(K.render(kind, d, 30).hashes, K.render(kind, was, 30).hashes, key + ': and it sounds the same');
    // the editor of this build, when it packs again, writes the source's patch: nothing of 857's visit is left behind
    const re = TM.pack(TM.unpack(d), d, { table: T }); assert.ok(re.ok); assert.equal(S(gens(re.doc)), S(gens(was)), key); assert.equal(S(re.doc.cables), S(was.cables), key);
  }
});

test('C2: a value changed inside a group in build 857: here that instance becomes ordinary modules, the sound keeps the change, the other instances stay linked', () => {
  for (const key in OLD.edits){
    const e = OLD.edits[key], kind = kindOf(key), T = K.table(kind), was = GOLD[key], d = copy(e.inside), inst = e.id.slice(0, e.id.indexOf('/')), all = was.macro.inst.map(I => I.id);
    assert.equal(d.modules.find(m => m.id === e.id).params[e.p], e.v, key + ': 857 made the edit'); assert.equal(S(d.macro), S(was.macro), '857 knows nothing of the source');
    for (const table of [T, undefined]){   // the editor (with its table) and the page (without) agree on a changed value
      const x = copy(d), rep = TM.migrate(x, table); assert.deepEqual(rep.detached.map(q => q.inst), [inst], key); assert.equal(rep.detached[0].why, 'param');
      assert.deepEqual(x.macro.inst.map(I => I.id), all.filter(id => id !== inst), key + ': the others are still instances'); assert.equal(S(x.macro.defs), S(was.macro.defs));
      const nm = id => id.split('/')[0] === inst ? id.replace(/\//g, '_') : id;
      assert.deepEqual(x.modules.map(m => [m.id, m.type, m.params]), d.modules.map(m => [nm(m.id), m.type, m.params]), key + ': only names changed'); assert.equal(x.modules.find(m => m.id === nm(e.id)).params[e.p], e.v);
      assert.deepEqual(x.cables.map(c => [c.from, c.to, c.fb === true]), d.cables.map(c => [[nm(c.from[0]), c.from[1]], [nm(c.to[0]), c.to[1]], c.fb === true]));
      const g = x.groups.find(q => q.id === 'g' + inst); assert.ok(g && g.gen === undefined && g.name === was.groups.find(q => q.id === 'g' + inst).name, key + ': a group with the macro\'s name');
      assert.deepEqual(K.render(kind, x, 30).hashes, K.render(kind, d, 30).hashes, key + ': it sounds as 857 left it');
      if (table) assert.notDeepEqual(K.render(kind, x, 120).hashes, K.render(kind, was, 120).hashes, key + ': which is not how it sounded before the edit');
      const v = TM.verify(x, T); assert.equal(v.ok, true, key + ': ' + S(v)); const s = S(x); TM.migrate(x, T); assert.equal(S(x), s);
    }
    // through the page's own load, with the sentence for the person
    const toasts = [], P = X.run('index.html', ['macroLoad'], { ThunderMacro: TM, setTimeout: f => f(), toast: m => toasts.push(m), tpLog() {} }), y = P.macroLoad(copy(d));
    assert.deepEqual(toasts, [was.groups.find(q => q.id === 'g' + inst).name + ' was edited in an older version, so it is now ordinary modules.']); assert.ok(!y.modules.some(m => m.id.startsWith(inst + '/')));
  }
});

test('C3: an ordinary module added or removed in build 857: every macro stays, and the patch is loaded as it is', () => {
  for (const key in OLD.edits) for (const how of ['added', 'removed']){
    const kind = kindOf(key), T = K.table(kind), was = GOLD[key], d = copy(OLD.edits[key][how]), what = key + ', ' + how;
    assert.notEqual(d.modules.filter(m => !TM.isGen(m.id)).length, was.modules.filter(m => !TM.isGen(m.id)).length, what + ': 857 made the edit');
    const flat = x => S([x.modules, x.cables, x.groups, x.macro.defs, x.macro.inst]), s = flat(d), drawnWas = d.macro.cables.length, rep = TM.migrate(d, T);
    assert.deepEqual(rep.detached, [], what + ' ' + S(rep)); assert.equal(flat(d), s, what + ': modules, cables and instances are as 857 saved them');
    // removed: the module went with its cables, among them the flat cables into the macro. The cables drawn from it leave the source too, and that is all
    const ids = new Set(d.modules.map(m => m.id)), dead = was.macro.cables.filter(c => !ids.has(c.from[0]) && !was.macro.inst.some(I => I.id === c.from[0])).length;
    assert.equal(rep.dropped, how === 'removed' ? dead : 0, what); assert.ok(how === 'added' || kind === 'waves' || dead > 0);   // (…waves: the module removed is the Host In, which no macro is cabled to)
    assert.equal(d.macro.cables.length, drawnWas - rep.dropped);
    assert.equal(rep.changed, rep.dropped > 0);
    const again = S(d); assert.equal(TM.migrate(d).changed, false); assert.equal(TM.migrate(d, T).changed, false); assert.equal(S(d), again, what + ': settled'); assert.equal(TM.verify(d, T).ok, true);
    assert.equal(S(d.macro.inst), S(was.macro.inst), what);
    // the editor's next pack keeps every value and cable; the added module moves in front of the generated ones, and no BYP number changes for it
    const re = TM.pack(TM.unpack(d), d, { table: T, lenient: true }); assert.ok(re.ok, what + S(re.errs));
    assert.deepEqual(re.doc.modules.map(m => m.id).sort(), d.modules.map(m => m.id).sort()); assert.deepEqual(re.doc.cables.map(c => S([c.from, c.to])).sort(), d.cables.map(c => S([c.from, c.to])).sort(), what);
    const now = TM.bnMap(re.doc, T); for (const [id, n] of TM.bnMap(d, T)) if (!TM.isGen(id)) assert.equal(now.get(id), n, what + ': BYP number of ' + id);
  }
});

test('C4: the bottom panel of build 857 (its own deckChains) draws nothing for a macro knob\'s entry and keeps it; today\'s does the same', () => {
  for (const [name, source] of [['857', OLD.deckChains], ['this build', X.extract('index.html', ['deckChains'])]]){
    const d = copy(GOLD['chains: plain']); d.deck = [{ id: 'i', p: 'track', l: 'Track', r: [1, 32, 1] }, { id: 'xA', p: 'k1', l: 'Tone', r: [0, 1, .01], dv: .5 }, { id: 'xA/c0', p: 'cutoff', l: 'Cutoff', r: [20, 20000, 1] }];
    const was = S(d), r = K.deckRun(source, d);
    assert.equal(r.texts.dkChnI, '2 controls', name + ': the Track In\'s and the inner filter\'s; the knob entry (the instance id is no module) is passed over'); assert.equal(r.rows, 2);
    assert.equal(S(d), was, name + ': the patch, its deck entries included, is untouched');
    d.deck = [{ id: 'xA', p: 'k1', l: 'Tone', r: [0, 1, .01] }]; assert.equal(K.deckRun(source, d).rows, 0, name + ': a knob entry alone draws no control and throws nothing'); assert.equal(d.deck.length, 1);
  }
});

test('this build\'s own editors keep `macro` through open, an edit, undo and save, in …chains and in …waves', () => {
  for (const key of ['chains: plain', 'chains: bypass', 'waves: plain', 'waves: nested to depth 4']){
    const kind = kindOf(key), was = GOLD[key], saved = [], ops = [];
    const E = editorPage(kind, { embed: { load: () => copy(was), save: d => saved.push(copy(d)), mod: o => ops.push(o), param: (id, k, v) => ops.push({ op: 'param', id, name: k, value: v }), reload() {}, deck() {}, tracks: 32, chainOn: () => [], undo() {}, canUndo: () => false, canRedo: () => false, playing: () => false } });
    assert.equal(typeof E.ev('typeof ThunderMacro'), 'string');   // (the page's script tag is not run by the stand-in page; that it is there is tested with the file)
    // …chains draws the instances as boxes since M3 (chains/macro-ui.js): what it would hand on is the stored patch, store.out(). …waves still shows the flat copy
    const out = P => kind === 'chains' ? copy(JSON.parse(P.ev('JSON.stringify(store.out())'))) : P.doc();
    assert.deepEqual(out(E).macro, was.macro, key + ': after the load'); assert.deepEqual(out(E).modules.map(m => m.id), was.modules.map(m => m.id));
    E.ev('store.snapshot(); addModule("drive", 40, 400)'); E.ev('store.dirty = true; store.save()'); E.tick(5000);
    const d = saved[saved.length - 1]; assert.ok(d, key + ': saved'); assert.deepEqual(d.macro, was.macro, key + ': after an edit and a save'); assert.equal(d.modules.length, was.modules.length + 1);
    assert.deepEqual(d.groups.filter(g => g.gen === 1).map(g => g.modules), was.groups.filter(g => g.gen === 1).map(g => g.modules));
    assert.equal(TM.migrate(copy(d), K.table(kind)).changed, false, key + ': and every macro is intact');
    // on its own (not inside the app, where undo is the song's): the editor's own undo and redo
    const A = editorPage(kind, { patch: copy(was) }); A.ev('store.snapshot(); addModule("drive", 40, 400); store.touch()'); assert.equal(out(A).modules.length, was.modules.length + 1);
    A.ev('undo()'); assert.deepEqual(out(A).macro, was.macro, key + ': after undo'); assert.equal(out(A).modules.length, was.modules.length);
    A.ev('redo()'); assert.deepEqual(out(A).macro, was.macro, key + ': after redo'); assert.equal(out(A).modules.length, was.modules.length + 1);
  }
});
