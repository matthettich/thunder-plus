// The stage beside the grid (KEYS, or the dogs) stops above Pattern view's sideways scrollbar. A classic scrollbar (Windows)
// takes the grid's bottom strip, and the stage was laid out at the grid's full height, over it. The rules are pinned as text;
// the real-page run is opt-in (TP_BROWSER_TESTS=1) and keeps headless Chrome's scrollbars on.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), http = require('http');
const H = require('./helpers');
const src = H.read('index.html');

test('the stage room leaves out the grid’s sideways scrollbar, and is re-placed when the bar comes or goes', () => {
  assert.match(src, /h:gr\.height - \(asg \? 0 : grid\.offsetHeight - grid\.clientHeight\), ovf/);
  assert.match(src, /new ResizeObserver\(\(\) => \{ const b = grid\.offsetHeight - grid\.clientHeight; if \(b !== was\)\{ was = b; stageLayout\(\); \} \}\)\.observe\(grid\)/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: the keys end above Pattern view’s scrollbar, and take the full height without one', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  const { chromium } = await import(PW);
  const srv = http.createServer((q, r) => { let p = decodeURIComponent(new URL(q.url, 'http://x').pathname); if (p.endsWith('/')) p += 'index.html';
    fs.readFile(path.join(H.ROOT, path.normalize(p)), (e, d) => { if (e) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': p.endsWith('.html') ? 'text/html' : p.endsWith('.js') ? 'text/javascript' : p.endsWith('.wasm') ? 'application/wasm' : 'application/octet-stream' }); r.end(d); }); });
  await new Promise(ok => srv.listen(0, ok));
  const b = await chromium.launch({ executablePath: ['/usr/bin/google-chrome'].find(f => fs.existsSync(f)), ignoreDefaultArgs: ['--hide-scrollbars'] });
  try {
    const c = await b.newContext({ viewport: { width: 1408, height: 800 } }), page = await c.newPage();
    await page.addInitScript(() => { localStorage.setItem('thunderplus-platform-v1', 'desktop'); localStorage.setItem('thunderplus-welcome-v1', '1'); localStorage.setItem('thunderplus-seen-build', '9999'); });
    await page.goto(`http://localhost:${srv.address().port}/index.html?seqtest=1`); await page.waitForFunction(() => window.__seqTest && window.__seqTest.ev('S.name'), null, { timeout: 30000 });
    await page.waitForTimeout(1500);
    const E = x => page.evaluate(t => window.__seqTest.ev(t), x);
    const look = async () => { await page.waitForTimeout(700); return JSON.parse(await E(`JSON.stringify((()=>{ const g=grid.getBoundingClientRect(), s=$('tStage'), r=s.getBoundingClientRect(); return {shown:!s.hidden, kind:stgKindNow, bar:grid.offsetHeight-grid.clientHeight, stage:r.bottom, barTop:g.top+grid.clientHeight, grid:g.bottom}; })())`)); };
    // three tracks: they fit beside the keys, and the room past the last one makes the grid scroll sideways
    await E(`(()=>{ for (const r of S.song) for (let t = 3; t < r.length; t++) r[t] = -1; songVer++; tv='phrase'; setPhStage('keys'); pvGo(0,0,null,3); draw(); })()`);
    let l = await look(); assert.ok(l.shown && l.kind === 'piano', JSON.stringify(l)); assert.ok(l.bar > 0, 'a classic scrollbar is there');
    assert.ok(l.stage <= l.barTop + 0.5, 'the keys end above the scrollbar: ' + JSON.stringify(l));
    await E(`grid.style.overflowX = 'hidden'`);   // the bar goes with no draw
    l = await look(); assert.equal(l.bar, 0); assert.ok(Math.abs(l.stage - l.grid) < 0.5, 'no bar, full height: ' + JSON.stringify(l));
    await E(`grid.style.overflowX = ''`);
    l = await look(); assert.ok(l.bar > 0 && l.stage <= l.barTop + 0.5, JSON.stringify(l));
  } finally { await b.close(); srv.close(); }
});
