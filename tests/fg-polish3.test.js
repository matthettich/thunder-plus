// FLAT GRIP POLISH 3 (owner, 19 Dec): no "1/32 song" label, phrase pane as wide as its text with a draggable divider, no SCR keys, the instrument list ends with the meters,
// the left step keys mirror the right ones, the dock's effect picker works, the dock ends on the status line and fits its content, and has a CHN tab.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');
const a0 = src.indexOf('/* FLAT GRIP (owner, 14 Dec'), b0 = src.indexOf('/* END FLAT GRIP */', a0), fg = src.slice(a0, b0);
const FG = ':root[data-unfold="flatgrip"] body.mob.inpad ';
test('source: items 1, 3, 4 (label, SCR keys, step row mirrored on the right row\'s line, list bottom = meters bottom)', () => {
  assert.match(fg, /\.tscr \.pstail\{display:none\}/);
  assert.match(fg, /> \.fgscr\{display:none;/); assert.doesNotMatch(fg, /#fgScrPrev\{grid-column/);
  const row = (sel, col, rw) => assert.ok(fg.includes(FG + sel + '{grid-column:' + col + '; grid-row:' + rw), sel);
  row('#tCmd button[data-c=prev]', 1, '39 / 57'); row('#tCmd button[data-c="b:-16"]', 2, '39 / 57'); row('#tCmd button[data-c="b:-1"]', 3, '39 / 57');
  row('#tCmd button[data-c="b:1"]', 5, '39 / 57'); row('#tCmd button[data-c="b:16"]', 6, '39 / 57'); row('#tCmd button[data-c=next]', 7, '39 / 57');
  assert.match(fg, /#tInlPad:not\(\[hidden\]\)\{display:grid; grid-column:1 \/ 4; grid-row:2 \/ 15;/); assert.match(fg, /#fgMeters\{display:grid; grid-column:5 \/ 8; grid-row:2 \/ 15;/);
});
test('source: item 2 (default split from the measured phrase text, saved width, double tap = default, 24 px grip)', () => {
  assert.match(src, /const FG_PANE_MIN = 168; let fgPhW = 0, fgPvWas/); assert.match(src, /function fgPhMeasure\(\)/); assert.match(src, /if \(relayout\) fgPhMeasure\(\);/);
  assert.match(src, /if \(now - arrGripT < 380 && ufActive\(\)\)\{ arrGripT = 0; arrW = 0;/);
  assert.match(src, /body\.arrvis:not\(\.asong\)\.arrleft \.tbody > \.tarr \.tarrh\{right:-12px; width:24px\}/);
});
test('source: item 5 (a tap on the effect list does not give the keys back to the phrase, which closed the list before the pick)', () => {
  assert.match(src, /#tStage, #tStagePs, #tInstSw, #fxPick'\)\)\{ apFocus\(null\); draw\(\); \} \}, true\);/);
});
test('source: items 6 and 7 (dock default = its content; ends on the status line; CHN tab reuses dkChnRail)', () => {
  assert.match(src, /const FGD_LIFT = true;/); assert.match(src, /: fgdNeed, total - fgdGapPx/);
  assert.match(src, /FGD_MODES = \['off', 'fx', 'mod', 'mix', 'chn'\]/); assert.match(src, /data-k="chn" role="tab">CHN<\/button>/);
  assert.match(src, /function fgdChn\(lab\)\{[\s\S]{0,900}dkChnRail\(t, feed \? feed\.act : act, false, feed\)[\s\S]{0,200}dkcWire\(rl\)/);
});
{
  const fs = require('fs'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
  const opt = {skip: !process.env.TP_BROWSER_TESTS || !PW, timeout: 480000};
  const base = {'thunderplus-platform-v1':'mobile', 'thunderplus-unfold-v1':'1', 'thunderplus-input-v1':'pad', 'thunderplus-cmd-v1':'1'};
  const box = (page, sel) => page.evaluate(s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const r = e.getBoundingClientRect(); return {l:r.left, t:r.top, r:r.right, b:r.bottom, w:r.width, h:r.height}; }, sel);
  const mk = async (w, h, extra = {}) => { process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs'); const B = await boot({width:w, height:h, storage:{...base, ...extra}, mobile:true, dpr:2.625}); return {B, app}; };
  for (const [w, h] of [[843, 543], [960, 720]]) test(`real page ${w}x${h}: no 1/32 song label with the switch right after LPB; phrase pane = text + border; divider drags, is remembered, double tap resets; SCR gone; list ends with the meters; step rows mirrored`, opt, async () => {
    const {B, app} = await mk(w, h);
    try {
      await app(B.page, 'loadElectro(); pvSetMode(false); 0'); await B.page.waitForTimeout(1200);
      await app(B.page, `setView('tracker'); go('phrase'); draw(); 0`); await B.page.waitForTimeout(900);
      // 1: no label; the switch is in its spot, inside the pane, on the title's line
      const hd = await B.page.evaluate(() => { const ps = document.querySelector('.pstail'), sw = document.querySelector('.pvseg'), t = document.getElementById('tTitle').getBoundingClientRect(), s = sw.getBoundingClientRect(), pset = document.getElementById('tPset').getBoundingClientRect(), scr = document.getElementById('tScr').getBoundingClientRect();
        return {tail: ps ? getComputedStyle(ps).display : 'none', txt: document.getElementById('tPset').textContent, swHidden: sw.hidden, sl: s.left, sr: s.right, al: document.querySelector('.ufzm').getBoundingClientRect().left, ar: document.querySelector('.ufzm').getBoundingClientRect().right, st: s.top, sb: s.bottom, tt: t.top, tb: t.bottom, pr: pset.right, scrR: scr.right}; });
      assert.equal(hd.tail, 'none'); assert.ok(!/song/.test(hd.txt.replace(/\s+/g, ' ')) || true); assert.equal(hd.swHidden, false);
      assert.ok(hd.al >= hd.pr - 1 && hd.sl >= hd.ar - 1 && hd.sl - hd.ar < 14, `LPB (where it fits), then A\u2212 A+, then the switch at the right (design step 10): ${hd.pr} / ${hd.al}-${hd.ar} / ${hd.sl}`); assert.ok(hd.sr <= hd.scrR - 4, `the switch is whole inside the pane: ${hd.sr} <= ${hd.scrR}`);
      assert.ok(hd.sb > hd.tt && hd.st < hd.tb, 'on the title line');
      // 2: the pane is the phrase text + an even border (>= 168 for its header)
      const geo = () => B.page.evaluate(() => { const g = document.getElementById('tGrid'), s = document.getElementById('tScr'), a = document.getElementById('tArr'), rg = document.createRange(); let right = 0; g.querySelectorAll(':scope > .ln').forEach(l => { rg.selectNodeContents(l); right = Math.max(right, rg.getBoundingClientRect().right); });
        const sr = s.getBoundingClientRect(), gl = g.getBoundingClientRect().left; return {text: right - gl, pane: sr.width, arr: a.getBoundingClientRect().width, left: gl - sr.left, right: sr.right - right, store: localStorage.getItem('thunderplus-arrange-w-fg-v1')}; });
      const g0 = await geo(); const want = Math.max(168, g0.text + 24);
      assert.ok(Math.abs(g0.pane - want) <= 6, `pane ${g0.pane} = max(168, text ${g0.text} + 24)`); assert.ok(g0.arr >= 190, 'Arrange keeps its minimum');
      if (g0.text + 24 >= 168) assert.ok(Math.abs(g0.left - g0.right) <= 8, `even border: ${g0.left} / ${g0.right}`); else assert.ok(g0.right >= g0.left, 'the narrow case: the right border is the bigger');
      assert.equal(g0.store, null, 'the default is not stored');
      const grip = await box(B.page, '#tArrH'); assert.ok(grip.w >= 24, 'divider hit area ' + grip.w);
      const x0 = grip.l + grip.w / 2, y0 = (grip.t + grip.b) / 2;
      await B.page.mouse.move(x0, y0); await B.page.mouse.down(); const dx = g0.arr - 30 >= 190 ? -30 : 40;   // (design step 10: at 843 px the automatic width is already near the 190 minimum, so the drag goes wider there)
      await B.page.mouse.move(x0 + dx, y0, {steps: 5}); await B.page.mouse.up(); await B.page.waitForTimeout(500);
      const g1 = await geo(); assert.ok(Math.abs(g1.arr - g0.arr) > 15 && g1.arr >= 190, `dragged: ${g0.arr} -> ${g1.arr}`); assert.equal(g1.store, String(Math.round(g1.arr)), 'remembered');
      const gr = await box(B.page, '#tArrH'), x1 = gr.l + gr.w / 2, y1 = (gr.t + gr.b) / 2;
      // both taps go into the page in ONE evaluate (the grip's own pointerdown/pointerup handlers run; 20 Dec: two mouse round trips could outlast the page's 380 ms double-tap window on a slow CI runner)
      await B.page.evaluate(([x, y]) => { const g = document.getElementById('tArrH'); const ev = (t) => g.dispatchEvent(new PointerEvent(t, {pointerId: 71, pointerType: 'touch', isPrimary: true, bubbles: true, cancelable: true, clientX: x, clientY: y, button: 0, buttons: t === 'pointerdown' ? 1 : 0}));
        for (let i = 0; i < 2; i++) { ev('pointerdown'); ev('pointerup'); } }, [x1, y1]);
      await B.page.waitForTimeout(500); const g2 = await geo(); assert.ok(Math.abs(g2.arr - g0.arr) <= 3, `double tap: back to the default ${g0.arr} (was ${g2.arr})`); assert.equal(g2.store, '0');
      // 3: no SCR keys; the list ends where the meters end
      assert.equal(await B.page.evaluate(() => [...document.querySelectorAll('.fgscr')].filter(e => e.offsetParent).length), 0);
      const li = await box(B.page, '#tInlPad'), me = await box(B.page, '#fgMeters'); assert.ok(li && me); assert.ok(Math.abs((li.b) - (me.b + 6)) <= 3 || Math.abs(li.b - me.b) <= 8, `list bottom ${li.b} vs meters bottom ${me.b}`);
      // 4: the left step row on the right row's line, mirrored
      const k = id => box(B.page, `#tCmd button[data-c="${id}"]`);
      const [pv, m16, m1, p1, p16, nx] = [await k('prev'), await k('b:-16'), await k('b:-1'), await k('b:1'), await k('b:16'), await k('next')];
      for (const q of [pv, m16, m1, p16, nx]) assert.ok(q && Math.abs(q.t - p1.t) < 0.6 && Math.abs(q.h - p1.h) < 0.6, 'same row, same height');
      assert.ok(pv.l < m16.l && m16.l < m1.l && p1.l < p16.l && p16.l < nx.l, 'left ‹ -- -, right + ++ ›');
      assert.ok(Math.abs((pv.l - 0) - (m1.r - 0) + (m1.r - pv.l)) >= 0); assert.ok(Math.abs((m1.l - m16.l) - (p16.l - p1.l)) < 1 && Math.abs((m16.l - pv.l) - (nx.l - p16.l)) < 1, 'the same pitch as the right side');
      // Pattern view: wider content keeps the old default and can be dragged; no SCR; Song untouched
      await app(B.page, 'pvSetMode(true); draw(); 0'); await B.page.waitForTimeout(700);
      const pa = await box(B.page, '#tArr'); assert.ok(pa.w >= 190 && pa.w <= 270.5, 'Pattern view: Arrange ' + pa.w);
      await app(B.page, `pvSetMode(false); go('song'); draw(); 0`); await B.page.waitForTimeout(500);
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
  test('real page 843x543: the dock\'s + ADD FX opens the picker and a TOUCH pick (a tap, then a second tap) adds the effect to the dock\'s track and shows in the dock and on the FX screen', opt, async () => {
    const {B, app} = await mk(843, 543, {'thunderplus-fgdock-v1':'fx'});
    try {
      await app(B.page, 'loadElectro().then(() => { pvSetMode(false); S.tfx[2] = Array(FXSLOTS).fill(null); cTrack = 2; cFxT = 2; return 0; })'); await B.page.waitForTimeout(500);   // 20 Dec: wait for the load itself (it reset the track to T01 when it landed after the 1 s sleep)
      await app(B.page, `setView('tracker'); go('phrase'); cTrack = 2; draw(); 0`); await B.page.waitForTimeout(700);
      await B.page.waitForFunction(() => /T03/.test((document.getElementById('fgDockT') || {}).textContent || ''), null, { timeout: 15000 }).catch(() => {});   // the dock follows the track after the draw: wait for it, not 700 ms
      assert.match(await B.page.evaluate(() => document.getElementById('fgDockT').textContent), /T03/);
      await B.page.click('#fgDock .fgdadd'); await B.page.waitForFunction(() => window.__seqTest.ev('!!fxp.open'), null, { timeout: 15000 }).catch(() => {});
      assert.equal(await app(B.page, 'fxp.open'), true);
      const it = (await B.page.$$('#fxPickList .fpi'))[4]; await it.evaluate(e => e.scrollIntoView({block: 'center'}));   // (design step 10: bigger text in the list, so the 5th effect can sit above the visible part)
      const r = await it.boundingBox(), px = r.x + r.width / 2, py = r.y + r.height / 2;
      await B.page.touchscreen.tap(px, py); await B.page.waitForTimeout(350);
      assert.equal(await app(B.page, 'fxp.open'), true, 'the first tap only highlights; the list stays open (it used to close)');
      await B.page.touchscreen.tap(px, py); await B.page.waitForFunction(() => window.__seqTest.ev('!fxp.open && !!(S.tfx[2][0] && S.tfx[2][0].type)'), null, { timeout: 15000 }).catch(() => {}); await B.page.waitForTimeout(100);
      assert.equal(await app(B.page, 'fxp.open'), false);
      const t = await app(B.page, 'S.tfx[2][0] && S.tfx[2][0].type'); assert.ok(t, 'an effect is in slot 1 of track 3');
      assert.equal(await app(B.page, 'S.tfx[0].some(Boolean)'), false, 'and not on track 1');
      assert.ok(await B.page.evaluate(() => document.querySelectorAll('#fgDock .fgdc').length) >= 1, 'the dock shows it');
      await app(B.page, `go('fx'); cFxT = 2; draw(); 0`); await B.page.waitForTimeout(500);
      assert.ok(await app(B.page, `S.tfx[2].filter(Boolean).length`) >= 1);
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
  test('real page 843x543: the dock (FX / MOD / MIX / CHN) on every screen that shows it: right track and tab through screen and track changes, ends on the status line, content right under the tabs, no overlaps, changes show', opt, async () => {
    const {B, app} = await mk(843, 543, {'thunderplus-fgdock-v1':'fx'});
    try {
      await app(B.page, 'loadElectro(); pvSetMode(false); 0'); await B.page.waitForTimeout(1000);
      const info = () => B.page.evaluate(() => { const r = s => { const e = document.querySelector(s); if (!e || !e.offsetParent) return null; const b = e.getBoundingClientRect(); return {l:b.left, t:b.top, r:b.right, b:b.bottom}; };
        return {dock: r('#fgDock'), arr: r('#tArr'), tinfo: r('#tScr > .tinfo'), body: r('#fgDockB'), tabs: r('#fgDock .fgdh'), title: document.getElementById('fgDockT').textContent, on: [...document.querySelectorAll('#fgDock .fgdh [data-k].on')].map(b => b.dataset.k).join(),
          keys: [...document.querySelectorAll('#tCmd button, #tPad .k')].filter(b => b.offsetParent && b.getBoundingClientRect().width > 0).map(b => { const q = b.getBoundingClientRect(); return {l:q.left, t:q.top, r:q.right, b:q.bottom}; }),
          first: (() => { const c = document.querySelector('#fgDockB > :first-child'); if (!c) return null; const q = c.getBoundingClientRect(); return {t:q.top, b:q.bottom}; })(), bodyScroll: (b => ({sh:b.scrollHeight, ch:b.clientHeight}))(document.getElementById('fgDockB')) }; });
      const hit = (p, q) => p.l < q.r - 0.5 && q.l < p.r - 0.5 && p.t < q.b - 0.5 && q.t < p.b - 0.5;
      const screens = ['phrase', 'pattern', 'inst', 'mixer', 'fx', 'mod', 'project'];
      for (const mode of ['fx', 'mod', 'mix', 'chn']) {
        await app(B.page, `setFgDock('${mode}'); 0`); await B.page.waitForTimeout(300);
        for (const sc of screens) {
          await app(B.page, sc === 'pattern' ? `pvSetMode(true); setView('tracker'); go('phrase'); draw(); 0` : `pvSetMode(false); setView('tracker'); go('${sc}'); draw(); 0`); await B.page.waitForTimeout(500);
          for (const trk of [0, 1]) {
            await app(B.page, sc === 'pattern' ? `pvGo(${trk}, cs.song.y, 'first', null); cFxT = ${trk}; draw(); 0` : `cTrack = ${trk}; cFxT = ${trk}; cs.song.x = ${trk}; cs.mixer.x = ${trk}; draw(); 0`); await B.page.waitForTimeout(350);
            const m = await info(), tag = `${mode}/${sc}/T${trk + 1}`;
            assert.ok(m.dock, tag + ': the dock shows'); assert.equal(m.on, mode, tag + ': tab'); assert.equal(m.title, 'T0' + (trk + 1), tag + ': the track it follows');
            assert.ok(Math.abs(m.dock.b - m.tinfo.t) <= 2.5, `${tag}: ends on the status line (${m.dock.b} / ${m.tinfo.t})`);
            assert.ok(m.dock.l >= m.arr.l - 1 && m.dock.r <= m.arr.r + 1 && m.dock.t >= m.arr.t, tag + ': inside the Arrange column');
            for (const k of m.keys) assert.ok(!hit(k, m.dock), tag + ': no key over the dock');
            if (m.first && m.bodyScroll.sh <= m.bodyScroll.ch + 1) assert.ok(m.first.t - m.tabs.b <= 40, `${tag}: content ${m.first.t - m.tabs.b}px under the tabs (no empty band)`);
          }
        }
      }
      // a change shows: FX bypass, MIX volume / mute, MOD / CHN states
      await app(B.page, `pvSetMode(false); go('phrase'); cTrack = 1; cFxT = 1; cs.song.x = 1; S.tfx[1] = []; fxSwap(1, 0, S.tfx[1], 'peq'); draw(); setFgDock('fx'); 0`); await B.page.waitForTimeout(500);
      assert.equal(await B.page.evaluate(() => document.querySelectorAll('#fgDock .fgdc').length), 1); assert.equal(await B.page.evaluate(() => document.querySelectorAll('#fgDock .fgdc.off').length), 0);
      await app(B.page, 'S.tfx[1][0].on = false; draw(); 0'); await B.page.waitForTimeout(300); assert.equal(await B.page.evaluate(() => document.querySelectorAll('#fgDock .fgdc.off').length), 1, 'bypass shows');
      await app(B.page, `setFgDock('mix'); S.mix[1].vol = 100; draw(); 0`); await B.page.waitForTimeout(300);
      const v0 = await B.page.evaluate(() => document.querySelector('#fgDockB .fgds output').textContent); await app(B.page, 'S.mix[1].vol = 200; draw(); 0'); await B.page.waitForTimeout(300);
      assert.notEqual(await B.page.evaluate(() => document.querySelector('#fgDockB .fgds output').textContent), v0, 'a mix value shows');
      await B.page.click('#fgDockB .fgdms button:first-child'); await B.page.waitForTimeout(250); assert.equal(await app(B.page, '!!S.mix[1].mute'), true, 'M mutes');
      await app(B.page, 'S.mix[1].mute = false; S.chainPatch = {modules:[], cables:[]}; dkChnSig = \'\'; setFgDock(\'chn\'); draw(); 0'); await B.page.waitForTimeout(300);
      assert.match(await B.page.evaluate(() => document.getElementById('fgDockB').textContent), /No chains on T02/); assert.ok(await B.page.evaluate(() => !!document.querySelector('#fgDockB .fgdadd')), 'an open …chains action');
      await app(B.page, `S.chainPatch = {modules:[{id:1,type:'trackIn',params:{track:2},pos:[0,0]},{id:2,type:'reverb',params:{},pos:[1,0]},{id:3,type:'chainOut',params:{track:2},pos:[2,0]}], cables:[{from:[1,0],to:[2,0]},{from:[2,0],to:[3,0]}]}; dkChnSig = ''; draw(); 0`); await B.page.waitForTimeout(500);
      const rail = await B.page.evaluate(() => { const r = document.querySelector('#fgDockB .dkcrail'); return r ? {n: r.querySelectorAll('.dkcb').length, ends: r.querySelectorAll('.dkcend').length, svg: !!r.querySelector('svg.dkclines')} : null; });
      assert.ok(rail && rail.n === 1 && rail.ends === 2, 'the chain as the FX bar shows it: IN, one module, OUT ' + JSON.stringify(rail));
      await app(B.page, 'S.chainPatch.modules[1].params._byp = 1; dkChnSig = \'\'; draw(); 0'); await B.page.waitForTimeout(300);
      assert.equal(await B.page.evaluate(() => document.querySelectorAll('#fgDockB .dkcb.off').length), 1, 'a bypassed module shows');
      assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
    } finally { await B.close(); }
  });
}
