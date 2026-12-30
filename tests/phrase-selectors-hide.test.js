// PHRASE | PATTERN on a narrow Phrase pane (owner, 29 Dec: "hide them instead of dropping"): thdFit's `nopv` step hides both
// buttons before the title line may wrap (f7). Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 200000 };
test('source: the switch goes before the line may wrap', () => {
  assert.match(src, /'f6', 'nopv', 'f7'\]/);
  assert.match(src, /if \(over\(\)\) add\('nopv'\);[^\n]*\n  if \(over\(\)\) add\('f7'\);/);
  assert.match(src, /^\.tscr \.thd\.nopv \.pvseg\{display:none\}/m);
});
const flat = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1' };
for (const [w, h] of [[843, 543], [960, 690]]) test(`${w}x${h} Flat grip: Arrange dragged wide hides both buttons on a one-row title line; narrow again shows them`, opt, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: w, height: h, storage: flat, mobile: true, dpr: 2 });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(700);
  try {
    await ev('loadElectro(); 0'); await B.page.waitForTimeout(900);
    await ev("setView('tracker'); go('phrase'); setPv(true); 0"); await wait();
    const state = () => ev(`(() => { const hd = scr.querySelector('.thd'), r = hd.getBoundingClientRect(), v = [...hd.querySelectorAll('.pvseg button, .ufzm button, #tTitle')].filter(e => e.offsetParent).map(e => e.getBoundingClientRect());
      return { seg: [...hd.querySelectorAll('.pvseg button')].filter(e => e.offsetParent).length, h: hd.offsetHeight, out: v.filter(b => b.top < r.top - 1 || b.bottom > r.bottom + 1 || b.right > r.right + 1).length, state: [cPhrase, cTrack, cs.phrase.y, pvActive()].join() }; })()`);
    const wide = await state(); assert.equal(wide.seg, 2); assert.equal(wide.h, 28); assert.equal(wide.out, 0);
    await ev('arrW = 2000; arrLayout(true); 0'); await wait();
    const narrow = await state(); assert.deepEqual([narrow.seg, narrow.h, narrow.out], [0, 28, 0]); assert.equal(narrow.state, wide.state, 'nothing but the look changes');
    await ev('arrW = 0; arrLayout(true); 0'); await wait();
    assert.deepEqual(await state(), wide);
    assert.deepEqual(takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)), []);
  } finally { await B.close(); }
});
