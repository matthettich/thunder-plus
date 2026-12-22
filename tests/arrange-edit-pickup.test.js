// EDIT PICKS UP A PATTERN IN ARRANGE (build 766; owner, 5 Dec, Fold: "Can EDIT / Enter in the Arrange window pick up a pattern, like it does with notes and commands in Phrase?").
// Wiring pinned as text; the real-page run is opt-in (TP_BROWSER_TESTS=1). Undo: HANDOVER 5 Dec, build 766.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
test('wiring: EDIT and Enter pick up a block on the Song screen / Arrange; the unique copy and the new empty pattern are as before', () => {
  assert.match(src, /if \(tv === 'song' && v >= 0\)\{ const nm = sectsOn \? 'sect ' \+ hp\(v\) : 'pattern ' \+ hp\(firstPhrase\(v\)\); sectPicked = v;/);
  assert.match(src, /toast\(enter \? 'Now current: ' \+ nm[^\n]*: 'Picked up: ' \+ nm \+ ' · EDIT on an empty cell places it, twice/);
  assert.match(src, /if \(tv === 'song' && !sectsOn && k !== 'tsp' && v < 0 && !\(sectPicked >= 0 && sectPicked === last\.sect && S\.chains\[sectPicked\]\)\)\{ lastTap = \{t:0, key:'', empty:false\}; return c\.x === MT \? masterDrop\(c\.y\) : newBlock\(c, -1\); \}/);
  assert.match(src, /function editDouble\(wasEmpty\)\{[\s\S]{0,120}newBlock\(c, wasEmpty \|\| getCell\('song', c\.x, c\.y\) < 0 \? -1 : getCell\('song', c\.x, c\.y\)\)/);
  assert.match(src, /function setSong\([^)]*\)\{[^\n]*try \{ sectPicked = -1; \} catch\(e\)\{\}/, 'opening a song clears the pick-up');
  assert.match(src, /function songSet\(y, t, v, o = \{\}\)\{\n  if \(v >= 0 && !o\.raw\)\{\n    if \(t < NT && busNo\(t, v\)\) return false;/, 'notes never go into a bus');
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page (phone pad, Song screen): EDIT on a pattern, move to an empty cell, EDIT: the same pattern lands; EDIT twice on an empty cell is a new pattern', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 884, height: 1000, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad' } });
  const pg = B.page, tap = b => pg.click(`#tPad [data-b="${b}"]`);
  try {
    await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E); await pg.waitForTimeout(500);
    await app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, 1)`);
    await app(pg, `tStop(true), go('song'), (cs.song.x = 1, cs.song.y = 3, cTrack = 1, 1)`);
    const id = await app(pg, `S.song[3][1]`); assert.ok(id >= 0);
    await tap('edit'); await pg.waitForTimeout(600);
    assert.equal(await app(pg, `last.sect`), id, 'picked up');
    await app(pg, `(cs.song.x = 14, cs.song.y = 40, 1)`); assert.equal(await app(pg, `S.song[40][14]`), -1);
    await tap('edit'); await pg.waitForTimeout(100);
    const d = await app(pg, `S.song[40][14]`); assert.ok(d >= 0, 'a block lands');
    assert.equal(await app(pg, `JSON.stringify(S.phrases[firstPhrase(${d})]) === JSON.stringify(S.phrases[firstPhrase(${id})])`), true, 'the same pattern (with UNIQUE PER TRACK on, a copy of it, as for a clone)');
    await app(pg, `(cs.song.y = 41, 1)`); await pg.waitForTimeout(600); await tap('edit'); await tap('edit');
    const n = await app(pg, `S.song[41][14]`); assert.ok(n >= 0 && n !== id, 'EDIT twice on an empty cell: a new pattern');
  } finally { await B.close(); }
});
