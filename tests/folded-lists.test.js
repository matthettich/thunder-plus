// FOLDED MIXER, FX, INST (GUI audit, 28 Dec): the Mobile setup under 600 px. FX since 29 Dec (owner, option B): the cursor's slot opens in place, all slots stay listed (tests/fx-open-slot.test.js). Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 200000 };
test('source: one rule for the folded screens, every style hangs on body.fmob', () => {
  assert.match(src, /const foldMob = \(\) => view === 'tracker' && isMobile\(\) && !mqUnfolded\.matches;/);
  for (const [, sel] of src.matchAll(/^(body[^{\n]*\[data-v=(?:mixer|fx|inst)\][^{\n]*)\{/gm)) assert.match(sel, /^body\.fmob/, sel);
  assert.match(src, /if \(!isMobile\(\)\) rows\.push\(\{l:'› ADD TO SLOT '/);
  assert.match(src, /const foldList = \(\) => foldMob\(\) && \(tv === 'inst' \|\| tv === 'fx'\);/);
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
for (const [w, h, pp] of [[475, 694, true], [380, 850, false]]) test(`${w}x${h}: Mixer across the width, FX ruled rows, INST 28 px whole rows`, opt, async () => {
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
    // FX: eight ruled rows, one tap adds from anywhere on the row
    await ev("cs.mixer.x = 0; cs.mixer.y = 0; cFxT = 0; go('fx'); cs.fx.y = 1; draw(); 0"); await wait();
    const F = JSON.parse(await ev(`(() => { const p = grid.getBoundingClientRect(), r = [...grid.querySelectorAll('.ln.fxrow')].map(l => l.getBoundingClientRect()), eq = [...grid.querySelectorAll('.ln')].find(l => /EQ WINDOW/.test(l.textContent)).getBoundingClientRect();
      return JSON.stringify({ n: r.filter(b => b.bottom <= p.bottom + 1).length, h: r[0].height, eq: eq.bottom - grid.getBoundingClientRect().bottom, add: /ADD TO SLOT/.test(grid.textContent), info: $('tInfo').offsetHeight }); })()`));
    assert.equal(F.n, 8); assert.equal(Math.round(F.h), 28); assert.ok(F.eq <= .5, 'EQ WINDOW in view: ' + F.eq); assert.equal(F.add, false); assert.equal(F.info, 0, 'no empty-slot hint under the button');
    await ev('cs.fx.y = 0; draw(); 0'); await wait();
    await tapAt(B, '#tGrid .ln.fxrow', 0, (l, t) => [l + 3, t + 3]);
    assert.deepEqual(await ev('[fxp.open, cs.fx.y]'), [true, 1]); await ev('fxpClose(); 0'); await wait();
    // a filled slot: the same ruled rows, its controls under it
    await ev("S.tfx[0][0] = freshTfx('eq'); fxChanged(0); cs.fx.y = 1; draw(); 0"); await wait();
    assert.deepEqual(await ev("[grid.querySelectorAll('.fxrow').length, Math.round(grid.querySelector('.fxblk .fxrow').getBoundingClientRect().height), Math.round(grid.querySelector('.fxprm').getBoundingClientRect().height), !!grid.querySelector('.fxpane')]"), [8, 28, 28, false]);
    // INST, straight from Phrase (no Mixer visit first)
    await ev("go('phrase'); 0"); await wait(); await ev("go('inst'); 0"); await wait();
    const I = () => ev(`(() => { const g = grid.getBoundingClientRect(), r = [...grid.querySelectorAll('.ln.fmrow')].map(l => l.getBoundingClientRect()), v = r.filter(b => b.bottom > g.top + 1 && b.top < g.bottom - 1), c = grid.querySelector('.cur').getBoundingClientRect();
      return JSON.stringify({ h: Math.round(r[0].height), cut: v.filter(b => b.top < g.top - 1 || b.bottom > g.bottom + 1).length, cur: c.top >= g.top - 1 && c.bottom <= g.bottom + 1, more: $('tInstMore').hidden ? null : $('tInstMore').textContent }); })()`).then(JSON.parse);
    let r = await I(); assert.equal(r.h, 28); assert.equal(r.cut, 0, 'whole rows'); assert.match(r.more, /^▼ more below · .*SLICES/);
    await ev('cs.inst.y = 9; draw(); 0'); await wait(); r = await I(); assert.equal(r.cut, 0); assert.ok(r.cur, 'the list follows the cursor');
    await ev('cs.inst.y = 99; draw(); 0'); await wait(); r = await I(); assert.ok(r.cur); assert.equal(r.more, '', 'gone at the end');
    await ev('cs.inst.y = 0; draw(); 0'); await wait();
    await tapAt(B, '#tGrid .ln.fmrow', 2, (l, t) => [l + 200, t + 3]); assert.equal(await ev('cs.inst.y'), 2, 'the whole row takes the tap');
    // unfold: nothing of this stays
    await B.page.setViewportSize({ width: 900, height: 694 }); await B.page.waitForTimeout(1200);
    assert.deepEqual(await ev("[document.body.classList.contains('fmob'), grid.querySelectorAll('.fmrow').length, grid.style.maxHeight, $('tInstMore').hidden]"), [false, 0, '', true]);
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
test('unfolded phone: all eight slots, empty or filled', opt, async () => {
  const { B, ev, wait, takeErrors } = await open(690, 960, false);
  try {
    await ev("go('fx'); cs.fx.y = 1; draw(); 0"); await wait();
    const n = () => ev("[grid.querySelectorAll('.fxrow').length, grid.querySelectorAll('.fxprm').length > 0, !!grid.querySelector('.fxpane')]");
    assert.deepEqual(await n(), [8, true, false], 'EQ WINDOW is a ruled row too');
    await ev("S.tfx[0][0] = freshTfx('eq'); fxChanged(0); draw(); 0"); await wait(); assert.deepEqual(await n(), [8, true, false]);
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
// The open slot in place (29 Dec): the cursor's row is in view all the way down and up a long effect, the open slot's row stays at the top, and a tap picks a row.
const SEEN = `(() => { const g = grid.getBoundingClientRect(), c = grid.querySelector('.cur').closest('.ln').getBoundingClientRect(), b = grid.querySelector('.fxblk'), h = b && b.firstElementChild.getBoundingClientRect();
  return JSON.stringify({ cur: c.top >= g.top - 1 && c.bottom <= g.bottom + 1, under: !b || !b.contains(grid.querySelector('.cur')) || c.top >= h.bottom - 1 || grid.querySelector('.cur').closest('.ln') === b.firstElementChild,
    head: !b || !b.contains(grid.querySelector('.cur')) || h.top >= g.top - 1, rows: grid.querySelectorAll('.fxrow').length }); })()`;
for (const [w, h, pp] of [[475, 694, true], [380, 850, false], [843, 543, false]]) test(`${w}x${h}: up and down through open slots keeps the cursor and the open slot in view; a tap picks a row`, opt, async () => {
  const { B, ev, wait, takeErrors } = await open(w, h, pp);
  try {
    await ev("['eq','comp','filter'].forEach((t, i) => S.tfx[0][i * 3] = freshTfx(t)); fxChanged(0); go('fx'); cs.fx.y = 1; draw(); 0"); await wait();
    for (const d of [1, -1]) for (let i = 0; i < 60; i++){
      await ev(`move(0, ${d}); 0`); const s = JSON.parse(await ev(SEEN));
      assert.deepEqual(s, { cur: true, under: true, head: true, rows: 8 }, `${d} step ${i}, row ${await ev('cs.fx.y')} of slot ${await ev('cFxS + 1')}`);
    }
    assert.equal(await ev('cs.fx.y'), 0);
    await ev('cs.fx.y = 1; draw(); 0'); await wait();
    await tapAt(B, '#tGrid .fxblk .fxprm', 1, (l, t, wd, ht) => [l + wd / 2, t + ht / 2]);
    assert.equal(await ev('cs.fx.y'), 10, 'the second row under the slot');
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
