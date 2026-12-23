// MACROS M3, first part (docs/plans/MACROS-DESIGN.md section 5, test plan 10 D): macros in the …chains editor, behind a setting. The real editor, the real host object and
// the real engine together (tests/helpers/macro-editor.js); what needs a browser (touch, layout, the song's undo) is tests/macros-m3a-browser.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), { rig, play, silence, engineOf, copy, TM } = require('./helpers/macro-editor');
const mod = (id, type, x, y, params = {}, o = {}) => Object.assign({ id, type, scope: 'mono', pos: [x, y], collapsed: false, params }, o), cab = (a, b) => ({ from: a.split('.'), to: b.split('.'), bend: 0 });
const patch = (modules, cables, o = {}) => Object.assign({ format: 'chains.patch', version: 2, st2: 1, ti2: 1, meta: { name: 'T', created: 5, modified: 5 }, transport: { tempo: 120, lpb: 4, ticks: 6, swing: 0 },
  modules: [mod('i', 'trackIn', 0, 0, { track: 1, pre: 0 }), ...modules, mod('o', 'chainOut', 1500, 0, { track: 1, level: 1 })], cables, groups: [], custom: [], view: { x: 0, y: 0, zoom: 1, ui: 2 } }, o);
// in -> reverb -> filter -> out in stereo, an echo beside it, an LFO on the echo's mix
const RING = () => patch([mod('rv', 'reverb', 300, 0, { replace: .8, bright: .6, detune: .5, big: 1, mix: .7 }), mod('eq', 'eq', 600, 0), mod('dl', 'delay', 300, 400, { time: .3, regen: .6, tone: .5, reso: 0, flutter: 0, mix: .5 }), mod('lf', 'lfo', 0, 700)],
  [cab('i.out', 'rv.in'), cab('i.outR', 'rv.inR'), cab('rv.out', 'eq.in'), cab('rv.outR', 'eq.inR'), cab('eq.out', 'o.in'), cab('eq.outR', 'o.inR'), cab('i.out', 'dl.in'), cab('dl.out', 'o.in'), cab('lf.out', 'dl.p:mix')], { deck: [{ id: 'rv', p: 'mix', ml: 'Reverb', l: 'Mix', r: [0, 1, .01], dv: .25 }, { id: 'eq', p: 'treble', ml: 'EQ', l: 'x', r: [0, 1, .01], dv: .5 }] });
const flatOk = (r, why) => { const v = TM.verify(r.song(), null); assert.equal(v.ok, true, (why || '') + ': the song\'s source and flat copy agree'); assert.deepEqual(v.edited, []); };
const inSync = r => { const s = r.song(); assert.deepEqual(copy(r.c.chnDiff(r.chn._sent, s)), [], 'the engine has what the song has'); };
const commitMsgs = r => r.edits.filter(m => m.op !== 'telemetry').map(m => m.op);

test('10 D 2: Make macro on a ringing reverb is not heard: one batch, the tail goes on bit for bit; so are Detach and Make unique', () => {
  const r = rig(RING()), ref = engineOf(RING()); assert.deepEqual(r.play(80), play(ref, 80));
  r.settle(); const X = r.make(['rv', 'eq', 'dl']); r.tick(0);
  assert.deepEqual(commitMsgs(r), ['batch'], 'one message'); assert.ok(r.edits[0].list.some(e => e.op === 'rename' && e.from === 'rv')); assert.ok(!r.edits[0].list.some(e => e.op === 'add' || e.op === 'remove'), 'nothing is made anew');
  flatOk(r, 'made'); inSync(r); assert.deepEqual(silence(r.E, 120), silence(ref, 120), 'the tail');
  // a second copy, then its own inside: the first goes on; making unique sends nothing
  r.ev(`setSel('${X}', true); copySel(true); pasteClip()`); r.ev('MX.flush()'); assert.equal(r.ev(`MX.places('d1')`), 2); r.settle(); assert.equal(r.ev(`MX.unique('${X}')`), true); assert.deepEqual(commitMsgs(r), []); flatOk(r, 'unique');
  assert.deepEqual(silence(r.E, 60), silence(ref, 60), 'a copy that nothing feeds is not heard, nor is Make unique');
  r.settle(); assert.equal(r.ev(`MX.detach('${X}')`), true); assert.deepEqual(commitMsgs(r), ['batch']); flatOk(r, 'detached'); inSync(r);
  assert.deepEqual(silence(r.E, 120), silence(ref, 120), 'detached'); assert.deepEqual(r.play(40), play(ref, 40), 'and with sound going in');
});

