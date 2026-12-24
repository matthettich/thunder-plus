// Owner, build 883: "preset picker only shows 2 presets on unfolded". Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('unfolded: the Presets sheet shows at least 8 preset rows and opens on the picked one', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 843, height: 700, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-unfold-v1': '1' } }), p = B.page;
  try {
    await m.app(p, `setView('synth'); 0`); await p.waitForTimeout(600);
    const seen = () => p.evaluate(() => { const l = document.querySelector('.pbs .plist').getBoundingClientRect(), inside = e => { const r = e.getBoundingClientRect(); return r.top >= l.top - 1 && r.bottom <= l.bottom + 1; };
      const c = document.querySelector('.pbs .pit.cur'); return { rows: [...document.querySelectorAll('.pbs .pit')].filter(inside).length, cur: !!c && inside(c) }; });
    await p.locator('#vPre').tap(); await p.waitForTimeout(600);
    assert.ok((await seen()).rows >= 8, JSON.stringify(await seen()));
    const names = p.locator('.pbs .pit .pn'); await names.nth(await names.count() - 2).tap(); await p.waitForTimeout(700);
    await p.locator('.pbs .phd button').tap(); await p.locator('#vPre').tap(); await p.waitForTimeout(600);
    assert.ok((await seen()).cur, 'the picked preset is in view');
  } finally { await B.close(); }
});
