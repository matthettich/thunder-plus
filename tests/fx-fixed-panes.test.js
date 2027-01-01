// COMPUTER FX, FIXED SIZES (owner: "keep the fx selector and the fx parameters at a fixed size, 4 fx visible"): the slot pane is exactly four slot rows, the controls box
// takes the rest, and neither changes with the slot, the effect or its parameter count. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 150000 };
test('source: the pane is four rows and the controls box is the computer\'s only', () => {
  assert.match(src, /body:not\(\.mob\) \.tscr \.tgrid \.fxpane\{box-sizing:content-box; height:calc\(4 \* var\(--rw-h\)\)\}/);
  assert.match(src, /const box = !isMobile\(\); gl\.splice\(fxB, 0, '<\/div><div class="ln fxcue"><\/div>' \+ \(box \? '<div class="fxbody">' : ''\)\)/);
});
// boxes of the TRACK line, the slot pane and the controls box; the slot numbers whole inside the pane; whether the cursor's slot is one of them
const STATE = `(() => { const p = grid.querySelector('.fxpane'), b = grid.querySelector('.fxbody'), q = p.getBoundingClientRect(), box = e => { const r = e.getBoundingClientRect(); return [r.left, r.top, r.width, r.height].map(Math.round); };
  const seen = [...p.querySelectorAll('.ln.fxrow')].filter(l => { const r = l.getBoundingClientRect(); return r.top >= q.top - 1 && r.bottom <= q.bottom + 1; }).map(l => +l.querySelector('[data-y]').dataset.y);
  return JSON.stringify({ boxes: [box(grid.querySelector('[data-y="0"]').closest('.ln')), box(p), box(b)], seen, cur: cFxS + 1, scroll: [b.scrollHeight > b.clientHeight + 1, b.scrollTop, grid.scrollTop] }); })()`;
for (const [w, h] of [[1280, 800], [1600, 1000]]) test(`${w}x${h}: both boxes are the same for an empty track, few and many parameters, slot 1 and slot 8`, opt, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: w, height: h });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(500), key = async k => { await B.page.keyboard.press(k); await wait(); };
  const st = async s => { if (s){ await ev(s + '; draw(); 0'); await wait(); } return JSON.parse(await ev(STATE)); };
  try {
    await ev('loadElectro(); 0'); await B.page.waitForTimeout(1200);
    // a fresh empty track, nothing held by hand: the bottom panel folds on other screens, never by itself on FX
    await ev("setView('tracker'); go('mod'); S.tfx[0].fill(null); cFxT = 0; fxChanged(0); deckFoldReset(); draw(); 0"); await wait();
    assert.equal(await ev('dkMiniOn'), true, 'folded on MOD');
    const empty = await st("go('fx'); cs.fx.y = 1");
    assert.deepEqual(await ev("[dkMiniOn, localStorage.getItem('thunderplus-deckfold-v1')]"), [false, null], 'open on FX, nothing saved');
    assert.deepEqual(empty.seen, [1, 2, 3, 4]);
    const many = await ev("Object.keys(TFX).reduce((a, k) => fxtOk(0, k) && TFX[k].ps.length > TFX[a].ps.length ? k : a, 'eq')");
    const states = [['few', "S.tfx[0][0] = freshTfx('comp'); fxChanged(0); cs.fx.y = 1"], ['many', `S.tfx[0][0] = freshTfx('${many}'); fxChanged(0)`],
      ['slot 8, empty', 'cs.fx.y = 8'], ['slot 8, many', `S.tfx[0][7] = freshTfx('${many}'); fxChanged(0)`]];
    for (const [name, s] of states){ const r = await st(s); assert.deepEqual(r.boxes, empty.boxes, name); assert.equal(r.seen.length, 4, name); assert.ok(r.seen.includes(r.cur), name + ': ' + r.cur + ' in ' + r.seen); }
    // the arrows: down the whole list, then into the controls and down to the last of them, which scrolls the box and nothing else
    await st('cs.fx.y = 1');
    for (let k = 2; k <= 8; k++){ await key('ArrowDown'); const r = await st(); assert.equal(r.cur, k); assert.ok(r.seen.includes(k), k + ' in ' + r.seen); assert.deepEqual(r.boxes, empty.boxes); }
    await key('ArrowRight');
    const n = await ev("rowsOf('fx').length - cs.fx.y"); for (let i = 1; i < n; i++) await B.page.keyboard.press('ArrowDown'); await wait();
    const end = await st();
    assert.deepEqual(end.boxes, empty.boxes); assert.deepEqual(end.seen, [5, 6, 7, 8]); assert.equal(end.scroll[2], 0, 'the grid stays');
    assert.ok(end.scroll[0] && end.scroll[1] > 0, 'the box scrolled: ' + end.scroll);
    assert.equal(await ev("(() => { const b = grid.querySelector('.fxbody').getBoundingClientRect(), r = grid.querySelector('.fxbody .cur').getBoundingClientRect(); return r.top >= b.top - 1 && r.bottom <= b.bottom + 1; })()"), true, 'the cursor is in the box');
    assert.equal((await st('draw()')).scroll[1], end.scroll[1], 'a redraw keeps its place');
    await key('ArrowLeft'); assert.equal((await st()).scroll[1], 0, 'back in the list: from the top');
    // a drag held below the pane scrolls it, and the slot lands further down
    await st("S.tfx[0].fill(null); ['eq', 'comp'].forEach((t, i) => S.tfx[0][i] = freshTfx(t)); fxChanged(0); cs.fx.y = 1");
    const pt = await ev("JSON.stringify((() => { const r = grid.querySelector('.fxrow').getBoundingClientRect(), p = grid.querySelector('.fxpane').getBoundingClientRect(); return [r.left + 60, r.top + r.height / 2, p.top, p.bottom, r.height]; })())"), [x, y, , bot, rh] = JSON.parse(pt), M = B.page.mouse;
    await M.move(x, y); await M.down(); await M.move(x, bot + 20, { steps: 5 }); await B.page.waitForTimeout(1500);
    await M.move(x, bot - rh / 2, { steps: 3 }); await M.up(); await wait();
    assert.deepEqual(await ev('S.tfx[0].map(f => f ? f.type : null).slice(0, 2)'), ['comp', 'eq'], 'moved (an empty target lands after the last effect)');
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