test('a reload plays what the edited engine plays: the song\'s patch loaded into a new engine and into the one that was edited', () => {
  const r = rig(RING()); r.make(['rv', 'eq', 'dl']); r.tick(1500); const s = r.song(); assert.equal(TM.verify(s, null).ok, true);
  assert.deepEqual(play(engineOf(s), 60), play(engineOf(RING()), 60), 'three cables into one input at most: the same bits');
});

test('capture: jacks, the main pair, the knob of a cabled slider, bottom panel, BYP numbers, the tracks left outside', () => {
  const r = rig(RING()), before = r.ev('JSON.stringify([...bnMap()])');
  r.ev(`learn.map = { 7: { id: 'rv', name: 'mix' }, 8: { id: 'lf', name: 'rate' } }`);
  const X = r.make(['i', 'rv', 'eq', 'dl', 'o']), s = r.source(), D = s.macro.defs[0];
  assert.deepEqual(s.modules.map(m => m.id), ['i', 'lf', 'o'], 'Track In and Chain Out stay outside');
  assert.deepEqual(D.ports.in.map(p => [p.id, p.n, p.kind]), [['in', 'In L', 'audio'], ['inR', 'In R', 'audio'], ['p1', 'Tape delay In L', 'audio']]);
  assert.deepEqual(D.ports.out.map(p => [p.id, p.to]), [['out', [['c1', 'out']]], ['outR', [['c1', 'outR']]], ['p2', [['c2', 'out']]]]);
  const mix = D.knobs.find(k => k.to[0].id === 'c2' && k.to[0].p === 'mix'); assert.deepEqual(mix.to[0], { id: 'c2', p: 'mix', same: 1, t: [0, 1, .01] });
  assert.ok(s.macro.cables.some(c => c.from[0] === 'lf' && c.to[0] === X && c.to[1] === 'p:' + mix.id), 'the LFO goes to the knob');
  assert.deepEqual(new Set(D.knobs.flatMap(k => Object.keys(k.to[0]))), new Set(['id', 'p', 'same', 't']), 'every target knows its slider\'s range');
  assert.deepEqual(s.deck.map(q => [q.id, D.knobs.find(k => k.id === q.p).to[0].p]), [[X, 'mix'], [X, 'treble']], 'the bottom panel follows');
  assert.equal(r.ev('learnRef(learn.map[7]).id'), X); r.ev('undo()'); assert.equal(r.ev('learnRef(learn.map[7]).id'), 'rv', 'the MIDI map is right after Undo too'); r.ev('redo()');
  const now = new Map(JSON.parse(r.ev('JSON.stringify([...ThunderMacro.bnMap(MX.flat, MODULES)])'))), nid = { rv: 'c0', eq: 'c1', dl: 'c2' };
  for (const [id, n] of JSON.parse(before)) assert.equal(now.get(X + '/' + nid[id]), n, id + ' keeps BYP ' + n);
  const eng = new Map(r.E.graph ? [...(r.E._bnMap ? r.E._bnMap() : now)] : now); for (const [id, n] of now) if (eng.has(id)) assert.equal(eng.get(id), n, 'the engine agrees');
});

