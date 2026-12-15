// KEY AUTO-REPEAT (build 823, owner: a held arrow is ~30 keydowns a second and each one ran a full draw()).
// A repeated (e.repeat) plain / Shift arrow on the Phrase (incl. Pattern view) or Song screen applies its change at once, but draw() only books ONE redraw for the next animation frame while keyCo is on.
// A non-repeat key, keyup and every other caller of draw() still draw synchronously and cancel the booked one.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = require('./helpers').read('index.html');

test('source: draw() books one rAF while keyCo is on, and an ordinary draw cancels it', () => {
  assert.match(src, /var keyCo = false, keyRaf = 0, keyFast = false;/);
  assert.match(src, /function draw\(\)\{\n  if \(keyCo\)\{ if \(arrFast\) keyFast = true; if \(!keyRaf\) keyRaf = requestAnimationFrame\(keyCoDraw\); return; \}\n  if \(keyRaf\)\{ cancelAnimationFrame\(keyRaf\); keyRaf = 0; keyFast = false; \}/);
  assert.match(src, /function keyCoDraw\(\)\{ keyRaf = 0;/);
});
test('source: only a repeated plain / Shift arrow on Phrase or Song turns keyCo on, around the whole tracker key handler, and always turns it off', () => {
  const i = src.indexOf("document.addEventListener('keydown', e0 => {\n  const co = e0.repeat"), j = src.indexOf('function trackerKeyDown(e0){', i);
  assert.ok(i > 0 && j > i);
  const h = src.slice(i, j);
  for (const bit of ["view === 'tracker'", "(tv === 'phrase' || tv === 'song')", '!e0.ctrlKey', '!e0.metaKey', '!e0.altKey', "'ArrowUp'", "'ArrowDown'", "'ArrowLeft'", "'ArrowRight'", 'if (co) keyCo = true;', 'try { trackerKeyDown(e0); } finally { if (co) keyCo = false; }']) assert.ok(h.includes(bit), bit);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
for (const [name, setup, cursor] of [['Pattern view', `go('phrase'); pvSetMode(true); cs.song.y = 0; draw(); 0`, 'cs.phrase.y'], ['Phrase (text)', `go('phrase'); pvSetMode(false); cs.song.y = 0; draw(); 0`, 'cs.phrase.y'], ['Song', `go('song'); draw(); 0`, 'cs.song.y']]) {
  test(`in a real page (${name}): 20 repeated ArrowDown in one frame draw at most twice, the cursor ends where 20 moves leave it, the grid equals a full redraw; a single plain key draws at once`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: 1500, height: 800 }), song = fs.readFileSync(path.join(__dirname, '..', 'sounds/ELECTRO.thunder'), 'utf8');
    try {
      await app(B.page, `window.__seqTest.load(${JSON.stringify(song)}, 'ELECTRO.thunder')`); await B.page.waitForTimeout(600);
      await app(B.page, `setView('tracker'); ${setup}`); await B.page.waitForTimeout(400);
      await app(B.page, `window.__dn = 0; { const f = pvSync; pvSync = function(){ window.__dn++; return f.apply(this, arguments); }; } 0`);   // pvSync runs once per real draw()
      const key = (rep, type = 'keydown') => B.page.evaluate(([rep, type]) => { document.dispatchEvent(new KeyboardEvent(type, {key: 'ArrowDown', code: 'ArrowDown', repeat: rep, bubbles: true, cancelable: true})); }, [rep, type]);
      const y0 = await app(B.page, cursor), h = await app(B.page, `dims(tv).h`);
      // the expected end: 20 single moves with the app's own wrap (past the bottom: the last row first, then the first row)
      let ey = y0; for (let k = 0; k < 20; k++){ const ny = ey + 1; ey = ny > h - 1 ? (ey === h - 1 ? 0 : h - 1) : ny; }
      if (name === 'Song') ey = Math.min(y0 + 20, h - 1);
      // one frame: 20 repeats dispatched in one task
      await B.page.evaluate(() => { for (let k = 0; k < 20; k++) document.dispatchEvent(new KeyboardEvent('keydown', {key: 'ArrowDown', code: 'ArrowDown', repeat: true, bubbles: true, cancelable: true})); });
      const sync = await app(B.page, 'window.__dn');   // before the frame
      assert.ok(sync <= 1, 'at most one draw ran inside the task, got ' + sync);
      assert.equal(await app(B.page, cursor), ey, 'the state change is applied at once: the cursor is already 20 rows down');
      await B.page.waitForTimeout(250);
      const n = await app(B.page, 'window.__dn'); assert.ok(n <= 2, 'draw ran ' + n + ' times for 20 repeats'); assert.ok(n >= 1, 'and the frame drew');
      assert.equal(await app(B.page, cursor), ey);
      const got = await app(B.page, `JSON.stringify([grid.innerHTML, arrEl.innerHTML.length, tv])`);
      await app(B.page, `gridHTML = null; gridLines = null; arrSig = ''; draw(); 0`);
      const full = await app(B.page, `JSON.stringify([grid.innerHTML, arrEl.innerHTML.length, tv])`);
      assert.equal(got, full, 'the grid after the frame equals a full redraw');
      // a single non-repeat key draws at once, and the cursor moves
      await app(B.page, `window.__dn = 0; 0`); const y1 = await app(B.page, cursor);
      await key(false); const d1 = await app(B.page, 'window.__dn'); await key(false, 'keyup');
      assert.ok(d1 >= 1, 'a plain key drew synchronously'); const y2 = await app(B.page, cursor); assert.notEqual(y2, y1, 'and moved the cursor');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
