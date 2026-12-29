// PHONE FX, THE OPEN SLOT IN PLACE (owner, 29 Dec, "option B"): every slot stays listed, the cursor's slot opens under its own row, up / down walk the list as it is on screen. The real draw(),
// fxRows, the cursor, value steps and CLEAR run on the small song; the effects are stand-ins.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const { viewPage } = require('./helpers/view-page');
const src = require('./helpers').read('index.html');

const REALS = 'fxRows mstWinRows moveFx fxOpen fxExit fxStep fxUpInto fxInline foldMob foldSync foldList fxEmpty fmRH fxDelSlot del move scrollRows fxPaneTop'.split(' ');
const SETUP = `rowsOf = v => v === 'fx' ? fxRows() : [];
  var TFX = {eq:{n:'EQ', long:'Equaliser', ps:[{k:'a', l:'BASS', min:0, max:255, d:128, fmt:() => ''}, {k:'b', l:'TREBLE', min:0, max:255, d:100, fmt:() => ''}]},
    drv:{n:'DRIVE', long:'Drive: hot', ps:[{k:'g', l:'GAIN', min:0, max:255, d:10, fmt:() => ''}]}};
  fxtL = () => ['eq', 'drv']; fxtOk = () => true; tfxDef = t => TFX[t]; fxNameOf = k => k; tgtRowId = () => ''; FX_FACTORY = {}; fxPreSongList = () => []; lastFxType = 'eq';
  freshTfx = type => Object.assign({type, on:true}, ...TFX[type].ps.map(q => ({[q.k]:q.d}))); fxSwap = (t, k, A, type) => { A[k] = type ? freshTfx(type) : null; }; fxChanged = () => {};
  mqUnfolded = {matches:false}; fit = () => {}; fxInFit = () => {}; fxPaneFit = () => {}; S.tfx[0] = [null, null, null, null, null, null, null, null]; cFxT = 0; tv = 'fx';`;

// kind: 'folded' | 'unfolded' | 'computer'. fill: {slot index: type}
function fx(kind, fill = {}, y = 1){
  const p = viewPage({real:REALS, setup:'view = "tracker"; tv = "phrase"; draw(); flush();'});
  p.ev(SETUP);
  p.ev(`isMobile = () => ${kind !== 'computer'}; mqUnfolded = {matches:${kind === 'unfolded'}};`);
  for (const [k, t] of Object.entries(fill)) p.ev(`S.tfx[0][${k}] = freshTfx('${t}')`);
  p.ev(`cs.fx.y = ${y}; draw(); flush();`);
  p.lines = () => [...String(p.ev('gridHTML')).matchAll(/<div class="(ln[^"]*|fxpane|fxblk)"[^>]*>(.*?)(?=<div |<\/div>)/g)].map(m => ({cls:m[1].split(' '), text:m[2].replace(/<[^>]*>/g, ' ').replace(/\s+/g, ' ').trim(),
    y:(a => a ? +a[1] : null)(/data-y="(\d+)"/.exec(m[2]))}));
  p.ys = () => p.lines().filter(l => l.y != null).map(l => l.y);
  p.row = () => p.ev(`fxRows()[cs.fx.y].l`).replace(/^[›▪] /, '');
  p.go = (dy, dx = 0) => { p.ev(`moveFx(${dx}, ${dy}, fxRows().length); flush();`); return p.at1(); };
  p.at1 = () => `${p.ev('cFxS') + 1}:${p.row()}`;   // open slot : cursor row
  return p;
}
const slots = p => p.lines().filter(l => l.cls.includes('fxrow'));