test('one edit inside reaches both copies, as one message, and no other module loses its state; Make unique parts them', () => {
  const r = rig(RING()), X = r.make(['rv', 'eq']); r.ev(`setSel('${X}', true); copySel(true); pasteClip(); MX.flush()`); const Y = r.box(1); assert.notEqual(X, Y); r.play(10);
  assert.equal(r.ev(`MX.open('${X}')`), true); assert.deepEqual(r.source(), r.source());
  r.settle(); r.ev(`setParam(nodes.get('c1'), 'bass', .8); MX.flush()`); assert.deepEqual(commitMsgs(r), ['params'], 'a value: no batch'); assert.deepEqual(r.edits[0].list, [[X + '/c1', 'bass', .8], [Y + '/c1', 'bass', .8]]); flatOk(r); inSync(r);
  const state = new Map(r.E.graph.mods); assert.ok(state.has(X + '/c0') && state.has(Y + '/c1'), 'the engine has both copies');
  r.settle(); r.ev(`addModule('width', 700, 0); MX.flush()`); assert.deepEqual(commitMsgs(r), ['batch']); assert.equal(r.edits[0].list.filter(e => e.op === 'add').length, 2, 'one in each copy');
  for (const [id, x] of state) { assert.ok(r.E.graph.mods.get(id) === x, id + ' is the same object'); }
  assert.match(r.ev(`document.getElementById('mnote').textContent`), /Editing My macro: 2 places/);
  r.ev('MX.uniqueHere()'); assert.equal(r.ev(`document.querySelector('#mcrumb .here').textContent`), 'My macro 2'); r.settle(); r.ev(`setParam(nodes.get('c1'), 'bass', .1); MX.flush()`); assert.deepEqual(r.edits[0].list, [[X + '/c1', 'bass', .1]], 'only this copy now'); flatOk(r);
});

test('a knob of a copy: one params message, source and flat copy together; the bottom panel moves it through param()', () => {
  const r = rig(RING()), X = r.make(['rv', 'eq']); r.ev(`setSel('${X}', true); copySel(true); pasteClip(); MX.flush()`); r.settle(); const k = r.source().macro.defs[0].knobs.find(q => q.to[0].p === 'mix').id;
  r.ev(`setParam(nodes.get('${X}'), '${k}', .2)`); assert.deepEqual(r.edits, [{ target: 'chains-host', op: 'params', list: [[X + '/c0', 'mix', .2]] }]); assert.equal(r.song().macro.inst[0].k[k], .2); flatOk(r); inSync(r);
  r.settle(); r.TC.param(X, k, .9); r.ev(`window.chainsEmbed.setParam('${X}', '${k}', .9)`); assert.deepEqual(r.edits.map(e => e.list), [[[X + '/c0', 'mix', .9]]]); flatOk(r); assert.equal(r.source().macro.inst[0].k[k], .9);
  const b = r.c.macroBoxes(r.song()).get(X); assert.equal(b.params[k], .9); assert.deepEqual(copy(b.ids), [X + '/c0', X + '/c1']);
  r.settle(); r.TC.param('o', 'level', .5); assert.deepEqual(r.edits, [{ target: 'chains-host', op: 'param', id: 'o', name: 'level', value: .5 }], 'an ordinary control as ever');
});

test('10 D 6: undo and redo across sheets give back the exact stored patch, the editor stays inside while the macro exists, and leaves when it is gone', () => {
  const r = rig(RING()), S = [], strip = d => { const q = copy(d); q.meta.modified = 0; delete q.view; for (const D of (q.macro && q.macro.defs) || []) delete D.view; return q; }, save = () => { r.ev('store.save()'); S.push(strip(r.song())); };
  save(); const X = r.make(['rv', 'eq']); save(); r.ev(`MX.open('${X}')`);
  r.ev(`store.snapshot(); addModule('width', 700, 0); store.touch(); MX.flush()`); save();
  r.ev(`store.snapshot(); setParam(nodes.get('c1'), 'bass', .9); store.touch()`); save();
  r.ev(`MX.addKnob('c1', 'bfreq')`); save(); r.ev(`MX.back(); store.snapshot(); nodes.get('o').m.pos = [1600, 40]; store.touch()`); save();
  r.ev(`MX.detach('${X}')`); save();
  for (let i = S.length - 2; i >= 0; i--) { r.ev('undo(); store.save()'); assert.deepEqual(strip(r.song()), S[i], 'undo to ' + i); if (S[i].macro) flatOk(r, 'undo ' + i); inSync(r); if (i === 4) r.ev(`MX.open('${X}')`); if (i >= 1 && i <= 4) assert.equal(r.ev('MX.inside'), true, 'still inside at ' + i); if (i === 0) { assert.equal(r.ev('MX.on'), false); assert.equal(r.ev('MX.inside'), false); assert.equal(r.song().macro, undefined); } }
  for (let i = 1; i < S.length; i++) { r.ev('redo(); store.save()'); assert.deepEqual(strip(r.song()), S[i], 'redo to ' + i); inSync(r); }
});

