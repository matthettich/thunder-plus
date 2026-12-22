// UNKNOWN MODULES AND THE PATCH VERSION (build 861; code-quality audit B4, bug F1). A patch that holds a module type this build does not know (made by a newer version) used to lose that
// module and its cables as soon as …chains opened it, and the stripped patch was saved into the song; …waves kept it but drew nothing and dropped its `text`. Now both editors keep it
// exactly as it came and draw an inert box. These tests run the editors' real pages in Node (tests/helpers/editor-page.js), the host's appliers, and both engines; the last one is a real
// browser (opt-in). tests/fixtures/normalize-before-861.json holds what the editors made of known patches before the change (made by make-normalize-before-861.js beside it).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers'), X = require('./helpers/extract'), { editorPage } = require('./helpers/editor-page');
const clone = o => JSON.parse(JSON.stringify(o)), by = (d, id) => d.modules.find(m => m.id === id), touching = (d, id) => d.cables.filter(c => c.from[0] === id || c.to[0] === id);

const T = '<b>future&"x"</b>';   // the type's name is put on the page as text
const UNK = (id = 'u', x = 500) => ({ id, type: T, scope: 'weird', pos: [x, 90], collapsed: true, view: 'strip', label: 'My thing', params: { a: 1, name: 'two', on: true, list: [1, { deep: [null, 'x'] }], nothing: null }, text: 'z'.repeat(900), macro: { v: 3, inner: { modules: [{ id: 'q', type: 'delay' }] } }, extra: [1, 2] });
const M = (id, type, x, params = {}) => ({ id, type, scope: 'mono', pos: [x, 40], collapsed: false, params }), C = (a, p, b, q, more) => ({ from: [a, p], to: [b, q], bend: 0, ...more });
const PATCH = {
  chains: v => ({ format: 'chains.patch', ...(v === undefined ? {} : { version: v }), st2: 1, ti2: 1, meta: { name: 'P', created: 5, modified: 5 }, view: { x: 0, y: 0, zoom: 1, ui: 2 }, groups: [], custom: [], transport: { tempo: 120 },
    modules: [M('i', 'trackIn', 0, { track: 1, pre: 0 }), M('d', 'delay', 200), UNK(), M('l', 'lfo', 0), M('o', 'chainOut', 900, { track: 1, level: 1 })],
    cables: [C('i', 'out', 'd', 'in'), C('d', 'out', 'u', 'in', { gain: .5 }), C('u', 'side', 'o', 'in', { pts: [[600, 10], [610, 20]] }), C('l', 'out', 'u', 'p:cutoff'), C('u', 'side', 'd', 'p:mix', { fb: true }), C('i', 'outR', 'o', 'inR')] }),
  waves: v => ({ format: 'waves.patch', ...(v === undefined ? {} : { version: v }), st2: 1, meta: { name: 'P', created: 5, modified: 5 }, view: { x: 0, y: 0, zoom: 1, ui: 2 }, groups: [], custom: [], transport: { tempo: 120 }, voice: { maxVoices: 8 },
    modules: [M('i', 'hostIn', 0, { transpose: 0 }), M('d', 'vco', 200), UNK(), M('l', 'lfo', 0), M('o', 'out', 900, { slot: 1, level: 1 })],
    cables: [C('i', 'pitch', 'd', 'pitch'), C('d', 'out', 'u', 'in', { gain: .5 }), C('u', 'side', 'o', 'in', { pts: [[600, 10], [610, 20]] }), C('l', 'out', 'u', 'p:cutoff'), C('u', 'side', 'd', 'p:fine', { fb: true })] }) };
const kept = (d, src, why) => { assert.deepEqual(by(d, 'u'), by(src, 'u'), why + ': the module'); assert.deepEqual(touching(d, 'u'), touching(src, 'u'), why + ': its cables'); };

