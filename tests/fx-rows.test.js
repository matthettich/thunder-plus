// COMPUTER FX SLOT ROWS (build 901, the approved mockup): ruled rows, the cursor's tint over the row, Empty + ADD EFFECT. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 150000 };
test('source: the rows are the computer\'s only, and the button runs the row\'s own tap', () => {
  assert.match(src, /const fr = tv === 'fx' && y >= 1 && y <= FXSLOTS && !isMobile\(\)/);
  for (const [, sel] of src.matchAll(/^(.*\.ln\.fxrow[^{]*)\{/gm)) assert.match(sel, /body:not\(\.mob\)/, sel);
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
test('a phone keeps its rows', opt, async () => {
  const { B, ev } = await open(390, 844, true);
  try { assert.deepEqual(await ev("[isMobile(), grid.querySelectorAll('.fxrow, .fxadd').length]"), [true, 0]); } finally { await B.close(); }
});
