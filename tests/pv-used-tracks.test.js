// PATTERN VIEW: A TRACK WITH ANYTHING ANYWHERE IN THE SONG STAYS OPEN (14 Dec 2026, owner). It used to fold to a narrow strip whenever it had no block on the song row shown, so the columns jumped as the playhead moved
// between song rows. Now only a track with no block on any song row folds (pvFold, the EMPTY button); the answer is one scan of the song, kept until songVer changes.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');

test('source: pvLines folds a track only when no song row has a block on it; Tab steps by the same rule', () => {
  assert.ok(src.includes('if (!cur && cid < 0 && pvFold && !isBusT(t) && !pvSongUsed()[t]){'));
  assert.ok(src.includes('|| t === MT || isBusT(t) || pvSongUsed()[t]) return t; }'));
});
test('pvSongUsed: marks every track with a block on any row, is cached until songVer or the song changes, and costs no rescan per call', () => {
  const f = src.match(/let pvUsedMemo = null;\nfunction pvSongUsed\(\)\{[\s\S]*?\n\}\n/)[0];
  let scans = 0; const song = Array.from({ length: 256 }, () => Array.from({ length: 17 }, () => -1));
  const rows = new Proxy(song, { get(t, k, r) { if (k === Symbol.iterator) { scans++; } return Reflect.get(t, k, r); } });
  const c = { MT: 16, songVer: 1, S: { song: rows } }; vm.createContext(c); vm.runInContext(f.replace('let pvUsedMemo', 'var pvUsedMemo') + '\nthis.f = pvSongUsed;', c);
  song[200][5] = 3; song[0][16] = 0;
  const u = c.f(); assert.equal(u[5], true); assert.equal(u[16], true); assert.equal(u[0], false); assert.equal(u[4], false);
  const n = scans; for (let i = 0; i < 50; i++) c.f(); assert.equal(scans, n, 'cached: no scan per call');
  song[3][0] = 1; c.vm = 0; assert.equal(c.f()[0], false, 'still the cached answer until the song changes');
  vm.runInContext('songVer++', c); assert.equal(c.f()[0], true, 'a song change (songVer) rescans');
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: a track with a block only on another song row is open (full width) in the Pattern view, and its width does not change from row to row; a track empty everywhere folds', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1500, height: 800 });
  try {
    // an otherwise empty song: track 1 has a block on row 0, track 3 only on row 5, tracks 2 and 4 nothing anywhere
    await app(B.page, `for (const r of S.song) for (let t = 0; t < r.length; t++) r[t] = -1; S.song[0][0] = 0; S.song[5][2] = 1; ensureSectPhrase(0); ensureSectPhrase(1); saveSong(); setView('tracker'); go('phrase'); pvSetMode(true); cs.song.y = 0; pvFold = true; draw(); 0`);
    await B.page.waitForTimeout(400);
    const info = async () => JSON.parse(await app(B.page, `JSON.stringify([...grid.querySelectorAll(':scope > .ln:first-child span')].filter(s => /pvh|pvfh/.test(s.className)).map(s => ({fold: /pvfh/.test(s.className), t: s.textContent.trim().slice(0, 6)})))`));
    const a = await info(); const w = () => app(B.page, `grid.scrollWidth`);
    const w0 = await w();
    assert.ok(a.some(x => !x.fold && /^03/.test(x.t)), 'track 3 (a block on row 5 only) is open on row 0: ' + JSON.stringify(a));
    assert.ok(a.some(x => x.fold), 'tracks empty everywhere are still folded: ' + JSON.stringify(a));
    await app(B.page, `cs.song.y = 5; draw(); 0`); await B.page.waitForTimeout(200);
    const b = await info(); assert.equal(await w(), w0, 'the grid is as wide on row 5 as on row 0 (no jump)');
    assert.deepEqual(b.map(x => x.fold), a.map(x => x.fold), 'the same tracks are open on both rows');
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