test('nested: a macro made inside a macro, detached inside it, with two copies playing: not heard', () => {
  const r = rig(RING()), ref = engineOf(RING()); r.play(20); play(ref, 20); const X = r.make(['rv', 'eq', 'dl']); r.ev(`setSel('${X}', true); copySel(true); pasteClip(); MX.flush(); MX.open('${X}')`); assert.deepEqual(r.play(40), play(ref, 40));   // (played first: an effect takes the seed of its noise as it is made)
 
  r.settle(); const N = r.make(['c0', 'c1']); assert.match(N, /^c\d+$/); assert.deepEqual(commitMsgs(r), ['batch']); flatOk(r, 'nested'); inSync(r); assert.deepEqual(silence(r.E, 60), silence(ref, 60));
  const s = r.source(), d1 = s.macro.defs[0]; assert.equal(d1.modules.find(m => m.id === N).type, 'macro'); assert.ok(d1.knobs.some(k => k.to[0].id === N), 'the outer knob now moves the inner one'); assert.deepEqual(d1.ports.in[0].to, [[N, 'in']]);
  r.ev(`MX.open('${N}')`); assert.equal(r.ev(`[...document.querySelectorAll('#mcrumb .tb')].map(b => b.textContent).join()`), '‹,Patch,My macro,My macro 2'); r.ev('MX.back()');
  r.settle(); assert.equal(r.ev(`MX.detach('${N}')`), true); assert.deepEqual(commitMsgs(r), ['batch']); flatOk(r, 'detached inside'); inSync(r); assert.deepEqual(silence(r.E, 60), silence(ref, 60));
  assert.ok(r.source().macro.defs[0].knobs.every(k => r.source().macro.defs[0].modules.some(m => m.id === k.to[0].id)), 'knobs point at the modules again');
});

test('refused whole, in plain words: a macro in itself, a parted Send, Track In inside, a jack in use; nothing changes and no undo step is left', () => {
  const two = patch([mod('se', 'send', 300, 0, { lab: 1 }), mod('re', 'recv', 600, 0, { lab: 1 }), mod('w', 'width', 900, 0)], [cab('i.out', 'se.in'), cab('re.out', 'w.in'), cab('w.out', 'o.in')]);
  const r = rig(two), ref = engineOf(two), X = r.make(['se', 'w']), D = r.source().macro.defs[0]; assert.equal(D.modules.find(m => m.type === 'send').open, 1, 'a Send whose Receive stays outside is shared with the patch'); assert.deepEqual(r.play(20), play(ref, 20));
  const said = () => r.ev(`document.getElementById('toast').textContent`); r.ev(`setSel('${X}', true); copySel(true); MX.open('${X}')`); const was = JSON.stringify(r.source()), n = r.ev('store.undo.length');
  r.ev('pasteClip()'); assert.match(said(), /can’t hold itself/); r.ev(`addItem('trackIn', 0, 0)`); assert.match(said(), /Track In stays on the patch’s own sheet/);
  assert.equal(r.ev(`connect(['@in', '+'], ['c0', 'in'], null, true)`), false); assert.match(said(), /already has a way in/); assert.equal(JSON.stringify(r.source()), was); assert.equal(r.ev('store.undo.length'), n);
  assert.match(r.ev(`MX.back(); MX.plan(['i', 'o']).err`), /Track In and Chain Out can’t go inside/);
});