for (const ed of ['chains', 'waves']) {
  test(ed + ': patchMigrate keeps an unknown module and its cables exactly, whatever the version, and running it again changes nothing', () => {
    const E = editorPage(ed);
    for (const v of [undefined, 1, 2, 99]) {
      E.ctx.__d = JSON.stringify(PATCH[ed](v));
      const got = JSON.parse(E.ev('JSON.stringify(patchMigrate(JSON.parse(__d), new Set(Object.keys(MODULES))))')); kept(got, PATCH[ed](v), 'version ' + v);
      assert.equal(got.version, v === 99 ? 99 : 2, 'a newer build’s number is not lowered'); assert.equal(got.modules.length, 5);
      E.ctx.__d = JSON.stringify(got); assert.deepEqual(JSON.parse(E.ev('JSON.stringify(normalize(normalize(JSON.parse(__d))))')), JSON.parse(E.ev('JSON.stringify(normalize(JSON.parse(__d)))')));
      kept(JSON.parse(E.ev('JSON.stringify(normalize(JSON.parse(__d)))')), PATCH[ed](v), 'normalize, version ' + v);
    }
    // an old patch (no flags) with an unknown module: the migrations run on the rest, and move the unknown one only with the spread of the old layout
    const old = PATCH[ed](1); delete old.st2; delete old.ti2; delete old.view; E.ctx.__d = JSON.stringify(old); const got = JSON.parse(E.ev('JSON.stringify(normalize(JSON.parse(__d)))')), want = clone(old); by(want, 'u').pos = [660, 90]; kept(got, want, 'an old patch');
  });

  test(ed + ': a patch with only known modules comes out as it did before build 861, apart from the version', () => {
    const L = JSON.parse(H.read('tests/fixtures/normalize-before-861.json')).filter(q => q.ed === ed), E = editorPage(ed); assert.ok(L.length >= 3);
    for (const q of L) { E.ctx.__d = JSON.stringify(q.in); const got = JSON.parse(E.ev('JSON.stringify(normalize(JSON.parse(__d)))')), want = clone(q.out); assert.equal(got.version, 2); delete got.version; delete want.version; assert.deepEqual(got, want, q.name); }
  });

  test(ed + ': the editor opens, edits and saves such a patch, and undo, redo, setDoc and a backup keep the module', () => {
    const saved = [], src = PATCH[ed](1), E = editorPage(ed, { patch: src });
    kept(E.doc(), src, 'as opened');
    E.ev("store.snapshot(); setParam(nodes.get('d'), Object.keys(MODULES[doc.modules[1].type].params)[0], 1, true); store.save();");
    kept(JSON.parse(E.store[ed + '.patch']), src, 'as saved');
    E.ev('undo()'); kept(E.doc(), src, 'undo'); E.ev('redo()'); kept(E.doc(), src, 'redo'); assert.ok(E.nodeEl('u'));
    // inside the app: the host hands the patch over, gets it back, and its own undo puts it back through setDoc
    const F = editorPage(ed, { embed: { load: () => clone(src), save: d => saved.push(clone(d)), mod() {}, param() {}, reload() {}, tracks: 32 } });
    F.ev('store.snapshot(); store.touch(); store.save();'); kept(saved[saved.length - 1], src, 'the hand-off to the song'); assert.equal(saved[saved.length - 1].version, 2);
    F.ctx.__s = src; F.ev(`${ed}Embed.setDoc(__s)`); kept(F.doc(), src, 'setDoc'); assert.ok(F.nodeEl('u'));
  });

  test(ed + ': the placeholder: the type as text, one line, no controls, one jack per port its cables use, the skin’s own node classes', () => {
    const src = PATCH[ed](2); delete by(src, 'u').collapsed; const E = editorPage(ed, { patch: src }), el = E.nodeEl('u');
    assert.equal(el.querySelector('header .t').textContent, T); assert.equal(el.querySelectorAll('b').filter(b => /future/.test(b.textContent)).length, 0, 'no markup from the name');
    assert.ok(el.matches('.node.fam-unk')); assert.equal(el.querySelector('.status').textContent, 'Not in this version'); assert.equal(el.querySelectorAll('.body input, .body select, .byp, .presel').length, 0);
    const jacks = () => E.nodeEl('u').querySelectorAll('.jack').map(j => [j.dataset.dir, j.dataset.port, j.dataset.kind].join(' ')).sort();
    assert.deepEqual(jacks(), ['in in audio', 'in p:cutoff mod', 'out side audio']); assert.deepEqual(el.querySelectorAll('.pl').map(p => p.textContent), ['In', 'cutoff', 'side']);
    kept(E.doc(), src, 'drawing it writes nothing into it');
    // a cable removed: its jack goes when it was the last one on that port
    E.ev("disconnect(doc.cables.find(c => c.to[1] === 'p:cutoff'))"); assert.deepEqual(jacks(), ['in in audio', 'out side audio']);
    E.ev("disconnect(doc.cables.find(c => c.from[1] === 'side'))"); assert.deepEqual(jacks(), ['in in audio', 'out side mod'], 'another cable still uses the output (a slider’s: its kind is that input’s)');
    // no new cable, from code or from a press on a jack
    const n = E.doc().cables.length; assert.equal(E.ev("connect(['u', 'side'], ['o', 'inR'])"), false); assert.equal(E.ev("connect(['d', 'out'], ['u', 'other'])"), false); assert.equal(E.doc().cables.length, n);
    E.fire(E.nodeEl('u').querySelector('.jack'), 'pointerdown'); assert.equal(E.ev('drag'), null); assert.ok(E.ev("selCable && selCable.to[0] === 'u'")); assert.equal(E.doc().cables.length, n);
    const fed = E.doc().cables.find(c => c.from[0] === 'u').to; E.fire(E.nodeEl(fed[0]).querySelectorAll('.jack').find(j => j.dataset.dir === 'in' && j.dataset.port === fed[1]), 'pointerdown');
    assert.equal(E.ev('drag'), null); assert.equal(E.doc().cables.length, n, 'a cable out of it is not picked up at its other end either');
    // move, fold, menu, tidy, delete
    E.ev("setSel('u', true); nudgeAt = -1e9; tidy(); setView(nodes.get('u'), 'mini'); setView(nodes.get('u'), 'open'); setAllCollapsed(true); setAllCollapsed(false); paintMods([]); paintJacks([['u', 'in', 'in', .5]]); renameModule('u');");
    E.ev("ctxMenu(document.querySelector('.node[data-id=\"u\"]'), 5, 5)"); assert.ok(!E.document.getElementById('ctxmenu').textContent.includes('Rename module')); assert.match(E.document.getElementById('ctxmenu').textContent, /Delete module/);
    E.ev("mhelpShow(nodes.get('u').head, 'x', 'x', true); cabReadText(doc.cables.find(c => c.to[0] === 'u'));"); E.ev("store.snapshot(); removeModule('u')");
    assert.ok(!by(E.doc(), 'u')); assert.equal(touching(E.doc(), 'u').length, 0); E.ev('undo()'); assert.ok(E.nodeEl('u'), 'and undo brings it back');
  });

  test(ed + ': a module with no params, a type named like an object’s own function, and a folded one all draw', () => {
    const src = PATCH[ed](2); src.modules.push({ id: 'n', type: 'constructor', pos: [0, 300] }, { id: 'n2', type: 'zzz' }); src.cables.push(C('l', 'out', 'n', 'p:q'), C('n', '1', 'n2', '2'));
    const E = editorPage(ed, { patch: src }); E.ev('paintMods([]); compactAll(); drawCables();'); for (const id of ['u', 'n', 'n2']) assert.ok(E.nodeEl(id), id);
    assert.deepEqual(by(E.doc(), 'n'), src.modules[5]); assert.deepEqual(by(E.doc(), 'n2'), { id: 'n2', type: 'zzz', pos: [0, 0] }, 'only a place to stand is added'); kept(E.doc(), src, 'the folded one'); assert.ok(E.nodeEl('u').matches('.collapsed'));
  });

  test(ed + ': copy and paste, Alt-drag copy and a custom module clone it as it is, with the cables between the copied modules', () => {
    const src = PATCH[ed](2), E = editorPage(ed, { patch: src }), same = (m, why) => { const a = clone(m), b = UNK(); delete a.id; delete b.id; delete a.pos; delete b.pos; assert.deepEqual(a, b, why); };
    const check = (ids, why) => { const d = E.doc(), u = ids.map(id => by(d, id)).find(m => m.type === T), o = ids.map(id => by(d, id)).find(m => m.type !== T); assert.notEqual(u.id, 'u'); same(u, why);
      const L = d.cables.filter(c => ids.includes(c.from[0]) && ids.includes(c.to[0])).map(c => [c.from[1], c.to[1], c.gain]).sort(); assert.deepEqual(L, touching(src, 'u').filter(c => [c.from[0], c.to[0]].includes('d')).map(c => [c.from[1], c.to[1], c.gain]).sort(), why); assert.ok(o); };
    E.ev("setSel('u', true); setSel('d', true); copySel(true); pasteClip();"); check(E.ev('[...selected]'), 'paste');
    E.ev("clearSel(); setSel('u', true); setSel('d', true);"); check(E.ev("dupForDrag([nodes.get('u'), nodes.get('d')]).map(q => q[0].m.id)"), 'Alt-drag');
    E.ev("captureCustom('grp', ['u', 'd'])"); const g = E.doc().custom[0].graph; same(g.modules.find(m => m.type === T), 'the saved custom module'); check(E.ev("addCustom(doc.custom[0].id, [10, 10])"), 'a custom module placed');
    E.ev('store._restore(JSON.stringify(doc))'); same(E.doc().custom[0].graph.modules.find(m => m.type === T), 'and after a load'); kept(E.doc(), src, 'the original');
  });

  test(ed + ': a patch from a newer version says so once; ours and older ones say nothing', () => {
    const say = v => { const E = editorPage(ed, { patch: PATCH[ed](v) }); E.tick(10); return [E.document.getElementById('toast').textContent, E]; };
    for (const v of [undefined, 1, 2]) assert.doesNotMatch(say(v)[0], /newer version/, 'version ' + v);
    const [t, E] = say(99); assert.equal(t, 'This patch was made by a newer version of the app. Parts this version does not know are kept but do nothing here.');
    E.ev("toast('x'); store.snapshot(); undo();"); E.tick(10); assert.doesNotMatch(E.document.getElementById('toast').textContent, /newer version/, 'not again at an undo'); assert.equal(E.doc().version, 99);
    assert.equal(editorPage(ed).doc().version, 2, 'a new patch');
  });
}

