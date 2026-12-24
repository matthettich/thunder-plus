// UNFOLDED SYNTH (design step 3, 24 Dec 2026): in Flat grip the pad's name, Play, Audition and Pad ⋯ move into the top bar on the Synth screen only; then Engine + Preset, waveform + Level over Tune,
// and five slider rows above the pads at 843x543. Folded passport 475x694 keeps six rows. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: the elements are moved, not copied, from applyUnfold and setView', () => {
  assert.match(src, /function ufSynBar\(\)\{/);
  assert.match(src, /applyUnfold\(\)\{[^\n]*ufSynBar\(\); \}/);
  assert.match(src, /classList\.toggle\('synv', view === 'synth'\);[^\n]*\n  ufSynBar\(\);/);
  assert.match(src, /cp\.after\(nm, pl, au, more\)/);
  const css = src.match(/\/\* UNFOLDED SYNTH \(design step 3[\s\S]*?\/\* END UNFOLDED SYNTH \*\//);
  assert.ok(css);
  assert.doesNotMatch(css[0], /#[0-9a-fA-F]{6}\b|border-radius/, 'skin variables only, square');
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
// Waves and Chains shown: the widest screen switch the top bar can have.
const st = extra => ({ 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1', 'thunderplus-mobile-waves-v1': '1', 'thunderplus-mobile-chains-v1': '1', ...extra });
async function open(width, height, storage) {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width, height, storage, mobile: true, dpr: 2 });
  await m.app(B.page, "setView('synth'); cur = 0; refreshAll(); 0"); await B.page.waitForTimeout(1200);
  return { B, p: B.page, app: s => m.app(B.page, s), errors: () => m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)) };
}
const IDS = ['vName', 'vPlay', 'vAud', 'vMore'];
const where = p => p.evaluate(ids => ids.map(i => { const a = document.querySelectorAll('#' + i); return a.length !== 1 ? 'x' + a.length : a[0].closest('.top') ? 'top' : a[0].closest('.vbar') ? 'bar' : '?'; }).join(), IDS);
const rows = p => p.evaluate(() => { const d = document.getElementById('dock').getBoundingClientRect().top;
  return [...document.querySelectorAll('#xWrap .secs > .sec')].map(s => [...s.querySelectorAll('.row input[type=range]')].filter(i => i.getClientRects().length && i.closest('.row').getBoundingClientRect().bottom <= d + .5).length); });
for (const [w, h] of [[843, 543], [960, 690]]) {
  test(`${w}x${h} Flat grip: name, Play, Audition, Pad ⋯ in the top bar at every scroll position, nothing overflows`, { skip, timeout: 120000 }, async () => {
    const t = await open(w, h, st({ 'thunderplus-unfold-v1': '1' })), p = t.p;
    try {
      assert.equal(await where(p), 'top,top,top,top');
      // the worst case: a long pad name, a four-digit CPU readout and the Update button showing
      await t.app(`$('vName').value = 'A very long pad name indeed 123456'; $('bUpd').hidden = false; $('tCpu').querySelector('span').textContent = '1888%'; 0`); await p.waitForTimeout(300);
      const fit = () => p.evaluate(() => { const top = document.querySelector('.top'), r = [...top.querySelectorAll('button, input')].filter(e => e.getClientRects().length).map(e => e.getBoundingClientRect());
        return { over: top.scrollWidth - top.clientWidth, out: r.filter(q => q.left < -.5 || q.right > innerWidth + .5).length, lap: r.sort((a, b) => a.left - b.left).filter((q, i) => i && q.left < r[i - 1].right - .5).length,
          name: document.getElementById('vName').getBoundingClientRect().width, h: Math.min(...['vName', 'vPlay', 'vAud', 'vMore'].map(i => document.getElementById(i).getBoundingClientRect().height)), top: document.getElementById('vPlay').getBoundingClientRect().top }; });
      const a = await fit();
      assert.deepEqual([a.over, a.out, a.lap], [0, 0, 0], JSON.stringify(a)); assert.ok(a.name >= 100 && a.h >= 39.5, JSON.stringify(a));
      await p.evaluate(() => { const m = document.getElementById('main'); m.scrollTop = m.scrollHeight; }); await p.waitForTimeout(400);
      assert.equal((await fit()).top, a.top, 'still there scrolled to the end');
      assert.equal(await p.locator('#synPin .pinbar').isVisible(), false);
      // row two: Engine ◀ name ▶ and Preset ◀ name ▶ side by side
      const two = await p.evaluate(() => [...document.querySelectorAll('.vbar .stlab, .vbar .engstep, #vEngBtn, #vPre')].filter(e => e.getClientRects().length).map(e => Math.round(e.getBoundingClientRect().top + e.getBoundingClientRect().height / 2)));
      assert.equal(two.length, 8); assert.ok(Math.max(...two) - Math.min(...two) <= 1, two.join());
      const box = await p.evaluate(() => { const s = document.querySelector('.vright .screen').getBoundingClientRect(), c = [...document.querySelectorAll('#vRows .vcell')].map(e => e.getBoundingClientRect()); return { beside: c.every(q => q.left >= s.right), stacked: c[1].top >= c[0].bottom }; });
      assert.deepEqual(box, { beside: true, stacked: true });
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
}
test('843x543 Flat grip: five rows of each column above the pads', { skip, timeout: 120000 }, async () => {
  const t = await open(843, 543, st({ 'thunderplus-unfold-v1': '1' }));
  try { const n = await rows(t.p); assert.ok(n.length >= 2 && n[0] >= 5 && n[1] >= 5, n.join()); } finally { await t.B.close(); }
});
test('they go back on leaving Synth, folding, rotating and Flat grip off; typing a name keeps the cursor', { skip, timeout: 180000 }, async () => {
  const t = await open(843, 543, st({ 'thunderplus-unfold-v1': '1' })), p = t.p;
  try {
    const order = () => p.evaluate(() => [[...document.querySelector('.vbar .vid').children].map(e => e.id).join(), document.getElementById('vMore').nextElementSibling.getAttribute('aria-label')]);
    const home = async why => { assert.equal(await where(p), 'bar,bar,bar,bar', why); assert.deepEqual(await order(), ['vName,vPlay,vAud', 'Make'], why); };
    await p.click('#vName'); await p.keyboard.press('End'); await p.keyboard.type(' two');
    await t.app(`applyUnfold(); setView('synth'); 0`); await p.keyboard.type('!');
    assert.deepEqual(await p.evaluate(() => [document.activeElement.id, /two!$/.test(document.getElementById('vName').value)]), ['vName', true]);
    await p.evaluate(() => document.activeElement.blur()); await p.waitForTimeout(800);
    await t.app(`setView('tracker'); 0`); await p.waitForTimeout(500); await home('tracker screen');
    await t.app(`setView('synth'); 0`); await p.waitForTimeout(500); assert.equal(await where(p), 'top,top,top,top');
    for (const [w, h, why] of [[475, 694, 'folded'], [543, 843, 'upright']]) {
      await p.setViewportSize({ width: w, height: h }); await p.waitForTimeout(900); await home(why);
      await p.setViewportSize({ width: 843, height: 543 }); await p.waitForTimeout(900); assert.equal(await where(p), 'top,top,top,top', 'back after ' + why);
    }
    await t.app(`setUnfold(false); 0`); await p.waitForTimeout(500); await home('Flat grip off');
    await t.app(`setUnfold(true); 0`); await p.waitForTimeout(500); assert.equal(await where(p), 'top,top,top,top');
    await p.click('#vMore'); await p.waitForTimeout(200); assert.ok(await p.locator('.sxmenu').isVisible(), 'Pad ⋯ opens from the top bar'); await p.keyboard.press('Escape');
    const aud = await p.getAttribute('#vAud', 'aria-pressed'); await p.click('#vAud'); assert.notEqual(await p.getAttribute('#vAud', 'aria-pressed'), aud);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
test('folded passport 475x694: six slider rows of the Tone drum above the pads', { skip, timeout: 120000 }, async () => {
  const t = await open(475, 694, st({ 'thunderplus-passport-v1': '1', 'thunderplus-mobile-waves-v1': '0', 'thunderplus-mobile-chains-v1': '0' }));
  try { const n = await rows(t.p); assert.ok(n.reduce((a, b) => a + b, 0) >= 6, n.join()); assert.equal(await where(t.p), 'bar,bar,bar,bar'); } finally { await t.B.close(); }
});
