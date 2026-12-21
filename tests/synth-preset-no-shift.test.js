// SYNTH PAGE PRESET MENU LAYOUT SHIFT (build 823, owner nitpick, Windows): choosing a pad preset rearranged the section.
// Cause: the pad presets button (#vPre) takes the preset's name and its group had `flex:1 1 auto`, so the row's width followed the name's length;
// on a computer the row (.vact) sits beside the name row (.vid, flex 1 1 0) in a wrapping flex, so the name field, Play, Audition and (when it wrapped) the buttons moved.
// Fix: the group is a fixed 15em wide (never wider than the row) and the name is cut with an ellipsis.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: the pad preset group has a fixed width and the name is cut with an ellipsis', () => {
  assert.match(src, /\.vrow\.vact \.vprestep\{flex:none; width:15em; max-width:100%; min-width:0\} \.vrow\.vact \.vprestep \.presel\{flex:1 1 0; min-width:0; overflow:hidden; text-overflow:ellipsis; white-space:nowrap\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
for (const [name, opts] of [['computer 1600x1000', { width: 1600, height: 1000 }], ['computer 1100x800', { width: 1100, height: 800 }], ['Phone setup 880x1000', { width: 880, height: 1000, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }]]) {
  test(`in a real page (${name}): the boxes of the pad section's controls are identical before and after two presets with names of different length`, { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot(opts);
    try {
      await app(B.page, `setView('synth'); 0`); await B.page.waitForTimeout(500);
      const snap = () => B.page.evaluate(() => [...document.querySelector('#vPre').closest('.bar').querySelectorAll('*')].filter(e => e.offsetParent && !e.matches('.plab *')).map(e => { const r = e.getBoundingClientRect(); return [(e.id || e.className || e.tagName) + '', r.x, r.y, r.width, r.height]; }));
      const set = async n => { await app(B.page, `preAt.set(cur + '|voice', {key: 'k', name: ${JSON.stringify(n)}}); vPreLabel(); 0`); await B.page.waitForTimeout(100); };
      await set('Kick'); const a = await snap();
      for (const n of ['Hi', 'Funky Bass Pad With A Very Long Preset Name That Goes On And On']) {
        await set(n); const b = await snap(); assert.equal(b.length, a.length, 'the same controls are there');
        b.forEach((r, i) => { assert.equal(r[0], a[i][0]); for (let k = 1; k < 5; k++) assert.ok(Math.abs(r[k] - a[i][k]) <= 0.5, `${r[0]} moved: ${a[i].slice(1)} -> ${r.slice(1)} (${n})`); });
      }
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
