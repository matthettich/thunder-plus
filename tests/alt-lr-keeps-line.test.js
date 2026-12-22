// ALT + Left / Right KEEPS THE LINE during playback (build 763; owner, 5 Dec, Fold: "Alt plus Left/Right jumps to the playhead instead of staying on the same line").
// phraseGrid is cut out of index.html and run in a vm: with FOLLOW swapping the shown phrase for the playing one, a sideways move keeps the cursor's song row.
// The real-page run is opt-in (TP_BROWSER_TESTS=1). Undo: HANDOVER 5 Dec, build 763.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const { arrView } = require('./helpers/arr-view');
const src = H.read('index.html');
const fn = src.match(/\nfunction phraseGrid\(dir\)\{[\s\S]*?\n\}\n/); assert.ok(fn, 'phraseGrid moved');
function rig(o = {}) {
  const song = []; for (let y = 0; y < 256; y++) song.push(Array(33).fill(-1));
  // track 1: block 5 (phrase 50) on row 3, block 6 (phrase 60) on row 7; track 2: block 8 (phrase 80) on row 3, block 9 (phrase 90) on row 7
  song[3][1] = 5; song[7][1] = 6; song[3][2] = 8; song[7][2] = 9;
  const chains = []; for (const [c, p] of [[5, 50], [6, 60], [8, 80], [9, 90]]) chains[c] = [[p]];
  const c = Object.assign({ tp: { on: true }, followMode: 2, cTrack: 1, cPhrase: 60, selA: null, pendPlace: null, cs: { song: { x: 1, y: 3, top: 0, pg: true }, phrase: { y: 9, pg: true } },
    S: { song, chains }, pvActive: () => false, pvHas: (y, t, p) => { const id = song[y] && song[y][t]; return id >= 0 && chains[id].some(r => r[0] === p); },
    firstPhrase: id => chains[id][0][0], ntr: () => 8, arrSideMaster: () => false, MT: 32, freePhrase: () => 200, plen: () => 32, songViewRows: () => 8, clamp: (v, a, b) => Math.max(a, Math.min(b, v)),
    cSect: 0, toast: () => {}, draw: () => {}, followPhraseBlock: () => { c.cs.song.y = 7; c.fpb = (c.fpb || 0) + 1; }, NPH: 256 }, o);
  vm.createContext(arrView(c)); vm.runInContext(fn[0] + '\nthis.f = phraseGrid;', c); return c;
}
test('FOLLOW swapped the shown phrase (60, row 7 plays) but the cursor is on row 3: ◀▶ goes to the neighbour on row 3, not the playhead row', () => {
  const c = rig(); assert.equal(c.f('right'), true);
  assert.deepEqual([c.cs.song.x, c.cs.song.y], [2, 3]); assert.equal(c.cPhrase, 80); assert.equal(c.cTrack, 2); assert.equal(c.fpb || 0, 0, 'followPhraseBlock (which moved the row) was not asked');
  assert.equal(c.cs.phrase.y, 9, 'the phrase line stays'); assert.equal(c.cs.song.pg, false);
  const l = rig(); l.f('left'); assert.deepEqual([l.cs.song.x, l.cs.song.y], [0, 3]);
});
test('unchanged: FOLLOW OFF, not playing, or a phrase that is on the cursor row, and ▲▼', () => {
  for (const o of [{ followMode: 0 }, { tp: { on: false } }, { cPhrase: 50 }]) {
    const c = rig(o); c.f('right'); assert.ok(c.fpb >= 1 || o.cPhrase === 50 ? true : false, JSON.stringify(o) + ': the old path ran');
  }
  const c = rig(); c.f('down'); assert.equal(c.fpb, 1, '▲▼ still start from the shown pattern');
});
test('wiring: keepRow guards the re-anchor and the "not in the song" return', () => {
  assert.match(src, /const keepRow = \(dir === 'left' \|\| dir === 'right'\) && tp\.on && followMode && !pvActive\(\)/);
  assert.match(src, /if \(!keepRow\) followPhraseBlock\(\);/); assert.match(src, /if \(!keepRow && !pend && \(!\(here >= 0\)/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page (phone pad): playing with FOLLOW ON / PATTERN, ALT + ▶ keeps the song row; LOOP + EDIT×2 on the Song screen drops the block on the cursor', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 884, height: 1000, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad' } });
  const pg = B.page;
  try {
    await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E); await pg.waitForTimeout(500);
    await app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, 1)`);
    for (const mode of [2, 1, 0]) {
      await app(pg, `tStop(true), go('song'), (followMode = ${mode}), (pvMode = false), (cs.song.y = 3, cs.song.top = 0, cs.song.x = 0, cTrack = 0, go('phrase'), cs.phrase.y = 9, workT = arrActT = arrHandT = navT = -1e9, 1)`);
      await app(pg, `tStart('song', {row: 3}), 1`); await pg.waitForTimeout(8500);
      await pg.click('#tPad [data-b="opt"]'); await pg.click('#tPad [data-b="right"]');
      const r = JSON.parse(await app(pg, `JSON.stringify({x: cs.song.x, y: cs.song.y, py: cs.phrase.y})`));
      assert.deepEqual([r.x, r.y, r.py], [1, 3, 9], `follow ${mode}: the cursor stays on its line`);
    }
    await app(pg, `tStop(true), go('song'), (followMode = 2), (cs.song.x = 14, cs.song.y = 3, cs.song.top = 0, cTrack = 14, 1)`);
    await app(pg, `tStart('song', {row: 3}), 1`); await pg.waitForTimeout(300); await pg.click('#tPad [data-b="loop"]'); await pg.waitForTimeout(3000);
    await pg.click('#tPad [data-b="down"]'); await pg.click('#tPad [data-b="down"]'); await pg.click('#tPad [data-b="edit"]'); await pg.click('#tPad [data-b="edit"]');
    const y = await app(pg, `cs.song.y`), cell = await app(pg, `S.song[cs.song.y][14]`);
    assert.ok(cell >= 0, 'a block on the cursor cell (row ' + y + ')');
  } finally { await B.close(); }
});
