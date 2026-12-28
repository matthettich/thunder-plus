// GEN OVER (owner, 27 Dec: a generator over 4 patterns, 7 patterns, the whole song). Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), vm = require('vm');
const src = require('./helpers').read('index.html');
const lines = re => { const m = src.match(re); assert.ok(m, String(re)); return m[0]; };

test('how many patterns: a number stops at the last song row, 0 is the rest of the song', () => {
  const c = { clamp: (v, a, b) => Math.max(a, Math.min(b, v)) }; vm.createContext(c);
  vm.runInContext(lines(/^const genOverN = .*$/m).replace('const genOverN', 'var genOverN'), c);
  assert.equal(c.genOverN(7, 0, 3), 7);
  assert.equal(c.genOverN(7, 252, 3), 4);
  assert.equal(c.genOverN(0, 2, 9), 8);
  assert.equal(c.genOverN(0, 12, 9), 1, 'below the song’s last row: this pattern');
});
test('source: every generator panel has the OVER row', () => {
  for (const id of ['mut', 'drum', 'rat', 'fill', 'arp', 'chd', 'poly', 'mark', 'acid', 'euc']) assert.ok(src.includes(`genOverField('${id}'`), id);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: over several patterns, copies only where shared, one undo, refused when out of phrases', { skip, timeout: 280000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 1440, height: 900, storage: { 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  const p = B.page, A = s => m.app(p, s);
  try {
    // track 1: pattern 1 on rows 0, 1 and 3 (row 2 empty); track 2: pattern 2
    await A(`(() => { for (let y = 0; y < 256; y++) for (let t = 0; t <= MT; t++) S.song[y][t] = -1;
      for (const n of [1, 2]){ S.chains[n] = freshSect(); S.chains[n][0][0] = n; S.phrases[n] = freshPhrase(); S.phrases[n][0][0] = 60; S.phrases[n][4][0] = 62; S.phrases[n][0][IC] = 0; S.plen[n] = 16; }
      S.song[0][0] = S.song[1][0] = S.song[3][0] = 1; S.song[0][1] = 2; saveSong();
      window.__said = []; const o = toast; toast = (a, b) => { __said.push(a); return o(a, b); }; return 0; })()`);
    const open = async f => { await p.waitForTimeout(900); await A(`genSwap = null; go('song'); cs.song.x = 0; cs.song.y = 0; cTrack = 0; cSect = 1; cPhrase = 1; go('phrase'); ${f}(); 0`); };
    await p.waitForTimeout(900);   // (the setup is its own undo step)
    const state = () => A(`JSON.stringify([S.song.slice(0, 12).map(r => [r[0], r[1]]), S.phrases[1], S.phrases[2]])`);
    const rows = () => A(`[0, 1, 2, 3, 4, 5].map(y => S.song[y][0] < 0 ? -1 : firstPhrase(S.song[y][0]))`);
    const press = async () => { await p.waitForTimeout(900); await p.locator('.ask button.ok').click(); await p.waitForTimeout(150); };   // (each roll its own undo step)
    const over = async v => { await p.locator('.ask .genover select').selectOption(String(v)); };
    const before = await state();
    // 1 pattern (the default): as it was, in place
    await open('acidLine'); await press();
    assert.deepEqual(await rows(), [1, 1, -1, 1, -1, -1]);
    await p.keyboard.press('Escape'); await A(`undoStep(-1); 0`);
    assert.equal(await state(), before);
    for (const f of ['mutatePhrase', 'acidLine', 'arpGen', 'markovGen', 'polyGen', 'probFill', 'euclidFill']){
      await open(f); await over(4); await press();
      const r = await rows(), said = await A(`__said[__said.length - 1]`);
      if (f === 'markovGen' && !/ over /.test(said)){ await p.keyboard.press('Escape'); continue; }   // (too few notes to learn from in this song)
      assert.equal(new Set(r.slice(0, 4)).size, 4, f + ': four patterns ' + r);
      assert.equal(r[0], 1, f + ': the open phrase keeps its number');
      assert.ok(r.slice(0, 4).every(x => x >= 0 && x !== 2), f); assert.equal(r[4], -1, f);
      assert.equal(await A(`JSON.stringify(S.phrases[2].slice(0, 16).map(r => r[0]))`), JSON.stringify([60, -1, -1, -1, 62, ...new Array(11).fill(-1)]), f + ': the other track');
      assert.match(said, /over 4 patterns/, f);
      await p.keyboard.press('Escape'); await p.waitForTimeout(100); await A(`undoStep(-1); 0`);
      assert.equal(await state(), before, f + ': one undo step takes the whole run back');
      // rolling again after that undo still works, and once more rewrites the same four: no more copies
      if (f !== 'euclidFill'){ await p.waitForTimeout(900); await A(`${f}(); 0`); await p.locator('.ask .genover select').selectOption('4'); await press();
        const again = await rows(); assert.equal(new Set(again.slice(0, 4)).size, 4, f + ': after undo ' + again); await press(); assert.deepEqual(await rows(), again, f + ': again');
        await p.keyboard.press('Escape'); for (let i = 0; i < 2 && await state() !== before; i++) await A(`undoStep(-1); 0`); assert.equal(await state(), before, f); }
    }
    // a typed number, and the whole song (to its last row, 3)
    await open('arpGen'); await over(-1); await p.locator('.ask .genover input').fill('6'); await p.locator('.ask .genover input').press('Enter');
    assert.equal(await p.locator('.ask').count(), 1, 'Enter in the number box keeps the panel'); await press();
    assert.ok((await rows()).every(x => x >= 0)); await p.keyboard.press('Escape'); await A(`undoStep(-1); 0`);
    await open('arpGen'); await over(0); await press();
    const w = await rows(); assert.ok(w.slice(0, 4).every(x => x >= 0) && w[4] === -1, String(w)); await p.keyboard.press('Escape'); await A(`undoStep(-1); 0`);
    // Drum pattern: rows, every part
    await open('drumPattern'); await over(4); await press();
    assert.equal(new Set((await rows()).slice(0, 4)).size, 4); await p.keyboard.press('Escape'); await A(`undoStep(-1); 0`);
    assert.equal(await state(), before, 'drum: one undo step');
    // no free phrases: refused, nothing written
    await p.waitForTimeout(900); await A(`for (let i = 3; i < NPH; i++){ S.phrases[i] = freshPhrase(); S.phrases[i][0][0] = 60; } saveSong(); 0`);
    const full = await state();
    for (const f of ['acidLine', 'drumPattern']){ await open(f); await over(8); await press(); assert.match(await A(`__said[__said.length - 1]`), /nothing changed/, f); assert.equal(await state(), full, f); await p.keyboard.press('Escape'); }
  } finally { await B.close(); }
});