test('a waves file opened in the …chains editor keeps the modules chains does not have, and its Out becomes a Chain Out', () => {
  const E = editorPage('chains'); E.ctx.__d = JSON.stringify(PATCH.waves(1)); const d = JSON.parse(E.ev('JSON.stringify(normalize(JSON.parse(__d)))'));
  assert.deepEqual(d.modules.map(m => m.type), ['hostIn', 'vco', T, 'lfo', 'chainOut']); assert.equal(by(d, 'o').params.track, 1); assert.equal(d.cables.length, 5);
});

/* ---------- the host page ---------- */
test('host: patchOp, wvLiveMod and chnDiff keep an unknown module; the Arrange dock names it', () => {
  const h = X.run('index.html', ['patchCopy', 'patchApply', 'patchOp', 'chnClone', 'chnDiff', 'patchKey']), d = PATCH.chains(2), src = clone(d);
  for (const op of [{ op: 'param', id: 'd', name: 'mix', value: .3 }, { op: 'connect', a: ['d', 'outR'], b: ['o', 'inR'] }, { op: 'disconnect', a: ['i', 'out'], b: ['d', 'in'] }, { op: 'add', id: 'n', type: 'delay', params: {} }, { op: 'remove', id: 'n' }]) h.patchOp(d, op);
  kept(d, src, 'patchOp');
  h.patchOp(d, { op: 'add', id: 'u2', type: 'other', params: { s: 'x' }, pos: [1, 2] }); assert.deepEqual(clone(by(d, 'u2')), { id: 'u2', type: 'other', params: { s: 'x' }, pos: [1, 2] });
  assert.equal(h.chnDiff(src, clone(src)).filter(o => o.op !== 'param').length, 0); assert.equal(h.chnDiff({ ...src, modules: src.modules.filter(m => m.id !== 'u'), cables: src.cables.filter(c => !touching(src, 'u').includes(c)) }, src).filter(o => o.op === 'add' && o.type === T).length, 1);
  assert.equal(h.patchKey(PATCH.chains(1)), h.patchKey(PATCH.chains(2)), 'the editor’s version number is not an edit'); assert.equal(h.patchKey(PATCH.chains(undefined)), h.patchKey(PATCH.chains(2))); assert.notEqual(h.patchKey(d), h.patchKey(src));
  const w = PATCH.waves(2), sent = [], W = X.run('index.html', ['patchCopy', 'patchApply', 'wvLiveDoc', 'wvLiveMod'], { WV: { doc: w }, rt: { pl: { wlDoc() {}, wlEd: m => sent.push(m) } }, ncWavesEdit() {} });
  for (const op of [{ op: 'params', list: [['d', 'fine', 3], ['u', 'a', 2]] }, { op: 'connect', a: ['i', 'gate'], b: ['l', 'reset'] }, { op: 'remove', id: 'l' }]) W.wvLiveMod(op);
  const live = clone(W.WV.live), want = clone(by(w, 'u')); want.params.a = 2; assert.deepEqual(by(live, 'u'), want); assert.equal(touching(live, 'u').length, 3); assert.equal(sent.length, 3);
  const S = { chainPatch: src }, D = X.runClosure('index.html', ['dkcLab', 'chainOrder'], { S, MODFX: {}, TFX: {} }, { stop: ['S', 'MODFX', 'TFX'] });
  assert.equal(D.dkcLab({ type: T }), T); assert.equal(D.dkcLab({ id: 'x' }), 'undefined'); assert.ok(D.chainOrder(0, new Set(src.modules.map(m => m.id))).some(m => m.type === T));
});

