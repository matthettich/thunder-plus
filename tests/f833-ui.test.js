// Build 833 (owner's 830 notes): Flat grip key order, Synth tidy, FX page stable, CUT visual.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');
const fg = src.slice(src.indexOf('/* FLAT GRIP (owner, 14 Dec'), src.indexOf('/* END FLAT GRIP */'));

test('Flat grip key order: LOOP · ALT · EDIT on the bottom row, GEN · SHIFT · PLAY above (owner 19 Dec: GEN in loop play\'s place)', () => {
  const at = (sel, col, row) => assert.ok(fg.includes(sel + '{grid-column:' + col + '; grid-row:' + row + '}') || fg.includes(sel + ':not([hidden]){grid-column:' + col + '; grid-row:' + row + ';'), sel);
  at('#tPad .k[data-b=loop]', 5, '156 / 183'); at('#tPad .k[data-b=opt]', 6, '156 / 183'); at('#tPad .k[data-b=edit]', 7, '156 / 183');
  at('#tPad .k[data-b=gen]', 5, '127 / 154'); assert.ok(fg.includes('#tCmd button[data-c=song]{display:none}'), 'no loop play key'); at('#tPad .k[data-b=shift]', 6, '127 / 154'); at('#tPad .k[data-b=play]', 7, '127 / 154');
});
test('Synth page: no "outlined" legend, SLOTS under THIS PAD, engine line centred', () => {
  assert.doesNotMatch(src, /id="padKey"/); assert.doesNotMatch(src, /outlined = used in this song/i);
  assert.match(src, /body\.mob \.vbar > \.vrow\.vkit\{grid-column:1; grid-row:4\}/);
  assert.match(src, /body\.mob \.vbar > \.vrow\.vact\{grid-column:2; grid-row:3 \/ span 2\}/);
  assert.match(src, /body\.mob \.vengine \.lbl\{text-align:center;/); assert.match(src, /\n\.vengine \.lbl\{text-align:center;/);
});
test('FX page: fixed name / credit widths; CUT draws a kept-band strip from skin variables', () => {
  assert.match(src, /\.fxhead \.n\{[^}]*flex:0 0 17em; min-width:0; white-space:nowrap/);
  assert.match(src, /\.fxhead \.cr\{[^}]*flex:0 1 11em; min-width:0; white-space:nowrap/);
  assert.match(src, /if \(f\.type === 'cut'\)\{[\s\S]*?'fxcutv'/);
  const css = src.slice(src.indexOf('.fxcutv{'), src.indexOf('.fxhead .cr{')); assert.ok(css.length > 50);
  assert.doesNotMatch(css, /#[0-9a-fA-F]{3,6}\b/, 'no hard-coded colours'); for (const v of ['--ink', '--line', '--muted']) assert.ok(css.includes('var(' + v + ')'), v);
});

const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000 };
for (const [w, h, fgOn] of [[843, 543, '1'], [475, 694, '0']]) {
  test(`real page ${w}x${h}: switching through every effect keeps the FX header and ‹ › buttons still; CUT strip tracks its sliders`, opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({ width: w, height: h, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': fgOn, 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' }, mobile: true, dpr: 2.625 });
    try {
      await app(B.page, 'loadElectro(); 0'); await B.page.waitForTimeout(1500); await app(B.page, "setView('synth'); 0"); await B.page.waitForTimeout(600);
      const types = JSON.parse(await app(B.page, 'JSON.stringify(fxOrder())')); assert.ok(types.length > 30 && types.includes('cut'));
      const seen = new Set();
      for (const t of types) {
        await app(B.page, `{ const v = V(); v.fx = [freshFx('${t}')]; v.fx[0].on = true; renderFx(); } 0`); await B.page.waitForTimeout(30);
        seen.add(JSON.stringify(await B.page.evaluate(() => { const q = s => { const b = document.querySelector(s).getBoundingClientRect(); return [b.left, b.top, b.width, b.height].map(Math.round); }; const n = document.querySelector('.fxhead .n'); return { head: q('.fxhead'), l: q('.fxpg.l'), r: q('.fxpg.r'), n: q('.fxhead .n'), nClip: n.scrollWidth > n.clientWidth + 1 }; })));
      }
      assert.equal(seen.size, 1, 'header, ‹ and › boxes are the same for every effect: ' + [...seen].join(' | '));
      assert.ok(!JSON.parse([...seen][0]).nClip, 'no effect name is clipped');
      await app(B.page, "{ const v = V(); v.fx = [freshFx('cut')]; v.fx[0].low = 120; v.fx[0].high = 8000; renderFx(); } 0");
      const kept = () => B.page.evaluate(() => { const b = document.querySelector('.fxcutv .bar'), i = b.querySelector('i'); return { f: i.getBoundingClientRect().width / b.clientWidth, txt: document.querySelector('.fxcutv span').textContent }; });
      const a = await kept(); assert.ok(a.f > 0.4 && a.f < 0.9, 'kept fraction ' + a.f); assert.match(a.txt, /120 Hz.*8\.0 kHz/);
      await app(B.page, "{ const f = V().fx[0]; f.low = 2000; f.high = 3000; renderFx(); } 0"); const b = await kept(); assert.ok(b.f < a.f, 'narrower when cut harder');
    } finally { await B.close(); }
  });
}

test('fileSongName strips any run of trailing .thunder / .json (no growing names on save)', () => {
  const m = src.match(/const fileSongName = (f => [^\n]*);\n/); assert.ok(m, 'fileSongName');
  const fn = eval(m[1]);
  assert.equal(fn('song.thunder.json'), 'song'); assert.equal(fn('song.thunder.thunder.thunder'), 'song'); assert.equal(fn('Song.THUNDER'), 'Song'); assert.equal(fn('my.song.thunder'), 'my.song');
  assert.equal(fn('/a/b/x.json'), 'x'); assert.equal(fn(null), '');
});
test('SPACE size maps to at most 0.90 (index.html, chains and waves worklets)', () => {
  assert.match(src, /var SPACE_SIZE_MAX = 0\.90;/);
  for (const f of ['chains/chains-worklet.js', 'waves/waves-worklet.js']) assert.match(require('./helpers').read(f), /const SPACE_SIZE_MAX = 0\.90;/, f);
  assert.doesNotMatch(src, /SPACE_SIZE_MAX = 0\.99/);
});

test('build 833: in Flat grip the tracker tabs / tempo / rows / REC in the top bar show only on the Tracker screen', () => {
  const src = require('./helpers').read('index.html');
  assert.match(src, /:root\[data-unfold="flatgrip"\] body\.mob:not\(\.trkv\) \.top :is\(#tTabs, #tClk, #tRowsBar, #tRecBar\)\{display:none\}/);
});
