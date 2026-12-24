// DESKTOP FX SCREEN (24 Dec, design step 6): a track with no effects folds the bottom panel to a 36 px bar; it opens with the first effect by any route. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 150000 };
test('source: the fold is worked out on redraw and never saved', () => {
  const f = src.slice(src.indexOf('function deckMiniWant(){'), src.indexOf('function deckLayout(){'));
  assert.match(f, /tv !== 'fx' \|\| isMobile\(\)/); assert.doesNotMatch(f, /deckSave|setDeck|localStorage|deck\.\w+ =/);
  assert.match(src, /function resetCursors\(\)\{ dkHold = null;/, 'another song drops EXPAND');
});
async function open(width, height, storage) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width, height, storage });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(500);
  await ev("loadElectro(); 0"); await B.page.waitForTimeout(1200);
  await ev("setView('tracker'); go('fx'); S.tfx[0].fill(null); S.tfx[1].fill(null); S.mfx.fill(null); cFxT = 0; cs.fx.y = 1; draw(); 0"); await wait();
  return { B, ev, wait };
}
const STATE = `(() => { const h = e => e && e.getBoundingClientRect().height | 0, p = grid.querySelector('.fxpane'), n = p ? [...p.querySelectorAll('span.lb[data-x="0"]')].filter(l => { const r = l.getBoundingClientRect(), q = p.getBoundingClientRect(); return +l.dataset.y >= 1 && +l.dataset.y <= 8 && r.top >= q.top - 3 && r.bottom <= q.bottom + 3; }).length : -1;
  return JSON.stringify({ mini: !$('dkMini').hidden, body: !$('dkBody').hidden, bar: h($('dkMini')), deck: h($('tDeck')), slots: n, dogs: !$('tStage').hidden && !$('tStageDogs').hidden, saved: localStorage.getItem('thunderplus-deck-v1'), y: cs.fx.y, font: scr.style.fontSize }); })()`;
