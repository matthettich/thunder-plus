// CHOPPY SINCE BUILD 856 (build 881, owner 23 Dec 2026): the Flat grip list's --fglx was written on .trk in every redraw, and each write restyled the whole Tracker.
// Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: --fglx is set on the two elements that use it, never on the Tracker', () => {
  const f = src.slice(src.indexOf('function fgListFit(){'), src.indexOf('\n}\n', src.indexOf('function fgListFit(){')));
  assert.match(f, /for \(const e of \[pd, m\]\)/); assert.doesNotMatch(f, /closest\(/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('Flat grip 960x690: cursor moves leave the style and class of the Tracker, body and root alone; the list still ends on a whole row', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 960, height: 690, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1', 'thunderplus-view-v1': 'tracker' } });
  try {
    const p = B.page;
    for (const v of ['phrase', 'mixer']) {
      await m.app(p, `go('${v}'); 0`); await p.waitForTimeout(900);
      const r = await m.app(p, `(async () => { const hit = [], o = new MutationObserver(l => l.forEach(x => { const now = x.target.getAttribute(x.attributeName); hit.push((x.target.id || x.target.tagName) + ' ' + x.attributeName + ': ' + x.oldValue + ' -> ' + now); }));
        for (const e of [document.getElementById('tInlPad').closest('.trk'), document.body, document.documentElement]) o.observe(e, { attributes: true, attributeOldValue: true, attributeFilter: ['style', 'class'] });
        for (let i = 0; i < 8; i++){ cs[tv].y = i % 2; draw(); await new Promise(r => requestAnimationFrame(() => setTimeout(r, 0))); }
        o.disconnect(); const pd = document.getElementById('tInlPad'), g = parseFloat(getComputedStyle(pd).rowGap) || 0, c = getComputedStyle(pd), h = pd.children[0].offsetHeight + g;
        return { hit, over: pd.scrollHeight > pd.clientHeight + 1, part: (pd.clientHeight - parseFloat(c.paddingTop) - parseFloat(c.paddingBottom) + g) % h, h }; })()`);
      assert.deepEqual(r.hit.filter(x => /fglx/.test(x)), [], v);
      if (r.over) assert.ok(r.part < 1.5 || r.h - r.part < 1.5, v + ': whole rows ' + JSON.stringify(r));
      assert.equal(r.hit.length, 0, v + ': ' + r.hit.join(' | '));
    }
  } finally { await B.close(); }
});
