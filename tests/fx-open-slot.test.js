// PHONE FX, BACK TO BUILD 921 (owner, 29 Dec 22:10: "revert FX too", phones only). The 928 "open slot in place" and the 922 folded ruled rows are gone on a phone:
// folded and unfolded show the compact slot list (TRACK and the slots in their own pane), ▶ opens the cursor's slot's controls under the list, ◀ goes back to the
// list on that slot, up / down stay in their region, an empty slot has › ADD TO SLOT. Computers keep their ruled rows. The real draw(), fxRows, the cursor, value
// steps and CLEAR run on the small song; the effects are stand-ins.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const { viewPage } = require('./helpers/view-page');
const src = require('./helpers').read('index.html');

const REALS = 'fxRows mstWinRows moveFx fxOpen fxExit foldMob foldSync fxDelSlot del move scrollRows fxPaneTop'.split(' ');
const SETUP = `rowsOf = v => v === 'fx' ? fxRows() : [];
  var TFX = {eq:{n:'EQ', long:'Equaliser', ps:[{k:'a', l:'BASS', min:0, max:255, d:128, fmt:() => ''}, {k:'b', l:'TREBLE', min:0, max:255, d:100, fmt:() => ''}]},
    drv:{n:'DRIVE', long:'Drive: hot', ps:[{k:'g', l:'GAIN', min:0, max:255, d:10, fmt:() => ''}]}};
  fxtL = () => ['eq', 'drv']; fxtOk = () => true; tfxDef = t => TFX[t]; fxNameOf = k => k; tgtRowId = () => ''; FX_FACTORY = {}; fxPreSongList = () => []; lastFxType = 'eq';
  freshTfx = type => Object.assign({type, on:true}, ...TFX[type].ps.map(q => ({[q.k]:q.d}))); fxSwap = (t, k, A, type) => { A[k] = type ? freshTfx(type) : null; }; fxChanged = () => {};
  mqUnfolded = {matches:false}; fit = () => {}; fxPaneFit = () => {}; S.tfx[0] = [null, null, null, null, null, null, null, null]; cFxT = 0; tv = 'fx';`;

// kind: 'folded' | 'unfolded' | 'computer'. fill: {slot index: type}
function fx(kind, fill = {}, y = 1){
  const p = viewPage({real:REALS, setup:'view = "tracker"; tv = "phrase"; draw(); flush();'});
  p.ev(SETUP);
  p.ev(`isMobile = () => ${kind !== 'computer'}; mqUnfolded = {matches:${kind === 'unfolded'}};`);
  for (const [k, t] of Object.entries(fill)) p.ev(`S.tfx[0][${k}] = freshTfx('${t}')`);
  p.ev(`cs.fx.y = ${y}; draw(); flush();`);
  p.lines = () => [...String(p.ev('gridHTML')).matchAll(/<div class="(ln[^"]*|fxpane)"[^>]*>(.*?)(?=<div |<\/div>)/g)].map(m => ({cls:m[1].split(' '), text:m[2].replace(/<[^>]*>/g, ' ').replace(/\s+/g, ' ').trim(),
    y:(a => a ? +a[1] : null)(/data-y="(\d+)"/.exec(m[2]))}));
  p.ys = () => p.lines().filter(l => l.y != null).map(l => l.y);
  p.row = () => p.ev(`fxRows()[cs.fx.y].l`).replace(/^[›▪] /, '');
  p.go = (dy, dx = 0) => { p.ev(`moveFx(${dx}, ${dy}, fxRows().length); flush();`); return p.at1(); };
  p.at1 = () => `${p.ev('cFxS') + 1}:${p.row()}`;   // open slot : cursor row
  return p;
}

