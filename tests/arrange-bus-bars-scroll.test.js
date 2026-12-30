// ARRANGE's bus bars and a sideways scroll (owner, 29 Dec: a bus just off screen kept its lines): re-measured on the scroll and
// only drawn for what shows of the bus column, right of the sticky row numbers. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 200000 };
test('source: a scroll re-measures the bars, clipped to the track columns', () => {
  assert.match(src, /function arrHSync\(\)\{[^\n]*scrollLeft = x; arrBoxes\(\); \}/);
  assert.match(src, /if \(cx < vl \|\| cx > vr\) return;/);
});
test('Phrase with a zoomed Arrange: the bars leave with the bus and come back, never over the row numbers or past the grid', opt, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 843, height: 700, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '0' }, mobile: true, dpr: 2 });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(700);
  try {
    await ev('loadElectro(); 0'); await B.page.waitForTimeout(900);
    await ev("setView('tracker'); go('phrase'); 0"); await wait();
    await ev('arrSetZoom(2.5); arrZoomDone(); arrGrid.scrollLeft = 0; 0'); await wait();
    const state = () => ev(`(() => { const g = arrGrid.getBoundingClientRect(), vl = arrGrid.querySelector('.rn').getBoundingClientRect().right, vr = g.left + arrGrid.clientWidth, i = $('tArrTh').querySelector('i.bus').getBoundingClientRect(),
      x = [...arrEl.querySelectorAll('.agbus')].map(e => { const r = e.getBoundingClientRect(); return (r.left + r.right) / 2; });
      return { n: x.length, out: x.filter(c => c < vl - 1 || c > vr + 1).length, col: Math.min(i.right, vr) - Math.max(i.left, vl) }; })()`);
    // the column's left edge sits this far right of the row numbers' right edge
    const at = async d => { await ev(`(() => { const rn = arrGrid.querySelector('.rn').getBoundingClientRect(), b = $('tArrTh').querySelector('i.bus').getBoundingClientRect(); arrGrid.scrollLeft += b.left - rn.right - (${d})(b.width); })(); 0`); await wait(); return state(); };
    let r = await state(); assert.deepEqual([r.n, r.out], [2, 0], 'both bars with the bus on screen: ' + JSON.stringify(r));
    r = await at('w => -w / 2'); assert.deepEqual([r.n, r.out], [1, 0], 'half under the row numbers: the right bar only');
    r = await at('w => -w'); assert.ok(r.col < 4, 'just off'); assert.equal(r.n, 0, 'just off screen: no bars');
    r = await at('w => -5 * w'); assert.equal(r.n, 0);
    await ev('arrGrid.scrollLeft = 0; 0'); await wait(); assert.equal((await state()).n, 2, 'back');
    await ev('arrSetZoom(6); 0'); await wait(); r = await state(); assert.equal(r.out, 0, 'zoomed, no redraw asked for'); assert.equal(r.n > 0, r.col >= 4);
    assert.deepEqual(takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)), []);
  } finally { await B.close(); }
});
