// The Arrange dock's MIX tab stays put (owner, 27 Dec): the card does not move when effect tiles fill the space under it, and the master's card is as tall as a track's. Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: MIX is top-anchored under the tabs, both cards have three rows of room, the dock says which tab it shows', () => {
  assert.match(src, /#fgDock\[data-k="mix"\] \.fgdb\{margin-block:0\}/);
  assert.match(src, /#fgDock \.fgdc\.fgdmx \.fgdps\{min-height:90px\}/);
  assert.match(src, /if \(fgdEl\.dataset\.k !== fgdMode\)\{ fgdEl\.dataset\.k = fgdMode; fgdSpaceDirty = true; \}/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: the mixer card stays where it is, track or master, with or without effects, default or dragged split', { skip, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  for (const frac of ['0.48', '0.6']){
    const B = await m.boot({ width: 960, height: 690, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker', 'thunderplus-unfold-v1': '1', 'thunderplus-fgdock-v1': 'mix', 'thunderplus-fgdock-h-v1': frac } });
    const p = B.page, A = s => m.app(p, s);
    const at = async code => { await A(code + '; draw(); 0'); await p.waitForTimeout(700);
      return A(`(() => { const r = e => { const q = e.getBoundingClientRect(); return [Math.round(q.top), Math.round(q.height)]; }, d = $('fgDock'); return [r(d), r(d.querySelector('.fgdc')), r(arrGrid)]; })()`); };
    try {
      const a = await at(`go('phrase'); cTrack = 0; S.tfx[0] = freshFxSlots(); fxChanged(0)`);
      assert.deepEqual(await at(`S.tfx[0][0] = freshTfx('delay'); S.tfx[0][1] = freshTfx('comp'); fxChanged(0)`), a, frac + ': effects');
      assert.deepEqual(await at(`cTrack = MT`), a, frac + ': master');
    } finally { await B.close(); }
  }
});
