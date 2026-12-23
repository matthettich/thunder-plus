// MACROS M3, second part (docs/plans/MACROS-DESIGN.md section 5, 3.9): macros in the …waves editor, with the shared chains/macro-ui.js. The real editor, the real host object,
// the pads' live engine and the editor's own one together (tests/helpers/macro-editor.js); in Chrome: tests/macros-m3b-browser.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), { wavesRig, hold, wavesEngineOf, padRender, copy, TM } = require('./helpers/macro-editor'), X = require('./helpers/extract');
const mod = (id, type, x, y, params = {}, o = {}) => Object.assign({ id, type, scope: 'mono', pos: [x, y], collapsed: false, params }, o), cab = (a, b) => ({ from: a.split('.'), to: b.split('.'), bend: 0 });
const patch = (modules, cables, o = {}) => Object.assign({ format: 'waves.patch', version: 2, st2: 1, ti2: 1, meta: { name: 'T', created: 5, modified: 5 }, voice: { mode: 'poly', maxVoices: 8, steal: 'oldest', glide: 0 }, transport: { tempo: 120, lpb: 4, ticks: 6, swing: 0 }, host: { envelopes: 'internal' },
  modules: [mod('h', 'hostIn', 0, 0, { transpose: 0 }), ...modules, mod('o', 'out', 1500, 0, { slot: 1, level: 1 })], cables, groups: [], custom: [], view: { x: 0, y: 0, zoom: 1, ui: 2 } }, o);
// notes -> oscillator and noise -> filter (per voice, an LFO on its cutoff) -> VCA with an envelope -> reverb (shared) -> Out
const VOICE = () => patch([mod('v', 'vco', 200, 0, { wave: 0, tune: 0, fine: 0 }), mod('n', 'noise', 200, 300), mod('f', 'vcf', 500, 0), mod('e', 'adsr', 500, 300, { a: .005, d: .2, s: .7, r: .3 }), mod('g', 'vca', 800, 0, { gain: .5 }), mod('r', 'reverb', 1100, 0, { replace: .8, bright: .6, detune: .5, big: 1, mix: .6 }), mod('l', 'lfo', 0, 600)],
  [cab('h.pitch', 'v.pitch'), cab('h.gate', 'e.gate'), cab('v.out', 'f.in'), cab('n.out', 'f.in'), cab('f.out', 'g.in'), cab('e.out', 'g.cv'), cab('g.out', 'r.in'), cab('r.out', 'o.in'), cab('r.outR', 'o.inR'), cab('l.out', 'f.p:cutoff')]);
const flatOk = (d, why) => { const v = TM.verify(d, null); assert.equal(v.ok, true, (why || '') + ': source and flat copy agree'); assert.deepEqual(v.edited, []); };
const ops = L => L.map(m => m.op), strip = d => { const q = copy(d); q.meta.modified = 0; delete q.view; for (const D of (q.macro && q.macro.defs) || []) delete D.view; return q; };

test('a held note goes on bit for bit through Make macro, a second copy, Make unique and Detach: a per-voice filter and a shared reverb in one macro, in the pads\' live engine and in the editor\'s own', () => {
  const r = wavesRig(VOICE(), { own: true }), a = wavesEngineOf(VOICE()), b = wavesEngineOf(VOICE()), same = (n, why) => { assert.deepEqual(hold(r.live, n), hold(a, n), why + ' (live pad)'); assert.deepEqual(hold(r.mine, n), hold(b, n), why + ' (own engine)'); };
  same(80, 'before'); const X1 = r.make(['f', 'g', 'r']); assert.deepEqual(ops(r.edits), ['batch']); assert.deepEqual(ops(r.sent), ['batch']); assert.ok(!r.edits[0].list.some(e => e.op === 'add' || e.op === 'remove'), 'nothing is made anew'); same(80, 'made');
  r.dup(X1); same(40, 'a copy nothing feeds'); r.settle(); assert.equal(r.ev(`MX.unique('${X1}')`), true); r.flush(); assert.deepEqual([ops(r.edits), ops(r.sent)], [[], []]); same(20, 'unique');
  r.settle(); assert.equal(r.ev(`MX.detach('${X1}')`), true); r.flush(); assert.deepEqual([ops(r.edits), ops(r.sent)], [['batch'], ['batch']]); same(80, 'detached');
  r.ev('store.save()'); assert.equal(r.R.reloads, 0, 'the hand-off finds the live nodes playing the same patch: none is loaded anew (a reload would cut the note)'); flatOk(r.kit(), 'kit');
});

