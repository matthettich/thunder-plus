// GUI AUDIT, COMPUTERS (28 Dec): one-line top bar with KEY beside TRANSP, the folded bottom panel on every tracker screen, key hints behind "?", Pattern view text 11-13 px,
// Edit ▾ submenus, the waveform behind the Shape on short windows, the stage default on a short laptop. Real page, opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 240000 };
test('source: the stage default and the key hints default are the computer\'s own', () => {
  assert.match(src, /function smallScr\(\)\{ try \{ return isMobile\(\) && Math\.min\(screen\.width, screen\.height\) < 900;/);
  assert.match(src, /return v == null \? isMobile\(\) : v !== '0';/);
});
async function open(width, height, storage, mobile) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width, height, storage: { 'thunderplus-platform-v1': mobile ? 'mobile' : 'desktop', ...storage }, mobile });
  const ev = s => app(B.page, s), wait = ms => B.page.waitForTimeout(ms || 500);
  await ev('loadElectro(); 0'); await wait(1200);
  await ev("setView('tracker'); go('phrase'); S.tfx.forEach(a => a.fill(null)); S.mfx.fill(null); if (S.perf) S.perf.lfo = {}; draw(); 0"); await wait();
  return { B, ev, wait, errors: () => takeErrors(B.errors) };
}
const box = (B, s) => B.page.evaluate(q => { const e = document.querySelector(q); if (!e || !e.getClientRects().length) return null; const r = e.getBoundingClientRect(); return { l: r.left, t: r.top, r: r.right, b: r.bottom, w: r.width, h: r.height }; }, s);

