// SQUARE SLIDERS (24 Dec): every range input carries --sf, the handle's place (0..1), which the CSS gradient fills up to.
// The browser part is opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;

test('the value setter and the input event paint the fill; no timer or layout read', () => {
  assert.match(src, /Object\.defineProperty\(P, 'value', \{[^\n]*set\(v\)\{ d\.set\.call\(this, v\); if \(this\.type === 'range'\) sldFill\(this\); \}\}\); \}/);
  assert.match(src, /document\.addEventListener\('input', e => \{ if \(e\.target\.type === 'range'\) sldFill\(e\.target\); \}, true\);/);
  const fn = src.slice(src.indexOf('function sldFill('), src.indexOf('{ const P = HTMLInputElement.prototype'));
  assert.doesNotMatch(fn, /getBoundingClientRect|offsetWidth|requestAnimationFrame|setInterval|getComputedStyle/);
  assert.match(src, /var\(--sf, 0\)/, 'a slider nothing has painted shows an empty track');
});

// every slider on the page whose --sf is not where its handle is
const wrong = sel => [...document.querySelectorAll(sel)].filter(i => i.getClientRects().length).map(i => {
  const mn = i.min === '' ? 0 : +i.min, mx = i.max === '' ? 100 : +i.max, f = mx > mn ? (i.value - mn) / (mx - mn) : 0, s = i.style.getPropertyValue('--sf');
  return s !== '' && Math.abs(+s - f) < 1e-3 ? null : (i.id || i.getAttribute('aria-label')) + ' --sf=' + s + ' handle=' + f;
}).filter(Boolean);
const SYN = '#main input[type=range], #synRight input[type=range]';

for (const [w, h, touch] of [[475, 694, true], [1440, 900, false]]) {
  test(`${w}x${h}: the fill follows a drag, a typed value, a preset, Undo and a pad switch`, { skip, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
    const storage = touch ? { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1', 'thunderplus-passport-v1': '1' } : null;
    const B = await boot({ width: w, height: h, storage, ...(touch ? { mobile: true } : {}) });
    const P = B.page;
    try {
      await app(P, "setView('synth'); 0"); await P.waitForTimeout(800);
      const check = async when => {
        await P.waitForTimeout(250);
        const n = await P.evaluate(s => [...document.querySelectorAll(s)].filter(i => i.getClientRects().length).length, SYN);
        assert.ok(n >= 8, when + ': sliders found ' + n);
        assert.deepEqual(await P.evaluate(wrong, SYN), [], when);
      };
      await check('start');
      if (touch) {
        const rows = await P.evaluate(() => [...document.querySelectorAll('#secs .row:not(.two) input[type=range]')].filter(i => i.getClientRects().length)
          .map(i => [Math.round(i.closest('.row').getBoundingClientRect().height), Math.round(i.getBoundingClientRect().height), getComputedStyle(i).appearance]));
        for (const r of rows) assert.deepEqual(r, [40, 40, 'none'], 'row and slider height, drawn by the app');
      }
      const inp = P.locator('#r_xtonepitch');
      await inp.scrollIntoViewIfNeeded();
      const q = await inp.boundingBox(), y = q.y + q.height / 2, v0 = await inp.inputValue();
      if (touch) {
        const cdp = await B.ctx.newCDPSession(P);
        const tch = (type, x, yy) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y: yy, id: 1 }] });
        await tch('touchStart', q.x + q.width * 0.3, y);
        for (let i = 1; i <= 10; i++) { await tch('touchMove', q.x + q.width * (0.3 + 0.04 * i), y); await P.waitForTimeout(20); }
        await tch('touchEnd');
      } else {
        await P.mouse.move(q.x + q.width * 0.3, y); await P.mouse.down(); await P.mouse.move(q.x + q.width * 0.7, y, { steps: 10 }); await P.mouse.up();
      }
      await P.waitForTimeout(500);
      assert.notEqual(await inp.inputValue(), v0, 'the drag moved it');
      await check('after a drag');
      await inp.dispatchEvent('dblclick'); await P.keyboard.type('200'); await P.keyboard.press('Enter');
      assert.match(await P.evaluate(() => document.querySelector('#r_xtonepitch').closest('.row').querySelector('output').textContent), /200/, 'the typed value took');
      await check('after a typed value');
      const before = await P.evaluate(s => [...document.querySelectorAll(s)].map(i => i.value).join(), SYN);
      await app(P, 'presetStep(1); 0'); await P.waitForTimeout(600);
      assert.notEqual(await P.evaluate(s => [...document.querySelectorAll(s)].map(i => i.value).join(), SYN), before, 'the preset changed sliders');
      await check('after a preset');
      await app(P, 'undoStep(-1); 0'); await check('after Undo');
      await app(P, 'select(1); 0'); await check('after a pad switch');
      await app(P, 'select(9); 0'); await check('on a synth pad');
      assert.deepEqual(takeErrors(B.errors), []);
    } finally { await B.close(); }
  });
}

test('475x694 touch: Settings sliders are square too; a finger drag sets one, a swipe up from it scrolls', { skip, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 475, height: 420, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } });
  const P = B.page;
  try {
    await app(P, "sheetGrp.song = 1; setSheet('song')"); await P.waitForTimeout(600);
    const swing = () => P.evaluate(() => { const r = [...document.querySelectorAll('.rlock input[type=range]')].find(x => x.getAttribute('aria-label') === 'Swing'); r.scrollIntoView({ block: 'center' });
      let e = r; while (e && !(e.scrollHeight > e.clientHeight + 2 && /auto|scroll/.test(getComputedStyle(e).overflowY))) e = e.parentElement;
      const q = r.getBoundingClientRect(); return { l: q.left, t: q.top, w: q.width, h: q.height, v: r.value, look: getComputedStyle(r).appearance, top: e ? e.scrollTop : -1 }; });
    let q = await swing(); assert.equal(q.look, 'none');
    const cdp = await B.ctx.newCDPSession(P);
    const tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y, id: 1 }] });
    const y = q.t + q.h / 2;
    await tch('touchStart', q.l + q.w * 0.3, y);
    for (let i = 1; i <= 10; i++) { await tch('touchMove', q.l + q.w * (0.3 + 0.04 * i), y); await P.waitForTimeout(20); }
    await tch('touchEnd'); await P.waitForTimeout(300);
    const a = await swing(); assert.notEqual(a.v, q.v, 'the sideways drag set it');
    assert.deepEqual(await P.evaluate(wrong, '.rlock input[type=range]'), []);
    const yy = a.t + a.h / 2;
    await tch('touchStart', a.l + a.w * 0.5, yy);
    for (let i = 1; i <= 10; i++) { await tch('touchMove', a.l + a.w * 0.5, yy - i * 12); await P.waitForTimeout(16); }
    await tch('touchEnd'); await P.waitForTimeout(500);
    const b = await P.evaluate(() => { const r = [...document.querySelectorAll('.rlock input[type=range]')].find(x => x.getAttribute('aria-label') === 'Swing'); let e = r; while (e && !(e.scrollHeight > e.clientHeight + 2 && /auto|scroll/.test(getComputedStyle(e).overflowY))) e = e.parentElement; return { v: r.value, top: e.scrollTop }; });
    assert.equal(b.v, a.v, 'the swipe did not change it'); assert.ok(b.top > a.top + 20, 'the sheet scrolled: ' + a.top + ' -> ' + b.top);
  } finally { await B.close(); }
});
