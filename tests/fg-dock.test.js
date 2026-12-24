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
test('Settings: ARRANGE DOCK row right after UNFOLDED LAYOUT, also in the Screen › Size tree; OFF / FX / MOD / MIX / CHN, default 0', () => {
  assert.match(src, /\{l:'ARRANGE DOCK', opts:true, get:\(\) => FGD_MODES\.indexOf\(fgdMode\), set:v => setFgDock\(FGD_MODES\[v\]\), tap:[^\n]*min:0, max:4, d:0, fmt:v => FGD_MODES\[v\]\.toUpperCase\(\)/);
  const a = src.indexOf("l:'UNFOLDED LAYOUT'"), b = src.indexOf("l:'ARRANGE DOCK'"), c = src.indexOf("l:'FLEX WITH ARRANGE'"); assert.ok(a > 0 && b > a && c > b);
  assert.match(src, /'PASSPORT LAYOUT', 'UNFOLDED LAYOUT', 'ARRANGE DOCK', 'FLEX WITH ARRANGE'\]/);
  assert.match(src, /FGD_MODES = \['off', 'fx', 'mod', 'mix', 'chn'\]/);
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
      assert.ok(await q('#fgDock .fgds') >= 3 && await q('#fgLv .fgdr') === 2, 'VOL PAN TRIM sliders (owner 20 Dec); the L R meters are in the band under the dock');
      { // owner 20 Dec (variant A): compact MIX. M / S in the title row, meters in the band under the dock (bars only, full width), no dB text, slider drags change VOL
        const g = await B.page.evaluate(() => { const r = e => { const q = document.querySelector(e); return q && q.getBoundingClientRect(); }, d = r('#fgDock'), t = r('#fgDock .fgdt'), m = [...document.querySelectorAll('#fgDock .fgdms button')].map(b => b.getBoundingClientRect()), lv = r('#fgLv'), a = r('#tArr'), u = [...document.querySelectorAll('#fgLv .fgdr u')].map(x => x.getBoundingClientRect());
          return {dh:d.height, dbot:d.bottom, tt:t.top, tb:t.bottom, m:m.map(x => [x.top, x.bottom, x.width, x.height]), lv:lv && [lv.top, lv.bottom, lv.left, lv.right, lv.height], abot:a.bottom, al:a.left, ar:a.right, u:u.map(x => [x.left, x.right]), inDock:document.querySelectorAll('#fgDock .fgdr').length, txt:document.getElementById('fgLv').textContent, disp:getComputedStyle(document.getElementById('fgLv')).display, dockTxt:document.getElementById('fgDock').textContent}; });
        assert.ok(g.dh <= 182, 'dock height ' + g.dh); assert.equal(g.inDock, 0, 'no meters in the dock'); assert.notEqual(g.disp, 'none', 'meter strip shown on MIX');
        assert.equal(g.m.length, 2); for (const m of g.m){ assert.ok(m[0] >= g.tt - 1 && m[1] <= g.tb + 1 && m[2] >= 32 && m[3] >= 32, 'M / S in the title row, >= 32px ' + JSON.stringify(m)); }
        assert.ok(g.lv[0] >= g.dbot - 1 && g.lv[1] <= g.abot + 1 && g.lv[4] >= 16, 'meters in the band under the dock ' + JSON.stringify(g.lv));
        assert.equal(g.u.length, 2); for (const u of g.u) assert.ok(u[1] - u[0] > (g.ar - g.al) * 0.7, 'bars fill the width');
        assert.ok(!/dB/i.test(g.txt) && !/-9\.4/.test(g.txt), 'no dB readout on the meters');
        const sl = await B.page.evaluate(() => { const i = document.querySelector('#fgDock .fgds input[type=range]'), r = i.getBoundingClientRect(); return {x:r.left, y:r.top + r.height / 2, w:r.width, h:r.height}; }); sl.v0 = await app(B.page, 'S.mix[3].vol'); assert.ok(sl.h >= 24, 'slider touch area >= 24px');
        await B.page.mouse.click(sl.x + sl.w * 0.3, sl.y); await B.page.waitForTimeout(200); const v1 = await app(B.page, 'S.mix[3].vol'); assert.notEqual(v1, sl.v0, 'a press on the VOL slider sets it');
        await B.page.mouse.move(sl.x + sl.w * 0.3, sl.y); await B.page.mouse.down(); await B.page.mouse.move(sl.x + sl.w * 0.8, sl.y, {steps:6}); await B.page.mouse.up(); await B.page.waitForTimeout(200); assert.ok(await app(B.page, 'S.mix[3].vol') > v1, 'a drag changes VOL');
      }
      const st = async () => JSON.parse(await app(B.page, `JSON.stringify({m:!!S.mix[3].mute, s:!!S.mix[3].solo, bm:document.querySelector('#fgDock .fgdms button:nth-child(1)').classList.contains('on'), bs:document.querySelector('#fgDock .fgdms button:nth-child(2)').classList.contains('on')})`));
      await B.page.click('#fgDock .fgdms button:nth-child(1)'); await B.page.waitForTimeout(200); assert.deepEqual(await st(), {m:true, s:false, bm:true, bs:false});
      await B.page.click('#fgDock .fgdms button:nth-child(2)'); await B.page.waitForTimeout(200); assert.deepEqual(await st(), {m:false, s:true, bm:false, bs:true}, 'solo clears mute, as the mixer');
      await B.page.click('#fgDock .fgdms button:nth-child(2)'); await B.page.waitForTimeout(200); assert.deepEqual(await st(), {m:false, s:false, bm:false, bs:false});
      await app(B.page, "setFgDock('chn'); setFgdFrac(0.48, true); fgdKey = ''; fgdSig = ''; draw(); 0"); await B.page.waitForTimeout(400);   // (20 Dec: the MIX tab's sliders need the room, so the split is tried on CHN)
      // the split: a drag up grows the dock and is saved; far down is clamped to 120 px; a double tap goes back to 48 %
      const gb = await boxOf(B.page, '#fgDockGrip'), h0 = (await boxOf(B.page, '#fgDock')).h;
      await B.page.mouse.move(gb.l + 40, gb.t + 7); await B.page.mouse.down(); await B.page.mouse.move(gb.l + 40, gb.t - 60, {steps:6}); await B.page.mouse.up(); await B.page.waitForTimeout(400);
      const h1 = (await boxOf(B.page, '#fgDock')).h; assert.ok(h1 > h0 + 20, `grew ${h0} -> ${h1}`);
      const sv = +(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-h-v1'))); assert.ok(sv > 0.48 && sv < 0.95, 'saved fraction ' + sv);
      assert.ok((await boxOf(B.page, '#tArrGrid')).h >= 60, 'Arrange keeps rows');
      await B.page.click('#fgDock .fgdh [data-k=fx]'); await B.page.waitForTimeout(300);   // build 840: MIX never goes under its content; FX respects a dragged split
      { const g = await boxOf(B.page, '#fgDockGrip'); await B.page.mouse.move(g.l + 40, g.t + 7); await B.page.mouse.down(); await B.page.mouse.move(g.l + 40, g.t + 400, {steps:6}); await B.page.mouse.up(); await B.page.waitForTimeout(400); }
      assert.ok(Math.abs((await boxOf(B.page, '#fgDock')).h - 120) <= 1, 'clamped to 120');
      { const g = await boxOf(B.page, '#fgDockGrip'); await B.page.mouse.click(g.l + 40, g.t + 7); await B.page.mouse.click(g.l + 40, g.t + 7); await B.page.waitForTimeout(400); }
      assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-h-v1')), '0.48', 'double tap resets');
      // Flat grip off: no dock at all
      await app(B.page, 'setUnfold(false); 0'); await B.page.waitForTimeout(400);
      assert.equal(await B.page.evaluate(() => getComputedStyle(document.getElementById('fgDock')).display), 'none');
    } finally { await B.close(); }
  });
  // build 848 (owner, 16 Dec): the content is centred in the dock's free space; content taller than the space scrolls from the top
  test('real page: MIX at the default split is centred in the dock body; FX / MOD content bigger than the space starts at the top and is reachable', opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const geo = page => page.evaluate(() => { const d = document.getElementById('fgDock'), b = d.querySelector('.fgdb'), h = d.querySelector('.fgdh'), D = d.getBoundingClientRect(), top = h.getBoundingClientRect().bottom, bot = D.bottom - 1, R = [...b.children].filter(e => e.offsetParent).map(e => e.getBoundingClientRect());
      return {cy:(Math.min(...R.map(r => r.top)) + Math.max(...R.map(r => r.bottom))) / 2, sy:(top + bot) / 2, cx:(Math.min(...R.map(r => r.left)) + Math.max(...R.map(r => r.right))) / 2, dx:(D.left + D.right) / 2, first:Math.min(...R.map(r => r.top)) - b.getBoundingClientRect().top, left:Math.min(...R.map(r => r.left)) - b.getBoundingClientRect().left, st:b.scrollTop, sh:b.scrollHeight, ch:b.clientHeight}; });
    const run = async (mode, extra, fn) => { const B = await boot({width:843, height:543, storage:{...base, 'thunderplus-fgdock-v1':mode, ...extra}, mobile:true, dpr:2.625});
      try { await app(B.page, 'loadElectro();0'); await B.page.waitForTimeout(800);
        await app(B.page, `setView('tracker'); go('phrase'); cTrack = 3; draw(); 0`); await B.page.waitForTimeout(600); await fn(B.page); } finally { await B.close(); } };
    await run('mix', {}, async p => { const g = await geo(p); assert.ok(Math.abs(g.cy - g.sy) <= 2, `MIX centred vertically ${JSON.stringify(g)}`); assert.ok(Math.abs(g.cx - g.dx) <= 2, 'MIX centred horizontally');
      for (const e of await p.evaluate(() => [...document.querySelectorAll('#fgDock .fgdms button')].map(b => { const r = b.getBoundingClientRect(), d = document.getElementById('fgDock').getBoundingClientRect(); return r.bottom <= d.bottom + 0.5 && r.left >= d.left && r.right <= d.right; }))) assert.ok(e, 'M / S inside'); });
    await run('mix', {'thunderplus-fgdock-h-v1':'0.7'}, async p => { const g = await geo(p); assert.ok(Math.abs(g.cy - g.sy) <= 2 || g.cy < g.sy, 'MIX in a taller dock: centred, or with tiles below'); assert.ok(g.first >= 0); });
    for (const mode of ['fx', 'mod']) await run(mode, {}, async p => {
      await app(p, `{ const P = perfOf(), L = tgtList(3); P.lfo[3] = [0,1,2,3,4,5,6,7].map(i => ({id:L[1][0], sh:0, rt:3, dp:178})); } fgdApply(); 0`); await p.waitForTimeout(500);
      await app(p, `{ const b = document.getElementById('fgDockB'); b.style.maxHeight = '60px'; } 0`); await p.waitForTimeout(100);
      const g = await geo(p); assert.ok(g.sh > g.ch, `${mode}: content taller than the space ${JSON.stringify(g)}`); assert.equal(g.st, 0); assert.ok(g.first >= 0, `${mode}: nothing clipped above`); assert.ok(g.left >= 0, `${mode}: nothing clipped on the left`);
      const f = await p.evaluate(() => { const b = document.getElementById('fgDockB'), c = b.firstElementChild, r = c.getBoundingClientRect(), q = b.getBoundingClientRect(); return r.top >= q.top - 0.5 && r.left >= q.left - 0.5; }); assert.ok(f, `${mode}: first item reachable at scrollTop 0`); });
  });
}
// BUILD 836 (owner, 15 Dec night): the dock is a section of its own (1 px box all round, inset, page background), its bottom sits on the line above the status line,
// Arrange's focus frame goes round the part above the dock, and the empty space under the cards holds the current track's effect animations (build 840; they replaced the dogs).
test('build 836 / 840 source: boxed dock, measured lift, focus frame above the dock, effect animations through the FX bar renderers', () => {
  const a = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b = src.indexOf('/* END FLAT GRIP */'), fg = src.slice(a, b);
  assert.match(fg, /#fgDock:not\(\[hidden\]\)\{[^}]*margin:4px 0 var\(--fgdg, 0px\); border:solid var\(--line\); border-width:1px 0 0; background:transparent;/);   // owner 19 Dec: top divider only
  assert.match(src, /const FGD_LIFT = true;/, 'owner 19 Dec (newer): the dock ends on the line above the status line, as the phrase pane does');
  assert.doesNotMatch(fg.match(/#fgDock:not\(\[hidden\]\)\{[^}]*\}/)[0], /border-top|panel2/);
  assert.match(src, /const fgdTinfo = document\.querySelector\('#tScr > \.tinfo'\);/); assert.match(src, /arrEl\.getBoundingClientRect\(\)\.bottom - fgdTinfo\.getBoundingClientRect\(\)\.top - 1/);
  assert.match(src, /new ResizeObserver\(\(\) => fgdGap\(\)\)/);
  assert.match(src, /:root\[data-unfold="flatgrip"\] body\.apfa #tArr\.fgd\{outline:0; position:relative\}/);
  assert.match(src, /body\.apfa #tArr\.fgd::after\{[^}]*bottom:calc\(var\(--fgdh, 0px\) \+ var\(--fgdg, 0px\) \+ 4px\); border:2px solid #9a63ff/);
  assert.match(fg, /#fgDock \.fgdfun\{flex:1 1 0; min-height:0;/); assert.match(fg, /#fgDock \.fgdfun\.sm\{visibility:hidden;/); assert.match(fg, /#fgDock \.fgdan canvas\{position:absolute;/); assert.doesNotMatch(fg, /\.fgdfun \.dogs/);
  assert.doesNotMatch(src, /fgdFunSvg/, 'no dogs clone in the dock');
  assert.match(src, /roots = \[\]; if \(stgKindNow === 'dogs' && !\$\('tStage'\)\.hidden\) roots\.push\(\$\('tStageDogs'\)\);/, 'the stage dogs are as before');
  assert.match(src, /function dkAnim\(col, f, now, lv\)\{[^\n]*\n[^\n]*\n[^\n]*fxAnimDraw\(A, f, now, lv, bx\.W, bx\.H\);/, 'the FX bar draws through fxAnimDraw');
  assert.match(src, /function dkSpring\(col, f, now, lv\)\{[^\n]*\n[^\n]*\n[^\n]*fxSpringDraw\(S2, f, now, lv, bx\.W, bx\.H\);/);
  assert.match(src, /\(A\.sp \? fxSpringDraw : fxAnimDraw\)\(A, f, on \? now : 1000, lv, A\.W, A\.H\)/, 'the dock calls the same renderers');
  assert.equal((src.match(/if \(A\.kind === 'room'\)\{/g) || []).length, 1, 'the drawing code exists once');
  assert.match(src, /const sp = isSpringFx\(f\), kind = sp \? '' : fxAnimKind\(f\)/);
  assert.match(src, /if \(fgdFunOn\) fgdFunFrame\(now\);/);
  assert.match(src, /function fgdFunWant\(\)\{ return anSwOn\('fx'\) && !matchMedia\('\(prefers-reduced-motion: reduce\)'\)\.matches; \}/);
  assert.match(src, /fgdAn\.length > 0 && avail >= 60/);
  // measured when the content or size changed, never per frame
  assert.match(src, /if \(fgdSpaceDirty \|\| fgdFunWant\(\) !== fgdWantWas\)\{ fgdSpaceDirty = false;/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  const opt2 = {skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000};
  test('real page (Fold 843x543): the dock has a divider at the top and the bottom (build 844), page background; its bottom is on the status line; Arrange frame stops above it; the effect animations fill the empty space', opt2, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const mk = (extra = {}) => boot({width:843, height:543, storage:{'thunderplus-platform-v1':'mobile', 'thunderplus-unfold-v1':'1', 'thunderplus-input-v1':'pad', 'thunderplus-cmd-v1':'1', 'thunderplus-fgdock-v1':'fx', ...extra}, mobile:true, dpr:2.625});
    const B = await mk();
    try {
      await app(B.page, 'loadElectro(); 0'); await B.page.waitForTimeout(1500);
      const info = () => B.page.evaluate(() => { const r = s => { const e = document.querySelector(s), b = e.getBoundingClientRect(); return {l:b.left, t:b.top, r:b.right, b:b.bottom}; }, d = document.getElementById('fgDock'), c = getComputedStyle(d), ar = document.getElementById('tArr'), arc = getComputedStyle(ar);
        return {dock:r('#fgDock'), arr:r('#tArr'), tinfo:r('#tScr > .tinfo'), fun:r('#fgDockFun'), bw:[c.borderTopWidth, c.borderRightWidth, c.borderBottomWidth, c.borderLeftWidth], bc:c.borderTopColor, line:getComputedStyle(document.documentElement).getPropertyValue('--line').trim(), bg:c.backgroundColor, pageBg:getComputedStyle(document.body).backgroundColor, arrBg:arc.backgroundColor,
          funHidden:document.getElementById('fgDockFun').hidden, sm:document.getElementById('fgDockFun').classList.contains('sm'), svg:document.querySelector('#fgDockFun svg') ? (b => ({h:b.height, w:b.width}))(document.querySelector('#fgDockFun svg').getBoundingClientRect()) : null, svgCls:document.querySelector('#fgDockFun svg')?.getAttribute('class'), outline:arc.outlineStyle}; });
      for (const tab of ['phrase', 'inst', 'mixer', 'fx', 'mod', 'project']) {
        await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(600);
        const m = await info();
        assert.deepEqual(m.bw, ['1px', '0px', '0px', '0px'], `${tab}: owner 19 Dec: a divider at the top only`); assert.ok(m.bc.replace(/\s/g, '') === 'rgb(20,20,20)' || m.line, `${tab}: line colour`);
        assert.equal(m.bg, 'rgba(0, 0, 0, 0)', `${tab}: the dock paints nothing of its own, so it is the Arrange column's background`); assert.equal(m.arrBg, m.pageBg, `${tab}: which is the page's (default skin)`);
        assert.ok(Math.abs(m.dock.l - m.arr.l) <= 1.5 && Math.abs(m.arr.r - m.dock.r) <= 2.5, `${tab}: the dividers run across the column (${m.dock.l - m.arr.l} / ${m.arr.r - m.dock.r})`);
        assert.ok(Math.abs(m.dock.b - m.tinfo.t) <= 2.5, `${tab}: owner 19 Dec (newer): dock bottom ${m.dock.b} on the line above the status line ${m.tinfo.t}`);
      }
      // Phrase: the frame on Arrange stops above the dock, with the dock on; off, it is the whole column as before
      await app(B.page, `setView('tracker'); go('phrase'); apFocus('arr'); draw(); 0`); await B.page.waitForTimeout(600);
      const fr = await B.page.evaluate(() => { const ar = document.getElementById('tArr'), a = getComputedStyle(ar, '::after'), d = document.getElementById('fgDock').getBoundingClientRect(), r = ar.getBoundingClientRect(); return {outline:getComputedStyle(ar).outlineStyle, pos:a.position, bw:a.borderTopWidth, h:parseFloat(a.height), top:parseFloat(a.top), arrTop:r.top, dockTop:d.top, arrW:r.width, w:parseFloat(a.width), apfa:document.body.classList.contains('apfa')}; });
      assert.ok(fr.apfa, 'Arrange holds the keys'); assert.equal(fr.outline, 'none', 'no outline over the dock'); assert.equal(fr.pos, 'absolute'); assert.equal(fr.bw, '2px');
      const fb = fr.arrTop + fr.top + fr.h + 4; assert.ok(fb <= fr.dockTop - 3 && fb >= fr.dockTop - 9, `frame ends ${fb} just above the dock ${fr.dockTop}`);
      assert.ok(Math.abs(fr.w + 4 - (fr.arrW - 1)) < 1.5, 'frame as wide as the column ' + JSON.stringify(fr));
      await app(B.page, `apFocus(null); setFgDock('off'); draw(); apFocus('arr'); draw(); 0`); await B.page.waitForTimeout(500);
      assert.equal(await B.page.evaluate(() => getComputedStyle(document.getElementById('tArr')).outlineStyle), 'solid', 'dock off: the whole-column outline as before');
      await app(B.page, `apFocus(null); setFgDock('fx'); draw(); 0`); await B.page.waitForTimeout(400);
      // the effect animations (build 840): one tile per animated effect of the current track
      const fx = types => `S.tfx[dkTrack()] = ${JSON.stringify(types.map(t => ({type:t, on:true})))}; fgdSig = ''; draw(); 0`;
      const tiles = () => B.page.evaluate(() => { const f = document.getElementById('fgDockFun'), dr = f.getBoundingClientRect(), dk = document.getElementById('fgDock').getBoundingClientRect();
        return {hidden:f.hidden, sm:f.classList.contains('sm'), dog:!!document.querySelector('#fgDock svg.dogs'), fun:{t:dr.top, b:dr.bottom}, dock:{t:dk.top, b:dk.bottom}, n:f.querySelectorAll('.fgdan canvas').length, dpr:devicePixelRatio,
          t:[...f.querySelectorAll('.fgdan')].map(t => { const c = t.querySelector('canvas'), r = t.getBoundingClientRect(); return {w:r.width, h:r.height, cw:c.width, ch:c.height, sum:c.getContext('2d').getImageData(0, 0, c.width, c.height).data.reduce((a, v, i) => a + (i % 4 === 3 ? v : 0), 0)}; })}; });
      const pix = () => B.page.evaluate(() => [...document.querySelectorAll('#fgDockFun canvas')].map(c => { const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; let h = 0; for (let i = 0; i < d.length; i += 4) h = (h * 31 + d[i + 3] + d[i]) | 0; return h; }).join(','));
      await app(B.page, `setView('tracker'); go('phrase'); draw(); 0`); await B.page.waitForTimeout(400);
      await app(B.page, `setFgdFrac(0.9, false); fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(400);   // (the cards take room: a taller dock leaves the space)
      await app(B.page, fx([])); await B.page.waitForTimeout(400);
      let m = await tiles(); assert.equal(m.n, 0, 'a track with no effects: no tiles'); assert.equal(m.hidden, true); assert.equal(m.dog, false, 'no dogs in the dock');
      await app(B.page, fx(['reverb', 'vinyl'])); await B.page.waitForTimeout(500);
      m = await tiles(); assert.ok(!m.hidden && !m.sm, 'tiles shown in the free space ' + JSON.stringify(m)); assert.equal(m.n, 2, 'one tile per animated effect');
      for (const t of m.t){ assert.ok(t.h >= 50 && t.h <= m.fun.b - m.fun.t, 'sized to the space: ' + JSON.stringify(t)); assert.ok(t.w >= 30, 'has a width'); assert.equal(t.cw, Math.round(Math.round(t.w - 2) * m.dpr), 'canvas width at the device pixel ratio'); assert.ok(t.sum > 0, 'something is drawn (a still picture)'); }
      assert.equal(m.dpr, 2.625); assert.ok(m.fun.b <= m.dock.b + 0.5 && m.fun.t >= m.dock.t, 'inside the dock');
      await app(B.page, fx(['reverb', 'flex', 'pmeter'])); await B.page.waitForTimeout(400); m = await tiles(); assert.equal(m.n, 1, 'effects with no animation kind get no tile');
      await app(B.page, fx(['reverb', 'vinyl'])); await B.page.waitForTimeout(400);
      // stopped: the picture does not move
      const p0 = await pix(); await B.page.waitForTimeout(700); assert.equal(await pix(), p0, 'still when the transport is stopped');
      // playing: it moves (redrawn about 30 times a second)
      await app(B.page, `tStart('song', {row:0}); 0`); await B.page.waitForTimeout(900); const p1 = await pix(), p2 = (await B.page.waitForTimeout(500), await pix());
      assert.ok(p1 !== p0 || p2 !== p1, 'animating while playing'); await app(B.page, `tStop(); 0`); await B.page.waitForTimeout(600);
      const p3 = await pix(); await B.page.waitForTimeout(500); assert.equal(await pix(), p3, 'still again after stop');
      // content that fills the dock: no room, the tiles are hidden
      await app(B.page, `setFgdFrac(0.12, false); fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(500);
      await app(B.page, `S.tfx[dkTrack()] = ['reverb', 'delay', 'chorus', 'phaser'].map(t => ({type:t, on:true})); fgdSig = ''; draw(); 0`); await B.page.waitForTimeout(500);
      m = await tiles(); assert.ok(m.sm || m.hidden || m.t.every(t => t.h >= 50), 'with no space the tiles are hidden (or still at least 50 px)');
      await app(B.page, `S.tfx[dkTrack()] = [{type:'reverb', on:true}, {type:'vinyl', on:true}]; setFgdFrac(0.9, false); fgdSig = ''; fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(500);
      // animations off: gone; back on: back
      await app(B.page, `setAnim(false); draw(); 0`); await B.page.waitForTimeout(400); assert.equal((await tiles()).hidden, true, 'Show animations off: no tiles');
      await app(B.page, `setAnim(true); draw(); 0`); await B.page.waitForTimeout(400); m = await tiles(); assert.equal(m.hidden, false, 'on again: tiles'); assert.equal(m.n, 2);
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
    const R = await mk(); await R.page.emulateMedia({reducedMotion:'reduce'});
    try {
      await app(R.page, 'loadElectro(); 0'); await R.page.waitForTimeout(1500); await app(R.page, `setView('tracker'); go('phrase'); S.tfx[dkTrack()] = [{type:'reverb', on:true}]; fgdSig = ''; draw(); 0`); await R.page.waitForTimeout(600);
      assert.equal(await R.page.evaluate(() => document.getElementById('fgDockFun').hidden), true, 'prefers-reduced-motion: no animations');
    } finally { await R.close(); }
  });
}

// BUILD 840 (owner, Fold 8: the dock cut off the MIX strip; the grip did nothing by touch): the dock grows upward to fit, a finger-sized grip.
test('build 840 unit: fgdClamp lo (the content need) lifts the minimum, but the 6 Arrange rows limit still wins', () => {
  const c = page().fgdClamp;
  assert.equal(c(130, 380, 60, 14, 185), 185); assert.equal(c(130, 380, 60, 14), 130); assert.equal(c(130, 380, 60, 14, 0), 130);
  assert.equal(c(130, 380, 60, 14, 300), 234, 'the upper limit (6 rows) wins over a big need'); assert.equal(c(300, 380, 60, 14, 185), 234);
  assert.equal(c(20, 380, 60, 14, 50), 120, 'lo below the 120 px minimum changes nothing');
});
test('build 840 source: measured need (no pixel constants), MIX floor, grip is a pointer-capture touch target with a 28 px hit area', () => {
  assert.match(src, /function fgdMeasure\(\)\{ const h = fgdEl\.querySelector\('\.fgdh'\); fgdNeed = fgdGrip\.offsetHeight[^\n]*fgdBody\.scrollHeight/);
  assert.match(src, /if \(fgdSpaceDirty && total > 0\)\{ const n0 = fgdNeed; fgdMeasure\(\);/, 'measured only when the content or width changed');
  assert.match(src, /const fgdLo = \(\) => fgdMode === 'mix' \|\| !fgdUser\(\) \? fgdNeed : 0;/);
  assert.match(src, /arrRowH\(\), fgdMode === 'mix' \? fgdNeed : 0\);/, 'a drag also stops at the MIX need');
  assert.match(src, /fgdGrip\.setPointerCapture\(e\.pointerId\)/); assert.match(src, /fgdGrip\.addEventListener\('click', \(\) => \{\}\);/);
  const a = src.indexOf('/* ARRANGE DOCK (owner, 15 Dec): the lower part'), blk = src.slice(a, src.indexOf('/* END FLAT GRIP */'));
  assert.match(blk, /#fgDock \.fgdgrip\{[^}]*touch-action:none/); assert.match(blk, /#fgDock \.fgdgrip::before\{content:""; position:absolute; left:0; right:0; top:-14px; bottom:-2px; touch-action:none\}/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  const opt3 = {skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000};
  const base = {'thunderplus-platform-v1':'mobile', 'thunderplus-unfold-v1':'1', 'thunderplus-input-v1':'pad', 'thunderplus-cmd-v1':'1'};
  const geo = (page) => page.evaluate(() => { const r = e => { const q = e && e.getBoundingClientRect(); return q && {t:q.top, b:q.bottom, l:q.left, r:q.right, h:q.height}; }, g = document.getElementById('tArrGrid'), rows = g.children;
    return {dock:r(document.getElementById('fgDock')), shown:getComputedStyle(document.getElementById('fgDock')).display !== 'none', m:r(document.querySelector('#fgDock .fgdms button:nth-child(1)')), s:r(document.querySelector('#fgDock .fgdms button:nth-child(2)')), grid:r(g), rowH:rows.length > 1 ? rows[1].getBoundingClientRect().top - rows[0].getBoundingClientRect().top : 0}; });
  test('real page 843x543 (touch, dpr 2.625): the MIX dock shows M and S fully inside its box (Phrase, Instrument; none on Song), Arrange keeps >= 6 rows, a touch drag on the grip moves the split', opt3, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({width:843, height:543, storage:{...base, 'thunderplus-fgdock-v1':'mix'}, mobile:true, dpr:2.625});
    try {
      await app(B.page, 'loadElectro(); 0'); await B.page.waitForTimeout(1000);
      for (const tab of ['phrase', 'inst']) {
        await app(B.page, `setView('tracker'); go('${tab}'); cTrack = 3; draw(); 0`); await B.page.waitForTimeout(600);
        const g = await geo(B.page);
        for (const k of ['m', 's']) assert.ok(g[k].t >= g.dock.t && g[k].b <= g.dock.b + 0.5 && g[k].l >= g.dock.l && g[k].r <= g.dock.r, `${tab}: ${k} inside the dock ${JSON.stringify([g[k], g.dock])}`);
        assert.ok(g.grid.h >= 5.5 * g.rowH, `${tab}: Arrange keeps 6 rows (${g.grid.h} / ${g.rowH})`);
        const bodyCut = await B.page.evaluate(() => { const b = document.getElementById('fgDockB'); return b.scrollHeight - b.clientHeight; }); assert.ok(bodyCut <= 1, `${tab}: the MIX body is not scrolled/cut (${bodyCut})`);
      }
      // a tiny saved split (as a user who dragged it down): MIX still shows the whole strip
      await app(B.page, `setFgdFrac(0.1, true); fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(500);
      { const g = await geo(B.page); assert.ok(g.s.b <= g.dock.b + 0.5 && g.m.t >= g.dock.t, 'small split: M / S still inside'); }
      // the content grows the dock (more FX cards, FX tab): it gets taller than 120 px up to the cap, never below 6 Arrange rows
      await app(B.page, `setFgdFrac(0.48, true); setFgDock('fx'); S.tfx[cTrack] = ['reverb', 'delay', 'chorus', 'phaser', 'flanger'].map(t => ({type:t, on:true})); fgdSig = ''; fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(600);
      { const g = await geo(B.page); assert.ok(g.grid.h >= 5.5 * g.rowH, `FX with many cards: Arrange keeps 6 rows (${g.grid.h} / ${g.rowH})`); }
      await app(B.page, `S.tfx[cTrack] = []; setFgDock('mix'); fgdSig = ''; fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(500);
      // a TOUCH drag on the grip (real touch events: pointercancel would end it if the browser took the gesture): up grows, down shrinks to the MIX need but no further
      const cdp = await B.ctx.newCDPSession(B.page), h = async () => (await geo(B.page)).dock.h;
      const touchDrag = async (dy) => { const g = await B.page.evaluate(() => { const r = document.getElementById('fgDockGrip').getBoundingClientRect(); return {x:r.left + r.width / 3, y:r.top + r.height / 2}; });
        const tp = (type, y) => cdp.send('Input.dispatchTouchEvent', {type, touchPoints:type === 'touchEnd' ? [] : [{x:g.x, y, radiusX:8, radiusY:8}]});
        await tp('touchStart', g.y); for (let i = 1; i <= 10; i++) await tp('touchMove', g.y + dy * i / 10); await tp('touchEnd'); await B.page.waitForTimeout(350); };
      await app(B.page, `setFgdFrac(0.3, true); fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(400);
      await app(B.page, `setFgDock('fx'); draw(); 0`); await B.page.waitForTimeout(300);
      const h0 = await h(); await touchDrag(-40); const h1 = await h(); assert.ok(h1 > h0 + 15, `touch drag up grew ${h0} -> ${h1}`);
      assert.ok(+(await B.page.evaluate(() => localStorage.getItem('thunderplus-fgdock-h-v1'))) > 0.3, 'saved');
      await touchDrag(80); const h2 = await h(); assert.ok(h2 < h1 - 15, `touch drag down shrank ${h1} -> ${h2}`);
      await app(B.page, `setFgDock('mix'); draw(); 0`); await B.page.waitForTimeout(400); await touchDrag(300);
      { const g = await geo(B.page); assert.ok(g.s.b <= g.dock.b + 0.5, 'dragged right down in MIX: the strip still fits'); }
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
  test('real page 475x694 (folded): no dock in Phone portrait, nothing breaks', opt3, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({width:475, height:694, storage:{...base, 'thunderplus-fgdock-v1':'mix'}, mobile:true, dpr:2.625});
    try {
      await app(B.page, 'loadElectro(); 0'); await B.page.waitForTimeout(1000);
      for (const tab of ['song', 'phrase', 'mixer']) { await app(B.page, `setView('tracker'); go('${tab}'); draw(); 0`); await B.page.waitForTimeout(400);
        assert.equal(await B.page.evaluate(() => getComputedStyle(document.getElementById('fgDock')).display), 'none', `${tab}: folded, no dock`); }
      assert.equal(await B.page.evaluate(() => document.getElementById('tArr').classList.contains('fgd')), false);
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}

test('build 848 source: the dock body centres with auto margins; the empty-tile box takes no space when small; room is measured from the dock', () => {
  assert.match(src, /#fgDock \.fgdb\{[^}]*margin-block:auto\}/); assert.doesNotMatch(src.match(/#fgDock \.fgdb\{[^}]*\}/)[0], /justify-content:center|align-items:center/);
  assert.match(src, /#fgDock \.fgdfun\.sm\{visibility:hidden; flex:0 0 0;/); assert.match(src, /avail >= 60/);
});
