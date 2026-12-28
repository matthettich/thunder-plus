// ONE CHORD from the song's key (owner, 27 Dec). Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), vm = require('vm');
const src = require('./helpers').read('index.html');
const part = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i > 0 && j > i, a); return src.slice(i, j); };
const c = { NCOL: 4, isNoteV: v => v >= 0 && v < 120, ACID_SCALES: [['Minor', [0, 2, 3, 5, 7, 8, 10]], 0, 0, 0, 0, 0, ['Major', [0, 2, 4, 5, 7, 9, 11]]] };
vm.createContext(c); vm.runInContext(part('const ONE_TYPES', 'function oneChordGen').replace(/^const /gm, 'var '), c);
const MAJ = c.ACID_SCALES[6][1], MIN = c.ACID_SCALES[0][1], list = a => Array.from(a);

test('degrees, types, inversions and octave come from the key’s scale', () => {
  assert.deepEqual(list(c.oneChord(MAJ, 0, 0, 0, 0, 4)), [48, 52, 55]);       // I in C major
  assert.deepEqual(list(c.oneChord(MAJ, 0, 5, 0, 0, 4)), [57, 60, 64]);       // vi: A minor
  assert.deepEqual(list(c.oneChord(MIN, 9, 0, 1, 0, 3)), [45, 48, 52, 55]);   // A minor 7th
  assert.deepEqual(list(c.oneChord(MAJ, 0, 4, 1, 0, 4)), [55, 59, 62, 65]);   // V7
  assert.deepEqual(list(c.oneChord(MAJ, 0, 0, 0, 1, 4)), [52, 55, 60]);       // 1st inversion
  assert.deepEqual(list(c.oneChord(MAJ, 0, 0, 0, 2, 4)), [55, 60, 64]);
  assert.deepEqual(list(c.oneChord(MAJ, 0, 0, 3, 0, 4)), [48, 53, 55]);       // sus 4
  assert.equal(c.oneName(MAJ, 0), 'I'); assert.equal(c.oneName(MAJ, 1), 'ii'); assert.equal(c.oneName(MAJ, 6), 'vii°'); assert.equal(c.oneName(MIN, 0), 'i');
});
test('a scale without seven notes falls back to major or minor', () => {
  assert.deepEqual(list(c.oneScale([0, 3, 5, 7, 10])), MIN);
  assert.deepEqual(list(c.oneScale([0, 2, 4, 7, 9])), MAJ);
  assert.equal(c.oneScale(MIN), MIN);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: one chord on the cursor’s row of a poly track, one undo; a mono track has no such entry', { skip, timeout: 200000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 476, height: 1010, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  const p = B.page, A = s => m.app(p, s);
  try {
    await A(`(() => { S.scale = 1; S.sroot = 0; cs.song.x = 9; cs.song.y = 0; for (let t = 0; t <= MT; t++) S.song[0][t] = -1; arrNewAt(0, 9); tv = 'phrase'; cTrack = 9; cPhrase = firstPhrase(S.song[0][9]); cs.phrase.y = 3; draw(); return 0; })()`);
    const row = () => A(`S.phrases[cPhrase][3].slice(0, 4)`), before = await row();
    await p.waitForTimeout(900);
    await A(`oneChordGen(); 0`); await p.locator('.ask button.ok').click(); await p.waitForTimeout(150);
    const r = await row(); assert.equal(r.filter(n => n >= 0).length, 3); assert.equal(r[0] % 12, await A(`S.sroot`));
    assert.ok(await A(`(() => { const b = document.querySelector('.ask .askbox'), q = b.getBoundingClientRect(); return q.left >= 0 && q.right <= innerWidth && b.scrollWidth <= b.clientWidth; })()`), 'fits the phone');
    await p.keyboard.press('Escape'); await A(`undoStep(-1); 0`);
    assert.deepEqual(await row(), before);
    assert.equal(await A(`(cTrack = 9, genItems(true).some(i => i.a === 'one'))`), true);
    assert.equal(await A(`(cTrack = 0, genItems(true).some(i => i.a === 'one'))`), false);
  } finally { await B.close(); }
});