for (const kind of ['folded', 'unfolded']){
  test(`${kind}: a filled cursor slot keeps all 8 slot rows, its own rows right under it`, () => {
    const p = fx(kind, {0:'drv', 2:'eq'}, 3), L = p.lines();
    assert.equal(slots(p).length, 8);
    const n = p.ev('fxRows().tail') - 9;
    assert.ok(n >= 4, 'ACTIVE, two parameters, presets: ' + n);
    assert.deepEqual(p.ys().slice(0, 4 + n + 5), [0, 1, 2, 3, ...Array.from({length:n}, (_, i) => 9 + i), 4, 5, 6, 7, 8]);
    assert.deepEqual(p.ys().slice(4 + n + 5), [p.ev('fxRows().tail')], 'EQ WINDOW after slot 8');
    const i = L.findIndex(l => l.cls.includes('fxsel'));
    assert.ok(L[i - 1].cls.includes('fxblk') && L[i + 1].cls.includes('fxprm') && /ACTIVE/.test(L[i + 1].text), 'ACTIVE straight under the slot');
    assert.ok(L.slice(i + 1, i + 1 + n).every(l => l.cls.includes('fxprm')), 'ruled rows, no blank lines between');
    assert.ok(!L.some(l => l.cls.includes('fxpane') || l.cls.includes('fxact')), 'no inner pane, no second pinned line');
    assert.ok(L.some(l => /Equaliser/.test(l.text) && l.cls.includes('wrap')), 'the description stays, under the rows');
  });
  test(`${kind}: the same slot rows and no extra button row, empty or filled`, () => {
    const a = fx(kind, {}, 1), b = fx(kind, {0:'eq'}, 1);
    assert.equal(slots(a).length, 8); assert.equal(slots(b).length, 8);
    assert.match(slots(a)[0].text, /SLOT 1 Empty \+ ADD EFFECT/);
    assert.ok(!a.lines().some(l => /ADD TO SLOT/.test(l.text)));
  });
  test(`${kind}: down goes into the open slot and on to the next; up mirrors it`, () => {
    const p = fx(kind, {0:'drv', 1:'eq'}, 0);
    const seen = [p.at1()];
    for (let i = 0; i < 40 && !/EQ WINDOW/.test(seen.at(-1)); i++) seen.push(p.go(1));
    assert.deepEqual(seen.slice(0, 7), ['1:TRACK', '1:SLOT 1', '1:ACTIVE', '1:GAIN', '1:PRESET', '1:SAVE AS PRESET…', '2:SLOT 2']);
    assert.deepEqual(seen.slice(7, 14), ['2:ACTIVE', '2:BASS', '2:TREBLE', '2:PRESET', '2:SAVE AS PRESET…', '3:SLOT 3', '4:SLOT 4']);
    assert.match(seen.at(-1), /EQ WINDOW/); assert.equal(seen.at(-2), '8:SLOT 8');
    const back = [seen.at(-1)];
    for (let i = 1; i < seen.length; i++) back.push(p.go(-1));
    assert.deepEqual(back.map(s => s.replace(/^\d:/, '')), seen.map(s => s.replace(/^\d:/, '')).reverse());
    assert.deepEqual(back.slice(-7), seen.slice(0, 7).reverse());
  });
}
test('a full last slot: down runs on into the track’s rows and up comes back to its last row', () => {
  const p = fx('folded', {7:'drv'}, 8);
  for (let i = 0; i < 4; i++) p.go(1);
  assert.equal(p.at1(), '8:SAVE AS PRESET…'); assert.match(p.go(1), /EQ WINDOW/); assert.equal(p.go(-1), '8:SAVE AS PRESET…');
});
test('jumps and the finger walk screen order too', () => {
  const p = fx('folded', {0:'drv'}, 1);
  assert.equal(p.go(4), '1:SAVE AS PRESET…');
  p.ev('scrollRows(2); flush();'); assert.equal(p.at1(), '3:SLOT 3');
});
test('▶ opens the slot, ◀ goes back to it; on an empty slot ▶ stays', () => {
  const p = fx('folded', {1:'eq'}, 2);
  assert.equal(p.go(0, 1), '2:ACTIVE'); assert.equal(p.go(0, -1), '2:SLOT 2');
  p.go(1, 0); p.ev('cs.fx.y = 4; draw(); flush();'); assert.equal(p.go(0, 1), '4:SLOT 4');
});
test('a value step, the reset (CLEAR on a value) and removing an effect act on the row and slot under the cursor', () => {
  const p = fx('folded', {0:'eq', 2:'eq'}, 3);
  p.go(1); p.go(1); p.go(1); assert.equal(p.at1(), '3:TREBLE');
  p.ev('bump(1, false); flush();'); assert.deepEqual([p.ev('S.tfx[0][2].b'), p.ev('S.tfx[0][0].b'), p.ev('S.tfx[0][2].a')], [101, 100, 128]);
  p.ev('del(); flush();'); assert.deepEqual([p.ev('S.tfx[0][2].b'), p.ev('S.tfx[0][2].a')], [100, 128], 'back to its default, that row only');
  p.ev('cs.fx.y = 3; draw(); del(); flush();'); assert.equal(p.ev('S.tfx[0].map(f => f ? 1 : 0).join("")'), '10000000');
  assert.equal(slots(p).length, 8); assert.equal(p.at1(), '3:SLOT 3');
});
test('computer: the pane, the split lists and the stepping are as they were', () => {
  const p = fx('computer', {0:'eq'}, 1), L = p.lines();
  assert.ok(L.some(l => l.cls.includes('fxpane')) && L.some(l => l.cls.includes('fxact')) && !L.some(l => l.cls.includes('fxprm') || l.cls.includes('fxblk')));
  for (let i = 0; i < 12; i++) p.go(1); assert.equal(p.ev('cs.fx.y'), 8, 'down stops at slot 8');
  const q = fx('computer', {}, 1); assert.ok(q.lines().some(l => /ADD TO SLOT 1/.test(l.text)));
});
test('source: the open slot’s row stays at the top, and the styles are a phone’s only', () => {
  assert.match(src, /\.fxblk>\.ln\.fxrow\.fxsel:first-child\{position:sticky; top:0;/);
  for (const [, sel] of src.matchAll(/^([^\n{]*\.(?:fxprm|fxblk|fxfoot)[^\n{]*)\{/gm)) assert.match(sel, /body(?:\.fmob)?\.fxin/, sel);
});
