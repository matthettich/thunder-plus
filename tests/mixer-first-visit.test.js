// THE PHONE MIXER'S OVERLAYS (GUI audit, 28 Dec): frames, faders and the OUT bar are laid over rows that take their height from the pane; on a first visit they were measured before it settled.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const HAS = ['/opt/npm-tools/node_modules/playwright/index.mjs', path.join(__dirname, '../node_modules/playwright/index.mjs')].some(f => fs.existsSync(f));
for (const [n, width, height, extra] of [['passport', 475, 694, { 'thunderplus-passport-v1': '1' }], ['narrow cover', 380, 850, {}], ['unfolded', 843, 543, {}]]) test(`${n}: the first visit to the Mixer has faders at 0 dB on the meter's top, frames round every row, and the groups apart`, { skip: !HAS && 'no playwright here' }, async () => {
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width, height, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', ...extra } });
  try {
    await app(B.page, "(setView('tracker'), go('song'), 1)"); await B.page.waitForTimeout(500); await app(B.page, "(S.mix.forEach(m => { m.vol = TRK_UNITY; }), go('mixer'), 1)"); await B.page.waitForTimeout(700);
    const r = JSON.parse(await app(B.page, `(() => { const q = e => { const r = e.getBoundingClientRect(); return { t: r.top, b: r.bottom, l: r.left, r: r.right }; }; const bx = [...grid.querySelectorAll('.tgbox')].map(q), n = mixN;
      return JSON.stringify({ f: q(grid.querySelector('.mfhost:not(.mohost) .mfbar')), m0: q(meterEls[0]), m1: q(meterEls[(MH - 1) * n]), gm: bx[0], gp: bx[1], o: q(grid.querySelector('.mobar')), L: q(masterEls[0]) }); })()`));
    assert.ok(Math.abs(r.f.t - r.m0.t) <= 5, `fader ${r.f.t} on the meter's top ${r.m0.t}`);
    assert.ok(r.gm.t < r.m0.t && r.gm.b >= r.m1.b - 1, `frame to ${r.gm.b} round the last row ${r.m1.b}`);
    assert.ok(r.gp.l >= r.gm.r - 0.5, `POLY's frame ${r.gp.l} starts after MONO's ${r.gm.r}`);
    assert.ok(Math.abs(r.o.t - r.L.t) <= 4, `OUT bar ${r.o.t} on the L meter ${r.L.t}`);
  } finally { await B.close(); }
});
