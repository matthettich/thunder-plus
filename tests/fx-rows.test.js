// COMPUTER FX SLOT ROWS (build 901, the approved mockup): ruled rows, the cursor's tint over the row, Empty + ADD EFFECT. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 150000 };
test('source: the rows are the computer\'s and the phone\'s, and the button runs the row\'s own tap', () => {
  assert.match(src, /const fr = tv === 'fx' && y >= 1 && y <= FXSLOTS, none/);
  for (const [, sel] of src.matchAll(/^(.*\.ln\.fxrow[^{]*)\{/gm)) assert.match(sel, /body:is\(:not\(\.mob\), \.fmob, \.fxin\)|body\.fmob|body\.fxin/, sel);   // the computer and a phone (29 Dec, the open slot in place)
  assert.match(src, /closest\('\.fxadd'\); if \(!b \|\| tv !== 'fx'\) return;.*rowsOf\('fx'\)\[k \+ 1\]\.tap\(\);/);
});
async function open(width, height, mobile) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width, height, mobile });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(500);
  await ev("loadElectro(); 0"); await B.page.waitForTimeout(1200);
  await ev("setView('tracker'); go('fx'); S.tfx[0].fill(null); cFxT = 0; cs.fx.y = 1; draw(); 0"); await wait();
  return { B, ev, wait, takeErrors };
}
const ROWS = `JSON.stringify([...grid.querySelectorAll('.ln.fxrow')].map(l => [l.querySelector('.lb').textContent, l.querySelector('.lb + span').textContent, !!l.querySelector('.fxadd'), l.offsetTop, l.offsetHeight]))`;
test('1440x900: eight rows, the button follows the cursor, nothing moves, and it adds to its own slot', opt, async () => {
  const { B, ev, wait, takeErrors } = await open(1440, 900);
  const rows = async () => JSON.parse(await ev(ROWS));
  try {
    const a = await rows();
    assert.equal(a.length, 8); assert.deepEqual(a[0].slice(0, 3), ['SLOT 1', 'Empty', true]); assert.deepEqual(a[1].slice(0, 3), ['SLOT 2', '---', false]);
    assert.ok(a.every(r => r[4] === a[0][4] && r[4] >= 28), 'one height: ' + a.map(r => r[4]));
    await ev('cs.fx.y = 3; draw(); 0'); await wait();
    const b = await rows();
    assert.deepEqual(b.map(r => r[2]), [false, false, true, false, false, false, false, false]);
    assert.deepEqual(b.map(r => r.slice(3)), a.map(r => r.slice(3)), 'nothing moved');
    await B.page.click('#tGrid .fxadd'); await wait();
    assert.deepEqual(await ev('[fxp.open, fxp.slot, cs.fx.y]'), [true, 2, 3], 'the list for slot 3');
    await B.page.keyboard.press('ArrowDown'); await B.page.keyboard.press('Enter'); await wait();
    assert.deepEqual(await ev('S.tfx[0].map(f => !!f)'), [false, false, true, false, false, false, false, false]);
    const c = await rows(); assert.equal(c[2][2], false, 'no button on a full slot'); assert.notEqual(c[2][1], '---');
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
test('dragging a slot row with the mouse moves the slot and never changes an effect; an empty row stays empty; a click still opens the list', opt, async () => {
  const { B, ev, wait, takeErrors } = await open(1440, 900), M = B.page.mouse;
  const at = async k => JSON.parse(await ev(`(() => { const r = grid.querySelectorAll('.fxrow')[${k}].getBoundingClientRect(); return JSON.stringify([r.left + r.width * .6, r.top + r.height / 2]); })()`));
  const drag = async (a, b) => { const p = await at(a), q = await at(b); await M.move(...p); await M.down(); await M.move(...q, { steps: 10 }); await wait(); await M.up(); await wait(); };
  const types = () => ev('S.tfx[0].map(f => f ? f.type : null).slice(0, 4)');
  try {
    for (const cur of [1, 2]){   // the cursor on the dragged row, and on another
      await ev(`S.tfx[0].fill(null); ['eq','comp','drive'].forEach((t, i) => S.tfx[0][i] = freshTfx(t)); fxChanged(0); cs.fx.y = ${cur}; draw(); 0`); await wait();
      await drag(0, 2); assert.deepEqual(await types(), ['comp', 'drive', 'eq', null], 'cursor on slot ' + cur); assert.equal(await ev('fxp.open'), false);
    }
    await ev('S.tfx[0].fill(null); fxChanged(0); cs.fx.y = 4; draw(); 0'); await wait();
    await drag(3, 0); assert.deepEqual(await types(), [null, null, null, null], 'an empty row dragged up'); assert.equal(await ev('fxp.open'), false);
    await ev('cs.fx.y = 4; draw(); 0'); await wait(); await M.click(...await at(3)); await wait(); assert.equal(await ev('fxp.open'), true, 'a click on the cursor row is EDIT');
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
test('an unfolded phone has the ruled rows too (29 Dec, tests/folded-lists.test.js)', opt, async () => {
  const { B, ev } = await open(690, 960, true);
  try { assert.deepEqual(await ev("[isMobile(), grid.querySelectorAll('.fxrow').length, grid.querySelectorAll('.fxadd').length]"), [true, 8, 1]); } finally { await B.close(); }
});
// The signal chain beside the list stays whole: nothing in the grid that paints (a background or a line) reaches under the stage.
const OVER = `(() => { const s = $('tStage'); if (s.hidden) return 'no stage'; const x = s.getBoundingClientRect().left;
  return JSON.stringify([...grid.querySelectorAll('*')].filter(e => { const c = getComputedStyle(e), r = e.getBoundingClientRect();
    return r.width && r.right > x + .5 && (c.backgroundColor !== 'rgba(0, 0, 0, 0)' || parseFloat(c.borderTopWidth) || parseFloat(c.borderBottomWidth)); }).map(e => e.className)); })()`;
for (const [w, h] of [[1440, 900], [1100, 700]]) test(`${w}x${h}: nothing paints over the signal chain (empty, four, open, scrolled, playing, bus, master)`, opt, async () => {
  const { B, ev, wait } = await open(w, h);
  try {
    let seen = 0;
    for (const [name, s] of [['empty', 'cs.fx.y = 1'], ['four', "['eq','comp','drive','crush'].forEach((t, i) => S.tfx[0][i] = freshTfx(t)); fxChanged(0); cs.fx.y = 2"], ['open', 'draw(); fxOpen()'],
      ['scrolled', "S.tfx[0][1] = freshTfx('glue'); fxChanged(0); draw(); grid.scrollTop = 999"], ['playing', null], ['bus', 'cFxT = [...Array(ntr()).keys()].find(t => busTrack(t)) ?? 1; cs.fx.y = 1'], ['master', "cFxT = MT; S.mfx.fill(null); S.mfx[0] = freshTfx('eq'); cs.fx.y = 1; draw(); fxOpen()"]]) {
      if (s) await ev(s + '; draw(); 0'); else await B.page.click('#tSong');
      await wait();
      const o = await ev(OVER); if (o !== 'no stage'){ seen++; assert.equal(o, '[]', name); }
      if (!s){ await ev('tStop(); 0'); await wait(); }
    }
    if (w === 1440) assert.equal(seen, 7, 'the stage shows in every state');
  } finally { await B.close(); }
});
