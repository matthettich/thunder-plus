// ARRANGE DOCK (owner, 15 Dec): Flat grip only; the lower part of the Arrange column shows the current track's FX / MOD / MIX.
// Settings › Screen › ARRANGE DOCK (OFF / FX / MOD / MIX, default OFF, thunderplus-fgdock-v1) right after UNFOLDED LAYOUT; the split is thunderplus-fgdock-h-v1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const src = require('./helpers').read('index.html');
const i = src.indexOf("const FGDK = "), j = src.indexOf('/* END ARRANGE DOCK STATE */', i); assert.ok(i > 0 && j > i, 'the dock state block is in index.html');
function page(store = {}){
  const ctx = {localStorage:{getItem:k => k in store ? store[k] : null, setItem:(k, v) => { store[k] = v; }}, tpLog(){}, fgdApply(){ ctx.applied = (ctx.applied || 0) + 1; }};
  vm.createContext(ctx); vm.runInContext(src.slice(i, j) + '\nthis.api = {setFgDock, setFgdFrac, fgdClamp, get mode(){ return fgdMode; }, get frac(){ return fgdFrac; }, FGD_DEF};', ctx);
  return {store, ctx, api:ctx.api, setFgDock:ctx.api.setFgDock, setFgdFrac:ctx.api.setFgdFrac, fgdClamp:ctx.api.fgdClamp, get mode(){ return ctx.api.mode; }, get frac(){ return ctx.api.frac; }};
}
test('setting: default OFF, nothing stored; FX / MOD / MIX are saved and read back; junk is OFF', () => {
  const p = page(); assert.equal(p.mode, 'off'); assert.deepEqual(p.store, {});
  p.setFgDock('mod'); assert.equal(p.mode, 'mod'); assert.equal(p.store['thunderplus-fgdock-v1'], 'mod'); assert.equal(p.ctx.applied, 1);
  assert.equal(page({'thunderplus-fgdock-v1':'mix'}).mode, 'mix'); assert.equal(page({'thunderplus-fgdock-v1':'zzz'}).mode, 'off');
  p.setFgDock('nope'); assert.equal(p.mode, 'off');
});
test('split: default 48 %, saved as a fraction, junk falls back; clamp keeps 120 px for the dock and about 6 Arrange rows', () => {
  const p = page(); assert.equal(p.frac, 0.48); p.setFgdFrac(0.6, true); assert.equal(p.store['thunderplus-fgdock-h-v1'], '0.6'); assert.equal(page(p.store).frac, 0.6);
  p.setFgdFrac(0.3, false); assert.equal(p.store['thunderplus-fgdock-h-v1'], '0.6', 'a drag in progress is not saved'); p.setFgdFrac(NaN, false); assert.equal(p.frac, 0.48);
  assert.equal(page({'thunderplus-fgdock-h-v1':'7'}).frac, 0.48);
  // column 380 px, 60 above the grid, rows 14 px: the dock is at least 120 and at most 380 - 60 - 6 * 14 - 2 = 234
  assert.equal(p.fgdClamp(20, 380, 60, 14), 120); assert.equal(p.fgdClamp(300, 380, 60, 14), 234); assert.equal(p.fgdClamp(180, 380, 60, 14), 180);
  assert.equal(p.fgdClamp(50, 200, 60, 14), 120, 'a tiny column: the dock minimum wins');
});
test('Settings: ARRANGE DOCK row right after UNFOLDED LAYOUT, also in the Screen › Size tree; OFF / FX / MOD / MIX, default 0', () => {
  assert.match(src, /\{l:'ARRANGE DOCK', opts:true, get:\(\) => FGD_MODES\.indexOf\(fgdMode\), set:v => setFgDock\(FGD_MODES\[v\]\), tap:[^\n]*min:0, max:3, d:0, fmt:v => FGD_MODES\[v\]\.toUpperCase\(\)/);
  const a = src.indexOf("l:'UNFOLDED LAYOUT'"), b = src.indexOf("l:'ARRANGE DOCK'"), c = src.indexOf("l:'FLEX WITH ARRANGE'"); assert.ok(a > 0 && b > a && c > b);
  assert.match(src, /'PASSPORT LAYOUT', 'UNFOLDED LAYOUT', 'ARRANGE DOCK', 'FLEX WITH ARRANGE'\]/);
  assert.match(src, /FGD_MODES = \['off', 'fx', 'mod', 'mix'\]/);
});
test('wiring: the dock is last in #tArr and hidden by default; the draw and paintMeters hooks; only Flat grip (ufActive), only beside the screen', () => {
  assert.match(src, /\n\.fgdock\{display:none\}/);
  assert.match(src, /<div class="fgdock" id="fgDock" hidden[^>]*>[^\n]*id="fgDockGrip"[^\n]*data-k="fx"[^\n]*data-k="mod"[^\n]*data-k="mix"[^\n]*id="fgDockT"[^\n]*id="fgDockB"/);
  assert.match(src, /if \(fgdReady\) fgdSync\(\);/); assert.match(src, /typeof fgdReady !== 'undefined' && fgdReady && fgdLv\) fgdLevel\(bs, hold, lv\);/);
  assert.match(src, /const fgdOn = \(\) => fgdMode !== 'off' && ufActive\(\) && [^\n]*arrvis[^\n]*!document\.body\.classList\.contains\('asong'\)/);
  // reuses the existing paths: the FX bar's add and open, the mixer's mute / solo, the panel's MOD list and picker, the meters' own values
  for (const re of [/fxsOpen\(k, null, t\)/, /go\('fx'\)/, /setMute\(q, !q\.mute\); mixChanged\(\); draw\(\)/, /setSolo\(q, !q\.solo\); mixChanged\(\); draw\(\)/, /dkModList\(\)/, /modPick\(n\)/, /dkModGo\(t\)/, /fbCur\(q, g, t\)/]) assert.match(src.slice(src.indexOf('ARRANGE DOCK: the dock')), re);
  assert.match(src, /fgdBuild\(sig, mk\)\{? ?[^\n]*if \(sig === fgdSig\) return false/, 'memoised: nothing is rebuilt when the signature is the same');
});
test('CSS: the dock group sits just before END FLAT GRIP, every rule under the attribute, skin variables only', () => {
  const a = src.indexOf('/* ARRANGE DOCK (owner, 15 Dec): the lower part'), b = src.indexOf('/* END FLAT GRIP */'); assert.ok(a > 0 && b > a && src.indexOf('\n:root[data-unfold="flatgrip"]', a) > 0);
  const blk = src.slice(a, b), rules = blk.split('\n').filter(l => l.trim() && !l.trim().startsWith('/*') && l.includes('{'));
  assert.ok(rules.length >= 20);
  for (const r of rules) for (const sel of r.slice(0, r.indexOf('{')).split(/,(?![^(]*\))/)) assert.match(sel.trim(), /^:root\[data-unfold="flatgrip"\]/, sel.trim());
  assert.doesNotMatch(rules.join('\n'), /#[0-9a-f]{3,8}\b|rgb|hsl|border-radius/i);
  assert.match(blk, /#fgDock:not\(\[hidden\]\)\{display:flex;/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  const opt = {skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 240000};
  const base = {'thunderplus-platform-v1':'mobile', 'thunderplus-unfold-v1':'1', 'thunderplus-input-v1':'pad', 'thunderplus-cmd-v1':'1'};
  const boxOf = (page, sel) => page.evaluate(s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const r = e.getBoundingClientRect(); return {l:r.left, t:r.top, r:r.right, b:r.bottom, h:r.height}; }, sel);
  test('real page 843x543 (dpr 2.625, Flat grip): OFF shows no dock; FX / MOD / MIX sit in the Arrange column, clear of the side keys, nothing cut off', opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    { const B = await boot({width:843, height:543, storage:base, mobile:true, dpr:2.625});
      try { await app(B.page, 'loadElectro();0'); await B.page.waitForTimeout(800);
        assert.equal(await B.page.evaluate(() => { const d = document.getElementById('fgDock'); return d.hidden && getComputedStyle(d).display; }), 'none', 'OFF: no dock');
        assert.equal(await B.page.evaluate(() => document.getElementById('tArr').classList.contains('fgd')), false);
      } finally { await B.close(); } }
    for (const mode of ['fx', 'mod', 'mix']) {
      const B = await boot({width:843, height:543, storage:{...base, 'thunderplus-fgdock-v1':mode}, mobile:true, dpr:2.625});
      try {
        await app(B.page, 'loadElectro();0'); await B.page.waitForTimeout(800);
        for (const tab of ['phrase', 'mixer', 'fx', 'mod', 'inst']) {
          await app(B.page, `setView('tracker'); go('${tab}'); cTrack = 3; draw(); 0`); await B.page.waitForTimeout(500);
          const arr = await boxOf(B.page, '#tArr'), dock = await boxOf(B.page, '#fgDock'); assert.ok(dock, `${mode}/${tab}: dock shown`);
          assert.ok(dock.l >= arr.l - 0.5 && dock.r <= arr.r + 0.5 && dock.t >= arr.t && dock.b <= arr.b + 0.5, `${mode}/${tab}: inside Arrange ${JSON.stringify([arr, dock])}`);
          assert.ok(dock.h >= 119.5, `${mode}/${tab}: dock height ${dock.h}`);
          const grid = await boxOf(B.page, '#tArrGrid'); assert.ok(grid.b <= dock.t + 1, 'Arrange grid ends above the dock'); assert.ok(grid.h >= 60, 'Arrange keeps rows: ' + grid.h);
          const keys = await B.page.evaluate(() => [...document.querySelectorAll('#tCmd button, #tPad .k, .fgscr')].filter(b => b.offsetParent).map(b => { const r = b.getBoundingClientRect(); return {l:r.left, t:r.top, r:r.right, b:r.bottom}; }));
          for (const k of keys) assert.ok(!(dock.l < k.r - 0.5 && k.l < dock.r - 0.5 && dock.t < k.b - 0.5 && k.t < dock.b - 0.5), `${mode}/${tab}: dock overlaps a side key`);
          const cut = await B.page.evaluate(() => { const d = document.getElementById('fgDock'), r = d.getBoundingClientRect(), bad = []; for (const e of d.querySelectorAll('.fgdh *, .fgdc, .fgdadd, .fgdms button')) { const q = e.getBoundingClientRect(); if (e.closest('.fgdb') && d.querySelector('.fgdb').scrollHeight > d.querySelector('.fgdb').clientHeight) continue; if (q.right > r.right + 0.5 || q.left < r.left - 0.5 || q.bottom > r.bottom + 0.5) bad.push(e.className); } return bad; });
          assert.deepEqual(cut, [], `${mode}/${tab}: nothing cut off`);
          assert.equal(await B.page.evaluate(() => document.querySelector('#fgDock .fgdh .on').dataset.k), mode);
          assert.equal(await B.page.evaluate(() => document.getElementById('fgDockT').textContent), 'T04', `${mode}/${tab}: follows the track`);
        }
        // the Song screen: Arrange is the screen, no dock
        await app(B.page, `setView('tracker'); go('song'); draw(); 0`); await B.page.waitForTimeout(500);
        assert.equal(await B.page.evaluate(() => { const d = document.getElementById('fgDock'); return getComputedStyle(d).display; }), 'none', 'Song: no dock');
      } finally { await B.close(); }
    }
  });
  test('real page: tabs switch and persist; the content (FX cards / LFOs / MIX rows); M / S do the mixer mute / solo; the grip saves the split and double-tap resets; Flat grip off: no dock', opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({width:843, height:543, storage:{...base, 'thunderplus-fgdock-v1':'fx'}, mobile:true, dpr:2.625});
    try {
      await app(B.page, 'loadElectro();0'); await B.page.waitForTimeout(800);
      await app(B.page, `setView('tracker'); go('phrase'); cTrack = 3; { const P = perfOf(), L = tgtList(3); P.lfo[3] = [{id:L[1][0], sh:0, rt:3, dp:178}]; } draw(); 0`); await B.page.waitForTimeout(500);
      const q = s => B.page.evaluate(s2 => document.querySelectorAll(s2).length, s);
      assert.ok(await q('#fgDock .fgdc') >= 3, 'FX cards'); assert.equal(await q('#fgDock .fgdadd'), 1, '+ ADD FX');
      await B.page.click('#fgDock .fgdh [data-k=mod]'); await B.page.waitForTimeout(300);
      assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-v1')), 'mod'); assert.equal(await q('#fgDock .fgdc'), 1, 'one LFO'); assert.match(await B.page.evaluate(() => document.querySelector('#fgDock .fgdadd').textContent), /ADD MOD/);
      await B.page.click('#fgDock .fgdh [data-k=mix]'); await B.page.waitForTimeout(300);
      assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-v1')), 'mix');
      assert.ok(await q('#fgDock .fgdr') >= 5, 'VOL PAN TRIM L R');
      const st = async () => JSON.parse(await app(B.page, `JSON.stringify({m:!!S.mix[3].mute, s:!!S.mix[3].solo, bm:document.querySelector('#fgDock .fgdms button:nth-child(1)').classList.contains('on'), bs:document.querySelector('#fgDock .fgdms button:nth-child(2)').classList.contains('on')})`));
      await B.page.click('#fgDock .fgdms button:nth-child(1)'); await B.page.waitForTimeout(200); assert.deepEqual(await st(), {m:true, s:false, bm:true, bs:false});
      await B.page.click('#fgDock .fgdms button:nth-child(2)'); await B.page.waitForTimeout(200); assert.deepEqual(await st(), {m:false, s:true, bm:false, bs:true}, 'solo clears mute, as the mixer');
      await B.page.click('#fgDock .fgdms button:nth-child(2)'); await B.page.waitForTimeout(200); assert.deepEqual(await st(), {m:false, s:false, bm:false, bs:false});
      // the split: a drag up grows the dock and is saved; far down is clamped to 120 px; a double tap goes back to 48 %
      const gb = await boxOf(B.page, '#fgDockGrip'), h0 = (await boxOf(B.page, '#fgDock')).h;
      await B.page.mouse.move(gb.l + 40, gb.t + 7); await B.page.mouse.down(); await B.page.mouse.move(gb.l + 40, gb.t - 60, {steps:6}); await B.page.mouse.up(); await B.page.waitForTimeout(400);
      const h1 = (await boxOf(B.page, '#fgDock')).h; assert.ok(h1 > h0 + 20, `grew ${h0} -> ${h1}`);
      const sv = +(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-h-v1'))); assert.ok(sv > 0.48 && sv < 0.95, 'saved fraction ' + sv);
      assert.ok((await boxOf(B.page, '#tArrGrid')).h >= 60, 'Arrange keeps rows');
      { const g = await boxOf(B.page, '#fgDockGrip'); await B.page.mouse.move(g.l + 40, g.t + 7); await B.page.mouse.down(); await B.page.mouse.move(g.l + 40, g.t + 400, {steps:6}); await B.page.mouse.up(); await B.page.waitForTimeout(400); }
      assert.ok(Math.abs((await boxOf(B.page, '#fgDock')).h - 120) <= 1, 'clamped to 120');
      { const g = await boxOf(B.page, '#fgDockGrip'); await B.page.mouse.click(g.l + 40, g.t + 7); await B.page.mouse.click(g.l + 40, g.t + 7); await B.page.waitForTimeout(400); }
      assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-h-v1')), '0.48', 'double tap resets');
      // Flat grip off: no dock at all
      await app(B.page, 'setUnfold(false); 0'); await B.page.waitForTimeout(400);
      assert.equal(await B.page.evaluate(() => getComputedStyle(document.getElementById('fgDock')).display), 'none');
    } finally { await B.close(); }
  });
}