/* ---------- the engines ---------- */
for (const ed of ['chains', 'waves']) test(ed + ' engine: a patch with an unknown module plays the rest, and edits that name it do nothing', () => {
  const ctx = H.freezeClock(H.workletScope()); H.load(ctx, ed + '/' + ed + '-worklet.js'); const ch = ed === 'chains', wasm = n => new Uint8Array(fs.readFileSync(path.join(H.ROOT, n)));
  let E; if (ch) { ctx.ChainsDSP.wasmInit({ tfxBytes: wasm('chains/dsp/tfx.wasm') }); E = new ctx.ChainsDSP.ChainsEngine(48000, { focus: 0, quality: 'full', transport: { tempo: 120, lpb: 4, ticks: 6, playing: true } }); }
  else { const P = H.pageScope(); H.freezeClock(P); H.load(P, 'waves/waves-worklet.js'); E = new P.WavesDSP.WavesEngine(48000, { maxVoices: 4, quality: 'full', seed: 7, transport: { tempo: 120 } }); }
  const d = PATCH[ed](2); d.cables.push(ch ? C('i', 'out', 'o', 'in') : C('d', 'out', 'o', 'in'));
  const sig = H.testSignal(128 * 60), play = () => { let e = 0; for (let b = 0; b < 60; b++) { if (ch) { const s = sig.subarray(b * 128, b * 128 + 128); E.setTrackInputs(s, s); } E.process(128); for (const v of [...E.bus(1), ...E.busR(1)]) { assert.ok(Number.isFinite(v)); e += v * v; } } return e; };
  E.loadPatch(d); assert.equal(E.graph.mods.has('u'), false); if (!ch) E.noteOn(60, 1); assert.ok(play() > 0, 'the known part is heard');
  for (const m of [{ op: 'param', id: 'u', name: 'a', value: 1 }, { op: 'params', list: [['u', 'a', 1]] }, { op: 'text', id: 'u', value: 'x' }, { op: 'connect', a: ['d', 'out'], b: ['u', 'in'] }, { op: 'connect', a: ['u', 'side'], b: ['o', 'in'], fb: true }, { op: 'disconnect', a: ['u', 'side'], b: ['o', 'in'] }, { op: 'add', id: 'u3', type: T, params: { q: 'x' }, text: 'y' }, { op: 'remove', id: 'u3' }, { op: 'remove', id: 'u' }]) { E.handleMessage(m); assert.ok(play() > 0, m.op); }
  E.dispose();
});

