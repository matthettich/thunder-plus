// FOLDED MIXER (GUI audit, 28 Dec): the Mobile setup under 600 px. The folded FX and INST screens went back to their build 921 look (owner, 29 Dec 22:10): no ruled rows, the compact FX
// slot list (tests/fx-open-slot.test.js), INST in plain lines. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 200000 };
test('source: one rule for the folded Mixer, every style hangs on body.fmob; none for the folded FX or INST', () => {
  assert.match(src, /const foldMob = \(\) => view === 'tracker' && isMobile\(\) && !mqUnfolded\.matches;/);
  for (const [, sel] of src.matchAll(/^(body[^{\n]*\[data-v=mixer\][^{\n]*)\{/gm)) assert.match(sel, /^body\.fmob/, sel);
  assert.doesNotMatch(src, /body\.fmob[^{\n]*(\[data-v=(?:fx|inst)\]|\.fxrow|\.fxbare|\.fmrow)/, 'no folded FX / INST rules');
  assert.match(src, /if \(!f\)\{ rows\.push\(\{l:'› ADD TO SLOT '/, 'ADD TO SLOT on every platform, as in 921');
  assert.doesNotMatch(src, /instRowsFit|tInstMore|foldList|fmRH/);
});
async function open(width, height, passport) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const storage = { 'thunderplus-platform-v1': 'mobile', ...(passport ? { 'thunderplus-passport-v1': '1' } : {}) };
  const B = await boot({ width, height, storage, mobile: true, dpr: 2 });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(600);
  await ev("loadElectro(); 0"); await B.page.waitForTimeout(1200);
  await ev("setView('tracker'); S.tfx[0].fill(null); cFxT = 0; 0"); await wait();
  return { B, ev, wait, takeErrors };
}
const tapAt = async (B, sel, i = 0, at) => { const r = await B.page.evaluate(([s, k]) => { const b = document.querySelectorAll(s)[k].getBoundingClientRect(); return [b.left, b.top, b.width, b.height]; }, [sel, i]);
  const [x, y] = at ? at(...r) : [r[0] + r[2] / 2, r[1] + r[3] / 2]; await B.page.touchscreen.tap(x, y); await B.page.waitForTimeout(600); };
for (const [w, h, pp] of [[475, 694, true], [380, 850, false]]) test(`${w}x${h}: Mixer across the width; FX and INST as in build 921`, opt, async () => {
  const { B, ev, wait, takeErrors } = await open(w, h, pp);
  try {
    // MIXER
    await ev("go('mixer'); 0"); await wait();
    const M = JSON.parse(await ev(`(() => { const g = grid.getBoundingClientRect(), q = s => [...grid.querySelectorAll(s)].map(e => e.getBoundingClientRect()), heads = q('span.th'), ln = [...grid.querySelectorAll(':scope > .ln')];
      return JSON.stringify({ n: heads.length, right: g.right - heads.at(-1).right, rows: ln.length, last: ln.at(-1).getBoundingClientRect().bottom - g.bottom, fs: parseFloat(getComputedStyle(grid).fontSize),
        bars: q('.mfbar:not(.mobar)').map((b, i) => Math.abs((b.left + b.right) - (heads[i].left + heads[i].right)) / 2).reduce((a, b) => Math.max(a, b)), box: q('.tgbox').map(b => [b.left, b.right]), seam: (heads[7].right + heads[8].left) / 2, meter: q('span.mm').slice(0, 5).reduce((a, b) => a + b.width, 0) }); })()`));
    assert.equal(M.n, 16); assert.equal(M.rows, 19); assert.ok(M.right >= 0 && M.right < 8, 'the columns reach the right edge: ' + M.right); assert.ok(M.last <= .5, 'all rows fit: ' + M.last); assert.ok(M.fs >= 11, 'text ' + M.fs);
    assert.ok(M.bars < 2, 'fader bars sit on their columns: ' + M.bars); assert.ok(M.box[0][1] <= M.seam + .5 && M.box[1][0] >= M.seam - .5, 'MONO / POLY frames part between 08 and 09'); assert.ok(M.meter > w - 130, 'L meter across: ' + M.meter);
    // a tap anywhere in a meter's column takes its fader
    await tapAt(B, '#tGrid span.mt', 3 * 16 + 5, (l, t, wd, ht) => [l + 2, t + ht / 2]);
    assert.deepEqual(await ev('[cs.mixer.x, cs.mixer.y, mixFv()]'), [5, 6, true]);
    // FX and INST: build 921's look (owner, 29 Dec): the compact list, no ruled rows, ADD TO SLOT on an empty slot; INST in plain lines, no "more below" line
    await ev("cs.mixer.x = 0; cs.mixer.y = 0; cFxT = 0; go('fx'); cs.fx.y = 1; draw(); 0"); await wait();
    const F = () => ev("[grid.querySelectorAll('.fxrow, .fmrow, .fxprm, .fxblk').length, !!grid.querySelector('.fxpane'), /ADD TO SLOT 1/.test(grid.textContent), /ADD EFFECT/.test(grid.textContent)]");
    assert.deepEqual(await F(), [0, true, true, false]);
    await ev("S.tfx[0][0] = freshTfx('eq'); fxChanged(0); cs.fx.y = 1; draw(); 0"); await wait();
    assert.deepEqual(await F(), [0, true, false, false]);
    await ev('move(1, 0); 0'); await wait(); assert.deepEqual(await ev('[cs.fx.y, cFxS, !!grid.querySelector(".ln.fxact .cur")]'), [9, 0, true], '▶ opens the slot\u2019s controls');
    await ev('move(-1, 0); 0'); await wait(); assert.deepEqual(await ev('[cs.fx.y, cFxS]'), [1, 0], '◀ back to its slot');
    await ev("go('phrase'); 0"); await wait(); await ev("go('inst'); 0"); await wait();
    assert.deepEqual(await ev("[grid.querySelectorAll('.fmrow').length, !document.getElementById('tInstMore'), grid.style.maxHeight]"), [0, true, '']);
    // unfold: the Mixer's folded look goes
    await B.page.setViewportSize({ width: 900, height: 694 }); await B.page.waitForTimeout(1200);
    assert.equal(await ev("document.body.classList.contains('fmob')"), false);
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
test('unfolded phone: the compact FX list, empty or filled', opt, async () => {
  const { B, ev, wait, takeErrors } = await open(690, 960, false);
  try {
    await ev("go('fx'); cs.fx.y = 1; draw(); 0"); await wait();
    const n = () => ev("[grid.querySelectorAll('.fxrow, .fxprm').length, !!grid.querySelector('.fxpane'), /ADD TO SLOT 1/.test(grid.textContent)]");
    assert.deepEqual(await n(), [0, true, true]);
    await ev("S.tfx[0][0] = freshTfx('eq'); fxChanged(0); draw(); 0"); await wait(); assert.deepEqual(await n(), [0, true, false]);
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