test('the kit gets source and flat copy together; the rendered pad (page and render worker), the live pad\'s render and a reload give the samples of the patch before Make macro', () => {
  // `n`: a Noise. A render starts its fixed random sequence anew, and the modules take from it in patch order, so the flat copy has to keep that order
  for (const ids of [['f', 'g', 'r'], ['n', 'f'], ['v', 'n'], ['n'], ['l', 'f', 'r']]) {
    const r = wavesRig(VOICE()), was = r.kit(); r.make(ids); r.tick(1500); const d = r.kit(); assert.equal(d.macro.defs.length, 1); assert.equal(d.format, 'waves.patch'); assert.deepEqual(d.voice, was.voice); assert.deepEqual(d.host, was.host); flatOk(d, ids.join()); assert.equal(d.modules.length, was.modules.length);
    for (const fn of ['wavesPre', 'wavesLiveRender']) { const x = padRender(was, fn), y = padRender(d, fn); assert.ok(x.some(v => Math.abs(v) > .01), 'it sounds'); assert.deepEqual(y, x, fn + ' ' + ids); }
    assert.deepEqual(hold(wavesEngineOf(d), 60), hold(wavesEngineOf(was), 60), 'reload ' + ids);
    const again = wavesRig(d); assert.deepEqual(strip(again.kit()), strip(d), 'opened and handed back: the same patch, in the same order'); again.ev(`setParam(nodes.get('o'), 'level', .5); store.save()`); assert.deepEqual(again.kit().modules.map(m => m.id), d.modules.map(m => m.id), 'and after an edit');
  }
});

test('a knob of a macro is one `params` to each engine, never a batch, and native gets no patch with it; so is a control moved inside, in every copy', () => {
  const r = wavesRig(VOICE(), { own: true }), X1 = r.make(['f', 'g', 'r'], `for (const k of P.knobs) k.on = k.p === 'mix'`), Y = r.dup(X1), k = r.source().macro.defs[0].knobs.find(q => q.to[0].id === 'c2' && q.to[0].p === 'mix').id; r.settle();
  r.ev(`setParam(nodes.get('${X1}'), '${k}', .2); setParam(nodes.get('${X1}'), '${k}', .3)`); r.flush();
  assert.deepEqual(r.edits, [{ op: 'params', list: [[X1 + '/c2', 'mix', .3]] }], 'one message for the frame'); assert.deepEqual(r.native, [[r.edits[0], null]]); assert.deepEqual(r.sent.map(m => [m.op, m.list]), [['params', r.edits[0].list]]);
  r.ev(`MX.open('${X1}')`); r.settle(); r.ev(`setParam(nodes.get('c1'), 'gain', .9); MX.flush()`); r.flush(); const both = [[X1 + '/c1', 'gain', .9], [Y + '/c1', 'gain', .9]];
  assert.deepEqual(r.edits, [{ op: 'params', list: both }]); assert.equal(r.native[0][1], null); assert.deepEqual(r.sent.map(m => [m.op, m.list]), [['params', both]]);
  r.settle(); r.ev(`addModule('drive', 700, 0); MX.flush()`); r.flush(); assert.deepEqual(ops(r.edits), ['batch']); assert.equal(r.edits[0].list.filter(e => e.op === 'add').length, 2, 'one in each copy'); assert.ok(r.native[0][1].modules.length, 'an edit of the shape brings native the patch');
  r.ev('MX.uniqueHere()'); r.settle(); r.ev(`setParam(nodes.get('c1'), 'gain', .1); MX.flush()`); r.flush(); assert.deepEqual(r.edits[0].list, [[X1 + '/c1', 'gain', .1]], 'only this copy now'); r.ev('store.save()'); flatOk(r.kit()); assert.equal(r.R.reloads, 0);
});

test('Notes In and Out stay outside: their cables become jacks; a macro never gets them, and says why', () => {
  const r = wavesRig(VOICE()), X1 = r.make(['h', 'v', 'n', 'f', 'e', 'g', 'r', 'o']), s = r.source(), D = s.macro.defs[0]; assert.deepEqual(s.modules.map(m => m.id), ['h', 'l', 'o']);
  assert.deepEqual(D.ports.in.map(p => p.kind).sort(), ['cv', 'gate']); assert.deepEqual(D.ports.out.map(p => p.id), ['out', 'outR']); assert.ok(s.macro.cables.some(c => c.from[0] === 'h' && c.to[0] === X1));
  r.ev(`MX.open('${X1}'); addItem('hostIn', 0, 0)`); assert.match(r.ev(`document.getElementById('toast').textContent`), /Notes In stays on the patch’s own sheet/); r.ev(`addItem('out', 0, 0)`); assert.match(r.ev(`document.getElementById('toast').textContent`), /Out stays/); assert.ok(!r.source().macro.defs[0].modules.some(m => m.type === 'out' || m.type === 'hostIn'));
  assert.match(r.ev(`MX.back(); MX.plan(['h', 'o']).err`), /Notes In and Out can’t go inside/);
});