/* ---------- a real browser (opt-in: TP_BROWSER_TESTS=1) ---------- */
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: each editor opens the patch with no error, draws the box with its cables, moves it by its title bar, copies and deletes it', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : !PW && 'no Playwright here', timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot, takeErrors } = await import('./sweep/ui-lib.mjs'), B = await boot({ width: 1500, height: 900 }), { page } = B;
  try {
    for (const ed of ['chains', 'waves']) {
      const src = PATCH[ed](99); by(src, 'u').collapsed = false; const url = `http://127.0.0.1:${B.port}/${ed}/index.html`; takeErrors(B.errors);
      await page.goto(url); await page.evaluate(([k, d]) => { localStorage.clear(); localStorage.setItem(k, JSON.stringify(d)); }, [ed + '.patch', src]); await page.goto(url);
      const box = page.locator('.node.fam-unk'); await box.waitFor({ timeout: 20000 }); await page.waitForTimeout(600);
      assert.match(await page.locator('#toast').textContent(), /newer version/); assert.equal(await box.locator('.status').textContent(), 'Not in this version'); assert.equal(await box.evaluate(e => getComputedStyle(e).borderRadius), '0px');
      assert.equal(await page.evaluate(() => [...document.querySelectorAll('svg.cables .cln')].filter(p => p.getAttribute('d') && p.parentNode.style.display !== 'none').length), src.cables.length, ed + ': every cable is drawn');
      if (process.env.SHOT) await page.screenshot({ path: `${process.env.SHOT}-${ed}.png` });
      const t = await box.locator('header .t').boundingBox(); await page.mouse.move(t.x + 10, t.y + 8); await page.mouse.down(); await page.mouse.move(t.x + 70, t.y + 68, { steps: 6 }); await page.mouse.up();
      await page.keyboard.press('Control+d'); assert.equal(await box.count(), 2, 'duplicated'); await page.keyboard.press('Delete'); assert.equal(await box.count(), 1); await page.waitForTimeout(1500);
      const got = await page.evaluate(k => JSON.parse(localStorage.getItem(k)), ed + '.patch'), want = clone(src); assert.notDeepEqual(by(got, 'u').pos, by(src, 'u').pos, 'moved'); by(want, 'u').pos = by(got, 'u').pos; kept(got, want, ed + ': saved');
      assert.deepEqual(takeErrors(B.errors), [], ed);
    }
  } finally { await B.close(); }
});
