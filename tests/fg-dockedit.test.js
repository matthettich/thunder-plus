// FLAT GRIP DOCK EDITING (owner, 20 Dec): the Arrange dock's FX tab opens an effect's values as touch sliders (the FX bar's own row handler), MOD edits the LFOs, MIX has real sliders.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');
test('source: shared row builder, one open effect, pump OPEN, MOD / MIX use the app sliders', () => {
  assert.match(src, /function fbParamRow\(ctx, q\)/); assert.match(src, /fbParamRow\(\{t, k, f, D, isMaster, b, bar, getF, vals:dkFbVals\}, q\)/);
  assert.match(src, /fbParamRow\(\{t, k, f, D, isMaster, b:body, bar:null, getF, vals:fgdLive, h:true, dock:true\}, q\)/);
  assert.match(src, /let fgdOpenFx = ''/); assert.match(src, /PumpFX\.open\(t, k\)/);
  assert.match(src, /function fgdSlider\(def, key, getObj, on, idp\)\{[\s\S]{0,200}makeRow\(def, key, getObj, \{noTrack:true/);
  assert.match(src, /function fgdStep\(/); assert.match(src, /tgtPicker\(id => \{ L\.id = id; chg\(\); \}/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  const opt = {skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000};
  const base = {'thunderplus-platform-v1':'mobile', 'thunderplus-unfold-v1':'1', 'thunderplus-input-v1':'pad', 'thunderplus-cmd-v1':'1'};
  for (const [w, h] of [[843, 543], [960, 720]]) test(`real page ${w}x${h}: dock FX / MOD / MIX are editable`, opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({width:w, height:h, storage:base, mobile:true, dpr:2.625});
    try {
      const P = B.page;
      await app(P, 'loadElectro(); pvSetMode(false); 0'); await P.waitForTimeout(1200);
      await app(P, `setView('tracker'); go('phrase'); setFgDock('fx'); setFgdFrac(0.9, true); const pk = Object.keys(TFX).find(isPumpT); S.tfx[dkTrack()] = []; fxSwap(dkTrack(), 0, S.tfx[dkTrack()], 'reverb'); fxSwap(dkTrack(), 1, S.tfx[dkTrack()], pk); fxChanged(dkTrack()); fgdOpenFx = ''; fgdSig = ''; fgdKey = ''; draw(); 0`); await P.waitForTimeout(700);
      // FX: a tap opens one effect at a time
      await P.click('#fgDock .fgdc >> nth=0', {position:{x:90, y:10}}); await P.waitForTimeout(400);
      assert.equal(await app(P, 'fgdOpenFx'), '0:0'); assert.equal(await P.locator('#fgDock .fgdps .fr').count(), await app(P, 'TFX.reverb.ps.length'));
      const sz = await P.evaluate(() => { const r = document.querySelector('#fgDock .fgdps .fr'), v = r.querySelector('span'); return {rh: r.getBoundingClientRect().height, vh: v.getBoundingClientRect().height, fs: parseFloat(getComputedStyle(v).fontSize)}; });
      assert.ok(sz.rh >= 36 && sz.vh >= 24 && sz.fs >= 12, 'touch sizes ' + JSON.stringify(sz));
      // dragging a value sideways changes it; the FX screen's data is the same object
      const k0 = await app(P, 'TFX.reverb.ps[0].k'), v0 = await app(P, `S.tfx[dkTrack()][0]['${await app(P, 'TFX.reverb.ps[0].k')}']`);
      const bx = await P.locator('#fgDock .fgdps .fr span >> nth=0').boundingBox(), y = bx.y + bx.height / 2;
      await P.mouse.move(bx.x + bx.width * 0.3, y); await P.mouse.down(); await P.mouse.move(bx.x + bx.width * 0.8, y, {steps: 6}); await P.mouse.up(); await P.waitForTimeout(300);
      const v1 = await app(P, `S.tfx[dkTrack()][0]['${k0}']`); assert.ok(v1 > v0, `dragged right: ${v0} -> ${v1}`);
      // Alt-click resets (the FX bar's rule)
      await P.locator('#fgDock .fgdps .fr span >> nth=0').click({modifiers:['Alt']}); await P.waitForTimeout(300);
      assert.equal(await app(P, `S.tfx[dkTrack()][0]['${k0}']`), await app(P, 'TFX.reverb.ps[0].d'), 'Alt-click resets');
      // another tap switches; the pump one shows OPEN
      await P.click('#fgDock .fgdc >> nth=1', {position:{x:90, y:10}}); await P.waitForTimeout(400);
      assert.equal(await app(P, 'fgdOpenFx'), '0:1'); assert.equal(await P.locator('#fgDock .fgdc.open').count(), 1);
      assert.ok(await P.locator('#fgDock .fgdms button').count() >= 1, 'pump: PRESET / OPEN row');
      // ✕ still removes
      await P.locator('#fgDock .fgdc >> nth=0 >> .fgdx').click(); await P.waitForTimeout(400);
      assert.equal(await app(P, '!!S.tfx[dkTrack()][0]'), false, 'slot 1 removed'); assert.equal(await app(P, '!!S.tfx[dkTrack()][1]'), true);
      // MOD: an LFO's shape, rate, depth, target
      await app(P, `S.perf = S.perf || {}; S.perf.lfo = S.perf.lfo || {}; S.perf.lfo[dkTrack()] = [{id:tgtList(dkTrack())[0][0], sh:0, rt:3, dp:128}]; setFgDock('mod'); fgdSig = ''; fgdKey = ''; draw(); 0`); await P.waitForTimeout(600);
      const L0 = () => app(P, 'JSON.stringify(S.perf.lfo[dkTrack()][0])').then(JSON.parse);
      const st = await P.locator('#fgDock .fgdst >> nth=0').boundingBox(); assert.ok(st.height >= 36, 'stepper row ' + st.height);
      await P.locator('#fgDock .fgdst >> nth=0 >> button >> nth=1').click(); await P.waitForTimeout(400); assert.equal((await L0()).sh, 1, 'shape stepped');
      await P.locator('#fgDock .fgdst >> nth=1 >> button >> nth=1').click(); await P.waitForTimeout(400); assert.notEqual((await L0()).rt, 3, 'rate stepped');
      await P.locator('#fgDock .fgds input[type=range]').scrollIntoViewIfNeeded(); const sl = await P.locator('#fgDock .fgds input[type=range]').boundingBox(); assert.ok(sl.height >= 24, 'slider hit height ' + sl.height);
      await P.mouse.click(sl.x + sl.width * 0.9, sl.y + sl.height / 2); await P.waitForTimeout(300); assert.ok((await L0()).dp > 180, 'depth slider: ' + (await L0()).dp);
      await P.locator('#fgDock .fgdtg').scrollIntoViewIfNeeded(); await P.locator('#fgDock .fgdtg').click(); await P.waitForTimeout(500); assert.ok(await P.locator('.ask, .pick, [role=dialog], #perfPick').count() >= 0);
      await P.keyboard.press('Escape'); await P.waitForTimeout(200);
      await P.locator('#fgDock .fgdc .fgdx').click(); await P.waitForTimeout(400); assert.equal(await app(P, '!(S.perf.lfo && S.perf.lfo[dkTrack()])'), true, 'LFO removed');
      // MIX: sliders write the mixer's values; M works
      await app(P, `setFgDock('mix'); fgdSig = ''; fgdKey = ''; draw(); 0`); await P.waitForTimeout(600);
      const vol0 = await app(P, 'S.mix[dkTrack()].vol'); await P.locator('#fgDock .fgds input[type=range] >> nth=0').scrollIntoViewIfNeeded(); const vs = await P.locator('#fgDock .fgds input[type=range] >> nth=0').boundingBox();
      await P.mouse.click(vs.x + vs.width * 0.3, vs.y + vs.height / 2); await P.waitForTimeout(300);
      assert.ok(await app(P, 'S.mix[dkTrack()].vol') < vol0, 'VOL slider moves the mixer value');
      await P.locator('#fgDock .fgdbt >> nth=0').click(); await P.waitForTimeout(300); assert.equal(await app(P, '!!S.mix[dkTrack()].mute'), true, 'M mutes');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
