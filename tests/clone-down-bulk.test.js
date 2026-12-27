// CLN↓ of a large selection (owner, 27 Dec: it froze the screen): one save and one redraw for the whole clone, not one per block. Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: inside a bulk song edit, newBlock does not save and draw per block', () => {
  assert.match(src, /if \(songEdN\) last\.sect = cid; else after\('sect', 'song', c\.x, c\.y, cid\);/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: 32 rows of 8 tracks clone down quickly, every block unique, one undo step', { skip, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 476, height: 1010, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker', 'thunderplus-passport-v1': '1' } });
  const A = s => m.app(B.page, s);
  try {
    await A(`go('song'); for (let y = 0; y < 256; y++) S.song[y].fill(-1);
      for (let y = 0; y < 32; y++) for (let t = 0; t < 8; t++){ const i = t * 4 + (y % 4); S.chains[i] = freshSect(); S.chains[i][0][0] = i; S.phrases[i] = freshPhrase(); S.phrases[i][0][0] = 48; S.phrases[i][0][IC] = 0; S.song[y][t] = i; }
      selA = {v:'song', x:0, y:0}; cs.song.x = 7; cs.song.y = 31; saveSong(); draw(); 0`);
    await B.page.waitForTimeout(800);
    const before = await A(`JSON.stringify(S.song)`);
    const ms = await A(`(() => { const t = performance.now(); cloneDown(); return performance.now() - t; })()`);
    assert.ok(ms < 8000, 'took ' + Math.round(ms) + ' ms (it took 40000)');
    const r = await A(`(() => { const a = new Set(), b = []; for (let y = 0; y < 64; y++) for (let t = 0; t < 8; t++){ if (y < 32) a.add(S.song[y][t]); else b.push(S.song[y][t]); } return [b.every(v => v >= 0 && !a.has(v)), new Set(b).size]; })()`);
    assert.equal(r[0], true, 'every clone is a new block'); assert.ok(r[1] > 1);
    await B.page.waitForTimeout(300);
    await A(`undoStep(-1); 0`);
    assert.equal(await A(`JSON.stringify(S.song)`), before, 'one undo step');
  } finally { await B.close(); }
});
