// Owner, build 883: typing the tempo on the unfolded phone jumped to the Flat grip layout (the keyboard shrinks the window, which then
// reads as landscape) and the box was gone. Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('the keyboard opening over the tempo box does not switch layout', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 700, height: 843, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-unfold-v1': '1' } }), p = B.page;
  try {
    await m.app(p, `setView('tracker'); 0`); await p.waitForTimeout(600);
    const uf = () => p.evaluate(() => document.documentElement.dataset.unfold || '');
    const arr = () => p.evaluate(() => [document.body.classList.contains('arrvis'), Math.round(document.getElementById('tArr').getBoundingClientRect().width)].join()), was = await arr();
    await p.locator('#tClkB').dblclick(); await p.waitForTimeout(200);
    await p.setViewportSize({ width: 700, height: 460 }); await p.waitForTimeout(900);
    assert.equal(await uf(), '', 'no switch while typing'); assert.equal(await m.app(p, 'ufActive()'), false, 'held for Arrange too'); if (/^true/.test(was)) assert.equal((await arr()).split(',')[1], was.split(',')[1], 'Arrange keeps its width');
    await p.keyboard.type('133'); await p.keyboard.press('Enter'); await p.setViewportSize({ width: 700, height: 843 }); await p.waitForTimeout(900);
    assert.equal(await m.app(p, 'S.bpm'), 133); assert.equal(await uf(), '');
    // with nothing being typed, turning to landscape still switches
    await p.setViewportSize({ width: 843, height: 700 }); await p.waitForTimeout(900); assert.equal(await uf(), 'flatgrip');
  } finally { await B.close(); }
});
