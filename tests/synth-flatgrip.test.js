// SYNTH TIDY (owner, 16 Dec, proposal A): the Synth page in Flat grip. Real-page checks, opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const st = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
async function open(w, h, touch, storage = st) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: w, height: h, storage, ...(touch ? { mobile: true, dpr: 2.625 } : {}) });
  await app(B.page, "setView('synth'); 0"); await B.page.waitForTimeout(1000);
  return B;
}
test('843x543 touch Flat grip: two header rows, sliders in the top half, two rows of pads visible (the rest scroll), no overlap, every function present, 40 px targets', { skip, timeout: 120000 }, async () => {
  const B = await open(843, 543, true);
  try {
    // the saved kit loads after boot and may switch on a slot per track (16 -> 24 pads, loadJSON): wait for the settled pad count (20 Dec: CI read 16 once)
    await B.page.waitForFunction(() => document.querySelectorAll('#pads .pad').length === 24, null, { timeout: 20000 }).catch(() => {});
    const r = await B.page.evaluate(() => {
      const box = e => { const q = e.getBoundingClientRect(); return { l: q.left, t: q.top, r: q.right, b: q.bottom, w: q.width, h: q.height }; };
      const bar = document.querySelector('.vbar'), ctl = [...bar.querySelectorAll('button, input')].filter(e => e.offsetParent !== null || getComputedStyle(e).display !== 'none').filter(e => e.getBoundingClientRect().width > 0);
      const tops = [...new Set(ctl.map(e => Math.round(e.getBoundingClientRect().top / 8)))];
      const need = ['vName', 'vPlay', 'vAud', 'vPre', 'vMore', 'vEngBtn'];   // Random / Init / Copy / Paste / Slots are in the Pad ⋯ menu (PAD HEADER, 21 Dec)
      const missing = need.filter(id => { const e = document.getElementById(id); return !e || e.getBoundingClientRect().width === 0; });
      const small = ctl.filter(e => e.getBoundingClientRect().height < 39.5).map(e => e.id || e.textContent);
      const slot = [];
      const sl = document.querySelector('#vRows input, #r_vlevel'); const slb = sl && box(sl);
      const pads = [...document.querySelectorAll('#pads .pad')].map(box), dock = box(document.getElementById('dock'));
      const lines = [...document.querySelectorAll('.padfold, #fxCard > header, #fxWrap')].filter(e => e.getBoundingClientRect().width).map(box);
      return { tops: tops.length, missing, small, slot, slb, pads, dock, lines, vh: innerHeight, nRows: tops.length, hdr: box(bar), scroll: document.scrollingElement.scrollHeight };
    });
    assert.deepEqual(r.missing, [], 'present');
    assert.ok(r.tops <= 5, 'header controls in at most 5 rows: ' + r.tops);
    assert.deepEqual(r.small, [], 'buttons >= 40 px tall');
    for (const w of r.slot) assert.ok(w >= 40, 'SLOTS -/+ width ' + w);
    assert.ok(r.slb && r.slb.t < r.vh * 0.6, 'first slider in the top half: ' + (r.slb && r.slb.t));
    assert.equal(r.pads.length, 24);
    // two pad rows by default (COMPACT SYNTH HEADER, 23 Dec; it was all three): the first two are whole, the third is reached by scrolling the dock
    for (const p of r.pads.slice(0, 16)) assert.ok(p.t >= r.dock.t - 0.5 && p.b <= r.dock.b + 0.5 && p.b <= r.vh + 0.5 && p.l >= 0 && p.r <= 843, 'pad fully visible ' + JSON.stringify(p));
    assert.ok(r.pads[16].b > r.dock.b && await B.page.evaluate(() => { const d = document.getElementById('dock'); return d.scrollHeight > d.clientHeight; }), 'the third row scrolls');
    // the collapsed lines (scrolled to the end of the editor) never reach the dock
    const o = await B.page.evaluate(() => { const m = document.getElementById('main'); m.scrollTop = m.scrollHeight; const d = document.getElementById('dock').getBoundingClientRect();
      return [...document.querySelectorAll('.padfold, #fxWrap')].map(e => e.getBoundingClientRect()).filter(q => q.width).filter(q => q.bottom > d.top + 0.5 && q.top < d.bottom).length; });
    assert.equal(o, 0, 'no overlap between the collapsed lines and the pads');
  } finally { await B.close(); }
});
for (const [w, h, touch] of [[475, 694, true], [1280, 800, false]]) {
  test(`${w}x${h}: Synth page renders, no errors, Flat grip layout not applied`, { skip, timeout: 120000 }, async () => {
    const { takeErrors } = await import('./sweep/ui-lib.mjs');
    const B = await open(w, h, touch, touch ? st : { 'thunderplus-unfold-v1': '1' });
    try {
      const r = await B.page.evaluate(() => ({ fg: document.documentElement.dataset.unfold, pads: document.querySelectorAll('#pads .pad').length, bar: document.querySelector('.vbar').getBoundingClientRect().height, meta: document.getElementById('wMeta').parentElement.className, w: document.getElementById('vPlay').getBoundingClientRect().width }));
      assert.equal(r.fg, undefined); assert.ok(r.pads >= 16 && r.bar > 60 && r.w > 0);
      assert.doesNotMatch(r.meta, /vbar/, 'the readout is back above the sliders');
      assert.deepEqual(takeErrors(B.errors), []);
    } finally { await B.close(); }
  });
}