test('the poly badge says what runs per voice, as the engine decides it, per copy; no BYP numbers are written', () => {
  const r = wavesRig(VOICE()), X1 = r.make(['f', 'g', 'r']), Y = r.dup(X1), tag = id => JSON.parse(r.ev(`(() => { const e = nodes.get('${id}').el.querySelector('.mpoly'); return JSON.stringify([!e.hidden, e.title || '', nodes.get('${id}').foot.textContent]); })()`));
  assert.deepEqual(tag(X1), [true, 'Runs once for every note you hold: VCF, VCA. Shared by all the notes: Reverb.', '3 modules inside · used in 2 places · 2 per voice']); assert.deepEqual(tag(Y).slice(0, 1), [false], 'the copy no note reaches is shared');
  r.ev(`connect(['v', 'out'], ['${Y}', 'in'], null, true)`); r.flush(); assert.equal(tag(Y)[0], true);
  // the badge's rule against the engine's own answer, also through a Send and a Receive
  const p = VOICE(); p.modules.push(mod('s', 'send', 0, 900, { lab: 1 }), mod('c', 'recv', 300, 900, { lab: 1 }), mod('w', 'onepole', 600, 900), mod('s2', 'send', 0, 1200, { lab: 2 }), mod('c2', 'recv', 300, 1200, { lab: 2 }), mod('w2', 'onepole', 600, 1200)); p.cables.push(cab('v.out', 's.in'), cab('c.out', 'w.in'), cab('l.out', 's2.in'), cab('c2.out', 'w2.in'));
  const q = wavesRig(p), M1 = q.make(['f', 'r', 'w', 'w2', 'l'], 'for (const k of P.knobs) k.on = !!k.lock'); q.ev('store.save()'); const E = wavesEngineOf(q.kit()), on = [...E.graph.mods.values()].filter(m => m.poly && m.id.startsWith(M1 + '/')).map(m => m.id.split('/')[1]);
  assert.deepEqual(on.sort(), ['c0', 'c3']); assert.match(q.ev(`nodes.get('${M1}').el.querySelector('.mpoly').title`), /^Runs once for every note you hold: VCF, .+\. Shared by all the notes: Reverb, LFO, .+\.$/); assert.match(q.ev(`nodes.get('${M1}').foot.textContent`), /2 per voice/);
  const M = require('./helpers/macro-cases').KINDS.waves.make().D.MODULES, say = JSON.parse(q.ev('JSON.stringify(Object.fromEntries(Object.keys(MODULES).filter(t => !MX.isMac(t)).map(t => [t, PER_VOICE.has(t) ? "poly" : MODULES[t].scope])))')); for (const t in say) assert.equal(say[t], M[t].scope, t + ': the editor knows how the engine runs it');
  assert.ok(!JSON.stringify(q.kit()).includes('_bn') && !JSON.stringify(q.kit()).includes('"bn"'));
});

test('undo and redo give back the exact stored patch, on its own and as the app\'s undo puts it back (setDoc)', () => {
  const r = wavesRig(VOICE(), { alone: true }), S = [], save = () => S.push(strip(r.stored())); save(); const X1 = r.make(['f', 'g', 'r']); save(); r.dup(X1); save(); r.ev(`MX.open('${X1}'); store.snapshot(); addModule('drive', 700, 0); store.touch(); MX.flush()`); save(); r.ev(`MX.addKnob('c1', 'gain') || 0; store.snapshot(); setParam(nodes.get('c2'), 'bright', .1); store.touch()`); save();
  r.ev('MX.back()'); r.ev(`MX.detach('${X1}')`); save(); const steps = r.ev('store.undo.length');
  for (let i = 0; i < steps; i++) r.ev('undo()'); assert.deepEqual(strip(r.stored()), S[0]); assert.equal(r.ev('MX.on'), false); for (let i = 0; i < steps; i++) r.ev('redo()'); assert.deepEqual(strip(r.stored()), S[S.length - 1]); flatOk(r.stored());
  assert.deepEqual(JSON.parse(r.P.store['waves.patch'] || 'null') && true, true); r.ev('store.dirty = true; store.save()'); assert.deepEqual(strip(JSON.parse(r.P.store['waves.patch'])), S[S.length - 1], 'what a reload of the page opens');
  const w = wavesRig(VOICE()), was = w.kit(); const Z = w.make(['f', 'g', 'r']); w.ev('store.save()'); const made = w.kit(); assert.ok(w.c.steps.length >= 1); w.ev(`MX.open('${Z}')`); w.P.ctx.__d = copy(was); w.ev('wavesEmbed.setDoc(__d)'); assert.equal(w.ev('MX.on'), false); assert.deepEqual(strip(w.stored()), strip(was)); w.P.ctx.__d = copy(made); w.ev('wavesEmbed.setDoc(__d)'); assert.equal(w.ev('MX.on'), true); assert.deepEqual(strip(w.stored()), strip(made));
});

