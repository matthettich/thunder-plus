// FX SCREEN VALUE GESTURE (owner, Windows: changing an effect's values on the FX screen was slow and stuttered; the FX bar was smooth).
// Every step of a drag, wheel or held key on the FX screen ran a full draw(). A parameter step now writes the changed texts in place, once a frame,
// and draw() runs once, when the gesture ends.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: a parameter row skips the full draw; a draw drops the pending paint; a drag draws when let go', () => {
  assert.match(src, /for \(const q of TFX\[f\.type\]\.ps\) rows\.push\(\{l:q\.l, fxp:true,/);
  assert.match(src, /if \(tv === 'fx' && r\.fxp\) return fxValSoon\(\);[^\n]*\n  saveSong\(\); draw\(\);/);
  assert.match(src, /\n  if \(fxvT\) fxValDrop\(\);/);
  assert.match(src, /if \(d\.edit && typeof fxvT !== 'undefined' && fxvT\) draw\(\);/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: a scrub of 20 steps draws no more than once, shows what a full draw shows, and leaves the value and undo as the FX bar does', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 300000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1600, height: 950 });
  try {
    const P = B.page, wait = (ms = 500) => P.waitForTimeout(ms);
    await app(P, `S.tfx[0][0] = freshTfx('compressor'); cFxT = 0; cFxS = 0; setView('tracker'); go('fx'); draw(); cs.fx.y = rowsOf('fx').findIndex(r => r.fxp); draw(); saveSong(); 0`);
    await wait();
    await app(P, `window.__dn = 0; { const f = pvSync; pvSync = function(){ window.__dn++; return f.apply(this, arguments); }; } 0`);   // pvSync runs once per real draw()
    const shot = () => app(P, `JSON.stringify([grid.innerHTML, $('tInfo').textContent, $('dkFxBar') ? $('dkFxBar').textContent : ''])`);
    const cell = await app(P, `(() => { const r = grid.querySelector('span[data-x="0"][data-y="' + cs.fx.y + '"]:not(.lb)').getBoundingClientRect(); return [r.left + 5, r.top + r.height / 2]; })()`);
    const v0 = await app(P, 'S.tfx[0][0].thresh'), u0 = await app(P, 'undo.past.length');
    // the mouse drag on the value, 20 steps of 16 px
    await P.mouse.move(cell[0], cell[1]); await P.mouse.down();
    for (let i = 1; i <= 20; i++) await P.mouse.move(cell[0], cell[1] - 16 * i);
    await wait(100);
    const during = await app(P, 'window.__dn');
    assert.equal(during, 0, 'no full draw while the drag is held, got ' + during);
    assert.match(await app(P, `grid.querySelector('.cur').textContent`), new RegExp('^' + await app(P, `rowsOf('fx')[cs.fx.y].fmt(S.tfx[0][0].thresh).slice(0, 2)`)), 'the value shown follows the drag');
    await P.mouse.up(); await wait();
    assert.equal(await app(P, 'window.__dn'), 1, 'one full draw when the drag ends');
    const v1 = await app(P, 'S.tfx[0][0].thresh');
    assert.equal(v1, Math.min(255, v0 + 20)); assert.equal(await app(P, 'undo.past.length'), u0 + 1, 'one undo step for the drag');
    const got = await shot(); await app(P, `gridHTML = null; draw(); 0`); assert.equal(got, await shot(), 'at rest: what a full draw shows');
    // held-key steps: 20 in one task draw at most once, after the gesture
    await app(P, 'window.__dn = 0; 0');
    await app(P, `for (let i = 0; i < 20; i++) bump(-1, false); 0`);
    assert.equal(await app(P, 'window.__dn'), 0, 'no draw inside the task'); await wait(700);
    assert.equal(await app(P, 'window.__dn'), 1); assert.equal(await app(P, 'S.tfx[0][0].thresh'), v1 - 20);
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
