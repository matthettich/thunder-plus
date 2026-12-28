// FOLLOW = PATTERN and undo (owner, 27 Dec: "pressing undo on song page moved my cursor to playhead"). The 4 s wait (31 Oct) starts again from undo / redo and from
// edits made off the grid (command bar, keypad), so none of them lets FOLLOW pull the cursor to the playing row. Source pins always; the real page is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const PW = process.env.PLAYWRIGHT || '/opt/npm-tools/node_modules/playwright/index.mjs';

test('pins: undoStep, the command bar and the keypad restart FOLLOW’s wait; transport keys do not', () => {
  assert.match(src, /function undoStep\(dir\)\{\n  workT = performance\.now\(\);/);
  assert.match(src, /if \(c !== 'song' && c !== 'lpsel' && c !== 'save'\) workT = performance\.now\(\);/);
  assert.match(src, /if \(cmd !== 'play'\) workT = performance\.now\(\);/);
});

test('in a real page: undo / redo by command bar, keyboard and call never lets FOLLOW move the cursor, on Song and in Arrange', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const ELECTRO = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 1600, height: 1000, storage: { 'thunderplus-platform-v1': 'desktop', 'thunderplus-follow-v1': 'p' } });
  const J = async e => JSON.parse(await app(B.page, `JSON.stringify(${e})`));
  try {
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), ELECTRO); await B.page.waitForTimeout(500);
    await app(B.page, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, cmdOn = true, draw(), 1)`);
    const [a, b] = await J(`(() => { const r = []; for (let y = 0; y < 256 && r.length < 2; y++) if (S.song[y].some(v => v >= 0)) r.push(y); return r; })()`);
    // the song loops row a, the cursor sits on row b: FOLLOW wants to move it as soon as your hands are off
    await app(B.page, `go('song'), cs.song.y = ${a}, loopPat = true, tStart('song', {row:${a}}), 1`);
    for (let i = 0; i < 60 && !(await J(`!!(tp.pos && tp.pos.some(Boolean))`)); i++) await B.page.waitForTimeout(100);
    const routes = [
      ['command bar', async () => { await B.page.click('#tCmd button[data-c=undo]'); await B.page.click('#tCmd button[data-c=redo]'); }],
      ['keyboard', async () => { await B.page.keyboard.press('Control+KeyZ'); await B.page.keyboard.press('Control+Shift+KeyZ'); }],
      ['undoStep (menus, pop-up windows)', async () => { await app(B.page, `undoStep(-1), undoStep(1), 1`); }],
    ];
    // the page's own follow tick is held, and asked by hand below: with hands off it may (rightly) move the cursor before the route has run
    await app(B.page, `(window.__follow = followPlay, followPlay = () => {}, 1)`);
    for (const where of ['song', 'arrange']) {
      await app(B.page, where === 'song' ? `go('song'), 1` : `go('phrase'), apFocus('arr', true), draw(), 1`); await B.page.waitForTimeout(200);
      // a running loop goes to the row you move to, so by now it may be on b: back to row a before asking
      await app(B.page, `(tStop(), cs.song.y = ${a}, tStart('song', {row:${a}}), 1)`);
      for (let i = 0; i < 80 && !(await J(`!!(tp.pos && tp.pos.some(q => q && q.row === ${a}))`)); i++) await B.page.waitForTimeout(100);
      const follow = `(cs.song.y = ${b}, arrHandT = -1e9, fpMem = null, __follow(), cs.song.y)`;
      assert.equal(await J(`(workT = -1e9, ${follow})`), a, where + ': control, with hands off FOLLOW does move the cursor');
      for (const [name, run] of routes) {
        await app(B.page, `(S.song[${b}][0] = S.song[${b}][0] === 0 ? 1 : 0, songEdit(), cs.song.y = ${b}, workT = -1e9, arrHandT = -1e9, 1)`);
        await run();
        assert.equal(await J(`(fpMem = null, __follow(), cs.song.y)`), b, where + ' / ' + name + ': the cursor stays put');
        await app(B.page, `(undoStep(-1), 1)`);   // the edit is taken back: the next check starts from the same song
      }
    }
  } finally { await B.close(); }
});