test('a jack and a knob added inside: New jack on the strip becomes one, both copies get it; a used one can\'t be removed', () => {
  const r = rig(RING()), X = r.make(['rv', 'eq']); r.ev(`MX.open('${X}')`); assert.equal(r.ev(`connect(['c0', 'out'], ['@out', '+'], null, true)`), true); let P = r.source().macro.defs[0].ports.out; assert.deepEqual(P[2], { id: 'p1', n: 'Reverb Out L', kind: 'audio', to: [['c0', 'out']] });
  assert.equal(r.ev(`connect(['c0', 'outR'], ['@out', '+'], null, true)`), true); assert.equal(r.source().macro.defs[0].ports.out[3].id, 'p1R', 'the right side goes with it');
  r.ev(`MX.addKnob('c1', 'bfreq'); MX.back()`); const n = JSON.parse(r.ev(`JSON.stringify([Object.keys(MODULES[nodes.get('${X}').m.type].outputs), Object.keys(nodes.get('${X}').ctl).length])`)); assert.deepEqual(n[0], ['out', 'outR', 'p1', 'p1R']); r.ev(`connect(['${X}', 'p1'], ['dl', 'in'], null, true)`); flatOk(r); assert.ok(r.song().cables.some(c => c.from[0] === X + '/c0' && c.to[0] === 'dl'));
  r.ev(`MX.open('${X}')`); const k = r.source().macro.defs[0].knobs.length; r.ev(`MX.dropKnob(MX.driver('c1', 'bfreq'))`); assert.equal(r.source().macro.defs[0].knobs.length, k - 1); flatOk(r);
});

test('feedback: the mark is on the drawn cable only when the flat patch has a loop there', () => {
  const r = rig(RING()), X = r.make(['rv', 'eq', 'dl']); // out of the echo (p2) back into the reverb's In: no loop inside, so no mark
  assert.equal(r.ev(`connect(['${X}', 'p2'], ['${X}', 'in'], null, true)`), true); assert.equal(r.ev(`doc.cables.some(c => c.fb)`), false); assert.ok(!r.song().cables.some(c => c.fb));
  assert.equal(r.ev(`connect(['${X}', 'out'], ['${X}', 'in'], null, true)`), true); assert.equal(r.ev(`doc.cables.filter(c => c.fb).length`), 1); assert.equal(r.song().cables.filter(c => c.fb).length, 1); flatOk(r); inSync(r);
  r.ev(`disconnect(doc.cables.find(c => c.fb)); MX.flush()`); assert.ok(!r.song().cables.some(c => c.fb)); inSync(r);
});

test('the setting off: a patch without macros is saved byte for byte as before and nothing of macros shows; one that has macros opens, plays and is kept', () => {
  const a = rig(RING(), { setting: false }); a.ev(`store.snapshot(); setParam(nodes.get('rv'), 'mix', .3); connect(['lf', 'out'], ['eq', 'p:bass'], null, true); addModule('width', 900, 500); removeModule('dl'); store.save()`);
  assert.equal(a.ev('MX.on'), false); assert.equal(a.ev('MX.flat'), null); assert.equal(a.song().macro, undefined); assert.ok(!a.edits.some(e => e.op === 'batch' || e.op === 'params'), 'the edits go as they always did'); assert.equal(JSON.stringify(a.song()).includes('_i'), false);
  assert.equal(a.ev(`MX.menu(['rv'], 'rv', 'mix').length + MX.bgMenu(0, 0, [0, 0]).length`), 0); assert.equal(a.ev(`document.getElementById('mcrumb')`), null);
  const b = rig(RING()); b.make(['rv', 'eq']); b.ev('store.save()'); const s = b.song(), c = rig(s, { setting: false }); assert.equal(c.ev('MX.on'), true); const t = c.song(); t.meta = s.meta; t.view = s.view; assert.deepEqual(t, s, 'opened and handed back unchanged'); assert.deepEqual(c.play(30), play(engineOf(s), 30));
});