test('a kit with macros: saved and opened (kitFromJSON), exported and imported by the editor: `macro` and its flat copy stay whole', () => {
  const r = wavesRig(VOICE()), X1 = r.make(['n', 'f', 'g', 'r']); r.dup(X1); r.ev('store.save()'); const d = r.kit();
  const vm = require('vm'), said = [], c = vm.createContext({ ThunderMacro: TM, toast: m => said.push(m), setTimeout: f => { f(); return 0; }, tpLog(w, e) { throw e; } }); c.globalThis = c; vm.runInContext(X.closure('index.html', ['macroLoad'], { stop: ['toast', 'tpLog'] }), c); const back = copy(c.macroLoad(copy(d)));
  assert.deepEqual(back, d, 'as a kit, a project or a preset is opened'); assert.deepEqual(said, []); assert.deepEqual(padRender(back), padRender(d));
  const q = wavesRig(VOICE(), { alone: true }); q.P.ctx.__f = { text: () => Promise.resolve(JSON.stringify(d)) }; return q.ev('store.importFrom(__f)').then(() => { assert.equal(q.ev('MX.on'), true); const s = strip(q.stored()); assert.deepEqual(s, strip(d), 'imported from its file'); q.ev('undo()'); assert.equal(q.ev('MX.on'), false); });
});

test('the setting: one for both editors, off by default, …chains\' own from build 874 counts; off changes nothing', () => {
  const a = wavesRig(VOICE(), { setting: false }); assert.equal(a.ev('settings.macros'), false); a.ev(`store.snapshot(); setParam(nodes.get('r'), 'mix', .3); connect(['l', 'out'], ['r', 'p:bright'], null, true); addModule('drive', 900, 500); removeModule('n'); store.save()`);
  assert.equal(a.ev('MX.on'), false); assert.equal(a.kit().macro, undefined); assert.ok(!a.edits.some(e => e.op === 'batch')); assert.equal(JSON.stringify(a.kit()).includes('_i'), false); assert.equal(a.R.reloads, 0); assert.equal(a.ev(`MX.menu(['r'], 'r', 'mix').length + MX.bgMenu(0, 0, [0, 0]).length`), 0); assert.equal(a.ev(`document.getElementById('mcrumb')`), null);
  a.ev(`wavesEmbed.setPatchSetting('macros', true)`); assert.equal(a.P.store['thunderplus.macros'], '1'); assert.equal(a.ev('wavesEmbed.patchSettings().macros'), true); assert.equal(a.ev(`MX.menu(['r'], 'r', 'mix').length`), 1);
  const UI = require('../chains/macro-ui.js'), keep = globalThis.localStorage, st = { 'thunderplus.chains.settings': '{"macros":true}' }; Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: k => k in st ? st[k] : null, setItem: (k, v) => { st[k] = v; } } });
  try { assert.equal(UI.setting(true), true, 'as build 874 left it'); assert.equal(UI.setting(false), false); UI.setting(true, false); assert.equal(UI.setting(true), false); } finally { Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: keep }); }
});

test('both pages load the same file, and it is precached under that name', () => {
  const v = ed => H.read(ed + '/index.html').match(/<script src="[./a-z]*\/macro-ui\.js\?v=(\d+)"><\/script>/)[1]; assert.equal(v('waves'), v('chains')); assert.ok(H.read('waves/index.html').includes('src="../chains/macro-ui.js')); assert.ok(H.read('sw.js').includes("'./chains/macro-ui.js?v=" + v('waves') + "'"));
});

test('build 877: a MIDI map of a macro\'s knob answers while the macro is open, in the pads\' engine and the editor\'s own', () => {
  const r = wavesRig(VOICE(), { own: true }), X = r.make(['f', 'r']), k = r.source().macro.defs[0].knobs.find(q => q.to[0].p === 'mix').id; r.ev(`learn.map = { 7: { id: '${X}', name: '${k}' } }; MX.open('${X}')`); r.settle();
  r.ev('midi.onCC(7, 0)'); r.flush(); assert.ok(r.edits.length && r.sent.length, 'both engines hear it'); assert.equal(r.ev(`nodes.get('c1').m.params.mix`), 0); const d = r.stored(); flatOk(d); assert.equal(d.modules.find(m => m.id === X + '/c1').params.mix, 0); assert.equal(d.macro.inst[0].k[k], 0);
});
