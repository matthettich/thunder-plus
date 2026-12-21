// FAST DOUBLE-CLICK ON AN EMPTY ARRANGE / SONG CELL (14 Dec 2026, owner, Windows desktop: slowly it makes the phrase, quickly the cursor jumped to another track).
// The first click redraws Arrange (cursor, scroll, the phrase beside it), so the cell under the pointer for the second press may be another one. A second mouse press within 450 ms and 6 px of the first is the first
// press's cell. The cause on the owner's machine could not be reproduced here (the double-click works in a plain headless run); the real-page test moves the grid between the clicks, which is the failure it guards.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const src = H.read('index.html');

test('source: the Arrange press remembers the first press of a mouse double-click (450 ms, 6 px) and reuses its cell', () => {
  assert.ok(src.includes('let arrPress = null, arrDownMemo = null;'));
  assert.ok(src.includes("if (e.pointerType === 'mouse' && !e.altKey){ const now = performance.now(), m = arrDownMemo;"));
  assert.ok(src.includes('now - m.at < 450 && Math.hypot(e.clientX - m.cx, e.clientY - m.cy) <= 6){ y = m.y; t = m.t; arrDownMemo = null; }'));
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
for (const screen of ['song', 'phrase']) {
  test(`in a real page (${screen} with Arrange): a fast double-click on an empty cell makes the phrase on that cell even when the grid moves between the clicks`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: 1400, height: 900 }), song = fs.readFileSync(path.join(__dirname, '..', 'sounds/ELECTRO.thunder'), 'utf8');
    try {
      await app(B.page, `window.__seqTest.load(${JSON.stringify(song)}, 'ELECTRO.thunder')`); await B.page.waitForTimeout(600);
      await app(B.page, `S.song[1][3] = -1; S.song[2][3] = -1; setView('tracker'); go(${JSON.stringify(screen)}); cs.song.y = 0; arrSig = ''; draw(); 0`); await B.page.waitForTimeout(400);
      const cell = JSON.parse(await app(B.page, `(() => { const b = arrGrid.querySelector('b[data-y="1"][data-t="3"]'), r = b.getBoundingClientRect(); return JSON.stringify({x: r.x + r.width / 2, y: r.y + r.height / 2, h: r.height}); })()`));
      // the grid moves under the pointer between the clicks (Arrange redrawn / scrolled by the first click): one row down. Set by the
      // first click's own pointerup in the page (18 Dec: a round trip to the page between the clicks could outlast the 450 ms window on a busy CI runner)
      await app(B.page, `addEventListener('pointerup', () => setTimeout(() => { arrGrid.style.transform = 'translateY(${cell.h}px)'; }, 0), {capture:true, once:true}); 0`);
      // the page's clock is held still across the two presses and moved 60 ms between them, so the 450 ms window does not depend on how fast this runner relays the mouse calls (20 Dec)
      await app(B.page, `(() => { const real = performance.now.bind(performance); window.__pnReal = performance.now; window.__pnT = real(); performance.now = () => window.__pnT; })()`);
      await B.page.mouse.move(cell.x, cell.y); await B.page.mouse.down({ clickCount: 1 }); await B.page.mouse.up({ clickCount: 1 });
      await app(B.page, `window.__pnT += 60; 0`);
      await B.page.mouse.down({ clickCount: 2 }); await B.page.mouse.up({ clickCount: 2 });
      await app(B.page, `performance.now = window.__pnReal; 0`); await B.page.waitForTimeout(400);
      await app(B.page, `arrGrid.style.transform = ''; 0`);
      assert.ok(await app(B.page, `S.song[1][3] >= 0`), 'the phrase was made on the cell that was clicked');
      assert.equal(await app(B.page, `S.song[2][3]`), -1, 'and not on the cell that slid under the pointer');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
