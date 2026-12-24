// SEGMENT OR STRAIGHTEN SELECTED CABLES (24 Dec 2026, design step 8): pick several cables (Shift-, Ctrl- or ⌘-click, a tap with Select on, a long press), then
// Segment, Make straight or Remove them as one undo step; a module menu does the same for all the cables on the picked modules; a fully square cable squares up again
// when a module moves, a hand-bent one is left alone. Runs the real editor script (tests/helpers/editor-page.js) with jack places given by the module's position
// (the stand-in DOM has no layout). No new saved field: a segmented cable is c.pts, as before.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers'), { editorPage } = require('./helpers/editor-page');
const PATCH = ed => ({ modules: [
  { id:'n', type:ed === 'waves' ? 'vco' : 'osc', pos:[0, 0], params:{} }, { id:'f', type:'vcf', pos:[400, 100], params:{} }, { id:'a', type:'vca', pos:[800, 300], params:{} }],
  cables: [], groups: [], view: { x:0, y:0, zoom:1 }, meta: { name:'t' } });
const plain = v => JSON.parse(JSON.stringify(v));
function open(ed){
  const E = editorPage(ed, { patch: PATCH(ed) });
  // a jack: an output on the module's right edge, an input on its left, 40 px down (the second input of a module 30 px lower)
  E.ev(`jackPos = (id, dir, port) => { const n = nodes.get(id); if (!n) return null; const k = Object.keys(MODULES[n.m.type][dir === 'in' ? 'inputs' : 'outputs']).indexOf(port); return { x: n.m.pos[0] + (dir === 'out' ? 200 : 0), y: n.m.pos[1] + 40 + 30 * Math.max(0, k) }; }`);
  const names = t => E.ev(`[Object.keys(MODULES['${t}'].inputs), Object.keys(MODULES['${t}'].outputs)]`);
  const vcf = names('vcf'), vca = names('vca'), out = names(ed === 'waves' ? 'vco' : 'osc')[1][0];
  E.ev(`connect(['n', '${out}'], ['f', '${vcf[0][0]}']); connect(['f', '${vcf[1][0]}'], ['a', '${vca[0][0]}']); store.undo.length = 0; drawCables();`);
  assert.equal(E.ev('doc.cables.length'), 2);
  const hit = i => E.ev(`cableEls.get(doc.cables[${i}]).hit`);
  const cab = i => plain(E.ev(`doc.cables[${i}]`));
  const press = (i, extra) => E.fire(hit(i), 'pointerdown', extra || {});
  const picked = () => plain(E.ev('[...selCables].map(c => doc.cables.indexOf(c))'));
  const ctx = () => E.ev('ctx');
  const items = () => ctx().children.map(b => ({ text: b.textContent, dis: !!b.disabled, head: b.className === 'ctxhead', el: b }));
  const menu = (el, o) => { E.ctx.__t = el; E.ev(`ctxMenu(__t, 10, 10, ${JSON.stringify(o || {})})`); return items(); };
  const pick = (list, text) => { const it = list.find(q => q.text === text); assert.ok(it, 'menu item ' + text + ' in ' + list.map(q => q.text)); E.fire(it.el, 'click'); };
  const key = (k, extra) => E.fire(E.document.body, 'keydown', Object.assign({ key: k }, extra || {}));
  return { E, hit, cab, press, picked, menu, pick, key, undos: () => E.ev('store.undo.length'), ends: i => plain(E.ev(`cableEndPts(doc.cables[${i}])`)) };
}
const square = (ends, pts) => { const all = [ends[0], ...(pts || []), ends[1]]; return all.slice(1).every((q, i) => Math.abs(q[0] - all[i][0]) < 1.5 || Math.abs(q[1] - all[i][1]) < 1.5); };

