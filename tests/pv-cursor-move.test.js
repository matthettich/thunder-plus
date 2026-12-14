// PATTERN VIEW KEYBOARD NAVIGATION (14 Dec 2026, owner, Windows / Edge: the phrase editor in Pattern view was "jumpy" with the arrow keys on a full song, smooth on an empty one).
// Cause: every cursor move rebuilt the whole grid (innerHTML, ~900 spans) and then forced a style + layout of it in the middle of draw(): pvBusFrame read grid.clientWidth first (only a song with
// buses has frames, hence "an empty song is smooth") and draw() wrote grid.scrollTop right after the rebuild. Now a move swaps only the lines that changed, the bus frames are kept while no
// column moved, and the scrollTop reset waits for the next animation frame after a rebuild.
// The source guards always run; the real-page test is opt-in (TP_BROWSER_TESTS=1, as the other browser tests).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const src = H.read('index.html');

test('source: a Pattern view cursor move swaps the changed lines only (and falls back to the full rebuild)', () => {
  assert.match(src, /let rebuilt = gh !== gridHTML, pvKept = false;/);
  assert.match(src, /if \(rebuilt && tv === 'phrase' && gridLines && gridLines\.length === gl\.length && !pvLit\.size && !gridLit\.length && pvActive\(\)\)/);
  assert.match(src, /for \(const i of ch\) els\[i\]\.outerHTML = gl\[i\]/);
  assert.match(src, /gridHTML = gh; gridLines = gl; grid\.innerHTML = gh;/, 'a bigger change still rebuilds, and remembers the lines');
  for (const m of src.match(/gridHTML = null;[^\n]{0,40}/g)) assert.match(m, /gridLines = null/, 'every forced rebuild also forgets the lines: ' + m);
});
test('source: pvBusFrame reads no layout before it knows there is something to frame', () => {
  const f = src.match(/function pvBusFrame\(rebuilt\)\{[\s\S]*?\n\}\n/)[0];
  assert.ok(f.indexOf("if (rebuilt && !grid.querySelector('.th.pvbus.pvbl'))") > 0 && f.indexOf("if (rebuilt && !grid.querySelector('.th.pvbus.pvbl'))") < f.indexOf("grid.clientWidth + ':'"), 'no bus: return before clientWidth');
  assert.match(src, /if \(!pvKept\) pvBusFrame\(rebuilt\);/);
});
test('source: draw() does not write grid.scrollTop in the middle of a rebuild', () => {
  assert.match(src, /if \(!rebuilt\) grid\.scrollTop = 0;\s*\n\s*else if \(!gridTopRaf\) gridTopRaf = requestAnimationFrame/);
  assert.ok(!/^  if \(tv === 'song' \|\| tv === 'phrase'\) grid\.scrollTop = 0;/m.test(src), 'the unconditional write is gone');
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: arrow keys in Pattern view swap a few lines, no layout is forced mid-draw, and the grid equals a full rebuild', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1500, height: 800 }), song = fs.readFileSync(path.join(__dirname, '..', 'sounds/ELECTRO.thunder'), 'utf8');
  try {
    await app(B.page, `window.__seqTest.load(${JSON.stringify(song)}, 'ELECTRO.thunder')`); await B.page.waitForTimeout(600);
    await app(B.page, `setView('tracker'); go('phrase'); pvSetMode(true); cs.song.y = 0; draw(); 0`); await B.page.waitForTimeout(400);
    assert.equal(await app(B.page, 'pvActive()'), true);
    await app(B.page, `window.__t = {ins: 0, lns: [...grid.querySelectorAll(':scope > .ln')]}; new MutationObserver(l => { for (const m of l) if (m.type === 'childList') window.__t.ins += m.addedNodes.length; }).observe(grid, {childList: true}); 0`);
    for (const k of ['ArrowDown', 'ArrowDown', 'ArrowDown', 'ArrowRight', 'ArrowRight', 'ArrowUp']) { await B.page.keyboard.press(k); await B.page.waitForTimeout(60); }
    const r = JSON.parse(await app(B.page, `JSON.stringify({ins: window.__t.ins, same: [...grid.querySelectorAll(':scope > .ln')].filter((e, i) => e === window.__t.lns[i]).length, n: window.__t.lns.length})`));
    assert.ok(r.ins <= 6 * 6, 'at most a few lines are replaced per move: ' + r.ins); assert.ok(r.same >= r.n - 8, 'most lines are the very same elements: ' + JSON.stringify(r));
    const swapped = await app(B.page, `grid.innerHTML`); await app(B.page, `gridHTML = null; gridLines = null; draw(); 0`);
    assert.equal(await app(B.page, `grid.innerHTML`), swapped, 'the swapped grid is exactly what a full rebuild gives');
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
