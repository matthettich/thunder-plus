// EDIT / Ctrl + arrows on a Song block with UNIQUE PER TRACK on (owner, 27 Dec: "I wanted to go from 0e to 07 but couldn't get past 08"):
// stepping through the pattern numbers makes no copy, whichever track the numbers it passes are on. Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), vm = require('vm');
const code = require('./helpers/extract').extract('index.html', ['blockMixed']);

test('blockMixed with keep: another track’s block is not copied; the master-column rules still are', () => {
  const MT = 8, S = { song: Array.from({ length: 256 }, () => new Array(MT + 1).fill(-1)) };
  S.song[0][1] = 5; S.song[0][MT] = 6;
  const c = { S, MT, SX: { uniq: true } }; vm.createContext(c); vm.runInContext(code, c);
  assert.equal(c.blockMixed(5, 2, 3), true);
  assert.equal(c.blockMixed(5, 2, 3, null, true), false);
  assert.equal(c.blockMixed(6, 2, 3, null, true), true, 'the master column’s block');
  assert.equal(c.blockMixed(5, MT, 3, null, true), true, 'a track’s block on the master');
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: Ctrl + ◀ steps a block from 0E down to 07, past other tracks’ patterns, and copies nothing', { skip, timeout: 200000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 1440, height: 900, storage: { 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  const p = B.page, A = s => m.app(p, s);
  try {
    await A(`(() => { for (let y = 0; y < 8; y++) for (let t = 0; t <= MT; t++) S.song[y][t] = -1;
      for (const n of [7, 8, 9, 14]){ S.chains[n] = freshSect(); S.chains[n][0][0] = n; S.phrases[n] = freshPhrase(); S.phrases[n][0][0] = 60; S.phrases[n][0][IC] = 0; }
      S.song[0][0] = 7; S.song[1][0] = 14; S.song[0][1] = 8; S.song[0][2] = 9; go('song'); cs.song.x = 0; cs.song.y = 1; draw(); return 0; })()`);
    const seen = [];
    for (let i = 0; i < 7; i++){ await p.keyboard.press('Control+ArrowLeft'); await p.waitForTimeout(80); seen.push(await A(`songShown(S.song[1][0])`)); }
    assert.deepEqual(seen, [13, 12, 11, 10, 9, 8, 7]);
  } finally { await B.close(); }
});
