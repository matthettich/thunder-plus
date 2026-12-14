// SONG TAB (14 Dec 2026, owner): one click on SONG opens the Phrase screen with Arrange beside it; a second click, while it is there, opens the Song screen.
// Where Arrange cannot show (Phone setup, passport layout, ARRANGE off, a window too narrow for it) one click opens Song, as before. Keys (SHIFT+▲▼, Alt+A) still go through go().
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');

test('source: the SONG tab (and only it) goes through songTabClick; the other tabs and the keys still call go()', () => {
  assert.ok(src.includes("b.addEventListener('click', () => v === 'song' ? songTabClick() : go(v))"));
  const f = src.match(/function songTabClick\(\)\{[\s\S]*?\n\}\n/)[0];
  for (const bit of ["if (tv === 'song') return go('song')", "if (shown()) return go('song')", "arrMode > 0 && !isMobile() && !ppActive()", "go('phrase'); if (shown()) return;"]) assert.ok(f.includes(bit), bit);
  assert.ok(f.trim().endsWith("go('song');\n}".trim()) || /go\('song'\);\s*\n\}/.test(f), 'ends on Song when Arrange cannot show');
  assert.ok(src.includes("$('tMap').querySelectorAll('[data-v]').forEach(b => b.addEventListener('click', () => go(b.dataset.v)));"), 'the phone map is unchanged');
});

test('source: on a computer the SONG tab is not taken by apTabSong (it used to give Arrange the keys on the second click)', () => {
  assert.ok(src.includes("if (e.currentTarget === $('tTabs') && !isMobile() && !ppActive()) return;"));
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
for (const [name, opts, expect] of [['computer 1400x900', { width: 1400, height: 900 }, ['phrase', 'song']], ['Phone setup 344x780', { width: 344, height: 780, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }, ['song', 'song']]]) {
  test(`in a real page (${name}): click SONG from the Mixer -> ${expect[0]}${expect[0] === 'phrase' ? ' with Arrange showing' : ''}; click again -> ${expect[1]}`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts);
    try {
      await app(B.page, `setView('tracker'); go('mixer'); draw(); 0`); await B.page.waitForTimeout(300);
      const click = async () => { await B.page.evaluate(() => document.querySelector('#tTabs button[data-v="song"]').click()); await B.page.waitForTimeout(300); };
      await click(); assert.equal(await app(B.page, 'tv'), expect[0]);
      if (expect[0] === 'phrase') assert.equal(await app(B.page, 'arrEl.offsetWidth > 0'), true, 'Arrange is showing beside the phrase');
      await click(); assert.equal(await app(B.page, 'tv'), expect[1]);
      await click(); assert.equal(await app(B.page, 'tv'), 'song', 'on Song a click stays on Song');
      await app(B.page, `go('mixer'); 0`); await B.page.keyboard.press('Shift+ArrowUp'); await B.page.waitForTimeout(200);   // keys keep their own routes: no assertion on where, only that nothing throws
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
