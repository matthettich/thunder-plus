// BUILD 922, THE REVIEW'S FINDINGS: the bottom panel does not open under a double-click, MIXER SIZE on the unfolded phone never drops tracks, the key help closes with the tracker, and an idle redraw on the folded FX / INST reads no layout for the slot cap or the cue.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const HAS = ['/opt/npm-tools/node_modules/playwright/index.mjs', path.join(__dirname, '../node_modules/playwright/index.mjs')].some(f => fs.existsSync(f)), opt = { skip: !HAS && 'no playwright here' };
const go = async (o, f) => { const { boot, app } = await import('./sweep/ui-lib.mjs'); const B = await boot(o); try { await f(B.page, s => app(B.page, s), B); } finally { await B.close(); } };
const PH = { mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } };
test('computer: a click that lands on a track with effects does not open the panel under the pointer; it opens when the click is over, with the row in view; the keyboard opens it at once', opt, () => go({ width: 1440, height: 900, storage: { 'thunderplus-platform-v1': 'desktop' } }, async (p, ev) => {
  const at = (x, y) => `cs.song.x = cs.mixer.x = cTrack = ${x}, cs.song.y = ${y}`;
  await ev(`(S.tfx.forEach((a, t) => { S.tfx[t] = a.map(() => null); }), S.tfx[5][0] = freshTfx('delay'), setView('tracker'), go('mixer'), ${at(0, 0)}, arrV.top = 0, deckFoldReset(), draw(), 1)`); await p.waitForTimeout(700);
  assert.equal(await ev('dkMiniOn'), true, 'folded to start with'); const low = await ev('arrRows() - 1');
  assert.equal(await ev(`(dkDown = true, ${at(5, low)}, draw(), dkMiniOn)`), true, 'not while the button is down');
  assert.equal(await ev('(dkDown = false, dkPressT = performance.now(), draw(), dkMiniOn)'), true, 'nor in the double-click time after it');
  await p.waitForTimeout(1500); assert.equal(await ev('dkMiniOn'), false, 'open once the click is over');
  assert.equal(await ev("(() => { const e = arrGrid.querySelector('.c'), g = arrGrid.getBoundingClientRect(); if (!e) return 'no cursor'; const q = e.getBoundingClientRect(); return q.top >= g.top - 1 && q.bottom <= g.bottom + 1; })()"), true, "the cursor's row is in view");
  await ev(`(${at(0, 0)}, deckFoldReset(), dkPressT = -1e9, draw(), 1)`); assert.equal(await ev('dkMiniOn'), true); assert.equal(await ev(`(${at(5, 0)}, draw(), dkMiniOn)`), false, 'no click: at once');
}));
test('unfolded Mixer: all 16 tracks at every MIXER SIZE', opt, () => go({ width: 843, height: 543, ...PH }, async (p, ev) => {
  await ev('(S.ntr = 16, 1)');
  for (const k of [60, 100, 160, 200]){ await ev(`(setView('tracker'), mixScale = ${k}, go('mixer'), fit(), draw(), 1)`); await p.waitForTimeout(350); assert.equal(await ev('mixN'), 16, k + ' %'); }
}));
test('the key help closes when the tracker is left', opt, () => go({ width: 1440, height: 900, storage: { 'thunderplus-platform-v1': 'desktop' } }, async (p, ev) => {
  await ev("(setView('tracker'), go('mixer'), 1)"); await p.waitForTimeout(400); await p.click('#fpQ'); assert.equal(await ev("$('fpHelp').hidden"), false); await ev("(setView('synth'), setView('tracker'), 1)"); assert.equal(await ev("$('fpHelp').hidden"), true); assert.equal(await ev("$('fpQ').getAttribute('aria-expanded')"), 'false');
}));
test('folded FX and INST: an idle redraw does not measure the slots or the cue again; a resize does', opt, () => go({ width: 475, height: 694, ...PH }, async (p, ev) => {
  const n = async v => { await ev(`(setView('tracker'), go('${v}'), 1)`); await p.waitForTimeout(500); return ev("(() => { let n = 0; const d = Object.getOwnPropertyDescriptor(HTMLElement.prototype, 'offsetTop'); Object.defineProperty(HTMLElement.prototype, 'offsetTop', {configurable:true, get(){ n++; return d.get.call(this); }}); for (let i = 0; i < 10; i++) draw(); Object.defineProperty(HTMLElement.prototype, 'offsetTop', d); return n; })()"); };
  assert.equal(await n('inst'), 0, 'inst');
  // FX (29 Dec, the open slot in place): an idle redraw reads no row's place either, and a lower screen still has the cursor in view
  await ev("(S.tfx[cFxT][0] = freshTfx('eq'), fxChanged(cFxT), setView('tracker'), go('fx'), cs.fx.y = 14, draw(), 1)"); await p.waitForTimeout(500);
  assert.equal(await ev("(() => { let n = 0; const P = Element.prototype, r = P.getBoundingClientRect; P.getBoundingClientRect = function(){ if (this.classList.contains('ln')) n++; return r.call(this); }; for (let i = 0; i < 10; i++) draw(); P.getBoundingClientRect = r; return n; })()"), 0, 'fx');
  await p.setViewportSize({ width: 475, height: 560 }); await p.waitForTimeout(700);
  assert.equal(await ev("(() => { const g = grid.getBoundingClientRect(), c = grid.querySelector('.cur').closest('.ln').getBoundingClientRect(); return c.top >= g.top - 1 && c.bottom <= g.bottom + 1; })()"), true, 'the cursor is in view');
}));
