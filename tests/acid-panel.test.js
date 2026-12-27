// The Acid line panel (owner, 27 Dec): it opens at its top, and Reset puts its settings back to the defaults. Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: opening focuses Generate without scrolling; the defaults are kept for Reset', () => {
  assert.match(src, /go\.focus\(\{preventScroll:true\}\)/);
  assert.match(src, /const ACID_DEF = JSON\.stringify\(acidSet\);/);
  assert.match(src, /mk\('Reset', reset\)/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: at the top on a small screen; Reset restores sliders, style, base note and lanes', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 374, height: 780, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  const A = s => m.app(B.page, s);
  try {
    await A(`go('phrase'); acidLine(); 0`); await B.page.waitForTimeout(500);
    const state = () => A(`JSON.stringify([acidSet, [...document.querySelectorAll('.acidask select')].slice(1).map(s => s.value), [...document.querySelectorAll('.acidask input')].map(i => i.value), [...document.querySelectorAll('.acidask .seg button')].map(b => b.className)])`);
    assert.equal(await A(`document.querySelector('.acidask .askbox').scrollTop`), 0);
    const was = await state();
    await A(`(() => { const q = s => document.querySelectorAll('.acidask ' + s); q('input')[0].value = 90; q('input')[0].dispatchEvent(new Event('input')); q('input')[4].value = 80; q('input')[4].dispatchEvent(new Event('input'));
      q('select')[1].value = 3; q('select')[1].dispatchEvent(new Event('change')); q('select')[5].value = 36; q('select')[5].dispatchEvent(new Event('change')); q('.seg button')[0].click(); })(); 0`);
    assert.notEqual(await state(), was);
    await A(`{ const s = document.querySelector('.acidask .genover select'); s.value = 7; s.dispatchEvent(new Event('change')); } 0`); assert.equal(await A(`genOverOf('acid')`), 7);   // OVER is a setting too
    await A(`[...document.querySelectorAll('.acidask button')].find(b => b.textContent === 'Reset').click(); 0`);
    assert.deepEqual(await A(`[genOverOf('acid'), document.querySelector('.acidask .genover select').value]`), [1, '1']);
    assert.equal(await state(), was);
    assert.ok(await A(`[...document.querySelectorAll('.acidask .btnrow button')].every(b => { const r = b.getBoundingClientRect(); return r.left >= 0 && r.right <= innerWidth && b.scrollWidth <= b.clientWidth; })`), 'no button cut off');
  } finally { await B.close(); }
});
