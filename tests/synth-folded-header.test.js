// FOLDED PHONE HEADER (owner, 19 Dec 2026; docs/SYNTH-AUDIT-DEC.md proposal 3): Slots, Copy, Paste, Init and Random live in one "Pad ⋯" menu
// on the folded phone (:root[data-layout="passport"]); no sticky waveform strip. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: a Pad ⋯ button, shown and the rest hidden only in the passport layout', () => {
  assert.match(src, /id="vMore" class="sm vmore"[^>]*>Pad ⋯<\/button>/);
  assert.match(src, /\.vmore\{display:none\}/);
  assert.match(src, /:root\[data-layout="passport"\] body\.mob \.vrow\.vact \.grp\{display:none\}/);
  assert.match(src, /:root\[data-layout="passport"\] body\.mob \.vrow\.vkit\{display:none\}/);
  assert.match(src, /\$\('vMore'\)\.addEventListener\('click'/);
  assert.doesNotMatch(src, /vbar[^{}]*\{[^}]*position:sticky/);   // no sticky waveform strip
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const folded = { width: 380, height: 850, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-passport-v1': '1', 'thunderplus-input-v1': 'pad' } };
test('folded phone: four header rows, Pad ⋯ menu does Slots / Copy / Paste / Init / Random', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs'); const B = await boot(folded), p = B.page;
  try {
    await app(p, `setView('synth'); 0`); await p.waitForTimeout(600);
    const r = await app(p, `JSON.stringify({bar:document.querySelector('.vbar').getBoundingClientRect().height, vis:['vMore','vRand','vInit','vCopy','vPaste','kSlotUp','vKit','vPre','vPlay','vAud'].map(i => !!document.getElementById(i).offsetParent)})`);
    const j = JSON.parse(r); assert.ok(j.bar < 400, 'header height ' + j.bar); assert.deepEqual(j.vis, [true, false, false, false, false, false, false, true, true, true]);
    await p.click('#vMore'); await p.waitForTimeout(300);
    assert.deepEqual(await p.$$eval('.sxmenu button', b => b.map(x => x.textContent.replace(/\d+/, 'N'))), ['One-shot', 'Held', 'Copy pad', 'Paste pad', 'Init pad', 'Random sound', 'Slots: N · 8 more', 'Slots: N fewer', 'Slots: type a number…', 'N', 'N']);   // One-shot | Held and Pad rows 1 | 2 (COMPACT SYNTH HEADER, 23 Dec)
    const n0 = await app(p, 'nslots()'); await p.locator('.sxmenu button', { hasText: '8 more' }).click(); await p.waitForTimeout(400);
    assert.equal(await app(p, 'nslots()'), n0 + 8);
    await app(p, `V().tune = 7; 0`); await p.click('#vMore'); await p.locator('.sxmenu button', { hasText: 'Init pad' }).click(); await p.waitForTimeout(400);
    assert.notEqual(await app(p, 'V().tune'), 7, 'Init ran');
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
test('computer and Flat grip: the same Pad ⋯ menu (PAD HEADER, 21 Dec)', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
  for (const o of [{ width: 1440, height: 900 }, { width: 960, height: 720, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' } }]) {
    const B = await boot(o);
    try { await app(B.page, `setView('synth'); 0`); await B.page.waitForTimeout(600);
      assert.deepEqual(JSON.parse(await app(B.page, `JSON.stringify(['vMore','vRand','vInit','vCopy','vPaste','kSlotUp'].map(i => !!document.getElementById(i).offsetParent))`)), [true, false, false, false, false, false]); }
    finally { await B.close(); }
  }
});