for (const kind of ['folded', 'unfolded']){
  test(`${kind}: the compact list: slots in their pane, the open slot's controls below it, no ruled rows`, () => {
    const p = fx(kind, {0:'drv', 2:'eq'}, 3), L = p.lines();
    const n = p.ev('fxRows().length') - 10;   // (TRACK, 8 slots, EQ WINDOW)
    assert.deepEqual(p.ys(), Array.from({length:10 + n}, (_, i) => i), 'screen order is row order');
    assert.ok(L.some(l => l.cls.includes('fxpane')), 'the slot list is its own pane');
    assert.ok(!L.some(l => l.cls.some(c => /^(fxrow|fxprm|fxblk|fxfoot|fmrow)$/.test(c))), 'no ruled rows on a phone');
    assert.ok(L.some(l => l.cls.includes('fxact') && /ACTIVE/.test(l.text)), 'the pinned ACTIVE line');
    assert.match(L.find(l => l.cls.includes('fxsel')).text, /SLOT 3 EQ/, 'the cursor slot is highlighted, its label as in 921');
    assert.ok(L.some(l => /Equaliser/.test(l.text) && l.cls.includes('wrap')), 'the description above the controls');
  });
  test(`${kind}: an empty slot has › ADD TO SLOT and no + ADD EFFECT button`, () => {
    const a = fx(kind, {}, 1);
    assert.ok(a.lines().some(l => /ADD TO SLOT 1/.test(l.text)));
    assert.ok(!/fxadd|ADD EFFECT/.test(a.ev('gridHTML')));
    a.ev('cs.fx.y = 9; draw(); flush();'); assert.equal(a.row(), 'ADD TO SLOT 1');
    a.ev('fxRows()[cs.fx.y].act(); flush();'); assert.equal(a.ev('S.tfx[0][0] && S.tfx[0][0].type'), 'eq', 'it puts the last effect type in the slot');
  });
  test(`${kind}: ▶ opens the slot's controls, ◀ goes back to the list on that slot`, () => {
    const p = fx(kind, {0:'drv', 1:'eq'}, 2);
    assert.equal(p.go(0, 1), '2:ACTIVE'); assert.equal(p.ev('cs.fx.y'), 9);
    p.go(1); assert.equal(p.at1(), '2:BASS');
    assert.equal(p.go(0, -1), '2:SLOT 2', 'back on the slot it came from, still selected');
    assert.equal(p.go(0, 1), '2:ACTIVE');
  });
  test(`${kind}: up / down stay in their region`, () => {
    const p = fx(kind, {0:'drv', 1:'eq'}, 0);
    const seen = [p.at1()]; for (let i = 0; i < 12; i++) seen.push(p.go(1));
    assert.deepEqual(seen.slice(0, 3), ['1:TRACK', '1:SLOT 1', '2:SLOT 2'], 'the slot under the cursor is the one shown');
    assert.equal(p.ev('cs.fx.y'), 8, 'down stops at slot 8, never into the controls');
    p.ev('cs.fx.y = 2; draw(); flush();'); p.go(0, 1);
    for (let i = 0; i < 12; i++) p.go(-1); assert.equal(p.at1(), '2:ACTIVE', 'up stops at the top of the controls');
  });
}
test('a value step, the reset (CLEAR on a value) and removing an effect act on the row and slot under the cursor', () => {
  const p = fx('folded', {0:'eq', 2:'eq'}, 3);
  p.go(0, 1); p.go(1); p.go(1); assert.equal(p.at1(), '3:TREBLE');
  p.ev('bump(1, false); flush();'); assert.deepEqual([p.ev('S.tfx[0][2].b'), p.ev('S.tfx[0][0].b'), p.ev('S.tfx[0][2].a')], [101, 100, 128]);
  p.ev('del(); flush();'); assert.deepEqual([p.ev('S.tfx[0][2].b'), p.ev('S.tfx[0][2].a')], [100, 128], 'back to its default, that row only');
  p.ev('cs.fx.y = 3; draw(); del(); flush();'); assert.equal(p.ev('S.tfx[0].map(f => f ? 1 : 0).join("")'), '10000000');
});
test('computer: the pane, the ruled slot rows, + ADD EFFECT, the split lists and the stepping are as they were', () => {
  const p = fx('computer', {0:'eq'}, 1), L = p.lines();
  assert.ok(L.some(l => l.cls.includes('fxpane')) && L.some(l => l.cls.includes('fxact')) && L.filter(l => l.cls.includes('fxrow')).length === 8);
  for (let i = 0; i < 12; i++) p.go(1); assert.equal(p.ev('cs.fx.y'), 8, 'down stops at slot 8');
  const q = fx('computer', {}, 1); assert.ok(q.lines().some(l => /ADD TO SLOT 1/.test(l.text))); assert.match(q.ev('gridHTML'), /\+ ADD EFFECT/);
});
test('source: no phone-only FX layout is left (922 ruled rows, 928 open slot in place)', () => {
  assert.doesNotMatch(src, /body\.fxin|\.fxprm|\.fxblk|\.fxfoot|fxInline|fxStep|fxUpInto|fxInFit|--fmrh|foldList|fxbare/);
  assert.match(src, /:root:root body:not\(\.mob\) \.tscr \.tgrid \.ln\.fxrow\{/, 'the ruled slot rows are the computer\u2019s only');
});
