// DESKTOP FX SCREEN (24 Dec, design step 6): a track with no effects folds the bottom panel to a 36 px bar; it opens with the first effect by any route.
// The FX screen is the exception (owner, 1 Jan): open there even on an empty track, so the fold rule is checked on MOD (the same focused track).
// GUI AUDIT (28 Dec): the same bar on every tracker screen; once open it stays until FOLD, another view or another song; FOLD / EXPAND are remembered. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 150000 };
test('source: the fold is worked out on redraw; only FOLD / EXPAND are saved, never into the panel\'s settings', () => {
  const f = src.slice(src.indexOf('function deckMiniWant(){'), src.indexOf('function deckLayout(){'));
  assert.match(f, /isMobile\(\) \|\| view !== 'tracker'/); assert.doesNotMatch(f, /deckSave|setDeck|localStorage|deck\.\w+ =/);
  assert.match(src, /function resetCursors\(\)\{ deckFoldReset\(\);/, 'another song folds it again');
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
test('1440x900: empty track folds to the bar, every route opens it, the last effect folds it, it stays open, EXPAND / FOLD are remembered, the panel\'s settings untouched', opt, async () => {
  const { B, ev, wait } = await open(1440, 900, { 'thunderplus-deck-v1': DECK });
  const st = async () => JSON.parse(await ev(STATE)), after = async s => { await ev(s + '; 0'); await wait(); return st(); };
  try {
    let r = await st();
    assert.equal(r.mini, false, 'open on FX, empty track'); assert.equal(r.body, true);
    assert.equal(r.slots, 4, 'four slots'); assert.equal(r.dogs, true, 'the dogs'); assert.equal(r.saved, DECK, 'byte for byte');
    const font = r.font;
    // the dogs dance with the song
    await B.page.click('#tSong'); await B.page.waitForTimeout(1000);
    assert.deepEqual(await ev("[!!tp.on, $('tStageDogs').querySelector('.dogs').classList.contains('dance')]"), [true, true]); await ev('tStop(); 0'); await wait();
    r = await after("go('mod')"); assert.equal(r.mini, true); assert.equal(r.body, false); assert.equal(r.bar, 36); assert.ok(r.deck <= 38, 'panel is the bar: ' + r.deck);
    // + ADD on the bar, then pick from the list
    await B.page.click('#dkmFxAdd'); await wait();
    assert.ok(await B.page.locator('#fxPick').count(), 'the effect list opens');
    await B.page.keyboard.press('Escape'); await ev("go('mod'); 0"); await wait();
    // a slot set, a paste / undo / load stand-in: the song's state alone decides
    r = await after("S.tfx[0][2] = freshTfx('eq'); fxChanged(0); draw()"); assert.equal(r.mini, false); assert.equal(r.body, true); 
    r = await after("go('fx'); cs.fx.y = 1"); assert.equal(r.slots, 4, 'cursor on an empty slot'); assert.equal(r.font, font, 'the text keeps its size');
    r = await after("cs.fx.y = 3; draw()"); assert.equal(r.slots, 4, 'controls open: four too'); assert.equal(r.dogs, false, 'no dogs with controls'); assert.equal(r.y, 3, 'the cursor stays');
    await ev("go('mod'); 0"); await wait();
    r = await after("S.tfx[0][2].on = false; draw()"); assert.equal(r.mini, false, 'switched off still counts');
    r = await after("S.tfx[0][2] = {type:'from-a-newer-build', on:true}; draw()"); assert.equal(r.mini, false, 'unknown type counts');
    r = await after("S.tfx[0][2] = null; cs.fx.y = 1; draw()"); assert.equal(r.mini, false, 'stays open: it does not jump about'); assert.equal(r.saved, DECK);
    r = await after("setView('synth'); setView('tracker'); go('mod')"); assert.equal(r.mini, true, 'another view: folded again');
    // undo brings an effect back
    await ev("S.tfx[0][0] = freshTfx('eq'); fxChanged(0); draw(); 0"); await B.page.waitForTimeout(1200);
    r = await after("S.tfx[0][0] = null; fxChanged(0); draw()"); await B.page.waitForTimeout(1200); r = await after("undoStep(-1)"); assert.equal(r.mini, false, 'undo opens it');
    r = await after("S.tfx[0].fill(null); resetCursors(); cFxT = 0; cs.fx.y = 1; draw()"); assert.equal(r.mini, true, 'another song: folded');
    // the master: the same rule, no M, S or CHAINS
    r = await after("cFxT = MT; draw()"); assert.equal(r.mini, true);
    assert.deepEqual(await ev("[$('dkmT').textContent, $('dkmMS').hidden, $('dkmChn').hidden]"), ['MASTER OUT', true, true]);
    r = await after("S.mfx[0] = freshTfx('eq'); draw()"); assert.equal(r.mini, false); await after("S.mfx[0] = null; cFxT = 0; resetCursors(); draw()");
    // every tracker screen folds, and the panel and grid don't move stepping through empty tracks
    for (const v of ['song', 'phrase', 'mixer', 'mod']) {
      await ev(`go('fx'); S.tfx.forEach(c => c.fill(null)); S.perf && (S.perf.lfo = {}); deckFoldReset(); go('${v}'); 0`); await wait(); const boxes = [];
      for (const t of [0, 1, 3]) { await ev(`cTrack = cFxT = cs.song.x = cs.mixer.x = ${t}; draw(); 0`); await wait(); boxes.push(await ev("JSON.stringify([$('tDeck').getBoundingClientRect(), grid.getBoundingClientRect(), $('dkMini').hidden])")); }
      assert.equal(new Set(boxes).size, 1, v); assert.match(boxes[0], /false\]$/, v);
    }
    // EXPAND and FOLD are remembered and win over the rule
    await ev("go('mod'); cFxT = 0; deckFoldReset(); draw(); 0"); await wait();
    await B.page.click('#dkmOpen'); await wait(); r = await st(); assert.equal(r.mini, false); assert.equal(r.saved, DECK);
    r = await after("cFxT = 1; draw()"); assert.equal(r.mini, false, 'still open on another track');
    await B.page.click('#dkFold'); await wait(); assert.equal((await st()).mini, true);
    r = await after("go('fx')"); assert.equal(r.mini, true, 'a remembered FOLD holds on FX too');
    assert.equal((await st()).saved, DECK);
    assert.deepEqual((await import('./sweep/ui-lib.mjs')).takeErrors(B.errors), []);
  } finally { await B.close(); }
});
test('the bar: fader, M and S are the panel\'s own, follow outside changes, keep the keys', opt, async () => {
  const { B, ev, wait } = await open(1024, 768, {});
  try {
    await ev("go('mod'); 0"); await wait();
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
for (const [w, h] of [[1024, 700], [1440, 900]]) test(`${w}x${h}, panel 500 px: every tracker screen has the same text size coming from a folded FX screen as from an open one`, opt, async () => {
  const { B, ev, wait } = await open(w, h, { 'thunderplus-deck-v1': JSON.stringify({ h: 500 }) });
  try {
    // (the same empty track both ways, open by EXPAND: with an effect the FX screen's own hint lines differ, and go() measures with the lines of the screen it leaves)
    const size = async (open, v) => { await ev(`go('fx'); dkPref = ${open} ? 'open' : 'fold'; cFxT = 0; cTrack = 0; cs.song.x = 0; draw(); 0`); await wait();
      assert.equal(await ev('dkMiniOn'), !open); await ev(`go('${v}'); 0`); await wait(); await ev('fit(); draw(); 0'); await wait(); return ev('scr.style.fontSize'); };   // (one settling refit both ways: Phrase keeps the size go() gave it)
    for (const v of ['song', 'phrase', 'inst', 'mixer', 'mod', 'project']) await size(false, v);   // (a screen's first visit settles its own size)
    for (const v of ['song', 'inst', 'mixer', 'mod', 'project']) assert.equal(await size(false, v), await size(true, v), v);
    // (GUI audit, 28 Dec) Pattern view takes the room it really has, so 32 rows fit: between 11 and about 13 px either way
    const f = parseFloat(await size(false, 'phrase')), o = parseFloat(await size(true, 'phrase'));
    assert.ok(o >= 11 && f >= o && f <= 13.1, `${o} open, ${f} folded`);
  } finally { await B.close(); }
});
test('the dogs give way to a long chain; SOLO · CLEAR on the bar; a duplicated track, a mixer step, a song put back, master effects, a bus track and FOLLOW', opt, async () => {
  const { B, ev, wait } = await open(1440, 900, {});
  const after = async s => { await ev((/fill\(null\)/.test(s) ? 'deckFoldReset(); ' : '') + s + '; 0'); await wait(); return ev('dkMiniOn'); };
  try {
    assert.equal(await ev('stgFxDogs'), true);
    await after("for (let k = 0; k < 7; k++) S.tfx[0][k] = freshTfx(k === 3 ? 'compressor' : 'eq'); cs.fx.y = 8; draw()");
    assert.deepEqual(await ev('[stgFxDogs, !$("tStageDogs").hidden]'), [false, false], 'seven effects: the chain gets the height');
    await after("S.tfx[0].fill(null); cs.fx.y = 1; go('mod')");
    // another track soloed: the bar says so and clears it, at 1024 too
    await B.page.setViewportSize({ width: 1024, height: 768 }); await after('S.mix[2].solo = true; draw()');
    assert.ok(await ev("!$('dkmSoloClr').hidden && [...$('dkMini').children].every(e => !e.getClientRects().length || e.getBoundingClientRect().right <= innerWidth + .5)"), 'shown, and fits 1024');
    await B.page.click('#dkmSoloClr'); await wait(); assert.deepEqual(await ev("[S.mix.some(m => m.solo), $('dkmSoloClr').hidden]"), [false, true]);
    // Duplicate track (the track "paste")
    await after("S.tfx[0][0] = freshTfx('eq'); cFxT = 0; draw()"); await after('dupTrack(false, 0)'); assert.equal(await ev('dkMiniOn'), false, 'the copy has effects: open');
    await after('S.tfx.forEach(a => a.fill(null)); cFxT = 0; draw()');
    // the Mixer's FX row (a command that adds an effect)
    assert.equal(await after('fxActiveStep(0, 1)'), false);
    // a song put in place (the loader's own path): with effects, then without
    const txt = await ev('JSON.stringify(songOut(S))');
    assert.equal(await after('S.tfx[0].fill(null); draw()'), true);
    assert.equal(await after(`perfSongIn(${JSON.stringify(txt)})`), false, 'loaded with an effect');
    assert.equal(await after('S.tfx[0].fill(null); draw()'), true);
    // the mastering preset puts effects on the master
    assert.equal(await after('cFxT = MT; draw()'), true);
    assert.equal(await after('S.mfx = mstPumpFresh(); draw()'), false, 'switched-off master effects count');
    await after('S.mfx.fill(null); draw()');
    // a bus track: the same rule, with its CHAINS route
    const bus = await ev('[...Array(ntr()).keys()].find(t => isBusT(t))'); assert.ok(bus != null, 'the demo has a bus');
    assert.equal(await after(`cFxT = ${bus}; S.tfx[${bus}].fill(null); draw()`), true); assert.equal(await ev("$('dkmChn').hidden"), false);
    assert.equal(await after(`S.tfx[${bus}][0] = freshTfx('eq'); draw()`), false);
    // FOLLOW while playing: the track and the fold stay
    await after('S.tfx[0].fill(null); cFxT = 0; setFollow(2); draw()'); await B.page.click('#tSong'); await B.page.waitForTimeout(2500);
    assert.deepEqual(await ev('[!!tp.on, cFxT, dkMiniOn]'), [true, 0, true]); await ev('tStop(); 0');
    assert.deepEqual((await import('./sweep/ui-lib.mjs')).takeErrors(B.errors), []);
  } finally { await B.close(); }
});
