// PLAY RE-STYLES ONLY THE TRANSPORT (build 828). The IDM skins' "playing" look was keyed on `:root.tpon`, a class toggled on <html> at PLAY,
// which made the browser re-match every rule against the whole page (~50-100 ms headless, 6545 elements). The class now sits on the three
// elements those rules style: #tSong, #tPad, #tCmd. Undo: HANDOVER 15 Dec build 828.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');

test('source: no CSS selector keys on tpon at the root / html; the toggle is on the three elements', () => {
  const css = src;
  assert.deepEqual(css.split('\n').filter(l => /^\s*(:root|html|body)[^{]*?\.tpon\b/.test(l.replace(/:is\(#tSong\.on\.tpon[^)]*\)/g, ""))), [], 'no root / html / body selector with .tpon');
  const rules = css.split('\n').filter(l => /^:root/.test(l) && l.includes('tpon'));
  assert.ok(rules.length >= 7, 'the skin rules are still there: ' + rules.length);
  for (const l of rules) assert.match(l, /:is\(#tSong\.on\.tpon, #tPad\.tpon \.k\[data-b="play"\], \.tcmd\.tpon button\[data-c=song\]\)/, 'every tpon rule is scoped to the three elements');
  assert.doesNotMatch(src, /documentElement\.classList\.(toggle|add|remove)\('tpon'/);
  assert.match(src, /function songBtn\(\)\{ for \(const id of \['tSong', 'tPad', 'tCmd'\]\)\{ const e = \$\(id\); if \(e\) e\.classList\.toggle\('tpon', !!tp\.on\); \}/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: tpon sits on the three elements (not <html>) while playing, and the IDM skins\' playing colours are the same as before', { skip: !process.env.TP_BROWSER_TESTS || !PW }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, ROOT } = await import('./sweep/ui-lib.mjs');
  const E = fs.readFileSync(require('path').join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8');
  const want = { idm: ['rgb(255, 77, 0)', 'rgb(20, 20, 20)'], idmpg: ['rgb(255, 45, 138)', 'rgb(20, 20, 20)'], idmpink: ['rgb(255, 30, 168)', 'rgb(10, 26, 18)'] };
  const B = await boot({ width: 1400, height: 900 }), pg = B.page;
  try {
    await pg.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), E);
    for (const sk of Object.keys(want).concat(['minimal', 'nord'])) {
      await pg.evaluate(s => window.__seqTest.ev('applySkin(' + JSON.stringify(s) + ')'), sk); await pg.waitForTimeout(300);
      const q = () => pg.evaluate(() => { const c = getComputedStyle(document.getElementById('tSong')); return { bg: c.backgroundColor, fg: c.color, root: document.documentElement.classList.contains('tpon'), els: ['tSong', 'tPad', 'tCmd'].map(i => document.getElementById(i).classList.contains('tpon')) }; });
      const a = await q(); assert.equal(a.root, false); assert.deepEqual(a.els, [false, false, false]);
      await pg.keyboard.press('Space'); await pg.waitForTimeout(400);
      const b = await q(); assert.equal(b.root, false, 'not on <html>'); assert.deepEqual(b.els, [true, true, true]);
      if (want[sk]) { assert.equal(b.bg, want[sk][0], sk + ' playing background'); assert.equal(b.fg, want[sk][1], sk + ' playing text'); assert.notEqual(a.bg, b.bg, sk + ' stopped differs'); }
      await pg.keyboard.press('Space'); await pg.waitForTimeout(400);
      const c = await q(); assert.deepEqual([c.bg, c.fg], [a.bg, a.fg], sk + ' back to stopped'); assert.deepEqual(c.els, [false, false, false]);
    }
  } finally { await B.close(); }
});
