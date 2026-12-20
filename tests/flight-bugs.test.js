// FLIGHT BUGS (19 Dec 2026, owner, Fold 8): (1) ALT+◀▶ from FX onto an empty track kept the phrase / EDIT on the last track with notes (apFollow left cTrack alone on an empty cell);
// (2) choosing a track on FX / MOD / Mixer moved Arrange's cursor but not the phrase (arrHostSync); (3) the Synth page's two-column sections left a hole under Source beside a tall chip-engine section (secsPack).
// Static pins always; the real-page runs are opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
test('wiring: apFollow moves the track onto an empty cell from FX / MOD / Mixer; arrHostSync runs the follow; secsPack is called from secTabsUpd', () => {
  assert.match(src, /if \(cid < 0 && hm && !pvActive\(\) && cs\.song\.x !== MT && cs\.song\.x < ntr\(\) && !isBusT\(cs\.song\.x\)\)\{ cTrack = cs\.song\.x; phraseToCursor\(\); return true; \}/);
  assert.match(src, /if \(tv === 'fx' \|\| tv === 'mod' \|\| tv === 'mixer'\)\{ const h = apHost; apHost = tv; apLastKey = ''; try \{ apFollow\(\); \} finally \{ apHost = h; \} \}/);
  assert.match(src, /host\.hidden = names\.length < 2; secs\.classList\.toggle\('tabbed', names\.length >= 2\);[\s\S]{0,200}?secsPack\(\);\n\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const passport = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-passport-v1': '1', 'thunderplus-input-v1': 'pad' };
test('real page (passport, pad): ALT+▶ from FX walks every track, bus and empty ones included; the phrase and EDIT follow onto the empty track and start a new pattern there', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 380, height: 850, mobile: true, storage: passport }); const pg = B.page;
  try {
    await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E); await pg.waitForTimeout(500);
    await app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, go('fx'), cs.song.x = 8, cs.song.y = 0, cFxT = 8, cTrack = 8, 1)`);
    const bus = +await app(pg, `[...Array(ntr()).keys()].find(t => isBusT(t)) + 0`);
    for (let i = 0; i < 3; i++) { await pg.click('#tPad [data-b="opt"]'); await pg.click('#tPad [data-b="right"]'); }
    const r = JSON.parse(await app(pg, `JSON.stringify({x: cs.song.x, fx: cFxT, tr: cTrack, pend: pendPlace && pendPlace.x, bus: ${bus}})`));
    assert.equal(r.x, 11); assert.equal(r.fx, 11); assert.equal(r.tr, 11, 'the track follows the song cursor onto the empty column'); assert.equal(r.pend, 11, 'a new pattern waits on it');
    await app(pg, `go('phrase'), 1`); await pg.click('#tPad [data-b="edit"]');
    assert.ok(+await app(pg, `S.song[0][11]`) >= 0, 'EDIT on the empty cell started a pattern straight away');
    // stepping over the bus track keeps walking
    await app(pg, `go('fx'), cs.song.x = ${bus - 1}, cFxT = ${bus - 1}, cs.song.y = 0, 1`);
    for (let i = 0; i < 2; i++) { await pg.click('#tPad [data-b="opt"]'); await pg.click('#tPad [data-b="right"]'); }
    assert.equal(+await app(pg, `cs.song.x`), bus + 1);
  } finally { await B.close(); }
});
test('real page: a track chosen on FX (its TRACK row) moves the phrase too, so Phrase and Arrange agree on going back', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const B = await boot({ width: 960, height: 720, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-unfold-v1': '1' } }); const pg = B.page;
  try {
    await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E); await pg.waitForTimeout(500);
    await app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, go('phrase'), 1)`);
    const before = JSON.parse(await app(pg, `JSON.stringify({x: cs.song.x, t: cTrack})`));
    await app(pg, `go('fx'), (cFxT = 5), draw(), 1`);
    await app(pg, `(cFxT = 12), draw(), 1`);   // an empty track
    await app(pg, `go('phrase'), 1`);
    const r = JSON.parse(await app(pg, `JSON.stringify({x: cs.song.x, t: cTrack})`));
    assert.equal(r.x, 12); assert.equal(r.t, 12, 'phrase track = Arrange cursor track (was ' + before.t + ')');
  } finally { await B.close(); }
});
test('real page (Flat grip and the older unfolded layout): with a chip engine the Pitch section sits right under Source, no hole', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  for (const [w, h, uf] of [[960, 720, '1'], [843, 543, '0']]) {
    const B = await boot({ width: w, height: h, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-unfold-v1': uf } }); const pg = B.page;
    try {
      await app(pg, `(document.querySelectorAll('.ask').forEach(e => e.remove()), askOpen = null, setView('synth'), 1)`); await pg.waitForTimeout(600);
      await app(pg, `(() => { for (let i = 0; i < nslots(); i++) if (isSyn(i)){ cur = i; break; } return 0; })()`);
      for (const k of ['LL:ym', 'LL:nkopn2', 'L:nkopl']) {
        await app(pg, `setEngine('${k}'), 1`); await pg.waitForTimeout(600);
        const g = JSON.parse(await pg.evaluate(() => { const v = [...document.getElementById('secs').children].filter(c => !c.hidden); const n = t => v.find(c => c.querySelector('h3').textContent === t);
          const s = n('Source'), p = n('Pitch'); return JSON.stringify({ gap: Math.round(p.getBoundingClientRect().top - s.getBoundingClientRect().bottom), cols: getComputedStyle(document.getElementById('secs')).gridTemplateColumns.split(' ').length }); }));
        assert.equal(g.cols, 2); assert.ok(g.gap < 40, `${w}px ${k}: Pitch is ${g.gap}px under Source`);
      }
    } finally { await B.close(); }
  }
});