const DECK = JSON.stringify({ on: true, scope: true, inst: true, chn: false, fx: true, strip: true, h: 230, ws: 300, wf: 320, fxbar: true, perf: true, perfOn: false, mod: true });
test('1440x900: empty track folds to the bar, every route opens it, the last effect folds it, EXPAND holds until the track changes, nothing saved', opt, async () => {
  const { B, ev, wait } = await open(1440, 900, { 'thunderplus-deck-v1': DECK });
  const st = async () => JSON.parse(await ev(STATE)), after = async s => { await ev(s + '; 0'); await wait(); return st(); };
  try {
    let r = await st();
    assert.equal(r.mini, true); assert.equal(r.body, false); assert.equal(r.bar, 36); assert.ok(r.deck <= 38, 'panel is the bar: ' + r.deck);
    assert.equal(r.slots, 8, 'all eight slots'); assert.equal(r.dogs, true, 'the dogs'); assert.equal(r.saved, DECK, 'byte for byte');
    const font = r.font;
    // the dogs dance with the song
    await B.page.click('#tSong'); await B.page.waitForTimeout(1000);
    assert.deepEqual(await ev("[!!tp.on, $('tStageDogs').querySelector('.dogs').classList.contains('dance')]"), [true, true]); await ev('tStop(); 0'); await wait();
    // + ADD on the bar, then pick from the list
    await B.page.click('#dkmFxAdd'); await wait();
    assert.ok(await B.page.locator('#fxPick').count(), 'the effect list opens');
    await B.page.keyboard.press('Escape');
    // a slot set, a paste / undo / load stand-in: the song's state alone decides
    r = await after("S.tfx[0][2] = freshTfx('eq'); fxChanged(0); draw()"); assert.equal(r.mini, false); assert.equal(r.body, true); assert.equal(r.slots, 8, 'cursor on an empty slot'); assert.equal(r.font, font, 'the text keeps its size');
    r = await after("cs.fx.y = 3; draw()"); assert.equal(r.slots, 4, 'controls open: four'); assert.equal(r.dogs, false, 'no dogs with controls'); assert.equal(r.y, 3, 'the cursor stays');
    r = await after("S.tfx[0][2].on = false; draw()"); assert.equal(r.mini, false, 'switched off still counts');
    r = await after("S.tfx[0][2] = {type:'from-a-newer-build', on:true}; draw()"); assert.equal(r.mini, false, 'unknown type counts');
    r = await after("S.tfx[0][2] = null; cs.fx.y = 1; draw()"); assert.equal(r.mini, true, 'folds again'); assert.equal(r.saved, DECK);
    // undo brings an effect back
    await ev("S.tfx[0][0] = freshTfx('eq'); fxChanged(0); draw(); 0"); await B.page.waitForTimeout(1200);
    r = await after("S.tfx[0][0] = null; fxChanged(0); draw()"); await B.page.waitForTimeout(1200); r = await after("undoStep(-1)"); assert.equal(r.mini, false, 'undo opens it');
    r = await after("S.tfx[0].fill(null); draw()"); assert.equal(r.mini, true);
    // EXPAND holds on this track, through another screen; another track drops it
    await B.page.click('#dkmOpen'); await wait(); r = await st(); assert.equal(r.mini, false); assert.equal(r.saved, DECK);
    r = await after("go('mixer')"); r = await after("go('fx')"); assert.equal(r.mini, false, 'still held');
    r = await after("cFxT = 1; draw()"); assert.equal(r.mini, true); r = await after("cFxT = 0; draw()"); assert.equal(r.mini, true, 'the hold is gone');
    // master: the same rule, no M, S or CHAINS
    r = await after("cFxT = MT; draw()"); assert.equal(r.mini, true);
    assert.deepEqual(await ev("[$('dkmT').textContent, $('dkmMS').hidden, $('dkmChn').hidden]"), ['MASTER OUT', true, true]);
    r = await after("S.mfx[0] = freshTfx('eq'); draw()"); assert.equal(r.mini, false); await after("S.mfx[0] = null; cFxT = 0; draw()");
    // the other screens never fold, and the panel and grid don't move stepping through tracks
    for (const v of ['song', 'phrase', 'mixer', 'mod']) {
      await ev(`go('${v}'); 0`); await wait(); const boxes = [];
      for (const t of [0, 1, 3]) { await ev(`cTrack = cFxT = cs.song.x = cs.mixer.x = ${t}; draw(); 0`); await wait(); boxes.push(await ev("JSON.stringify([$('tDeck').getBoundingClientRect(), grid.getBoundingClientRect(), $('dkMini').hidden])")); }
      assert.equal(new Set(boxes).size, 1, v); assert.match(boxes[0], /true\]$/, v);
    }
    assert.equal((await st()).saved, DECK);
    assert.deepEqual((await import('./sweep/ui-lib.mjs')).takeErrors(B.errors), []);
  } finally { await B.close(); }
});
test('the bar: fader, M and S are the panel\'s own, follow outside changes, keep the keys', opt, async () => {
  const { B, ev, wait } = await open(1024, 768, {});
  try {
    assert.equal(await ev("$('dkMini').hidden"), false);
    assert.ok(await ev("[...$('dkMini').children].every(e => !e.getClientRects().length || e.getBoundingClientRect().right <= innerWidth + .5)"), 'fits 1024');
    await B.page.click('#dkmMute'); await wait(); assert.equal(await ev('S.mix[0].mute'), true);
    await B.page.click('#dkmSolo'); await wait(); assert.deepEqual(await ev('[S.mix[0].mute, S.mix[0].solo]'), [false, true], 'the solo rule');
    await ev('S.mix[0].solo = false; S.mix[0].vol = 100; draw(); 0'); await wait();
    assert.deepEqual(await ev("[$('dkmVol').getAttribute('aria-valuenow'), $('dkmSolo').classList.contains('on')]"), ['100', false]);
    await B.page.focus('#dkmVol'); await B.page.keyboard.press('ArrowRight'); assert.equal(await ev('S.mix[0].vol'), 104);
    await ev("S.tfx[0][0] = freshTfx('eq'); draw(); 0"); await wait();
    assert.equal(await ev('document.activeElement.id'), 'stVol', 'the keys go with the fader');
  } finally { await B.close(); }
});
test('a panel hidden by hand stays hidden and no bar shows', opt, async () => {
  const off = JSON.stringify({ on: false });
  const { B, ev } = await open(1440, 900, { 'thunderplus-deck-v1': off });
  try { assert.deepEqual(await ev("[$('tDeck').hidden, $('dkMini').hidden, localStorage.getItem('thunderplus-deck-v1')]"), [true, true, off]); } finally { await B.close(); }
});
