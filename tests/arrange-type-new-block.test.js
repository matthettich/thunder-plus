// TYPE INTO AN EMPTY ARRANGE SLOT (build 781; owner, 6 Dec: "typing a note, or an OFF, into a phrase where the playhead / cursor sits over an
// empty arrange slot makes a new pattern in that slot"). Wiring pinned as text; the real-page run is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
test('wiring: slotBlock makes the block with newBlock and is called by typeNote, typeOff, editTap, EDIT+arrows and step REC', () => {
  const m = /function slotBlock\(\)\{([\s\S]*?)\n\}\n/.exec(src); assert.ok(m, 'slotBlock exists');
  const b = m[1];
  assert.match(b, /if \(pvActive\(\)\)\{ pendOrphan\(\); return false; \}/, 'no slot block on the Pattern view');
  assert.match(b, /S\.song\[y\]\[x\] >= 0\) return false/, 'nothing when the slot has a block');
  assert.match(b, /isBusT\(x\)/, 'not on a bus');
  assert.match(b, /newBlock\(\{x, y\}, -1\)/, 'the same path as EDIT x2 / GEN on an empty cell (UNIQUE PER TRACK is its own)');
  assert.match(b, /cSect = cid; cPhrase = p;/, 'the editor opens the new phrase');
  assert.match(src, /slotBlock\(\);\n  const n = clamp\(kOct \* 12 \+ semi, 0, 119\), x = c\.x;\n  setCell\('phrase', x, c\.y, n\)/, 'typeNote');
  assert.match(src, /slotBlock\(\); const x = c\.x; setCell\('phrase', x, c\.y, OFF\)/, 'typeOff');
  assert.match(src, /if \(k === 'note' && tv === 'phrase' && typeof slotBlock === 'function'\) slotBlock\(\); insertAt\(c\.x, c\.y, k, true\)/, 'editTap (the pad EDIT and Enter on an empty note)');
  assert.match(src, /if \(k === 'note' && tv === 'phrase'\) slotBlock\(\); return insertAt\(c\.x, c\.y, k\)/, 'EDIT+arrows');
  assert.match(src, /slotBlock\(\);\n  if \(!S\.phrases\[cPhrase\]\) S\.phrases\[cPhrase\] = freshPhrase\(\);/, 'step REC');
  assert.equal((src.match(/slotBlock\(\);/g) || []).length, 5, 'five calls');
  assert.match(b, /if \(pendOrphan\(\)\) return false;/, 'an empty phrase on no block waits for the cell');
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: a note, an OFF and the pad EDIT over an empty slot make a block; one undo removes note and block; a filled slot is as before', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 1200, height: 900 });
  const pg = B.page;
  try {
    await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E); await pg.waitForTimeout(500);
    await app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, 1)`);
    await app(pg, `tStop(true), go('song'), (cs.song.x = 1, cs.song.y = 3, cTrack = 1, 1)`);
    const id = await app(pg, `S.song[3][1]`); assert.ok(id >= 0);
    await app(pg, `(pvOn = false, go('phrase'), 1)`);
    const ph0 = await app(pg, `cPhrase`);
    // cursor onto an empty slot of the same track, the open phrase stays the old one
    await app(pg, `(cs.song.y = 60, cs.song.x = 1, cTrack = 1, cs.phrase.y = 2, 1)`);
    assert.equal(await app(pg, `S.song[60][1]`), -1);
    await app(pg, `(typeNote(0), 1)`); await pg.waitForTimeout(50);
    const cid = await app(pg, `S.song[60][1]`); assert.ok(cid >= 0, 'a block lands in the empty slot');
    const p1 = await app(pg, `cPhrase`); assert.notEqual(p1, ph0, 'the editor is on the new phrase');
    assert.equal(await app(pg, `firstPhrase(${cid})`), p1);
    assert.ok(await app(pg, `S.phrases[${p1}][2][0] >= 0`), 'the note is in the new phrase');
    await app(pg, `(undoStep(-1), 1)`); await pg.waitForTimeout(50);
    assert.equal(await app(pg, `S.song[60][1]`), -1, 'one undo removes the block');
    assert.equal(await app(pg, `!!(S.phrases[${p1}] && S.phrases[${p1}][2][0] >= 0)`), false, 'and the note');
    // an OFF
    await app(pg, `(cPhrase = ${ph0}, cs.song.y = 61, cs.song.x = 1, cTrack = 1, cs.phrase.y = 0, cs.phrase.x = 0, typeOff(), 1)`); await pg.waitForTimeout(50);
    const c2 = await app(pg, `S.song[61][1]`); assert.ok(c2 >= 0, 'an OFF makes a block too');
    assert.equal(await app(pg, `S.phrases[firstPhrase(${c2})][0][0] === OFF`), true);
    // the pad's EDIT on an empty note (editTap)
    await app(pg, `(cPhrase = ${ph0}, cs.song.y = 62, cs.song.x = 1, cTrack = 1, cs.phrase.y = 1, cs.phrase.x = 0, editTap(), 1)`); await pg.waitForTimeout(50);
    assert.ok(await app(pg, `S.song[62][1]`) >= 0, 'EDIT makes a block');
    // a filled slot: no new block, the note goes into the open phrase as before
    const before = await app(pg, `S.song.flat().filter(v => v >= 0).length`);
    await app(pg, `(cPhrase = ${ph0}, cs.song.y = 3, cs.song.x = 1, cTrack = 1, cs.phrase.y = 5, cs.phrase.x = 0, typeNote(2), 1)`); await pg.waitForTimeout(50);
    assert.equal(await app(pg, `S.song.flat().filter(v => v >= 0).length`), before);
    assert.equal(await app(pg, `cPhrase`), ph0);
  } finally { await B.close(); }
});

test('in a real page: an empty phrase on no block (New, a reload) joins the song at the cursor\u2019s cell with its first note, once; browsing places nothing', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1200, height: 900 });
  const pg = B.page;
  const blocks = () => app(pg, `S.song.flat().filter(v => v >= 0).length`);
  const wait = () => pg.waitForTimeout(80);
  const clean = () => app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, 1)`);
  // A new song on the Phrase screen, then what a reload leaves: nothing waiting and no block for the open phrase.
  const orphan = async () => { await app(pg, `(tStop(true), pvOn = window.PVT, go('phrase'), setDirty(false), newSong(), 1)`); await wait();
    await app(pg, `(pendPlace = null, cs.phrase.x = 0, cs.phrase.y = 0, draw(), 1)`); assert.equal(await blocks(), 0); };
  const placed = async (how) => { await wait(); assert.equal(await blocks(), 1, how + ': one block');
    assert.equal(await app(pg, `firstPhrase(S.song[0][0])`), await app(pg, `cPhrase`), how + ': it holds the open phrase');
    assert.ok(await app(pg, `!isEmptyPhrase(S.phrases[cPhrase])`), how + ': and the entry'); };
  const undone = async (how) => { await app(pg, `(undoStep(-1), 1)`); await wait(); assert.equal(await blocks(), 0, how + ': one undo removes the block');
    assert.ok(await app(pg, `isEmptyPhrase(S.phrases[cPhrase])`), how + ': and the entry'); };
  try {
    await clean();
    for (const pv of [false, true]){ await app(pg, `(window.PVT = ${pv}, 1)`);
    for (const [how, js] of [['note key', `typeNote(0)`], ['OFF', `typeOff()`], ['EDIT', `editTap()`], ['EDIT+arrow', `bump(1, false)`], ['step REC', `(rec.on = true, rec.chord = null, recNote(48, -1, 0, null), rec.on = false)`],
      ['paste', `(clip = {v:'phrase', d:[[48]], x0:0}, paste())`], ['while playing', `(tStart('song', {row:0}), typeNote(0))`]]){
      await orphan(); await app(pg, `(${js}, 1)`); await placed(how);
      await app(pg, `(tStop(true), cs.phrase.y = 4, typeNote(2), 1)`); await wait(); assert.equal(await blocks(), 1, how + ': not placed twice');
      await app(pg, `(undoStep(-1), 1)`); await wait(); await undone(how);
    } }
    await app(pg, `(window.PVT = false, 1)`);
    // the GEN menu, then a generator's write
    await orphan(); await app(pg, `(genMenuOpen(true), sxMenuEl && sxMenuEl.remove(), 1)`); assert.equal(await blocks(), 0, 'opening GEN places nothing');
    await app(pg, `((S.phrases[cPhrase] || (S.phrases[cPhrase] = freshPhrase()))[0][0] = 48, saveSong(), 1)`); await placed('GEN');
    // browsing phrases by number places nothing
    await orphan(); await app(pg, `(cPhrase = 5, draw(), cPhrase = 9, saveSong(), draw(), 1)`); await wait();
    assert.equal(await blocks(), 0); assert.equal(await app(pg, `pendPlace`), null);
    // a real reload of the page
    await app(pg, `(go('song'), go('phrase'), S.song[0][0] = -1, pendPlace = null, saveSong(), flushSong(), saveCur(), setDirty(false), 1)`); await pg.waitForTimeout(900);
    await pg.reload(); await pg.waitForFunction(() => window.__seqTest); await pg.waitForTimeout(1500); await clean();
    await app(pg, `(go('phrase'), cs.phrase.x = 0, cs.phrase.y = 0, typeNote(0), 1)`); await wait();
    assert.equal(await blocks(), 1, 'after a reload the note has its block');
  } finally { await B.close(); }
});
