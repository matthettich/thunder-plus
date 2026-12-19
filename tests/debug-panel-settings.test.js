// DEBUG PANEL FROM SETTINGS (build 756, owner 5 Dec: "hide the debug target, open the debug panel from the bottom of Settings"). The Android app's debug panel
// (its "≡" tab) belongs to the shell; the page keeps a saved tick for the tab (default OFF) and sends it to the shell, and Settings > App > Diagnostics has an
// Open debug panel row that shows the report with a Copy button. Source pins always; real-page run (1440x900 and 380x800) opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html'), sw = H.read('sw.js');
test('source: the tick is saved like the other settings (localStorage, default OFF) and sent to the shell, never a browser-only API', () => {
  assert.match(src, /const DBG_TAB_KEY = 'thunderplus-dbgtab-v1';/);
  assert.match(src, /var dbgTabOn = \(\(\) => \{ try \{ return localStorage\.getItem\(DBG_TAB_KEY\) === '1'; \} catch\(e\)\{ return false; \} \}\)\(\);/, 'default hidden');
  assert.match(src, /function setDbgTab\(on\)\{ dbgTabOn = !!on; try \{ localStorage\.setItem\(DBG_TAB_KEY, dbgTabOn \? '1' : '0'\); \} catch\(e\)\{ tpLog\('debug tab setting save', e\); \} dbgTabSend\(\); \}/);
  assert.match(src, /dbgShell\(\{t:'debug\.tab', show: dbgTabOn\}\)/); assert.match(src, /dbgShell\(\{t:'debug\.open'\}\)/);
  assert.match(src, /tc\.on\('bridge', dbgTabSend\)/, 'sent again when the bridge comes up');
});
test('source: Settings > App ends with Diagnostics: the tick row, then the Open debug panel row, after Storage', () => {
  const a = src.indexOf('<h3>Storage</h3>'), b = src.indexOf('<h3>Diagnostics</h3>'), c = src.indexOf('id="ckDbgTab"'), d = src.indexOf('id="dbgOpen"'), e = src.indexOf('</section>', d);
  assert.ok(a > 0 && b > a && c > b && d > c && e > d, 'order');
  assert.doesNotMatch(src.slice(d, e).replace(/<\/div>\s*$/, ''), /<h3>/, 'nothing after it in App');
  assert.ok(src.indexOf('id="pApp"') < a && src.slice(0, a).lastIndexOf('<section') === src.indexOf('<section class="band grey" id="pApp"'), 'inside #pApp');
  assert.ok(src.indexOf('GLOBAL_SECS = [') > 0 && /\['pApp', 'App'\]\];\s*\/\/ the Kit/.test(src), 'App is the last section of the menu');
});
test('source: the Settings search finds both rows (they are .btnrow / label.cb rows in #pApp; the words debug, report, copy are in the text or title)', () => {
  assert.match(src, /<div class="btnrow" id="dbgTabRow" hidden><label class="cb" title="[^"]*"><input type="checkbox" id="ckDbgTab">Show the debug panel tab \(app\)<\/label><\/div>/);
  assert.match(src, /<button type="button" id="dbgOpen" title="[^"]*report to copy[^"]*">Open debug panel \(copy report\)<\/button>/);
});
test('source: the report is one function shared with Copy report; the sheet reuses sheetShell', () => {
  assert.match(src, /function pbReportText\(\)\{/); assert.match(src, /async function pbCopy\(\)\{\s*const txt = pbReportText\(\);/);
  assert.match(src, /function debugSheet\(\)\{\s*const sh = sheetShell\('ssh', 'Debug panel'/);
});
test('build 756: BUILD, the service-worker cache and the core URL agree, and CHANGES leads with 756', () => {
  assert.ok(+/const BUILD = (\d+);/.exec(src)[1] >= 756);
  const b = +/const BUILD = (\d+);/.exec(src)[1];
  assert.ok(sw.includes("'thunderplus-v" + b + "'")); assert.ok(sw.includes('core/seq-core.js?v=' + b + '-'));
  assert.match(src, /const CHANGES = \[\n\s*\[\d+, '\d+ Dec', \[/); assert.match(src, /\[756, '5 Dec', \['Settings > App has a new Diagnostics part/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 };
for (const [name, o] of [['computer 1440x900', { width: 1440, height: 900 }],
  ['folded phone 380x800', { width: 380, height: 800, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }]]) {
  test('in a real page (' + name + '): the row opens the debug sheet with the report and Copy; the tick hides / shows the tab, is saved, and is found by search', opt, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(o), p = B.page;
    try {
      // an app shell: a thunderCore stand-in that records what the page sends (the real one is Android's shim)
      await p.evaluate(() => { window.__sent = []; window.thunderCore = { send: m => window.__sent.push(JSON.stringify(m)), on() {}, host: 'test' }; });
      await p.click('#bSet'); await p.waitForTimeout(400);
      assert.equal(await app(p, 'dbgTabOn'), false, 'default: the tab is hidden');
      const vis = id => p.evaluate(i => { const e = document.getElementById(i); if (!e) return false; const r = e.getBoundingClientRect(); return !e.closest('[hidden]') && r.width > 0 && r.height > 0; }, id);
      await p.evaluate(() => { document.getElementById('dbgOpen').scrollIntoView({ block: 'center' }); });
      assert.ok(await vis('ckDbgTab'), 'the tick shows once a shell is there'); assert.ok(await vis('dbgOpen'));
      const last = await p.evaluate(() => { const b = document.getElementById('gsetBody'); const kids = [...b.children].filter(c => !c.hidden && c.getBoundingClientRect().height > 0); return kids[kids.length - 1].id; });
      assert.equal(last, 'pApp', 'App is the bottom of the menu');
      const fits = await p.evaluate(() => { const r = document.getElementById('dbgOpen').getBoundingClientRect(); return r.left >= 0 && r.right <= innerWidth && r.height >= 24; });
      assert.ok(fits, 'the button is inside the screen');
      await p.evaluate(() => { document.getElementById('ckDbgTab').click(); });
      assert.equal(await app(p, 'dbgTabOn'), true); assert.equal(await p.evaluate(() => localStorage.getItem('thunderplus-dbgtab-v1')), '1');
      assert.ok((await p.evaluate(() => window.__sent)).includes('{"t":"debug.tab","show":true}'));
      await p.evaluate(() => { document.getElementById('ckDbgTab').click(); });
      assert.equal(await p.evaluate(() => localStorage.getItem('thunderplus-dbgtab-v1')), '0'); assert.ok((await p.evaluate(() => window.__sent)).includes('{"t":"debug.tab","show":false}'));
      // search finds both rows
      await p.fill('#gsetQ', 'debug'); await p.waitForTimeout(300);
      const hits = await p.evaluate(() => [...document.querySelectorAll('#gsetRes .gsline')].map(b => b.textContent));
      assert.ok(hits.some(t => /Show the debug panel tab/.test(t)), 'search finds the tick: ' + hits.join(' | ')); assert.ok(hits.some(t => /Open debug panel/.test(t)), 'search finds the row');
      await p.fill('#gsetQ', 'report'); await p.waitForTimeout(300);
      assert.ok(await p.evaluate(() => [...document.querySelectorAll('#gsetRes .gsline')].some(b => /Open debug panel/.test(b.textContent))), 'search "report" finds the row');
      await p.fill('#gsetQ', ''); await p.waitForTimeout(200);
      await p.evaluate(() => document.getElementById('dbgOpen').click()); await p.waitForTimeout(600);
      assert.ok((await p.evaluate(() => window.__sent)).includes('{"t":"debug.open"}'));
      const sheet = await p.evaluate(() => { const r = document.querySelector('.pbs .dbgrep'); if (!r) return null; const b = r.closest('.pbox').getBoundingClientRect(); return { txt: r.textContent, ok: b.left >= 0 && b.right <= innerWidth + 1, copy: !!document.querySelector('.pbs .dbgbar button') }; });
      assert.ok(sheet, 'the debug sheet opened'); assert.match(sheet.txt, /^Thunder Plus build \d{3,}/); assert.ok(sheet.ok, 'inside the screen'); assert.ok(sheet.copy, 'Copy report button');
      assert.equal(await p.evaluate(() => document.getElementById('gset').hidden), true, 'Settings closed behind it');
      await p.keyboard.press('Escape'); await p.waitForTimeout(200);
      assert.equal(await p.evaluate(() => !!document.querySelector('.pbs .dbgrep')), false, 'Escape closes it');
    } finally { await B.close(); }
  });
}

test('in a real page (web, no app shell, 380x800): no tick (there is no tab), the Open debug panel row is there and opens the sheet', opt, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 380, height: 800, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }), p = B.page;
  try {
    await p.click('#bSet'); await p.waitForTimeout(400);
    assert.equal(await p.evaluate(() => document.getElementById('dbgTabRow').hidden), true);
    await p.evaluate(() => document.getElementById('dbgOpen').click()); await p.waitForTimeout(500);
    assert.ok(await p.evaluate(() => !!document.querySelector('.pbs .dbgrep')));
  } finally { await B.close(); }
});
