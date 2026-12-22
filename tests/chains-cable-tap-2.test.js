// CABLE TAPS ON TOUCH, round 2 (5 Dec 2026, build 774; owner on a Fold, after build 764: "a menu still opened" on two quick taps on a patched input).
// What 764 did not cover: in a COLLAPSED module (and for a modulation stub) only patched ports are drawn. Tap 1 picks the cable up, which un-patches the port, and the module
// laid itself out again at once (compactAll): the port row was gone, so tap 2 landed on the module body (or the background) instead of the jack. That tap was not "on a jack", so:
// the cable was dropped on empty space and lost ("Cable removed"), the long-press timer (the long press skips ports only) ran on the module, and a browser `contextmenu` from a
// finger held there (guarded for `.jack` only) opened the module menu. Now the layout is held while a cable is in the hand (`compactHold`, in both editors; one compactAll when it lets go),
// a finger's long press and browser contextmenu skip the whole port row (the row is the jack's hit area), and a finger's recent touch (not just the last pointerdown, which a mouse-type
// pointerdown could reset) keeps the browser's dblclick / contextmenu from opening a menu. A mouse keeps its double-click and right-click; a double tap on a cable LINE still removes it.
// The source checks run always; the run in a real page (collapsed modules, CDP touch, Fold-sized viewport) is opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), http = require('http');
const H = require('./helpers'), { editorPage } = require('./helpers/editor-page');
for (const ed of ['chains', 'waves']) {
  const src = H.read(ed + '/index.html');
  test(ed + ': the layout is held while a cable is in the hand', () => {
    assert.match(src, /let compactHold = false;/);
    assert.match(src, /function compactAll\(\)\{\s*if \(compactHold\) return;/);
    const E = editorPage(ed), jack = E.nodeEl('m1').querySelectorAll('.jack').find(j => j.dataset.dir === 'out'); assert.equal(E.ev('compactHold'), false);   // (run, not read: build 861)
    E.fire(jack, 'pointerdown'); assert.equal(E.ev('!!drag && compactHold'), true, 'held from the press on a jack'); E.ev('drag.cancel()'); assert.equal(E.ev('drag || compactHold'), false, 'and let go with the cable');
    assert.match(src, /const d = drag; drag = null; d\.el\.g\.remove\(\); autoPanV = \[0, 0\];\n\s*try \{[^\n]*\n[\s\S]*?\} finally \{ (?:MX\.cable\(false\); )?compactHold = false; compactAll\(\); \}/);
    assert.ok(src.indexOf('let compactHold') < src.indexOf('function compactAll'), 'declared before use (no temporal dead zone at load)');
  });
  test(ed + ': a finger\'s long press and browser contextmenu skip the whole port row; a recent touch is not forgotten by a mouse-type pointerdown', () => {
    assert.match(src, /if \(t\.closest\('\.jack, \.port, select,/);
    assert.match(src, /e\.target\.closest\('\.jack, \.port'\) && fingerNow\(e\)/);
    assert.match(src, /let lastTouchAt = -1e9;/);
    assert.match(src, /const fingerNow = e => lastDownFinger \|\| performance\.now\(\) - lastTouchAt < 1000 \|\| !!\(e && e\.sourceCapabilities && e\.sourceCapabilities\.firesTouchEvents\);/);
    assert.match(src, /window\.addEventListener\('pointerdown', e => \{ lastDownFinger = isFinger\(e\); if \(lastDownFinger\) lastTouchAt = performance\.now\(\); \}, true\);/);
    const m = src.match(/ws\.addEventListener\('dblclick', e => \{[\s\S]*?quickAddAt\(e\.clientX, e\.clientY\);\n\}\);/);
    assert.ok(m && /if \(fingerNow\(e\)\)\{ e\.preventDefault\(\); return; \}/.test(m[0]), 'the background dblclick ignores a recent touch');
    assert.match(src, /hit\.addEventListener\('dblclick', ev => \{ ev\.stopPropagation\(\); ev\.preventDefault\(\); cableDblAt/, 'a double-click on a cable line still removes it');
  });
}
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page, collapsed modules: two quick taps on a patched input put the cable back (tap 2 lands on the jack); a second tap held 700 ms opens no menu; a mouse double-click still works', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 400000 }, async () => {
  const { chromium } = await import(PW);
  const srv = http.createServer((q, r) => { let p = decodeURIComponent(new URL(q.url, 'http://x').pathname); if (p.endsWith('/')) p += 'index.html';
    fs.readFile(path.join(H.ROOT, path.normalize(p)), (e, d) => { if (e) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': p.endsWith('.html') ? 'text/html' : p.endsWith('.js') ? 'text/javascript' : p.endsWith('.wasm') ? 'application/wasm' : p.endsWith('.json') ? 'application/json' : 'application/octet-stream' }); r.end(d); }); });
  await new Promise(ok => srv.listen(0, ok));
  const b = await chromium.launch({ executablePath: ['/usr/bin/google-chrome'].find(f => fs.existsSync(f)) });
  const UA = 'Mozilla/5.0 (Linux; Android 14; SM-F956B) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/158.0.0.0 Mobile Safari/537.36';
  try {
    for (const ed of ['chains', 'waves']) {
      const open = async touch => {
        const c = await b.newContext({ viewport: { width: 884, height: 1000 }, hasTouch: touch, isMobile: touch, deviceScaleFactor: 2, userAgent: touch ? UA : undefined }), page = await c.newPage();
        const errs = []; page.on('pageerror', e => errs.push(e.message));
        await page.goto(`http://localhost:${srv.address().port}/${ed}/index.html`); await page.waitForTimeout(2200);
        await page.keyboard.press('Alt+KeyC'); await page.waitForTimeout(500);   // collapse every module: only patched ports are drawn
        await page.evaluate(() => { window.__downs = []; window.addEventListener('pointerdown', e => window.__downs.push(e.target.closest && e.target.closest('.jack') ? 'jack' : (e.target.className && e.target.className.baseVal !== undefined ? e.target.className.baseVal : String(e.target.className || e.target.tagName))), true); });
        return { c, page, errs, cdp: touch ? await c.newCDPSession(page) : null };
      };
      const ends = page => page.evaluate(() => [...document.querySelectorAll('svg.cables path.hit')].map((h, i) => { const L = h.getTotalLength(), m = h.getScreenCTM(), p = h.getPointAtLength(L).matrixTransform(m), jk = document.elementFromPoint(p.x, p.y), j = jk && jk.closest('.jack');
        if (!j || j.dataset.dir !== 'in') return null; const r = j.getBoundingClientRect(); return { i, x: r.left + r.width / 2, y: r.top + r.height / 2, port: j.dataset.port, n: document.querySelectorAll('svg.cables path.hit').length }; }).filter(Boolean));
      const menu = page => page.evaluate(() => { const m = document.getElementById('ctxmenu'); return !m.hidden ? m.textContent.slice(0, 60) : ''; });
      const T = (cdp, type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y, id: 1 }] });
      let tried = 0;
      for (let k = 0; k < 4; k++) for (const hold2 of [60, 700]) {
        const { c, page, errs, cdp } = await open(true); const list = await ends(page); if (k >= list.length) { await c.close(); continue; }
        const s = list[k]; tried++;
        await T(cdp, 'touchStart', s.x, s.y); await page.waitForTimeout(50); await T(cdp, 'touchEnd'); await page.waitForTimeout(100);
        await T(cdp, 'touchStart', s.x, s.y); await page.waitForTimeout(hold2); await T(cdp, 'touchEnd'); await page.waitForTimeout(900);
        const downs = await page.evaluate(() => window.__downs);
        assert.deepEqual(downs, ['jack', 'jack'], `${ed}: tap 2 on port ${s.port} (cable ${s.i}, hold ${hold2}) landed on ${downs[1]}, not on the jack`);
        assert.equal(await menu(page), '', `${ed}: two quick taps on port ${s.port} (hold ${hold2}) opened a menu`);
        assert.equal((await ends(page))[0] && (await page.evaluate(() => document.querySelectorAll('svg.cables path.hit').length)), s.n, `${ed}: the cable on port ${s.port} was lost`);
        assert.deepEqual(errs, []); await c.close();
      }
      assert.ok(tried >= 2, ed + ': no patched input found to tap');
      // mouse: a double-click on the empty background still opens Find a module; a right-click on a cable still opens its menu
      { const { c, page, errs } = await open(false); const bg = await page.evaluate(() => { for (let y = innerHeight - 60; y > 140; y -= 20) for (let x = 120; x < innerWidth - 60; x += 20) { const e = document.elementFromPoint(x, y); if (e && e.closest && (e.closest('.ws') || e.id === 'ws') && !e.closest('.node, .hint, .hit, .decor, .dock, .bend, button, input, select, textarea, svg path')) return [x, y]; } return null; });
        assert.ok(bg, ed + ': no empty background on screen'); await page.mouse.dblclick(bg[0], bg[1]); await page.waitForTimeout(200);
        assert.ok(await page.evaluate(() => !!document.querySelector('#ctxmenu:not([hidden]) .qainp')), ed + ': a mouse double-click on the background opens Find a module');
        assert.deepEqual(errs, []); await c.close(); }
    }
  } finally { await b.close(); srv.close(); }
});
