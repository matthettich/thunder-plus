// SONG TAB (14 Dec 2026, owner): one click on SONG opens the Phrase screen with Arrange beside it; a second click, while it is there, opens the Song screen.
// Where Arrange cannot show (Phone setup, passport layout, ARRANGE off, a window too narrow for it) one click opens Song, as before. Keys (SHIFT+▲▼, Alt+A) still go through go().
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');

test('source: the SONG tab (and only it) goes through songTabClick; the other tabs and the keys still call go()', () => {
  assert.ok(src.includes("b.addEventListener('click', () => v === 'song' ? songTabClick() : go(v))"));
  const f = src.match(/function songTabClick\(\)\{[\s\S]*?\n\}\n/)[0];
  for (const bit of ["if (tv === 'song' || apF === 'arr') return go('song')", "apFocus('arr', true)", "if (shown()){ if (!take()) go('song'); return; }", "arrMode > 0 && !ppActive()", "go('phrase'); if (shown()){ take(); return; }"]) assert.ok(f.includes(bit), bit);
  assert.ok(f.trim().endsWith("go('song');\n}".trim()) || /go\('song'\);\s*\n\}/.test(f), 'ends on Song when Arrange cannot show');
  assert.ok(src.includes("$('tMap').querySelectorAll('[data-v]').forEach(b => b.addEventListener('click', () => go(b.dataset.v)));"), 'the phone map is unchanged');
});

test('source: the SONG tab is not taken by apTabSong any more (build 823: not on the Phone setup either); the side panel map still is', () => {
  assert.ok(src.includes("if (e.currentTarget === $('tTabs')) return;"));
  assert.ok(src.includes("$('tTabs').addEventListener('click', apTabSong, true); $('tMap').addEventListener('click', apTabSong, true);"));
});
test('source: fgScr goes to Song itself, so SCR ▶ never stops on SONG\'s first click', () => {
  assert.ok(src.includes("if (bs[i].dataset.v === 'song') go('song'); else bs[i].click();"));
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
for (const [name, opts, expect] of [['computer 1400x900', { width: 1400, height: 900 }, ['phrase', 'song']], ['Phone setup 344x780 (passport)', { width: 344, height: 780, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }, ['song', 'song']], ['Phone setup 476x1000 (folded)', { width: 476, height: 1000, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }, ['song', 'song']], ['Phone setup 880x1000 (unfolded)', { width: 880, height: 1000, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }, ['phrase', 'song']]]) {
  test(`in a real page (${name}): click SONG from the Mixer -> ${expect[0]}${expect[0] === 'phrase' ? ' with Arrange showing' : ''}; click again -> ${expect[1]}`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts);
    try {
      await app(B.page, `setView('tracker'); go('mixer'); draw(); 0`); await B.page.waitForTimeout(300);
      const click = async () => { await B.page.evaluate(() => document.querySelector('#tTabs button[data-v="song"]').click()); await B.page.waitForTimeout(300); };
      await click(); assert.equal(await app(B.page, 'tv'), expect[0]);
      if (expect[0] === 'phrase') {
        assert.equal(await app(B.page, 'arrEl.offsetWidth > 0'), true, 'Arrange is showing beside the phrase');
        assert.equal(await app(B.page, 'apF'), 'arr', 'the first click gives Arrange the keys (27 Dec)');
        await B.page.keyboard.press('ArrowDown'); await B.page.waitForTimeout(150); assert.equal(await app(B.page, 'apF'), 'arr');
      }
      await click(); assert.equal(await app(B.page, 'tv'), expect[1]);
      await click(); assert.equal(await app(B.page, 'tv'), 'song', 'on Song a click stays on Song');
      if (expect[0] === 'phrase') {   // on Phrase with the phrase holding the keys: again Arrange first, then Song; on another screen with Arrange holding the keys: one click to Song
        await app(B.page, `go('phrase'); 0`); await B.page.waitForTimeout(200); assert.equal(await app(B.page, 'apF'), null);
        await click(); assert.equal(await app(B.page, `tv + ' ' + apF`), 'phrase arr');
        await app(B.page, `go('mixer'); apFocus('arr', true); draw(); 0`); await B.page.waitForTimeout(200);
        await click(); assert.equal(await app(B.page, `tv + ' ' + apF`), 'song null');
      }
      await app(B.page, `go('mixer'); 0`); await B.page.keyboard.press('Shift+ArrowUp'); await B.page.waitForTimeout(200);   // keys keep their own routes: no assertion on where, only that nothing throws
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}

test('in a real page (Phone setup 1000x700 landscape, Flat grip): SCR ▶ from the tab before SONG lands on Song, and every press moves on (never stuck)', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1000, height: 700, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1' } });
  try {
    await app(B.page, `setView('tracker'); go('mixer'); draw(); 0`); await B.page.waitForTimeout(300);
    assert.equal(await app(B.page, `document.documentElement.dataset.unfold`), 'flatgrip');
    const seen = [];
    for (let k = 0; k < 12; k++) {
      const before = await app(B.page, 'tv');
      await B.page.evaluate(() => document.getElementById('fgScrNext').click()); await B.page.waitForTimeout(250);
      const after = await app(B.page, 'tv'); seen.push(after); assert.notEqual(after, before, 'SCR ▶ moved on from ' + before + ' (seen ' + seen.join(',') + ')');
    }
    assert.ok(seen.includes('song'), 'the cycle reaches Song: ' + seen.join(','));
    // SCR ◀ onto Song too
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
