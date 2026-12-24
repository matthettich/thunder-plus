// FIRST VISIT SETTLES (build 880, owner 23 Dec 2026: the Tracker's text was very large when first opened). Mobile setup only.
// Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: setView lays the Tracker out again, on the Mobile setup only, when fit() or arrSize() measured another layout', () => {
  const block = src.match(/\/\/ FIRST VISIT SETTLES \(build 880[\s\S]*?refitSize = /);
  assert.ok(block);
  assert.match(block[0], /for \(let i = 0; i < 3 && isMobile\(\) && \(fitSaw !== /, 'bounded, phone only');
  assert.match(block[0], /phraseFitScale = -1; arrLayout\(true\)/);
  assert.match(src, /function arrSize\(\)\{\n {2}arrSaw = arrGrid\.clientWidth \+ 'x' \+ arrAvail\(\);/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const VK = 'thunderplus-view-v1';
const mob = (view, fg) => ({ 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': fg, [VK]: view });
// Read from the DOM only, so it also works while the page is starting.
const SIZES = `(() => { const g = document.getElementById('tArrGrid'), a = document.getElementById('tArr'), cs = getComputedStyle(g); return { fs: document.getElementById('tScr').style.fontSize,
  arf: cs.getPropertyValue('--arf').trim(), arh: cs.getPropertyValue('--arh').trim(), arn: cs.getPropertyValue('--arn').trim(), h: a.clientHeight, gh: g.style.height, w: a.getBoundingClientRect().width }; })()`;
const lib = () => { process.env.PLAYWRIGHT = PW; return import('./sweep/ui-lib.mjs'); };
async function open(width, height, storage, extra = { mobile: true, dpr: 2 }) {
  const m = await lib(), B = await m.boot({ width, height, storage, ...extra }), p = B.page;
  const tab = async name => { await p.locator('#segView button', { hasText: new RegExp('^' + name + '$', 'i') }).click(); await p.waitForTimeout(800); };
  const go = async v => { await m.app(p, `go('${v}'); 0`); await p.waitForTimeout(500); };
  const sizes = () => p.evaluate(SIZES), font = () => p.evaluate(() => document.getElementById('tScr').style.fontSize);
  return { B, p, tab, go, sizes, font, app: s => m.app(p, s), errors: () => m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)) };
}
// Song, then PHRASE and INST, then back to Song.
async function round(t) {
  await t.tab('Tracker'); const s = await t.sizes();
  await t.go('phrase'); s.phrase = await t.font(); await t.go('inst'); s.inst = await t.font(); await t.go('song');
  return s;
}
for (const [w, h, fg] of [[480, 701, '1'], [960, 690, '0'], [960, 690, '1'], [843, 700, '1']]) {
  for (const view of ['tracker', 'synth', 'chains']) {   // (folded, Chains is hidden and opens on Synth)
    test(`${w}x${h}, Flat grip ${fg === '1' ? 'on' : 'off'}, saved screen ${view}: the first visit's sizes are the second visit's`, { skip, timeout: 120000 }, async () => {
      const t = await open(w, h, mob(view, fg));
      try {
        const first = await round(t); await t.tab('Synth'); const second = await round(t);
        assert.deepEqual(first, second);
        assert.deepEqual(t.errors(), []);
      } finally { await t.B.close(); }
    });
  }
}
for (const [w, h, fg] of [[480, 701, '1'], [960, 690, '0'], [960, 690, '1']]) {
  test(`${w}x${h}, Flat grip ${fg === '1' ? 'on' : 'off'}: no jump, every painted frame after the Tracker tap has the final sizes`, { skip, timeout: 120000 }, async () => {
    const t = await open(w, h, mob('synth', fg));
    try {
      await t.p.evaluate(expr => {
        window.__frames = [];
        document.getElementById('segView').addEventListener('click', () => { const t0 = performance.now(), one = () => requestAnimationFrame(() => setTimeout(() => {
          window.__frames.push((0, eval)(expr)); if (performance.now() - t0 < 600 || window.__frames.length < 20) one(); }, 0)); one(); }, { capture: true, once: true });
      }, SIZES);
      await t.tab('Tracker'); await t.p.waitForFunction(() => window.__frames.length > 3, null, { timeout: 20000 });   // (a slow runner paints few frames in the wait)
      const frames = await t.p.evaluate(() => window.__frames), final = await t.sizes();
      assert.ok(frames.length > 3, 'frames ' + frames.length);
      for (const f of frames) assert.deepEqual(f, final);
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
  test(`${w}x${h}, Flat grip ${fg === '1' ? 'on' : 'off'}: started on the Tracker, the sizes when the page appears are the sizes a second later`, { skip, timeout: 120000 }, async () => {
    const t = await open(w, h, mob('tracker', fg));
    try {
      await t.p.addInitScript(expr => { new MutationObserver((_, o) => { const de = document.documentElement; if (window.__booting && !de.classList.contains('booting')){ o.disconnect(); window.__atShow = (0, eval)(expr); }
        window.__booting = window.__booting || de.classList.contains('booting'); }).observe(document, { subtree: true, childList: true, attributes: true, attributeFilter: ['class'] }); }, SIZES);
      await t.p.reload(); await t.p.waitForFunction(() => window.__atShow, null, { timeout: 30000 }); await t.p.waitForTimeout(1000);
      assert.deepEqual(await t.p.evaluate(() => window.__atShow), await t.sizes());
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
}
test('computer 1440x900: the extra layout passes do not run', { skip, timeout: 120000 }, async () => {
  const t = await open(1440, 900, { 'thunderplus-platform-v1': 'desktop', 'thunderplus-welcome-v1': '1', [VK]: 'synth' }, {});
  try {
    await t.app(`{ const real = arrLayout; window.__passes = 0; arrLayout = f => { if (f) window.__passes++; return real(f); }; } 0`);
    await t.p.evaluate(() => document.getElementById('segView').querySelector('[data-sv=tracker]').click());
    assert.equal(await t.p.evaluate(() => window.__passes), 1);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
