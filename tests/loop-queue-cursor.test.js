// QUEUED LOOP (owner, 19 Dec: "I'd like loop to take effect once the playhead hits the currently playing pattern"). LOOP pressed while the song plays queues
// the pattern under the cursor: the song plays on until the playhead is on that row, then it loops there (syncLoop). On the playing row it loops at its end.
// After STOP, PLAY with LOOP on starts from the cursor. Source pins always; the real-page run is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const PW = process.env.PLAYWRIGHT || '/opt/npm-tools/node_modules/playwright/index.mjs';
test('pins: LOOP while playing queues (no patPlayRow jump), syncLoop waits for the playhead, STOP / PLAY clear it, the key blinks', () => {
  const tl = src.match(/function toggleLoopPat\(\)\{[\s\S]*?\n\}\n/)[0];
  assert.doesNotMatch(tl, /patRow = tp\.on && tp\.mode === 'song' \? patPlayRow\(\)/, 'no more looping the playing row at once');
  assert.match(tl, /loopQ = tp\.on && tp\.mode === 'song'/);
  assert.match(tl, /if \(loopQ\) loopQY = loopQPick\(\)/, '27 Dec: the row is locked at the press');
  const sl = src.match(/function syncLoop\(\)\{[\s\S]*?\n\}\n/)[0];
  assert.match(sl, /if \(loopQ\)\{[\s\S]*?const y = loopQY; if \(!loopQReached\(y\)\) return;[\s\S]*?setLoop\(\{v:'pat', y0:y, y1:y\}\)/);
  assert.match(src, /function tStop\(quiet\)\{\n  loopQ = false;/);
  assert.equal((src.match(/patRow = o\.row; patCur = cs\.song\.y; loopQ = false;/g) || []).length, 2, 'both start paths clear the queue and loop from the start row');
  assert.match(src, /#kLoop\.lq,#tLoop\.lq\{animation:lqBlink/);
  assert.match(src, /classList\.toggle\('lq', loopQ\)/);
});
test('in a real page: LOOP mid-song queues the cursor row, then loops it; on the playing row it loops at its end; STOP + PLAY starts at the cursor', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const ELECTRO = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 1600, height: 1000, storage: { 'thunderplus-platform-v1': 'desktop' } });
  const J = async e => JSON.parse(await app(B.page, `JSON.stringify(${e})`));
  const rowsNow = () => J(`tp.pos ? tp.pos.filter(q => q && q.phrase >= 0).map(q => q.row) : []`);
  try {
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), ELECTRO); await B.page.waitForTimeout(500);
    await app(B.page, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, $('toast').hidden = true, 1)`);
    const rows = await J(`(() => { const r = []; for (let y = 0; y < 256 && r.length < 3; y++) if (S.song[y].some(v => v >= 0)) r.push(y); return r; })()`);
    assert.ok(rows.length >= 2); const [a, b] = rows;
    // 1. LOOP mid-song, cursor on a later row: plays on, then loops it
    await app(B.page, `tStop(true), loopPat = false, go('song'), cs.song.y = ${b}, tStart('song', {row:${a}}), 1`); await B.page.waitForTimeout(800);
    await app(B.page, `tp.seq.__same = 1, toggleLoopPat(), 1`);
    let r = await J(`({q: loopQ, loopV: tp.loopV, on: tp.on, lit: $('kLoop').classList.contains('lq'), same: tp.seq.__same})`);
    assert.ok(r.q && r.on && !r.loopV, 'queued, nothing loops yet: ' + JSON.stringify(r)); assert.ok(await rowsNow().then(x => x.every(y => y === a)), 'still on the first row');
    let hit = false; for (let i = 0; i < 120 && !hit; i++) { await B.page.waitForTimeout(250); hit = (await rowsNow()).includes(b); }
    assert.ok(hit, 'the song played on to the cursor row'); await B.page.waitForTimeout(500);
    r = await J(`({q: loopQ, loopV: tp.loopV, row: patRow, same: tp.seq.__same})`); assert.ok(!r.q && r.loopV === 'pat' && r.row === b && r.same === 1, 'looping the cursor row, not restarted: ' + JSON.stringify(r));
    await app(B.page, `tStopUser(), 1`); await B.page.waitForTimeout(300);
    // 2. STOP + PLAY with LOOP on starts from the cursor
    await app(B.page, `cs.song.y = ${a}, press('play'), 1`); await B.page.waitForTimeout(800);
    r = await J(`({on: tp.on, row0: tp.row0, loopV: tp.loopV, q: loopQ})`); assert.ok(r.on && r.row0 === a && r.loopV === 'pat' && !r.q, 'PLAY starts at the cursor and loops it: ' + JSON.stringify(r)); await app(B.page, `tStopUser(), 1`); await B.page.waitForTimeout(300);
    // 3. LOOP with the cursor on the playing row: loops it at its end, no jump
    await app(B.page, `loopPat = false, cs.song.y = ${a}, tStart('song', {row:${a}}), 1`); await B.page.waitForTimeout(800);
    await app(B.page, `tp.seq.__same = 1, toggleLoopPat(), 1`); await B.page.waitForTimeout(400);
    r = await J(`({q: loopQ, loopV: tp.loopV, row: patRow, same: tp.seq.__same, cy: cs.song.y})`); assert.ok(!r.q && r.loopV === 'pat' && r.row === a && r.same === 1 && r.cy === a, 'on the playing row: loops at once, no jump: ' + JSON.stringify(r));
    await B.page.waitForTimeout(4000); assert.ok((await rowsNow()).every(y => y === a), 'stays on the row');
    // LOOP off: carries on
    await app(B.page, `toggleLoopPat(), 1`); r = await J(`({on: tp.on, loopV: tp.loopV, q: loopQ})`); assert.ok(r.on && !r.q, 'LOOP off: plays on'); await app(B.page, `tStopUser(), 1`);
    // 4. LOCKED AT THE PRESS (27 Dec): with FOLLOW = PATTERN and the cursor moved (by hand or by FOLLOW) after LOOP, the row chosen at the press is the one that loops; each entry point
    for (const [name, press] of [['LOOP pad key', `press('loop')`], ['tab-bar LOOP', `$('tLoop').click()`], ['Alt+L', null]]) {
      await app(B.page, `tStop(true), loopPat = false, setFollow(1), go('song'), cs.song.y = ${b}, tStart('song', {row:${a}}), 1`); await B.page.waitForTimeout(600);
      if (press) await app(B.page, `cs.song.y = ${b}, ${press}, 1`); else { await app(B.page, `cs.song.y = ${b}, 1`); await B.page.keyboard.press('Alt+KeyL'); } await app(B.page, `cs.song.y = ${a}, draw(), 1`);
      r = await J(`({q: loopQ, y: loopQY, label: $('tLoopN').textContent})`); assert.ok(r.q && r.y === b && r.label === 'Q' + (await J(`rS(${b}, 3)`)), name + ': target stays: ' + JSON.stringify(r));
      let at = false; for (let i = 0; i < 120 && !at; i++) { await B.page.waitForTimeout(250); at = await J(`!loopQ`); }
      r = await J(`({row: patRow, loopV: tp.loopV})`); assert.ok(at && r.loopV === 'pat' && r.row === b, name + ': loops the locked row: ' + JSON.stringify(r));
      await B.page.waitForTimeout(1500); assert.ok((await rowsNow()).includes(b) && await J(`patRow`) === b, name + ': still on it');
      await app(B.page, `tStopUser(), 1`); await B.page.waitForTimeout(300);
    }
    // LOOP again while queued cancels
    await app(B.page, `loopPat = false, cs.song.y = ${b}, tStart('song', {row:${a}}), 1`); await B.page.waitForTimeout(500);
    await app(B.page, `toggleLoopPat(), toggleLoopPat(), 1`); r = await J(`({q: loopQ, l: loopPat, v: tp.loopV})`); assert.ok(!r.q && !r.l && !r.v, 'cancelled: ' + JSON.stringify(r)); await app(B.page, `tStopUser(), 1`);
  } finally { await B.close(); }
});
