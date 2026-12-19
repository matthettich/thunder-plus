// PAD-WIDE SECTIONS FOLD (owner, 19 Dec 2026; docs/SYNTH-AUDIT-DEC.md proposal 4): Pitch / filter / amp, Envelopes and LFOs & modulation are folds with one-line
// summaries; closed on phones (folded and Flat grip), open on a computer; the state is remembered; MIDI learn shows them all. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: makeFold takes a default (o.def) and returns set; the three groups are wrapped; MIDI learn shows closed folds', () => {
  assert.match(src, /set\(synFoldSt\[id\] != null \? !!synFoldSt\[id\] : !!o\.def, false\)/);
  assert.match(src, /\['voiceSecs', 'vg-pad', 'Pitch, filter & amp'\], \['voiceEnvSecs', 'vg-env', 'Envelopes'\], \['voiceModSecs', 'vg-mod', 'LFOs & modulation'\]/);
  assert.match(src, /def:!isMobile\(\)/);
  assert.match(src, /function learnFolds\(on\)/); assert.match(src, /learnFolds\(midi\.learn\)/);
  assert.match(src, /function vgSums\(\)/); assert.match(src, /vgSums\(\);\n\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const st = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
for (const [name, o, open] of [['folded phone', { width: 380, height: 850, mobile: true, dpr: 2, storage: { ...st, 'thunderplus-passport-v1': '1' } }, false], ['Flat grip', { width: 960, height: 720, mobile: true, dpr: 2, storage: { ...st, 'thunderplus-unfold-v1': '1' } }, false], ['computer', { width: 1440, height: 900 }, true]]) {
  test(`${name}: folds start ${open ? 'open' : 'closed'}, summaries show, opening is remembered, MIDI learn shows all`, { skip, timeout: 120000 }, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs'); const B = await boot(o), p = B.page;
    try {
      await app(p, `setView('synth'); setEngine('layers'); 0`); await p.waitForTimeout(800);
      const st0 = JSON.parse(await app(p, `JSON.stringify([...document.querySelectorAll('.secfold')].map(f => [f.classList.contains('open'), f.querySelector('.fsum').textContent]))`));
      assert.equal(st0.length, 3); for (const [op, sum] of st0) { assert.equal(op, open); assert.ok(sum.length > 8, 'a one-line summary: ' + sum); }
      if (!open) {
        const vis = () => app(p, `[...document.querySelectorAll('#voiceSecs .row')].some(r => r.offsetParent)`);
        assert.equal(await vis(), false);
        await app(p, `document.querySelector('.secfold .foldh').scrollIntoView(); 0`); await p.locator('.secfold .foldh').first().click(); await p.waitForTimeout(200);
        assert.equal(await vis(), true, 'opened by tap');
        assert.equal(await app(p, `JSON.parse(localStorage.getItem('thunderplus-synfold-v1'))['vg-pad']`), 1, 'remembered');
        await p.locator('.secfold .foldh').first().click(); await p.waitForTimeout(100);
        await app(p, `midi.learn = true; ccBadges(); 0`); assert.equal(await vis(), true, 'MIDI learn shows the closed folds'); await app(p, `midi.learn = false; ccBadges(); 0`);
      }
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
