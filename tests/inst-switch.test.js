// INST SWITCHER (owner, 16 Dec): ‹ name › on the INST title line plus a list picker (the FX picker, fxp.ip). Source checks always; real page opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');
test('source: switcher markup once, between the title and the sub line; ‹ › and the name are buttons', () => {
  assert.equal((src.match(/id="tInstSw"/g) || []).length, 1);
  assert.match(src, /<\/span><span class="instsw" id="tInstSw"[^>]*hidden><button type="button" id="tInstPrev"[^>]*>‹<\/button><button type="button" id="tInstPick"[^>]*><\/button><button type="button" id="tInstNext"[^>]*>›<\/button><\/span><span class="tsub" id="tSub">/);
});
test('source: the switcher 34 px high (owner, 29 Dec: smaller, one light line), picker reuses the FX picker (fxp.ip) and the in-use marks', () => {
  assert.match(src, /\.instsw button\{box-sizing:border-box; min-width:34px; min-height:34px; height:34px;[^}]*border-width:1px\}/);
  assert.doesNotMatch(src, /#tInstPick[^{\n]*\{[^}]*outline:/, 'no heavier outline on the name');
  assert.match(src, /\.fxpick\.inst \.fpi\{min-height:40px/);
  assert.match(src, /fxp\.ip = null; \$\('fxPick'\)\.classList\.remove\('inst'\)/);
  assert.match(src, /if \(fxp\.ip\)\{ const p = fxp\.ip\.list\[k\]; fxpClose\(\); if \(p\) instSet\(p\.i, true\)/);
  assert.match(src, /instUseState\(p\.i\)/);
});
test('source: no new side key (the pad keeps its one ‹ PREV / NEXT › pair, [ ] on the keyboard)', () => {
  // build 841 added no side key: the switcher's buttons live in the INST title line (.instsw), not in the key grid
  assert.doesNotMatch(src, /data-c="[^"]*inst(sw|prev|next)[^"]*"/i);
  assert.doesNotMatch(src, /class="[^"]*\bkey\b[^"]*"[^>]*\binstsw/);
});
const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000 };
for (const [w, h, fg, dpr, mob] of [[843, 543, '1', 2.625, true], [475, 694, '0', 2.625, true], [1280, 800, '0', 1, false]]) {
  test(`real page ${w}x${h}: ‹ › and the list change the current instrument; layout fits`, opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const storage = mob ? { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': fg, 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' } : null;
    const B = await boot({ width: w, height: h, storage, mobile: mob, dpr });
    try {
      const P = B.page; await app(P, 'loadElectro(); 0'); await P.waitForTimeout(1200);
      assert.equal(await P.evaluate(() => document.getElementById('tInstSw').hidden), true, 'hidden off INST');
      await app(P, "cInst = 2; go('inst'); 0"); await P.waitForTimeout(300);
      const box = id => P.evaluate(i => { const e = document.getElementById(i), r = e.getBoundingClientRect(), s = document.querySelector('.tscr').getBoundingClientRect(); return { bw:getComputedStyle(e).borderTopWidth, ol:getComputedStyle(e).outlineStyle, w:r.width, h:r.height, l:r.left, r:r.right, sl:s.left, sr:s.right, vis:!!e.offsetParent }; }, id);
      for (const id of ['tInstPrev', 'tInstPick', 'tInstNext']) { const b = await box(id); assert.ok(b.vis, id + ' visible'); assert.ok(b.w >= 33.5 && b.h >= 33.5 && b.h <= 34.5, `${id} ${b.w}x${b.h}: 34 px high`); assert.equal(b.bw, '1px', id + ' 1 px line'); assert.ok(b.l >= b.sl - 1 && b.r <= b.sr + 1, id + ' inside the screen'); }
      assert.match(await P.evaluate(() => document.getElementById('tInstPick').textContent), /^02 /);
      await P.click('#tInstNext'); assert.equal(await app(P, 'cInst'), 3); assert.match(await P.evaluate(() => document.getElementById('tInstPick').textContent), /^03 /);
      await P.click('#tInstPrev'); await P.click('#tInstPrev'); assert.equal(await app(P, 'cInst'), 1);
      await P.click('#tInstPick'); await P.waitForTimeout(150);
      const L = await P.evaluate(() => { const items = [...document.querySelectorAll('#fxPickList .fpi')]; return { n:items.length, on:items.findIndex(i => i.classList.contains('on')), now:items.findIndex(i => i.querySelector('i')), h:Math.min(...items.map(i => i.getBoundingClientRect().height)), txt:items.slice(0, 3).map(i => i.textContent), title:document.getElementById('fxPickT').textContent, open:!document.getElementById('fxPick').hidden }; });
      assert.ok(L.open && L.title === 'INSTRUMENT' && L.n >= 16, JSON.stringify(L)); assert.equal(L.on, 1); assert.equal(L.now, 1); assert.ok(L.h >= 39.5, 'rows >= 40 px: ' + L.h);
      await P.evaluate(() => document.querySelectorAll('#fxPickList .fpi')[5].dispatchEvent(new PointerEvent('pointerdown', { bubbles:true, pointerId:1, clientX:50, clientY:50, pointerType:'mouse' })));
      await P.evaluate(() => document.querySelectorAll('#fxPickList .fpi')[5].dispatchEvent(new PointerEvent('pointerup', { bubbles:true, pointerId:1, clientX:50, clientY:50, pointerType:'mouse' })));
      assert.equal(await app(P, 'cInst'), 5); assert.equal(await P.evaluate(() => document.getElementById('fxPick').hidden), true, 'closed after a pick');
      assert.match(await P.evaluate(() => document.getElementById('tInstPick').textContent), /^05 /);
      await app(P, "go('mixer'); 0"); await P.waitForTimeout(150); assert.equal(await P.evaluate(() => document.getElementById('tInstSw').hidden), true);
    } finally { await B.close(); }
  });
}