test('1280x720: one-line bars, KEY, 32 rows at 11 px, the panel folds, opens, stays, and remembers FOLD / EXPAND; "?" holds the hints', opt, async () => {
  const { B, ev, wait, errors } = await open(1280, 720, {});
  try {
    assert.ok((await box(B, '.top')).h < 60, 'top bar on one line');
    assert.equal(await ev("$('tKeyTrans').parentNode.id"), 'tSelBar'); assert.ok((await box(B, '.ttabbar')).h < 45, 'tabs and transport on one line');
    await B.page.click('#tKeyTrans'); assert.equal(await ev('xposeArm'), true, 'the same switch'); await B.page.click('#tKeyTrans');
    assert.ok(parseFloat(await ev('scr.style.fontSize')) >= 10.99, 'text at least 11 px');
    assert.equal(await ev("(() => { const g = grid.getBoundingClientRect(); return [...grid.querySelectorAll('.ln .rn')].filter(l => l.getBoundingClientRect().bottom <= g.bottom + 1).length; })()"), 32);
    assert.ok((await box(B, '.pvbar button')).h >= 24);
    // Arrange: whole rows, no specks
    assert.ok(await ev("(() => { const g = arrGrid.getBoundingClientRect(); return [...arrGrid.children].every(r => { const q = r.getBoundingClientRect(); return q.top >= g.bottom - 1 || q.bottom <= g.bottom + 1; }); })()"), 'no half row');
    assert.equal(await ev("getComputedStyle(arrGrid.querySelector('b')).fontSize"), '0px');
    // the panel
    assert.equal(await ev('dkMiniOn'), true, 'no effects, no LFOs: folded');
    await ev("S.tfx[1][0] = freshTfx('eq'); draw(); 0"); await wait(); assert.equal(await ev('dkMiniOn'), true, 'another track\'s effect');
    await ev('pvGo(1, cs.song.y, null, null); draw(); 0'); await wait(); assert.equal(await ev('dkMiniOn'), false, 'reached: opens');
    await ev('pvGo(0, cs.song.y, null, null); draw(); 0'); await wait(); assert.equal(await ev('dkMiniOn'), false, 'and stays');
    await ev("go('mixer'); 0"); await wait(); assert.equal(await ev('dkMiniOn'), false, 'another tracker screen is not another view');
    await ev("setView('synth'); setView('tracker'); go('phrase'); 0"); await wait(); assert.equal(await ev('dkMiniOn'), true, 'another view: folded again');
    await B.page.click('#dkmOpen'); await wait(); assert.equal(await ev('dkMiniOn'), false); assert.equal(await ev("localStorage.getItem('thunderplus-deckfold-v1')"), 'open');
    await ev('resetCursors(); draw(); 0'); await wait(); assert.equal(await ev('dkMiniOn'), false, 'EXPAND wins over another song');
    await B.page.click('#dkFold'); await wait(); assert.equal(await ev('dkMiniOn'), true); assert.equal(await ev("localStorage.getItem('thunderplus-deckfold-v1')"), 'fold');
    await ev('pvGo(1, cs.song.y, null, null); draw(); 0'); await wait(); assert.equal(await ev('dkMiniOn'), true, 'FOLD wins over the rule');
    await ev("S.tfx[1][1] = freshTfx('delay'); draw(); 0"); await wait(); assert.equal(await ev('dkMiniOn'), false, 'an effect added opens it');
    await ev('pvGo(0, cs.song.y, null, null); draw(); 0'); await wait();
    // key hints
    assert.equal((await box(B, '#tHint')), null); await B.page.click('#fpQ'); await wait();
    const help = await B.page.locator('#fpHelp').innerText(); assert.ok(help.length > 60 && /ARRANGE/.test(help), 'the hints, Arrange\'s too');
    await B.page.keyboard.press('Escape'); assert.equal(await box(B, '#fpHelp'), null);
    await ev('setKeyHints(true); 0'); await wait(); assert.ok(await box(B, '#tHint')); assert.equal(await box(B, '#fpQ'), null);
    // TEXT SIZE still moves the text, either way
    const at = async v => { await ev(`setTScale(${v}); 0`); await wait(); return parseFloat(await ev('scr.style.fontSize')); };
    const d = await at(80); assert.ok(await at(200) > d * 2); assert.ok(await at(60) < d);
    assert.deepEqual(errors(), []);
  } finally { await B.close(); }
});
test('1280x720 Edit ▾: six submenus beside the menu, by mouse and keys, all of it on the screen', opt, async () => {
  const { B, ev, wait, errors } = await open(1280, 720, {});
  try {
    await ev("go('song'); draw(); 0"); await wait();
    await B.page.click('#bEdit'); await wait();
    assert.deepEqual(await B.page.locator('#gedit > .msub > span').allTextContents(), ['Rows', 'Song blocks', 'Track', 'Make', 'Move', 'Play']);
    assert.ok(await ev("$('gedit').scrollHeight <= $('gedit').clientHeight + 1"), 'no scrolling');
    const all = await ev('editItems().filter(x => x && !x.h).length'), here = await B.page.locator('#gedit > .fitem:not(.msub), #gedit > .msubbox > .fitem').count();
    assert.ok(here >= all - 8, `items kept (${here} of ${all}, the value and play keys are left out as before)`);
    const inside = async () => { const q = await box(B, '#gedit > .msubbox.mfly:not([hidden])'), m = await box(B, '#gedit'); assert.ok(q && q.l >= 0 && q.r <= 1280 && q.t >= 0 && q.b <= 720, JSON.stringify(q)); assert.ok(q.r <= m.l + 3 || q.l >= m.r - 3, 'beside the menu'); };
    await B.page.locator('#gedit > .msub', { hasText: 'Track' }).hover(); await wait(); await inside();
    await B.page.locator('#gedit > .msub', { hasText: 'Track' }).click(); await wait(); await inside();   // a click after the hover keeps it open
    await B.page.locator('#gedit .msubbox.mfly:not([hidden]) .fitem', { hasText: 'Mute / unmute this track' }).click(); await wait();
    assert.equal(await ev("$('gedit').hidden"), true); assert.equal(await ev('S.mix[0].mute'), true);
    // keys: ▼ to a row, Enter or ▶ goes in, ▲▼ stay inside, Esc and ◀ come back
    await B.page.focus('#bEdit'); await B.page.keyboard.press('Enter'); await wait();
    await B.page.locator('#gedit > .msub', { hasText: 'Play' }).focus(); await B.page.keyboard.press('Enter'); await wait(); await inside();
    const where = () => ev("document.activeElement.closest('.msubbox') ? 'in' : document.activeElement.textContent");
    assert.equal(await where(), 'in'); for (let i = 0; i < 9; i++) await B.page.keyboard.press('ArrowDown'); assert.equal(await where(), 'in');
    await B.page.keyboard.press('Escape'); assert.match(await where(), /^Play/); assert.equal(await ev("$('gedit').hidden"), false);
    await B.page.keyboard.press('ArrowRight'); await wait(); assert.equal(await where(), 'in'); await B.page.keyboard.press('ArrowLeft'); assert.match(await where(), /^Play/);
    await B.page.keyboard.press('Escape'); assert.equal(await ev("$('gedit').hidden"), true);
    assert.deepEqual(errors(), []);
  } finally { await B.close(); }
});
test('Synth: under 800 px high the waveform is behind the Shape and its background plays; taller keeps the box; the empty Effects card is one line', opt, async () => {
  const { B, ev, wait, errors } = await open(1280, 720, {});
  try {
    await ev("setView('synth'); 0"); await wait(1500);
    assert.equal(await box(B, '#wave'), null, 'no waveform box');
    assert.ok(await box(B, '#shSvg .sh-wave'), 'the waveform behind the curves');
    assert.equal((await box(B, '#shPlot')).h, 120);
    assert.match(await B.page.locator('#vShape .shleg #wMeta').innerText(), / s.*peak/s);
    assert.ok((await box(B, '#fxCard')).h <= 56, 'Effects on one line');
    await ev('window.__n = 0; const P = play; play = (...a) => { window.__n++; return P(...a); }; 0');
    const p = await box(B, '#shPlot'); await B.page.mouse.click(p.r - 40, p.t + 20); await wait();
    assert.equal(await ev('window.__n'), 1, 'the background plays the pad');
    await B.page.setViewportSize({ width: 1440, height: 900 }); await wait(1200);
    assert.ok(await box(B, '#wave'), 'a taller window keeps the box'); assert.equal(await box(B, '#shSvg .sh-wave'), null);
    assert.ok(await ev("$('wMeta').parentNode.className === 'scrtop'")); assert.ok((await box(B, '#fxCard')).h <= 56);
    assert.deepEqual(errors(), []);
  } finally { await B.close(); }
});
test('1280x720 Mixer: STAGE is on by default, the strips take the pane (the spectrum column starts closed) and no words are under 11 px; a saved choice wins; a phone is as it was', opt, async () => {
  let t = await open(1280, 720, {});
  try {
    await t.ev("go('mixer'); 0"); await t.wait(1200);
    assert.equal(await t.ev('stage'), 'screen'); assert.equal(await t.ev('stgKindNow'), '');   // (owner, 29 Dec: the spectrum is a column, closed by default: tests/mixer-spectrum-col.test.js)
    assert.ok(await t.ev("document.body.classList.contains('ucmx')"));
    assert.deepEqual(await t.B.page.evaluate(() => [...document.querySelectorAll('body *')].filter(e => { const s = getComputedStyle(e), z = parseFloat(s.fontSize); return z > 0 && z < 11 && s.visibility !== 'hidden' && s.color !== 'rgba(0, 0, 0, 0)' && e.getClientRects().length && [...e.childNodes].some(n => n.nodeType === 3 && n.textContent.trim()); }).map(e => e.tagName + ' ' + e.id + ' ' + e.textContent.slice(0, 10))), []);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
  t = await open(1280, 720, { 'thunderplus-stage-v1': 'off', 'thunderplus-keyhints-v1': '1' });
  try { assert.equal(await t.ev('stage'), 'off'); assert.equal(await t.ev('keyHints'), true); } finally { await t.B.close(); }
  t = await open(380, 850, {}, true);
  try {
    assert.equal(await t.ev('stage'), 'off'); assert.equal(await t.ev('dkMiniOn'), false); assert.equal(await t.ev("$('tKeyTrans').classList.contains('tsong')"), true);
  } finally { await t.B.close(); }
});

test('EDIT: a pick made while a hover still waits (220 ms) closes the menu and leaves no error (build 923)', opt, async () => {
  const { boot, app } = await import('./sweep/ui-lib.mjs'); const B = await boot({ width: 1280, height: 720, storage: { 'thunderplus-platform-v1': 'desktop' } }), p = B.page, errs = []; p.on('pageerror', e => errs.push(e.message));
  try {
    await app(p, "(setView('tracker'), go('song'), 1)"); await p.waitForTimeout(400); await p.click('#bEdit'); await p.waitForTimeout(200);
    await p.locator('#gedit > .msub').first().hover(); await p.waitForTimeout(400); assert.equal(await app(p, "!!document.querySelector('#gedit > .msubbox:not([hidden])')"), true, 'the box is open');
    await p.locator('#gedit > button', { hasText: 'Copy' }).first().click(); await p.waitForTimeout(500);
    assert.equal(await app(p, "$('gedit').hidden"), true); assert.deepEqual(errs, []);
  } finally { await B.close(); }
});