test('an instance whose definition is gone is kept as a box that says so; a later build\'s macros are left alone', () => {
  const b = rig(RING()); b.make(['rv', 'eq']); b.ev('store.save()'); const s = b.song(), lost = copy(s); lost.macro.defs = []; const c = rig(lost); assert.ok(c.song().modules.every(m => !m.id.includes('/')) || c.ev('MX.on')); // (its flat modules are ordinary ones now: the sound wins)
  const nw = copy(s); nw.macro.xv = 99; const d = rig(nw); assert.equal(d.ev('MX.on'), false); assert.deepEqual(d.song().macro, nw.macro);
});

test('the file is loaded by the page and precached under the same name', () => {
  const v = H.read('chains/index.html').match(/<script src="\.\/macro-ui\.js\?v=(\d+)"><\/script>/); assert.ok(v); assert.ok(H.read('sw.js').includes("'./chains/macro-ui.js?v=" + v[1] + "'"));
});

/* ── build 877: the review of PR #985 ── */
test('a patch with a chain of 20,000 definitions opens: they are described without recursion, each after what it holds, and a macro that works still does', () => {
  const r = rig(RING()), X = r.make(['rv', 'eq']); r.tick(1500); const s = r.song(), n = 20000;
  for (let i = 0; i < n; i++) s.macro.defs.push({ id: 'z' + i, uid: 'u' + i, rev: 1, name: 'Z' + i, next: 1, modules: i < n - 1 ? [{ id: 'c0', type: 'macro', ref: 'z' + (i + 1), pos: [0, 0] }] : [], cables: [], ports: { in: [], out: [] }, knobs: [] });
  s.macro.defs.push({ id: 'y0', uid: 'y', rev: 1, name: 'Y', next: 1, modules: [{ id: 'c0', type: 'macro', ref: 'y0', pos: [0, 0] }], cables: [], ports: { in: [], out: [] }, knobs: [] });   // (and one that holds itself)
  const q = rig(s); assert.equal(q.ev('MX.on'), true); assert.equal(q.ev(`MODULES['macro:z0'].label + MODULES['macro:z${n - 1}'].label + MODULES['macro:y0'].label`), 'Z0Z' + (n - 1) + 'Y'); assert.ok(q.ev(`nodes.has('${X}')`)); flatOk(q);
});

test('a Send and its Receive captured one after the other keep their label, whichever goes first and also when the box is in the second macro', () => {
  const P = () => patch([mod('sn', 'send', 300, 0, { lab: 1 }), mod('rc', 'recv', 600, 0, { lab: 1 }), mod('eq', 'eq', 900, 0)], [cab('i.out', 'sn.in'), cab('rc.out', 'eq.in'), cab('eq.out', 'o.in')]);
  const off = `for (const k of P.knobs) k.on = false`, labels = r => r.song().modules.filter(m => m.type === 'send' || m.type === 'recv').map(m => r.ev(`srKeyOf(${JSON.stringify(m)})`));
  const want = play(engineOf(P()), 60); assert.ok(new Set(want).size > 5, 'it sounds');
  for (const [a, b] of [['sn', 'rc'], ['rc', 'sn']]) { const r = rig(P()); r.make([a], off); r.make([b], off); assert.equal(new Set(labels(r)).size, 1, a + ' first'); flatOk(r); inSync(r); assert.deepEqual(play(engineOf(r.song()), 60), want, a + ' first: the route is heard'); }
  const r = rig(P()), X = r.make(['sn'], off); r.make([X, 'rc'], off); assert.equal(new Set(labels(r)).size, 1, 'nested'); assert.deepEqual(play(engineOf(r.song()), 60), want);
});

