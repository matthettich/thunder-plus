// MIXER, SC AND THE FADERS (owner, 1 Jan: "sidechain setting overlapping with fader"): the fader bar sits on the meter's scale, up to half a line above it (+6 dB), with a 5 px grab
// each side, so the strips keep that much room between the SC row and the meter. Also: the SPECTRUM button is as wide as the OCT + above it. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: the strips keep the faders\' room above the meter', () => {
  assert.match(src, /body\.ucmx \.tscr \.tgrid \.ln:nth-child\(9\)\{margin-top:calc\(var\(--mxr\) \/ 2 \+ 8px\)\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs', path.join(__dirname, '../node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = {'thunderplus-platform-v1':'mobile', 'thunderplus-mobile-chains-v1':'1', 'thunderplus-mobile-waves-v1':'1'}, desk = {'thunderplus-platform-v1':'desktop'};
// every fader's pointer area (the bar and its ::before) against every FX and SC cell; the lowest line against the pane
const read = p => p.evaluate(() => { const g = document.querySelector('.tgrid'), cells = [...g.querySelectorAll('span[data-y="5"], span[data-y="6"]')], hits = [];
  for (const b of g.querySelectorAll('.mfbar:not(.mobar)')){ const r = b.getBoundingClientRect(), s = getComputedStyle(b, '::before'), a = {l:r.left + parseFloat(s.left), r:r.right - parseFloat(s.right), t:r.top + parseFloat(s.top), b:r.bottom - parseFloat(s.bottom)};
    for (const c of cells){ const q = c.getBoundingClientRect(); if (a.l < q.right - 0.5 && a.r > q.left + 0.5 && a.t < q.bottom - 0.5 && a.b > q.top + 0.5) hits.push({t:b.dataset.t, row:c.dataset.y, by:+(q.bottom - a.t).toFixed(1)}); } }
  const L = g.querySelectorAll(':scope > .ln');
  return {bars:g.querySelectorAll('.mfbar:not(.mobar)').length, hits:hits.slice(0, 4), under:+(L[L.length - 1].getBoundingClientRect().bottom - g.getBoundingClientRect().bottom).toFixed(1)}; });
for (const [what, w, h, storage, mobile] of [['computer 1280x800', 1280, 800, desk], ['computer 1600x1000', 1600, 1000, desk], ['unfolded phone', 960, 690, mob, true]]){
  test(what + ': no fader lies over FX or SC at any MIXER SIZE, at 0 dB or +6 dB', {skip, timeout:180000}, async () => {
    process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
    const t = await boot({width:w, height:h, storage, mobile:!!mobile});
    const ev = s => app(t.page, s), wait = ms => t.page.waitForTimeout(ms);
    try {
      await ev('loadElectro(); 0'); await wait(1200);
      // track 2's compressor listens to track 1: track 1's SC reads ON
      await ev(`setTracks(4, 4); S.tfx[1][0] = {type:'compressor', on:true, sck:9}; setView('tracker'); go('mixer'); cs.mixer.x = 0; cs.mixer.y = 6; cs.mixer.fv = false; draw(); 0`); await wait(900);
      assert.equal(await t.page.locator('.tgrid span[data-x="0"][data-y="6"]').innerText(), 'ON');
      for (const size of [60, 100, 150, 200]) for (const vol of ['TRK_UNITY', '255']){
        await ev(`setMixScale(${size}); for (let i = 0; i < ntr(); i++) S.mix[i].vol = ${vol}; draw(); 0`); await wait(700);
        const a = await read(t.page), m = `${what}, ${size}%, ${vol}: ${JSON.stringify(a)}`;
        assert.equal(a.bars, 8, m); assert.deepEqual(a.hits, [], m); assert.ok(a.under <= 1, 'every row still shows ' + m);
      }
      if (!mobile){
        const w2 = s => t.page.evaluate(s => document.querySelector(s).getBoundingClientRect().width, s);
        assert.equal(await w2('#tMixSpec'), await w2('#tOctUp'), 'SPECTRUM is as wide as OCT +');
      }
      assert.equal(t.errors.filter(e => /pageerror/.test(e)).length, 0, t.errors.join('\n'));
    } finally { await t.close(); }
  });
}
// TEXT UNDER THE TITLE (owner, 1 Jan: "text below mixer is cut off on top"): in a pane too short for every row, the grid used to scroll and cut MONO / POLY and the track numbers.
test('computer, a short pane: MONO / POLY and the track numbers stay whole under the title', {skip, timeout:180000}, async () => {
  process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
  const t = await boot({width:1000, height:560, storage:desk});
  const ev = s => app(t.page, s), wait = ms => t.page.waitForTimeout(ms);
  try {
    await ev('loadElectro(); 0'); await wait(1200);
    await ev(`setTracks(4, 4); setView('tracker'); go('mixer'); keyHints = true; keyHintsApply(); fit(); 0`); await wait(900);
    // the lines under the grid made tall (long hints, the bottom panel open) until it is 130 px high: less than the rows take
    await t.page.evaluate(() => { const g = document.querySelector('.tgrid'), i = document.querySelector('.tscr .tinfo'); i.style.minHeight = (i.offsetHeight + g.clientHeight - 130) + 'px'; }); await ev('fit(); draw(); 0'); await wait(900);
    for (const y of [0, 7, 0, 6]){
      await ev(`cs.mixer.x = 0; cs.mixer.y = ${y}; cs.mixer.fv = false; draw(); 0`); await wait(700);
      const a = await t.page.evaluate(() => { const g = document.querySelector('.tgrid'), top = g.getBoundingClientRect().top;
        return {over:g.scrollHeight - g.clientHeight, cut:[...g.querySelectorAll('.tgbox b, span.th')].map(e => +(top - e.getBoundingClientRect().top).toFixed(1)).filter(v => v > 0.5)}; });
      assert.ok(a.over > 0, 'the pane is short enough to matter ' + JSON.stringify(a));
      if (y < 7) assert.deepEqual(a.cut, [], `cursor row ${y}: ${JSON.stringify(a)}`);   // (on the master row itself the grid moves to show it)
    }
  } finally { await t.close(); }
});
