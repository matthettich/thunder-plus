// PAD HEADER (owner, 21 Dec 2026): the Synth page's pad header. The pad label sits in the grey above the waveform, the level meter in the grey below it;
// folded phone = variant A (rows under the name), Flat grip / unfolded = variant B (controls left, waveform + Level / Tune right); the computer is one column (design step 4, 24 Dec);
// a collapsible Layers line. Browser checks opt-in: TP_BROWSER_TESTS=1.
// COMPACT SYNTH HEADER (owner, 23 Dec): the Mobile setup lays the label and meter on the waveform's strip, has no Layers line and keeps One-shot | Held in Pad ⋯;
// the computer has its own (design step 4). The phone's own checks are in synth-compact-header.test.js.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: label and meter live in the waveform box; Layers is one button; Presets label leads with the engine', () => {
  assert.match(src, /<div class="screen"><div class="scrtop"><span class="ttl" id="vNum">Pad 1<\/span><div class="wmeta" id="wMeta"><\/div><\/div><canvas class="wave" id="wave"[^>]*><\/canvas><div class="scrbot"><span class="vmeter" id="vMeter"/);
  assert.match(src, /<button type="button" class="layhead" id="layHead" aria-expanded="true" aria-controls="strip"/);
  assert.match(src, /pre = engineBtnName\(engineKeyOf\(vv\)\) \+ ':'/);
  assert.match(src, /\/\* PAD HEADER \(owner, 21 Dec;[\s\S]*\/\* END PAD HEADER \*\//);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const LAYOUTS = [
  ['folded phone (A)', { width: 380, height: 850, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-passport-v1': '1', 'thunderplus-input-v1': 'pad' } }, 'below'],
  ['Flat grip (B)', { width: 843, height: 640, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad' } }, 'beside'],
  ['computer', { width: 1440, height: 900 }, 'below'],   // design step 4 (24 Dec): one column, see synth-computer-layout.test.js
];
for (const [name, opts, where] of LAYOUTS) {
  const phone = !!opts.mobile;
  test(`${name}: label and meter in the waveform box, the layers, header controls work`, { skip, timeout: 180000 }, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs'); const B = await boot(opts), p = B.page;
    try {
      await app(p, `setView('synth'); cur = 8; setEngine('layers'); { const v = kit.voices[cur]; v.name = 'OPZ glass'; v.layers[0].on = true; for (let i = 1; i < 8; i++) v.layers[i].on = false; } refreshAll(); 0`); await p.waitForTimeout(1200);
      const measure = () => p.evaluate(() => { const b = id => { const q = document.getElementById(id).getBoundingClientRect(); return { l: q.left, t: q.top, r: q.right, b: q.bottom, w: q.width, h: q.height }; };
        // box: what the waveform and the Shape share (the unfolded phone shows one of them in it)
        const q = document.getElementById('vMeter').closest('.screen').getBoundingClientRect();
        return { num: b('vNum'), wave: b('wave'), shape: b('vShape'), plot: b('shPlot'), box: { t: q.top, b: q.bottom, w: q.width, h: q.height }, meter: b('vMeter'), meta: b('wMeta'), bar: b('vRight'), hdr: document.querySelector('.vbar').getBoundingClientRect().toJSON(), inScreen: ['vNum', 'vMeter', 'wMeta'].map(i => !!document.getElementById(i).closest('.screen')), numText: document.getElementById('vNum').textContent }; });
      const meterAtBottom = g => assert.ok(g.meter.b <= g.box.b + 0.5 && g.box.b - g.meter.b <= 2.5 && g.meter.h <= 5 && g.meter.w > 40, 'meter a thin line at the bottom of the box: ' + g.meter.b + ' vs ' + g.box.b);
      let g = await measure();
      assert.deepEqual(g.inScreen, [true, true, true]); assert.equal(g.numText, 'Pad 08');
      // Flat grip: a Layers pad with no sample has the Shape in the box (build 905), its label and readout hidden as on the other engines; with a sample, the waveform
      if (where === 'beside'){
        assert.ok(g.shape.h > 60 && !g.wave.h && !g.num.h && !g.meta.h, 'the Shape has the box');
        meterAtBottom(g);
        assert.ok(g.plot.b <= g.meter.t + 0.5 && g.shape.b <= g.box.b, 'nothing of the Shape under the meter: ' + g.plot.b + ' vs ' + g.meter.t);
        assert.ok(g.bar.t >= g.hdr.bottom - 1, 'under the controls');
        await app(p, `assignSample(cur, new Float32Array(24000).map((_, i) => Math.sin(i / 20) * 0.6), 48000, 'beep'); V().name = 'OPZ glass'; refreshAll(); 0`); await p.waitForTimeout(1200);
        g = await measure(); assert.ok(g.wave.h > 60 && !g.shape.h, 'a sample: the waveform has the box');
      }
      if (phone){
        assert.ok(g.num.t >= g.wave.t - 1 && g.num.b <= g.wave.t + 20, 'label on the top of the waveform strip: ' + g.num.t + ' vs ' + g.wave.t);
        assert.ok(g.meta.t >= g.wave.t - 1 && g.meta.b <= g.wave.t + 20, 'length / peak readout there too');
        meterAtBottom(g);
        assert.ok(g.bar.t >= g.hdr.bottom - 1, 'waveform under the controls');
      } else {
        assert.ok(g.num.b <= g.wave.t + 1, 'label above the waveform: ' + g.num.b + ' vs ' + g.wave.t);
        assert.ok(g.meta.b <= g.wave.t + 1, 'length / peak readout above the waveform too');
        assert.ok(g.meter.t >= g.wave.b - 1 && g.meter.w > 40, 'meter below the waveform: ' + g.meter.t + ' vs ' + g.wave.b);
        if (where === 'beside') assert.ok(g.bar.l >= g.hdr.right - 1, 'waveform column beside the controls'); else assert.ok(g.bar.t >= g.hdr.bottom - 1, 'waveform under the controls');
      }
      // Layers: one pad layer on, so it starts closed; the button opens and closes it, and the choice is kept
      const lay = () => p.evaluate(() => ({ exp: document.getElementById('layHead').getAttribute('aria-expanded'), strip: !!document.getElementById('strip').offsetParent, cnt: document.getElementById('layCnt').textContent, st: localStorage.getItem('thunderplus-layfold-v1') }));
      let l = await lay(); assert.equal(await p.locator('#strip .lcell').count(), 8);
      if (phone){ assert.deepEqual([l.strip, l.cnt], [true, '1/8 on']); assert.equal(await p.locator('#layHead').isVisible(), false); }
      else {
        assert.deepEqual([l.exp, l.strip, l.cnt], ['false', false, '1/8 on']);
        await p.click('#layHead'); await p.waitForTimeout(200); l = await lay(); assert.deepEqual([l.exp, l.strip, l.st], ['true', true, 'open']);
        await p.click('#layHead'); await p.waitForTimeout(200); l = await lay(); assert.deepEqual([l.exp, l.strip, l.st], ['false', false, 'closed']);
      }
      // controls: name, Presets (+ ◀ ▶), Pad ⋯, engine picker, This pad, Play, Audition
      await p.fill('#vName', 'Glass 2'); await p.waitForTimeout(200); assert.equal(await app(p, 'V().name'), 'Glass 2');
      const t0 = await app(p, `$('vPre').textContent`); assert.match(t0, /^[^:]+: /);
      await p.locator('.vprestep .engstep').nth(1).click(); await p.waitForTimeout(400); assert.notEqual(await app(p, `$('vPre').textContent`), t0, '▶ steps the preset');
      await p.locator('.vprestep .engstep').nth(0).click(); await p.waitForTimeout(300);
      await p.click('#vPre'); await p.waitForTimeout(500); assert.ok(await p.locator('.pbs').count() >= 1, 'Presets opens the browser'); await p.keyboard.press('Escape'); await p.waitForTimeout(300);
      await p.click('#vEngBtn'); await p.waitForTimeout(500); assert.ok(await p.locator('.pbs[aria-label=Engine]').count() === 1, 'engine picker opens'); await p.keyboard.press('Escape'); await p.waitForTimeout(300);
      const items = ['Copy pad', 'Paste pad', 'Init pad', 'Random sound', 'Slots: N · 8 more', 'Slots: N fewer', 'Slots: type a number…'];
      await p.click('#vMore'); await p.waitForTimeout(300); assert.deepEqual(await p.$$eval('.sxmenu > button', b => b.map(x => x.textContent.replace(/\d+/, 'N'))), items);
      assert.equal(await p.locator('.sxmenu .sxseg button').count(), phone ? 4 : 0);
      await p.locator('.sxmenu button', { hasText: 'Init pad' }).click(); await p.waitForTimeout(400);
      const k0 = await app(p, `isSyn(cur)`); if (phone){ await p.click('#vMore'); await p.waitForTimeout(200); await p.locator('.sxmenu .sxseg button', { hasText: k0 ? 'One-shot' : 'Held' }).click(); } else await p.locator('#vKindSeg button:not(.on)').first().click(); await p.waitForTimeout(300); assert.notEqual(await app(p, `isSyn(cur)`), k0, 'One-shot / Held switches');
      const aud = await p.getAttribute('#vAud', 'aria-pressed'); await p.click('#vAud'); await p.waitForTimeout(200); assert.notEqual(await p.getAttribute('#vAud', 'aria-pressed'), aud);
      await p.click('#vPlay'); await p.waitForTimeout(300);
      assert.deepEqual(takeErrors(B.errors), []);
    } finally { await B.close(); }
  });
}
test('Layers pad with three layers on starts open', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs'); const B = await boot(LAYOUTS[2][1]), p = B.page;
  try { await app(p, `setView('synth'); cur = 9; setEngine('layers'); { const v = kit.voices[cur]; for (let i = 0; i < 3; i++) v.layers[i].on = true; } refreshAll(); 0`); await p.waitForTimeout(800);
    assert.equal(await p.getAttribute('#layHead', 'aria-expanded'), 'true'); assert.equal(await p.locator('#layCnt').textContent(), '3/8 on'); assert.ok(await p.locator('#strip').isVisible());
  } finally { await B.close(); }
});