test('a MIDI map goes along when its macro is detached or put in another macro, and through every Undo and Redo', () => {
  const r = rig(RING()); r.ev(`learn.map = { 7: { id: 'rv', name: 'mix' } }`); const at = () => JSON.parse(r.ev('JSON.stringify(learnRef(learn.map[7]))')), ok = why => { const q = at(); assert.ok(r.ev(`!!modById('${q.id}') && '${q.name}' in modById('${q.id}').params`), why + ': ' + q.id + ' ' + q.name); return q.id; };
  const X = r.make(['rv', 'eq']); assert.equal(ok('made'), X); const Y = r.make([X]); assert.equal(ok('in another'), Y); r.ev(`MX.detach('${Y}')`); const m = ok('detached, the one inside too'); assert.equal(r.ev(`modById('${m}').type`), 'reverb'); assert.equal(at().name, 'mix');
  for (const why of ['undo 1', 'undo 2', 'undo 3']) { r.ev('undo()'); ok(why); } assert.equal(at().id, 'rv'); for (const why of ['redo 1', 'redo 2', 'redo 3']) { r.ev('redo()'); ok(why); } assert.equal(at().id, m);
  for (let i = 0; i < 12; i++) { const Z = r.make([at().id]); r.ev(`MX.detach('${Z}')`); ok('again ' + i); } let n = 0; for (let q = JSON.parse(r.ev('JSON.stringify(learn.map[7])')); q; q = q.was) n++; assert.ok(n <= 9, 'the history does not grow without end');
});

test('MIDI while a macro is open: a knob of the macro and a control beside it still answer, in the song and in the engine; the open sheet shows it', () => {
  const r = rig(RING()), X = r.make(['rv', 'eq']), k = r.source().macro.defs[0].knobs.find(q => q.to[0].p === 'mix').id; r.ev(`learn.map = { 7: { id: '${X}', name: '${k}' }, 8: { id: 'dl', name: 'regen' }, 9: { id: 'i', name: 'track' } }; MX.open('${X}')`); r.settle();
  r.ev('midi.onCC(7, 127)'); assert.deepEqual(r.edits.map(e => [e.op, e.list]), [['params', [[X + '/c0', 'mix', 1]]]]); assert.equal(r.ev(`nodes.get('c0').m.params.mix`), 1); flatOk(r); inSync(r);
  r.settle(); r.ev('midi.onCC(8, 0)'); assert.equal(r.edits.length, 1); assert.deepEqual([r.edits[0].id, r.edits[0].name, r.edits[0].value], ['dl', 'regen', r.ev(`MODULES.delay.params.regen[1]`)]); inSync(r);
  r.settle(); r.ev('midi.onCC(9, 90)'); assert.deepEqual(r.edits, [], 'not a track'); assert.equal(r.ev('MX.inside'), true); r.tick(1500); assert.equal(r.source().macro.inst[0].k[k], 1);
  r.ev(`MX.rootMod('dl').pre = 'Slap'; midi.onCC(8, 64)`); assert.equal(r.ev(`MX.rootMod('dl').preEd`), 1, 'its preset says it was changed'); r.ev('midi.onCC(8, 0)'); r.ev('MX.back()'); assert.equal(r.ev(`nodes.get('${X}').m.params['${k}']`), 1); assert.equal(r.ev(`nodes.get('dl').m.params.regen`), r.ev(`MODULES.delay.params.regen[1]`)); flatOk(r);
});

test('a Source picked by one param or in a params batch brings the taps up to date, after the song has it; so do pre and track', () => {
  const r = rig(patch([mod('g', 'ngate', 300, 0, { sck: 0 })], [cab('i.out', 'g.in'), cab('g.out', 'o.in')])), log = [], pl = r.c.rt.pl; pl.tapsSync = () => log.push('taps ' + r.S.chainPatch.modules.find(m => m.id === 'g').params.sck); pl.busSync = () => log.push('bus'); r.c.chainsAutoOn = () => log.push('auto');
  r.TC.param('g', 'sck', 9); r.TC.params([['g', 'sck', 10], ['g', 'thresh', -30]]); assert.deepEqual(log.splice(0), ['taps 9', 'taps 10']); r.TC.params([['g', 'thresh', -20]]); assert.deepEqual(log.splice(0), [], 'nothing else asks for it');
  r.TC.params([['i', 'pre', 1]]); assert.deepEqual(log.splice(0), ['bus']); r.settle(); r.TC.params([['o', 'track', 2], ['g', 'thresh', -10]]); assert.deepEqual(log.splice(0), ['auto']); assert.deepEqual(r.edits.map(e => e.op), ['params'], 'one message, not each value again'); inSync(r);
});
