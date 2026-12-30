// ARRANGE: THE SELECTED BLOCK STAYS IN VIEW ON A ZOOM (owner, 29 Dec: "If we zoom on the arrange window, let's keep the currently selected pattern in view").
// Source pins, and (opt-in, TP_BROWSER_TESTS=1) a real page: a long song, the cursor on a far row and a far track, every zoom path (the − ○ + buttons, Ctrl+wheel, pinch, BIGGER CELLS,
// text size) in and out, and the cursor's block whole inside Arrange each time.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
test('source: every zoom change puts the selected block back', () => {
  assert.match(src, /const at = arrSelHold \|\| \(arrSelHold = arrSelAt\(\)\);/, 'one place held for a whole pinch or wheel gesture');
  assert.match(src, /arrHSync\(\); arrAlign\(\); arrSelPut\(at\);/, 'each zoom step (buttons, wheel, pinch all go through arrSetZoom)');
  assert.match(src, /draw\(\); arrSelPut\(arrSelHold\); arrSelHold = null; \}/, 'again after the draw, which sets the grid height');
  assert.match(src, /if \(arrZoom !== z0\) arrSelPut\(at\);/, 'a layout that changes the zoom itself');
});
let PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const BOX = `(()=>{const g = arrGrid, G = g.getBoundingClientRect(), r = g.querySelector("b.c").getBoundingClientRect(), n = g.querySelector(".rn").getBoundingClientRect(), s = {x: r.left - G.left, y: r.top - G.top, w: r.width, h: r.height, lw: n.right - G.left}; return JSON.stringify({z: arrZoom, x: s.x, y: s.y, w: s.w, h: s.h, lw: s.lw, W: g.clientWidth, H: g.clientHeight, row: cs.song.y, col: cs.song.x})})()`;
for (const [name, opts, screen] of [['computer 1440x900, Song screen', { width: 1440, height: 900 }, 'song'], ['computer 1440x900, Arrange beside Phrase', { width: 1440, height: 900 }, 'phrase'],
  ['unfolded phone 844x700, Arrange beside Phrase', { width: 844, height: 700, mobile: true }, 'phrase'], ['phone 344x780, Song screen', { width: 344, height: 780, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }, 'song']]) {
  test('in a real page (' + name + '): the selected block stays whole in view through every zoom', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts);
    try {
      const run = async s => { await app(B.page, s + '; 0'); await B.page.waitForTimeout(120); };
      await run(`for (let y = 0; y < 200; y++){ S.song[y][0] = 0; S.song[y][14] = 0; } cs.song.y = 150; cs.song.x = 14; cTrack = 14; go(${JSON.stringify(screen)}); draw()`);
      await B.page.waitForTimeout(500);
      const box = async () => JSON.parse(await app(B.page, BOX));
      const whole = async what => { const b = await box(), m = what + ' ' + JSON.stringify(b);
        assert.equal(b.row, 150, 'the cursor did not move: ' + m); assert.equal(b.col, 14, m);
        assert.ok(b.y >= -1 && b.y + b.h <= b.H + 1, 'row in view: ' + m); assert.ok(b.x >= b.lw - 1 && b.x + b.w <= b.W + 1, 'track in view: ' + m); return b; };
      // the block near the bottom edge (where a zoom in pushed it out), and one that was scrolled away altogether
      const nearBottom = () => run(`arrSetZoom(1); arrZoomDone(); arrV.top = 150 - arrRows(140) + 2; arrUserT = -1e9; draw()`);
      const away = () => run(`arrSetZoom(1); arrZoomDone(); arrIgnore = 0; arrV.top = 0; arrGrid.scrollTop = 0; arrGrid.scrollLeft = 0`);
      const click = id => run(`$('${id}').disabled || $('${id}').click()`);
      for (const [from, start] of [['near the bottom edge', nearBottom], ['out of view', away]]) {
        await start();
        for (let k = 0; k < 6; k++) { await click('tArrZi'); await whole(from + ', + ' + k); }
        for (let k = 0; k < 10; k++) { await click('tArrZo'); await whole(from + ', − ' + k); }
        await click('tArrZf'); await whole(from + ', ○');
      }
      // Ctrl+wheel: many small steps in one gesture; the block holds its place while it can
      await run(`arrSetZoom(1); arrZoomDone(); arrV.top = 144; arrUserT = -1e9; draw()`);
      const p0 = await whole('before the wheel');
      for (const d of [-30, 30]) for (let k = 0; k < 14; k++) { await run(`arrGrid.dispatchEvent(new WheelEvent('wheel', {ctrlKey: true, deltaY: ${d}, bubbles: true, cancelable: true, clientX: arrGrid.getBoundingClientRect().left + 40, clientY: 200}))`); await whole('wheel ' + d + ' ' + k); }
      await B.page.waitForTimeout(400);
      const p1 = await whole('after the wheel'); assert.ok(Math.abs((p1.y + p1.h / 2) - (p0.y + p0.h / 2)) <= p0.h, `in and back out again: about the same place (${p0.y} → ${p1.y})`);
      if (opts.mobile) {   // pinch, with the fingers well away from the block
        const pinch = async (d0, d1) => { const ev = (type, d) => run(`(() => { const g = arrGrid.getBoundingClientRect(), t = (id, x) => new Touch({identifier: id, target: arrGrid, clientX: x, clientY: g.top + 20});
            const l = ${d} ? [t(1, g.left + 30), t(2, g.left + 30 + ${d})] : []; arrGrid.dispatchEvent(new TouchEvent('${type}', {touches: l, changedTouches: l, bubbles: true, cancelable: true})) })()`);
          await ev('touchstart', d0); for (let k = 1; k <= 8; k++) { await ev('touchmove', d0 + (d1 - d0) * k / 8); await whole('pinch ' + d0 + '→' + d1 + ' step ' + k); } await ev('touchend', 0); await whole('pinch ' + d0 + '→' + d1 + ' released'); };
        await nearBottom(); await pinch(60, 200); await pinch(200, 40); await pinch(40, 120);
        await nearBottom(); await run('setBigCells(true)'); await whole('BIGGER CELLS on'); await run('setBigCells(false)'); await whole('BIGGER CELLS off');
      }
      await run(`arrSetZoom(2); arrZoomDone(); arrV.top = 145; arrUserT = -1e9; draw()`);
      for (const t of [150, 200, 80, 100]) { await run(`setTScale(${t})`); await B.page.waitForTimeout(300); await whole('text size ' + t); }
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
