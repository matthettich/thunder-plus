// FLAT GRIP POLISH 4 (owner, 20 Dec): padded instrument list with whole rows only, MUTE PAT / UNIQ on the steps row, GEN = SHIFT's size, dock FX tab: ✕ per effect, full-width slots.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');
const a0 = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b0 = src.indexOf('/* END FLAT GRIP */', a0), fg = src.slice(a0, b0);
const FG = ':root[data-unfold="flatgrip"] body.mob.inpad ';
test('source: list padding, whole rows, Song rows, GEN, dock ✕', () => {
  assert.match(fg, /#tInlPad:not\(\[hidden\]\)\{[^}]*padding:0 8px; margin:0 0 calc\(6px \+ var\(--fglx, 0px\)\)/);
  assert.ok(fg.includes(FG + '#fgMeters{margin-top:8px; margin-bottom:calc(6px + var(--fglx, 0px))}'));
  assert.match(src, /function fgListFit\(\)/);
  assert.ok(fg.includes(FG + '#tCmd.song button[data-c=mpat]{grid-column:2; grid-row:39 / 57}'));
  assert.ok(fg.includes(FG + '#tCmd.song button[data-c=uniq]{grid-column:6; grid-row:39 / 57}'));
  assert.ok(fg.includes(FG + '#tPad .k[data-b=gen]{grid-column:5; grid-row:127 / 154}'));
  assert.match(fg, /#fgDock \.fgdx\{flex:none; position:relative; width:32px; height:32px;/);
  assert.match(src, /fxDelSlot\(t, k\); \}\); x\.addEventListener/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  const opt = {skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 300000};
  const base = {'thunderplus-platform-v1':'mobile', 'thunderplus-unfold-v1':'1', 'thunderplus-input-v1':'pad', 'thunderplus-cmd-v1':'1'};
  const box = (page, sel) => page.evaluate(s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const r = e.getBoundingClientRect(); return {l:r.left, t:r.top, r:r.right, b:r.bottom, w:r.width, h:r.height}; }, sel);
  for (const [w, h] of [[843, 543], [960, 720]]) test(`real page ${w}x${h}: padded whole-row list, Song rows, GEN size, dock ✕ and width`, opt, async () => {
    process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
    const B = await boot({width:w, height:h, storage:base, mobile:true, dpr:2.625});
    try {
      await app(B.page, 'loadElectro(); pvSetMode(false); 0'); await B.page.waitForTimeout(1200);
      await app(B.page, `setView('tracker'); go('phrase'); draw(); 0`); await B.page.waitForTimeout(800);
      // 1: padding round the list, whole rows only, bottom level with the meters
      const L = await B.page.evaluate(() => { const p = document.getElementById('tInlPad'), pr = p.getBoundingClientRect(), cs = getComputedStyle(p), top = document.querySelector('.top').getBoundingClientRect(), bs = [...p.children].filter(b => b.offsetParent).map(b => b.getBoundingClientRect());
        const innerB = pr.bottom - parseFloat(cs.borderBottomWidth) - parseFloat(cs.paddingBottom);
        return {pt: parseFloat(cs.borderTopWidth) + parseFloat(cs.paddingTop), pl: parseFloat(cs.paddingLeft), pr: parseFloat(cs.paddingRight), pb: parseFloat(cs.borderBottomWidth) - 1 + parseFloat(cs.paddingBottom), first: bs[0].top - top.bottom, gap: bs[0].top - pr.top, partial: bs.filter(b => b.top < innerB - 0.5 && b.bottom > innerB + 0.5).length, scroll: p.scrollHeight > p.clientHeight + 1, lastB: Math.max(...bs.filter(b => b.bottom <= innerB + 0.5).map(b => b.bottom)), innerB}; });
      assert.ok(L.pt >= 8 && L.pl >= 8 && L.pr >= 8 && L.pb >= 8, 'even padding ' + JSON.stringify(L));
      assert.ok(L.first >= 8, 'the first instrument sits clear of the header line: ' + L.first);
      if (L.scroll) assert.equal(L.partial, 0, 'no partly visible row at the bottom');
      const li = await box(B.page, '#tInlPad'), me = await box(B.page, '#fgMeters'); assert.ok(Math.abs(li.b - me.b) <= 8, `list bottom ${li.b} vs meters ${me.b}`);
      // 2: GEN is SHIFT's size and row
      const g = await box(B.page, '#tPad .k[data-b=gen]'), sh = await box(B.page, '#tPad .k[data-b=shift]');
      assert.ok(Math.abs(g.h - sh.h) < 1 && Math.abs(g.t - sh.t) < 1 && Math.abs(g.b - sh.b) < 1 && Math.abs(g.w - sh.w) < 1, 'GEN = SHIFT');
      // 3: Song: MUTE PAT / UNIQ on the steps row
      await app(B.page, `go('song'); draw(); 0`); await B.page.waitForTimeout(600);
      const mp = await box(B.page, '#tCmd button[data-c=mpat]'), mi = await box(B.page, '#tCmd button[data-c="b:-1"]'), un = await box(B.page, '#tCmd button[data-c=uniq]'), pl = await box(B.page, '#tCmd button[data-c="b:1"]');
      assert.ok(Math.abs(mp.t - mi.t) < 1 && Math.abs(un.t - pl.t) < 1 && mp.r < mi.l && pl.r < un.l, 'M.PAT beside -, UNIQ beside +, same row');
      // 4: dock FX tab: ✕ removes, slots span the dock
      await app(B.page, `go('phrase'); setFgDock('fx'); const t = dkTrack(); S.tfx[t] = ['reverb', 'delay', 'chorus'].map(x => ({type:x, on:true})); fgdSig = ''; fgdKey = ''; draw(); 0`); await B.page.waitForTimeout(800);
      const W = await B.page.evaluate(() => { const b = document.querySelector('#fgDock .fgdb'), cs = getComputedStyle(b), c = [...document.querySelectorAll('#fgDock .fgdc')].map(e => e.getBoundingClientRect().width), x = [...document.querySelectorAll('#fgDock .fgdx')].map(e => { const r = e.getBoundingClientRect(); return [r.width, r.height]; });
        return {inner: b.clientWidth - parseFloat(cs.paddingLeft) - parseFloat(cs.paddingRight), c, x}; });
      assert.equal(W.c.length, 3); for (const c of W.c) assert.ok(Math.abs(c - W.inner) <= 1.5, `slot ${c} = dock ${W.inner}`);
      for (const [xw, xh] of W.x) assert.ok(xw >= 32 && xh >= 32, '✕ touch target');
      assert.equal(W.x.length, 3);
      const x2 = await B.page.$$('#fgDock .fgdx'); await x2[1].click(); await B.page.waitForTimeout(500);
      assert.deepEqual(await app(B.page, 'S.tfx[dkTrack()].map(f => f && f.type)'), ['reverb', null, 'chorus'], 'the 2nd effect is gone');
      assert.equal(await B.page.evaluate(() => document.querySelectorAll('#fgDock .fgdc').length), 2);
      await app(B.page, `go('fx'); draw(); 0`); await B.page.waitForTimeout(500);
      assert.ok(await app(B.page, `!S.tfx[dkTrack()][1]`), 'the FX screen shows slot 2 empty');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