for (const ed of ['chains', 'waves']){
  test(ed + ': a plain click picks one; Shift-, Ctrl- and ⌘-click add and take out; Escape and a background click clear; no bend, box or pan', () => {
    const T = open(ed), { E } = T;
    T.press(0); assert.deepEqual(T.picked(), [0]);
    for (const mod of ['shiftKey', 'ctrlKey', 'metaKey']){
      T.press(1, { [mod]: true }); assert.deepEqual(T.picked(), [0, 1], mod + ' adds');
      T.press(1, { [mod]: true }); assert.deepEqual(T.picked(), [0], mod + ' takes out');
    }
    assert.equal(T.undos(), 0, 'no bend was made'); assert.equal(E.ev('!!drag'), false); assert.equal(E.ev('ws.classList.contains("panning")'), false); assert.equal(E.ev('document.getElementById("lasso").hidden'), true);
    T.press(1, { shiftKey: true }); T.press(1); assert.deepEqual(T.picked(), [1], 'a plain click: that one alone');
    T.press(0, { shiftKey: true }); T.key('Escape'); assert.deepEqual(T.picked(), []); assert.equal(E.ev('selCable'), null);
    T.press(0); T.press(1, { shiftKey: true }); E.fire(E.ev('ws'), 'pointerdown'); assert.deepEqual(T.picked(), [], 'background click');
    T.press(0); E.fire(T.hit(0), 'dblclick', { shiftKey: true }); assert.equal(E.ev('doc.cables.length'), 2, 'a quick second Shift-click does not remove it');
  });
  test(ed + ': cables and modules are never picked together; a removed cable leaves the selection', () => {
    const T = open(ed), { E } = T;
    T.press(0); E.ev("setSel('n', true)"); assert.deepEqual(T.picked(), []);
    T.press(1, { shiftKey: true }); assert.equal(E.ev('selected.size'), 0);
    T.press(0, { shiftKey: true }); E.ev('store.snapshot(); disconnect(doc.cables[0])'); assert.deepEqual(T.picked(), [0], 'the other one stays picked');
    E.ev('store.back()'); assert.deepEqual(T.picked(), [], 'an undo builds the cables again: nothing stale stays picked');
    T.press(0); E.ev('drawCables(); syncCableEls()'); assert.deepEqual(T.picked(), [0], 'a redraw keeps it');
  });
  test(ed + ': touch: a tap picks one, Select on taps add and take out, a long press adds, a pan leaves the picks', () => {
    const T = open(ed), { E } = T;
    const tap = i => { T.press(i, { pointerType: 'touch' }); E.fire(T.hit(i), 'pointerup', { pointerType: 'touch' }); };
    T.press(0, { pointerType: 'touch' }); assert.deepEqual(T.picked(), [], 'a finger going down picks nothing yet'); E.fire(T.hit(0), 'pointerup', { pointerType: 'touch' }); assert.deepEqual(T.picked(), [0]);
    E.tick(1000); E.ev('setSelMode(true, true)');
    tap(1); assert.deepEqual(T.picked(), [0, 1]); tap(1); assert.deepEqual(T.picked(), [0]); assert.equal(E.ev('doc.cables.length'), 2, 'two quick taps with Select on do not remove it'); tap(1);
    E.ev('setSelMode(false, true)'); E.tick(1000); tap(0); assert.deepEqual(T.picked(), [0], 'Select off: a tap picks that one alone');
    let m = T.menu(T.hit(1), { touch: true }); assert.deepEqual(T.picked(), [0, 1], 'a long press adds');
    assert.deepEqual(m.map(q => q.text), ['2 cables selected', 'Add a bend here', 'Segment 2 cables', 'Make straight', 'Remove 2 cables']);
  });
  test(ed + ': right-click: menu texts with counts, dimming, and an unselected cable is acted on alone', () => {
    const T = open(ed);
    let m = T.menu(T.hit(0));
    assert.deepEqual(m.map(q => [q.text, q.dis]), [['Segment cable', false], ['Make straight', true], ['Remove cable', false]]);
    T.press(0); T.press(1, { shiftKey: true });
    m = T.menu(T.hit(1));
    assert.deepEqual(m.map(q => q.text), ['2 cables selected', 'Segment 2 cables', 'Make straight', 'Remove 2 cables']); assert.ok(m[0].head);
    T.press(1, { shiftKey: true });
    m = T.menu(T.hit(1)); assert.equal(m[0].text, 'Segment cable', 'not one of the picked: it alone'); T.pick(m, 'Segment cable');
    assert.ok(!T.cab(0).pts); assert.ok(square(T.ends(1), T.cab(1).pts)); assert.deepEqual(T.picked(), [0], 'and the picks are as they were');
    m = T.menu(T.hit(1)); assert.deepEqual(m.map(q => q.dis), [true, false, false], 'already square: Segment is dimmed');
  });
  test(ed + ': Segment, Make straight and Remove of a group are one undo step each; Delete removes all the picked ones', () => {
    const T = open(ed), { E } = T;
    T.press(0); T.press(1, { shiftKey: true });
    T.pick(T.menu(T.hit(0)), 'Segment 2 cables');
    assert.equal(T.undos(), 1); for (const i of [0, 1]) assert.ok(square(T.ends(i), T.cab(i).pts) && T.cab(i).pts.length);
    assert.deepEqual(Object.keys(T.cab(0)).sort(), ['bend', 'from', 'pts', 'to'], 'nothing new is saved');
    T.pick(T.menu(T.hit(0)), 'Make straight'); assert.equal(T.undos(), 2); assert.ok(!T.cab(0).pts && !T.cab(1).pts);
    E.ev('store.back()'); assert.ok(T.cab(0).pts && T.cab(1).pts, 'one undo brings both routes back');
    T.press(0); T.press(1, { shiftKey: true }); T.key('Delete'); assert.equal(E.ev('doc.cables.length'), 0); assert.deepEqual(T.picked(), []);
    E.ev('store.back()'); assert.equal(E.ev('doc.cables.length'), 2, 'one undo brings both back');
    T.press(0); T.press(1, { shiftKey: true }); T.pick(T.menu(T.hit(0)), 'Remove 2 cables'); assert.equal(E.ev('doc.cables.length'), 0);
  });
  test(ed + ': the module menu segments and straightens the cables on the picked modules', () => {
    const T = open(ed), { E } = T;
    E.ev("for (const k of nodes.keys()) setSel(k, true)");
    let m = T.menu(E.ev('ws'));
    const own = () => m.filter(q => /their cables/.test(q.text)).map(q => [q.text, q.dis]);
    assert.deepEqual(own(), [['Segment their cables', false], ['Make their cables straight', true]]);
    T.pick(m, 'Segment their cables'); assert.equal(T.undos(), 1); assert.ok(T.cab(0).pts && T.cab(1).pts);
    m = T.menu(E.ev('ws')); assert.deepEqual(own(), [['Segment their cables', true], ['Make their cables straight', false]]);
    T.pick(m, 'Make their cables straight'); assert.equal(T.undos(), 2); assert.ok(!T.cab(0).pts && !T.cab(1).pts);
    E.ev("clearSel(); setSel('n', true)"); T.pick(T.menu(E.ev('ws')), 'Segment their cables'); assert.ok(T.cab(0).pts && !T.cab(1).pts, 'only the cables on that module');
  });
  test(ed + ': a square cable squares up again after a move; a hand-bent one is left byte for byte; undo restores both', () => {
    const T = open(ed), { E } = T;
    T.pick(T.menu(T.hit(0)), 'Segment cable');
    E.ev('doc.cables[1].pts = [[650.5, 190], [700, 260.25]]; drawCables()');
    const before = [T.cab(0).pts, JSON.stringify(T.cab(1).pts)], pos = () => plain(E.ev("nodes.get('f').m.pos"));
    E.ev("setSel('f', true); nudgeAt = -1e9; store.undo.length = 0");
    const p0 = pos(); T.key('ArrowDown'); T.key('ArrowDown'); T.key('ArrowRight');
    assert.deepEqual(pos(), [p0[0] + 10, p0[1] + 20]);
    assert.ok(square(T.ends(0), T.cab(0).pts), JSON.stringify(T.cab(0).pts)); assert.equal(T.cab(0).pts.length, 2, 'the route keeps its two bends');
    assert.equal(JSON.stringify(T.cab(1).pts), before[1]);
    assert.equal(T.undos(), 1, 'one step for the run of key presses');
    E.ev('store.back()'); assert.deepEqual(pos(), p0); assert.deepEqual(T.cab(0).pts, before[0]);
  });
  test(ed + ': a group move carries a square cable between two moved modules; align squares up too', () => {
    const T = open(ed), { E } = T;
    T.pick(T.menu(T.hit(0)), 'Segment cable');
    const was = T.cab(0).pts;
    E.ev("setSel('n', true); setSel('f', true); nudgeAt = -1e9"); T.key('ArrowRight', { shiftKey: true }); T.key('ArrowDown');
    assert.deepEqual(T.cab(0).pts, was.map(p => [p[0] + 1, p[1] + 10]));
    E.ev('store.undo.length = 0; alignSel("top")'); assert.ok(square(T.ends(0), T.cab(0).pts)); assert.equal(T.undos(), 1);
    for (const fn of [/const sq = squareWatch\(nodes\.keys\(\)\);/, /sq = squareWatch\(start\.map\(q => q\[0\]\.m\.id\)\);/, /if \(moved\)\{ reSquare\(sq\); store\.touch\(\); \}/, /sq = squareWatch\(members\.map\(n => n\.m\.id\)\);/])
      assert.match(H.read(ed + '/index.html'), fn, 'tidy, the title-bar drag and the group box use it too');
  });
  test(ed + ': the title-bar drag squares up on the drop, not before', () => {
    const T = open(ed), { E } = T;
    T.pick(T.menu(T.hit(0)), 'Segment cable');
    const was = T.cab(0).pts, head = E.nodeEl('f').querySelector('header'), p0 = plain(E.ev("nodes.get('f').m.pos"));
    E.ev('store.undo.length = 0; snapOn = false');
    E.fire(head, 'pointerdown', { clientX: 100, clientY: 100 }); E.fire(head, 'pointermove', { clientX: 130, clientY: 160 });
    assert.deepEqual(T.cab(0).pts, was);
    E.fire(head, 'pointerup', { clientX: 130, clientY: 160 });
    assert.deepEqual(plain(E.ev("nodes.get('f').m.pos")), [p0[0] + 30, p0[1] + 60]);

    assert.ok(square(T.ends(0), T.cab(0).pts)); assert.notDeepEqual(T.cab(0).pts, was); assert.equal(T.undos(), 1);
    E.ev('store.back()'); assert.deepEqual(T.cab(0).pts, was);
  });
  test(ed + ': isSquare and reSquarePts', () => {
    const { E } = open(ed);
    const is = (e, p) => E.ev(`isSquare(${JSON.stringify(e)}, ${JSON.stringify(p)})`), re = (a, b, p) => plain(E.ev(`reSquarePts(${JSON.stringify(a)}, ${JSON.stringify(b)}, ${JSON.stringify(p)})`));
    assert.equal(is([[0, 0], [100, .8]], []), true, 'level ends: nothing for Segment to change'); assert.equal(is([[0, 0], [100, 30]], []), false);
    assert.equal(is([[0, 0], [100, 80]], [[50.4, 1], [50, 80]]), true); assert.equal(is([[0, 0], [100, 80]], [[50, 3], [50, 80]]), false);
    assert.deepEqual(re([[0, 0], [100, 80]], [[0, 0], [100, 80]], [[50, 0], [50, 80]]), [[50, 0], [50, 80]]);
    assert.deepEqual(re([[0, 0], [100, 80]], [[0, 10], [160, 30]], [[50, 0], [50, 80]]), [[50, 10], [50, 30]]);
    assert.deepEqual(re([[0, 0], [100, 80]], [[0, 0], [130, 90]], [[100, 0]]), [[130, 0]], 'one corner (an L)');
    assert.ok(square([[0, 0], [200, 50]], re([[0, 0], [100, 0]], [[0, 0], [200, 50]], [[50, 0]])), 'a straight run with a bend in it');
  });
  test(ed + ': a move that would leave a bend past a jack routes afresh, so the cable does not double back', () => {
    const { E } = open(ed), re = (a, b, p) => plain(E.ev(`reSquarePts(${JSON.stringify(a)}, ${JSON.stringify(b)}, ${JSON.stringify(p)})`));
    assert.deepEqual(re([[300, 100], [420, 200]], [[234, 100], [282, 200]], [[368, 100], [368, 200]]), [[258, 100], [258, 200]]);
    assert.deepEqual(re([[0, 0], [100, 80]], [[0, 0], [40, 80]], [[130, 0], [130, 80]]), [[130, 0], [130, 80]], 'a route that already went past keeps it');
  });
  test(ed + ': dragging a collapsed group measures the real jacks: square cables follow, hand-bent ones stay', () => {
    const T = open(ed), { E } = T;
    T.pick(T.menu(T.hit(0)), 'Segment cable');
    E.ev('doc.cables[1].pts = [[650.5, 190], [700, 260.25]]');
    const was = T.cab(0).pts, hand = JSON.stringify(T.cab(1).pts);
    // as in the page: a hidden module's jack is the block's edge
    E.ev("window.__real = jackPos; jackPos = (id, dir, port) => nodes.get(id).gcol ? { x:5, y:7 } : __real(id, dir, port); for (const k of ['n', 'f']) nodes.get(k).gcol = { id:'g' }");
    E.ev("window.__w = squareWatch(['n', 'f']); for (const k of ['n', 'f']){ const m = nodes.get(k).m; m.pos = [m.pos[0] + 60, m.pos[1] + 100]; } reSquare(__w)");
    assert.deepEqual(T.cab(0).pts, was.map(p => [p[0] + 60, p[1] + 100]));
    assert.equal(JSON.stringify(T.cab(1).pts), hand);
    assert.equal(E.ev("!!(nodes.get('n').gcol && nodes.get('n').el.classList.contains('ghid'))"), true, 'hidden again');
  });
  test(ed + ': folding a module squares its cables again, so a later move still follows; one undo step each', () => {
    const T = open(ed), { E } = T;
    T.pick(T.menu(T.hit(0)), 'Segment cable');
    // a folded module's jacks sit 3 px lower
    E.ev("window.__real = jackPos; jackPos = (id, dir, port) => { const q = __real(id, dir, port); if (q && nodes.get(id).m.collapsed) q.y += 3; return q; }; store.undo.length = 0; foldToggle(nodes.get('f'))");
    assert.ok(square(T.ends(0), T.cab(0).pts), JSON.stringify([T.ends(0), T.cab(0).pts])); assert.equal(T.undos(), 1);
    E.ev("setSel('f', true); nudgeAt = -1e9"); T.key('ArrowDown'); assert.ok(square(T.ends(0), T.cab(0).pts), 'and after the move');
  });
  test(ed + ': a bend handle keeps the other picks with Select on, and leaves a Mac Ctrl+click to the menu', () => {
    const T = open(ed), { E } = T;
    T.press(0); T.press(1, { shiftKey: true }); T.pick(T.menu(T.hit(0)), 'Segment 2 cables');
    const bend = () => E.ev('cableEls.get(doc.cables[0]).hdl[0]');
    E.ev('setSelMode(true, true)'); E.fire(bend(), 'pointerdown'); assert.deepEqual(T.picked(), [1], 'Select: a mouse click takes it out, as on the line');
    E.fire(bend(), 'pointerdown'); assert.deepEqual(T.picked(), [1, 0]);
    assert.match(H.read(ed + '/index.html'), /r\.addEventListener\('pointerdown', ev => \{ if \(ev\.button !== 0 \|\| \(MAC && ev\.ctrlKey && ev\.pointerType !== 'touch'\)\) return;/);
  });
  test(ed + ': Segment keeps a near-level feedback cable on its detour below, and a move keeps it', () => {
    const T = open(ed), { E } = T;
    E.ev("nodes.get('n').m.pos = [500, 120]; doc.cables[0].fb = true");
    E.ev('segmentCables([doc.cables[0]])');
    const [a, b] = T.ends(0), y = Math.max(a[1], b[1]) + 56;
    assert.deepEqual(T.cab(0).pts, [[a[0] + 22, a[1]], [a[0] + 22, y], [b[0] - 22, y], [b[0] - 22, b[1]]]);
    E.ev("setSel('n', true); nudgeAt = -1e9"); T.key('ArrowRight');
    const [c, d] = T.ends(0); assert.equal(T.cab(0).pts[0][0], c[0] + 22); assert.equal(T.cab(0).pts[2][0], d[0] - 22);
  });
  test(ed + ': the ? card puts nothing, not "null", where a module has no examples', () => {
    assert.match(H.read(ed + '/index.html'), /h\('code', \{text:f\}\)\)\)\) : ''\);/);
  });
  test(ed + ': a section fold that moves a jack is one undo step, back to the old fold and the old bends', () => {
    const { E } = open(ed);
    // any long module (cut into sections) with a cable into its first input
    const port = E.ev(`(() => { for (const t of Object.keys(MODULES)){ const d = MODULES[t], inp = Object.keys(d.inputs || {})[0]; if (!inp || !secPlan(t, Object.keys(d.params).filter(k => k[0] !== '_'), k => k)) continue;
      addItem(t, 500, 500); const n = [...nodes.values()].pop(); if (!n.secs){ removeModule(n.m.id); continue; } window.__id = n.m.id; return inp; } })()`);
    assert.ok(port, 'a module with sections');
    E.ev(`const q = jackPos; jackPos = (id, dir, p) => { const r = q(id, dir, p); if (r && id === __id) r.y += 40 * secMask(id); return r; }; connect(['n', Object.keys(MODULES[nodes.get('n').m.type].outputs)[0]], [__id, '${port}']); drawCables(); segmentCables([doc.cables.at(-1)]); store.undo.length = 0`);
    const state = () => plain(E.ev('[secMask(__id), doc.cables.at(-1).pts]')), was = state();
    assert.ok(was[1].length);
    E.fire(E.ev('nodes.get(__id).secs[0].hd'), 'click');
    const now = state(); assert.notEqual(now[0], was[0]); assert.notDeepEqual(now[1], was[1]); assert.equal(E.ev('store.undo.length'), 1);
    E.ev('store.back()'); assert.deepEqual(state(), was);
  });
}

test('folding a section still redraws and saves, with or without a square cable on the module', () => {
  for (const f of ['chains/index.html', 'waves/index.html']){
    const l = require('fs').readFileSync(require('path').join(__dirname, '..', f), 'utf8').split('\n').find(x => /v\.sec\[n\.m\.id\] = was; store\.snapshot\(\)/.test(x));
    assert.match(l.split('//')[0], /\}\); markScene\(\); store\.touch\(\);/, f);   // (24 Dec: a comment put before them once swallowed both)
  }
});
