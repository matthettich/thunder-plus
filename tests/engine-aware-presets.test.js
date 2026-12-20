// ENGINE-AWARE PRESETS + the live chip header (owner, 19 Dec 2026): the Presets browser follows the pad's engine, a Pad preset that would change the engine
// says so in its row, and the live ymfm chip chooser has ◀ ▶ and a one-line header. Browser checks are opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: the engine of a Pad preset is read from its data, groups are ordered by it, rows carry the → tag', () => {
  assert.match(src, /function padEngOf\(it\)\{[\s\S]*?engineKeyOf\(it\[1\]\(\)\)/);
  assert.match(src, /function engineAwareGroups\(G, kind\)\{/);
  assert.match(src, /'Other engines \(replaces ' \+ nm \+ '\)'/);
  assert.match(src, /el\('span', 'peng', '→ ' \+ engineBtnName\(k\)\)/);
  assert.match(src, /\$\('vPre'\)\.addEventListener\('click', \(\) => presetSheet\('voice', true\)\)/);
  assert.match(src, /if \(eng2 && !pad && !selfEng && engKindOf\(V\(\)\)\) scope = 'engine'/);
});
test('source: the chip chooser has ◀ ▶ that wrap and play, and the header has its one-line class', () => {
  assert.match(src, /id="clPrev"[\s\S]*?id="clChip"[\s\S]*?id="clNext"/);
  assert.match(src, /clChipSet\(i < 0 \? \(d > 0 \? 0 : n - 1\) : \(\(i \+ d\) % n \+ n\) % n\); try \{ audition\(cur\)/);
  assert.match(src, /\.layercard>header\.clh\{flex-wrap:nowrap\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const M = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-passport-v1': '1', 'thunderplus-input-v1': 'pad' };
for (const [name, opts, rows] of [['computer 1440x900', { width: 1440, height: 900 }, 1], ['Flat grip 960x720', { width: 960, height: 720, mobile: true, dpr: 2, storage: { ...M, 'thunderplus-unfold-v1': '1' } }, 1], ['folded phone 380x850', { width: 380, height: 850, mobile: true, dpr: 2, storage: M }, 3]]) {
  test(`in a real page (${name}): the browser follows the engine; the chip header`, { skip, timeout: 150000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts), p = B.page;
    try {
      await app(p, `setView('synth'); 0`); await p.waitForTimeout(500);
      // an engine with presets of its own opens on the Engine scope
      await app(p, `setEngine('bass'); 0`); await p.waitForTimeout(600);
      await p.click('#vPre'); await p.waitForTimeout(500);
      assert.equal(await p.locator('.pscope .seg button.on').textContent(), 'Engine');
      // ... and follows an engine picked while it is open
      await app(p, `setEngine('tone'); 0`); await p.waitForTimeout(900);
      assert.match(await p.locator('.pscl').first().textContent(), /Tone drum/);
      await p.keyboard.press('Escape');
      // an FM chip engine (a Layers shortcut): Pad scope, its own groups first, the rest after a divider, a tag where a pick would change the engine
      await app(p, `setEngine('L:opl'); 0`); await p.waitForTimeout(700);
      await p.click('#vPre'); await p.waitForTimeout(900);
      assert.equal(await p.locator('.pscope .seg button.on').textContent(), 'Pad');
      const divs = await p.$$eval('.pbs .pdiv', d => d.map(x => x.textContent));
      assert.match(divs[0], /^This engine/); assert.match(divs[1], /^Other engines \(replaces /);
      assert.equal(await p.locator('.pbs .pcat').nth(1).textContent().then(t => t.replace(/\d+$/, '')), 'FM OPL', 'the chip engine\'s own group is first (after This song)');
      assert.equal(await p.locator('.pbs .pcat.open').first().textContent().then(t => t.replace(/\d+$/, '')), 'FM OPL');
      await p.locator('.pbs .pcat', { hasText: 'Kicks' }).first().click(); await p.waitForTimeout(300);
      assert.ok(await p.locator('.pbs .pit .peng').count() > 3, 'rows from other engines say where they go');
      assert.match(await p.locator('.pbs .pit .peng').first().textContent(), /^→ /);
      await p.keyboard.press('Escape');
      // the live chip chooser: ◀ ▶ wrap, and the header sits on its rows
      await app(p, `setEngine('LL:ym'); 0`); await p.waitForTimeout(800);
      await app(p, `clChipSet(0); 0`); const n = await app(p, `CL_CHIPS.length`);
      await p.locator('#clPrev').click(); await p.waitForTimeout(250);
      assert.equal(await app(p, `clChipIdx(Lc())`), n - 1, '◀ from the first chip wraps to the last');
      await p.locator('#clNext').click(); await p.waitForTimeout(250);
      assert.equal(await app(p, `clChipIdx(Lc())`), 0, '▶ from the last wraps to the first');
      await p.locator('#clNext').click(); await p.waitForTimeout(250);
      assert.equal(await app(p, `clChipIdx(Lc())`), 1);
      assert.equal(await app(p, `engineKeyOf(V())`), 'LL:ym');
      const tops = await p.evaluate(() => [...document.querySelectorAll('#layerCard>header>*, #layerCard>header>.pkw>.pickbtn, #layerCard>header .acts>*, #layerCard>header .clgrp>*')].filter(e => !e.matches('.acts, .clgrp, .pkw') && e.offsetParent && e.getBoundingClientRect().height > 0).map(e => Math.round(e.getBoundingClientRect().top + e.getBoundingClientRect().height / 2)));
      const srt = tops.slice().sort((x, y) => x - y); let rowsNow = 1; for (let i = 1; i < srt.length; i++) if (srt[i] - srt[i - 1] > 12) rowsNow++;   // centres more than 12px apart are different rows
      assert.ok(rowsNow <= (rows === 1 ? 1 : rows), `header rows: ${rowsNow}`);
      const fs = await p.evaluate(() => Math.min(...[...document.querySelectorAll('#layerCard>header button, #layerCard>header select, #layerCard>header .pickbtn')].filter(e => e.offsetParent).map(e => parseFloat(getComputedStyle(e).fontSize))));
      assert.ok(fs >= 11, 'no text under 11px: ' + fs);
      assert.equal(await app(p, `$('bLoad').hidden`), true, 'no sample buttons on a live chip');
      assert.deepEqual(B.errors.filter(e => !/favicon|accounts\.google/.test(e)), []);
    } finally { await B.close(); }
  });
}
