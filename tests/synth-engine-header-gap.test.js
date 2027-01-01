// ENGINE HEADER CLEARANCE (owner bug: ? / Random / Init overlapped the first parameter's focus box).
// Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;

for (const [name, width, height, platform, more] of [['computer', 1600, 1000, 'desktop'], ['folded phone', 416, 900, 'mobile'], ['unfolded phone', 884, 960, 'mobile'], ['flat grip', 843, 543, 'mobile', { 'thunderplus-unfold-v1': '1' }]]) {
  test(`${name}: engine ? / Random / Init stay clear of the first row and its focus ring`, { skip, timeout: 240000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const m = await import('./sweep/ui-lib.mjs'), mobile = platform === 'mobile';
    const B = await m.boot({ width, height, storage: { 'thunderplus-platform-v1': platform, ...more }, ...(mobile ? { mobile: true, dpr: 2 } : {}) });
    try {
      await m.app(B.page, `setView('synth'); cur = 14; refreshAll(); 0`);
      for (const engine of ['bass', 'blip', 'acid', 'table', 'sf']) {
        await m.app(B.page, `setEngine('${engine}'); refreshAll(); 0`); await B.page.waitForTimeout(400);
        const hit = await B.page.evaluate(() => {
          const card = [...document.querySelectorAll('.basscard')].find(c => c.getClientRects().length);
          const acts = card.querySelector('.sec > .acts'), row = acts.nextElementSibling.nextElementSibling;
          const focus = row.querySelector('input, select, button'); focus.focus({ focusVisible: true });
          const grow = (r, by) => ({ left: r.left - by, right: r.right + by, top: r.top - by, bottom: r.bottom + by });
          const st = getComputedStyle(focus), ring = st.outlineStyle === 'none' ? 0 : parseFloat(st.outlineWidth) + Math.max(0, parseFloat(st.outlineOffset));
          const boxes = [row.getBoundingClientRect(), grow(focus.getBoundingClientRect(), ring)];
          const over = (a, b) => a.left < b.right && b.left < a.right && a.top < b.bottom - .5 && b.top < a.bottom - .5;
          return { ring, bad: [...acts.children].filter(b => b.getClientRects().length && boxes.some(x => over(b.getBoundingClientRect(), x))).map(b => b.textContent) };
        });
        assert.ok(hit.ring > 0, engine + ': the focus ring is drawn');
        assert.deepEqual(hit.bad, [], engine);
      }
    } finally { await B.close(); }
  });
}
