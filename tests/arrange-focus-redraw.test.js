// ARRANGE HAS THE KEYS (30 Dec 2026, owner, Windows: "GUI is choppy if the phrase screen isn't in focus": the meters, playhead and dogs
// stutter with Phrase showing and the focus in Arrange or its dock). Two causes: every playhead step took the full redraw while Arrange
// had the keys (playLite bailed on apF), and each full redraw wrote Phrase's info / hint / lit tab / command row and then apAfterDraw
// wrote the Song screen's over them (and the FOLLOWS tag's text afresh), so every redraw laid the screen out again. Source pins here;
// the sandbox run of playLite is in draw-pass.test.js; the real page (opt-in, TP_BROWSER_TESTS=1) counts redraws and flips.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: the playhead path no longer bails on who has the keys (an Arrange selection still does); draw() writes the Song lines while Arrange has the keys', () => {
  assert.match(src, /function playLite\(now\)\{\n  if \(!plBase \|\| now - plBase\.t > PL_BEAT \|\| view !== 'tracker' \|\| apHold \|\| apSel \|\| selA /);
  assert.match(src, /const plStamp = ns => \[[^\n]*\barrMode, apF, /, 'who has the keys is in the stamp');
  assert.match(src, /const apK = apReady && !apHold && !!apF;\n  if \(!apK\)\{ const e = \$\('tInfo'\)/);
  assert.match(src, /if \(!apK\) hintFit\(h, txt\); \}/);
  assert.match(src, /b\.classList\.toggle\('on', b\.dataset\.v === \(apK \? 'song' : tv\)\)/);
  assert.match(src, /\$\('tCmd'\)\.classList\.toggle\('song', onSong \|\| !!apK\);/);
  assert.match(src, /if \(apF && !apOk\(apF\)\)\{ apF = null; apSel = null; draw\(\); return; \}/, 'Arrange gone: redrawn with the phrase\'s lines');
  assert.match(src, /if \(apF\) setText\(apTagEl, apPin \? 'PINNED' : 'FOLLOWS'\);/);
  assert.match(src, /setText\(\$\('tInfo'\), \(apF === 'arr' \? 'ARRANGE · ' : 'SONG STRIP · '\) \+ apAsSong\(info\)\);/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page (computer layout, a song playing): Arrange holding the keys redraws no more than Phrase, and a redraw flips nothing back and forth', { skip, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  for (const [width, height] of [[1280, 720], [1920, 1080]]) {
    const B = await m.boot({ width, height, storage: { 'thunderplus-platform-v1': 'desktop', 'thunderplus-welcome-v1': '1', 'thunderplus-view-v1': 'tracker' } });
    const A = s => m.app(B.page, s);
    try {
      await A(`(go('phrase'), draw(), 1)`);
      // a stopped redraw with Arrange holding the keys: nothing outside the two grids is written one way and then back
      const flips = await A(`(() => { apFocus('arr'); draw(); draw();
        const snap = () => { const M = new Map(); document.body.querySelectorAll('*').forEach(e => { if (e.closest('#tGrid,#tArrGrid,svg,canvas')) return; let s = ''; for (const a of e.attributes) s += a.name + '=' + a.value + ';'; for (const n of e.childNodes) if (n.nodeType === 3) s += '#' + n.data; M.set(e, s); }); return M; };
        const a = snap(); let mid = null; const o = apAfterDraw; apAfterDraw = function(){ if (!mid) mid = snap(); return o.apply(this, arguments); };
        try { draw(); } finally { apAfterDraw = o; }
        const z = snap(), out = []; for (const [e, s] of a) if (mid.get(e) !== s && z.get(e) === s) out.push(e.id || e.className || e.tagName); return out; })()`);
      assert.deepEqual(flips, [], width + ': written by draw() and put back by apAfterDraw');
      assert.equal(await A(`apAfterDraw.toString().includes('apTagEl') && (() => { const t = apTagEl.firstChild; draw(); return apTagEl.firstChild === t; })()`), true, 'the FOLLOWS tag keeps its text node');
      await A(`(tStart('song', {row: 0}), 1)`); await B.page.waitForTimeout(1200);
      const run = f => A(`new Promise(ok => { apFocus(${f}); draw(); setTimeout(() => { const pt = playTick; let ticks = 0, full = 0;
        playTick = function(){ ticks++; const b = plBase; const r = pt.apply(this, arguments); if (plBase !== b) full++; return r; };
        setTimeout(() => { playTick = pt; ok({ticks, full, apF}); }, 2500); }, 400); })`);
      const ph = await run('null'), ar = await run("'arr'");
      assert.equal(ar.apF, 'arr'); assert.ok(ph.ticks > 4 && ar.ticks > 4, 'the playhead stepped: ' + JSON.stringify([ph, ar]));
      assert.ok(ar.full <= ph.full + 2, width + ': full redraws with Arrange focused ' + JSON.stringify(ar) + ' vs Phrase ' + JSON.stringify(ph));
      assert.ok(ar.full < ar.ticks / 2, 'most playhead steps are drawn in place: ' + JSON.stringify(ar));
      assert.deepEqual(m.takeErrors(B.errors), []);
    } finally { await B.close(); }
  }
});
