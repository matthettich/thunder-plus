// CABLE TAPS ON TOUCH (5 Dec 2026, build 764; owner on a Fold: "Double tapping a cable in seems to open the menu, would like to make that less finicky").
// Cause: two quick taps on a patched input = pick the cable up, then drop it on empty space; the browser then sent a dblclick to the background, which
// opened "Find a module" (the quick-add menu). On touch a menu now needs a long press (500 ms, cancelled by moving more than 8 px), never a double tap;
// a mouse keeps its double-click / right-click. The checks below read both editors' source; the run in a real page (touch and mouse) is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), http = require('http');
const H = require('./helpers');
for (const ed of ['chains', 'waves']) {
  const src = H.read(ed + '/index.html');
  test(ed + ': the background dblclick (Find a module) ignores a finger and a pen', () => {
    const m = src.match(/ws\.addEventListener\('dblclick', e => \{[\s\S]*?quickAddAt\(e\.clientX, e\.clientY\);\n\}\);/);
    assert.ok(m, 'the dblclick handler is gone');
    assert.match(m[0], /if \(fingerNow\(e\)\)\{ e\.preventDefault\(\); return; \}/);   // (build 774: fingerNow = the last press was a finger, or one went down within 1 s, or the browser says touch)
    assert.ok(m[0].indexOf('fingerNow') < m[0].indexOf('quickAddAt'), 'the finger test comes before the menu opens');
    assert.match(src, /window\.addEventListener\('pointerdown', e => \{ lastDownFinger = isFinger\(e\); if \(lastDownFinger\) lastTouchAt = performance\.now\(\); \}, true\);/);
  });
  test(ed + ': the long press is 500 ms with an 8 px slop; a tap on a port may wander 16 px; the port hit area is 32 px or more on touch', () => {
    assert.match(src, /const LP_MS = 500, LP_SLOP = 8, TOUCH_SLIDE_PX = 8;/);
    assert.match(src, /const JACK_TAP_PX = 16;/);
    assert.match(src, /ev\.type === 'pointerup' && Math\.hypot\(ev\.clientX - sx, ev\.clientY - sy\) < JACK_TAP_PX/);
    assert.match(src, /@media \(pointer: coarse\)\{[\s\S]*?\.jack::before\{content:''; position:absolute; inset:-9px;/);   // 20 + 18 = 38 px (a gate jack: 15 + 22 = 37)
  });
  test(ed + ': a finger held on a port gets no browser contextmenu; a mouse right-click still does', () => {
    assert.match(src, /e\.target\.closest\('\.jack, \.port'\) && fingerNow\(e\)\) return;/);   // (build 774: the whole port row)
    assert.match(src, /hit\.addEventListener\('dblclick', ev => \{ ev\.stopPropagation\(\); ev\.preventDefault\(\); cableDblAt/, 'a mouse double-click on a cable still removes it');
  });
}
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: two quick taps on a patched input are two taps (no menu); a long press opens the cable menu; a mouse double-click still opens Find a module', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 240000 }, async () => {
  const { chromium } = await import(PW);
  const srv = http.createServer((q, r) => { let p = decodeURIComponent(new URL(q.url, 'http://x').pathname); if (p.endsWith('/')) p += 'index.html';
    fs.readFile(path.join(H.ROOT, path.normalize(p)), (e, d) => { if (e) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': p.endsWith('.html') ? 'text/html' : p.endsWith('.js') ? 'text/javascript' : p.endsWith('.wasm') ? 'application/wasm' : 'application/octet-stream' }); r.end(d); }); });
  await new Promise(ok => srv.listen(0, ok));
  const b = await chromium.launch({ executablePath: ['/usr/bin/google-chrome'].find(f => fs.existsSync(f)) });
  try {
    for (const ed of ['chains', 'waves']) {
      const open = async touch => {
        const c = await b.newContext({ viewport: { width: 1000, height: 760 }, hasTouch: touch, isMobile: touch }), page = await c.newPage();
        const errs = []; page.on('pageerror', e => errs.push(e.message));
        await page.goto(`http://localhost:${srv.address().port}/${ed}/index.html`); await page.waitForTimeout(2500);
        return { c, page, errs, cdp: touch ? await c.newCDPSession(page) : null };
      };
      // the end of the first cable whose input is on screen, the middle of that cable
      const spots = page => page.evaluate(() => {
        for (const h of document.querySelectorAll('svg.cables path.hit')) {
          const L = h.getTotalLength(), m = h.getScreenCTM(), pt = l => { const p = h.getPointAtLength(l).matrixTransform(m); return [p.x, p.y]; };
          const e = pt(L), mid = pt(L / 2), jk = document.elementFromPoint(e[0], e[1]);
          if (e[0] > 20 && e[0] < innerWidth - 20 && e[1] > 20 && e[1] < innerHeight - 20 && jk && jk.closest('.jack')) { const r = jk.closest('.jack').getBoundingClientRect(); return { end: [r.left + r.width / 2, r.top + r.height / 2], mid, n: document.querySelectorAll('svg.cables path.hit').length }; }
        }
        return null;
      });
      const menuOpen = page => page.evaluate(() => { const m = document.getElementById('ctxmenu'); return !m.hidden ? m.textContent : ''; });
      const T = { touch: async (cdp, type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y, id: 1 }] }) };
      // touch: two quick taps on a patched input
      { const { c, page, errs, cdp } = await open(true); const s = await spots(page); assert.ok(s, ed + ': no patched input on screen'); const [x, y] = s.end;
        for (let i = 0; i < 2; i++) { await T.touch(cdp, 'touchStart', x, y); await page.waitForTimeout(40); await T.touch(cdp, 'touchEnd'); await page.waitForTimeout(90); }
        await page.waitForTimeout(700);
        assert.equal(await menuOpen(page), '', ed + ': two quick taps on a patched input opened a menu');
        assert.equal((await spots(page)).n, s.n, ed + ': pick up, then drop on the same jack puts the cable back');
        // a long press on the cable opens its menu
        await T.touch(cdp, 'touchStart', s.mid[0], s.mid[1]); await page.waitForTimeout(250); assert.equal(await menuOpen(page), '', ed + ': 250 ms is not a long press');
        await page.waitForTimeout(450); await T.touch(cdp, 'touchEnd'); assert.match(await menuOpen(page), /Remove cable/, ed + ': a long press on a cable opens its menu');
        assert.deepEqual(errs, []); await c.close(); }
      // touch: a finger that moves more than 8 px does not open the menu
      { const { c, page, cdp } = await open(true); const s = await spots(page);
        await T.touch(cdp, 'touchStart', s.mid[0], s.mid[1]); await page.waitForTimeout(100); await T.touch(cdp, 'touchMove', s.mid[0] + 14, s.mid[1] + 14); await page.waitForTimeout(700); await T.touch(cdp, 'touchEnd');
        assert.equal(await menuOpen(page), '', ed + ': a finger that moved 14 px is a drag, not a long press'); await c.close(); }
      // mouse: a double-click on the empty background still opens Find a module
      { const { c, page, errs } = await open(false); const bg = await page.evaluate(() => { const ws = document.getElementById('ws') || document.querySelector('.ws'); for (let y = innerHeight - 40; y > 120; y -= 20) for (let x = 60; x < innerWidth - 60; x += 20){ const u = document.elementFromPoint(x, y); if (u && !u.closest('.node, .hint, .hit, .decor, .dock, .bend, button, input, select, textarea, .ctxmenu') && ws && ws.contains(u)) return [x, y]; } return null; });
        assert.ok(bg, ed + ': no empty background on screen'); await page.mouse.dblclick(bg[0], bg[1]); await page.waitForTimeout(200);
        assert.ok(await page.evaluate(() => !!document.querySelector('#ctxmenu:not([hidden]) .qainp')), ed + ': a mouse double-click on the background opens Find a module');
        assert.deepEqual(errs, []); await c.close(); }
    }
  } finally { await b.close(); srv.close(); }
});
