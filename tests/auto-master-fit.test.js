// Owner, build 883: the Auto Master window ran off the unfolded screen and leaving it often pressed REC. Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('unfolded: Auto Master stays on screen, covers REC, and its ✕ does not arm it', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 960, height: 690, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-unfold-v1': '0' } }), p = B.page;
  try {
    await m.app(p, `setView('tracker'); tv = 'mixer'; draw(); openMst(); 0`); await p.waitForTimeout(900);
    const g = await p.evaluate(() => { const w = document.querySelector('.pumpwin').getBoundingClientRect(), c = document.querySelector('.pumpwin canvas').getBoundingClientRect(), r = document.getElementById('tRecBar').getBoundingClientRect();
      return { w: w.toJSON(), c: c.toJSON(), r: r.toJSON(), vw: innerWidth, vh: innerHeight }; });
    assert.ok(g.w.left >= 0 && g.w.right <= g.vw && g.w.bottom <= g.vh && g.c.right <= g.vw + .5, JSON.stringify(g));
    assert.ok(g.w.top <= g.r.top && g.w.right >= g.r.right && g.w.bottom >= g.r.bottom, 'REC is covered');
    const before = await m.app(p, 'rec.on || rec.cnt > 0');
    // ✕ is the header's last control, 30 x 28 window units, 12 from the right edge and 9 from the top
    const sc = g.c.width / 940;   // pump MASTER is 940 window units wide
    await p.touchscreen.tap(g.c.right - 27 * sc, g.c.top + 23 * sc); await p.waitForTimeout(700);
    assert.equal(await p.locator('.pumpwin').count(), 0, 'closed');
    assert.equal(await m.app(p, 'rec.on || rec.cnt > 0'), before);
  } finally { await B.close(); }
});
