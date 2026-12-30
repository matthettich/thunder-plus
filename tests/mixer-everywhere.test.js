// MIXER, ONE LOOK (owner, 28 Dec: "I like how the new mixer takes up all of the empty space ... the new layout everywhere"): the strips fill the Mixer's pane on every unfolded layout
// (Current, over 16 tracks, upright, half open with Flex, Flat grip) and on computers, and never fall back to the old text columns. The folded phone keeps its own. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: the strips are up for every Mixer but the folded phone\'s', () => {
  assert.match(src, /const mx = view === 'tracker' && tv === 'mixer' && !foldMob\(\),/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs', path.join(__dirname, '../node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = {'thunderplus-platform-v1':'mobile', 'thunderplus-mobile-chains-v1':'1', 'thunderplus-mobile-waves-v1':'1'}, desk = {'thunderplus-platform-v1':'desktop'};
async function open(w, h, storage, mobile){
  process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
  const B = await boot({width:w, height:h, storage, mobile, dpr:mobile ? 2 : 1});
  const ev = s => app(B.page, s), wait = ms => B.page.waitForTimeout(ms || 500);
  await ev('loadElectro(); 0'); await wait(1200);
  const tracks = async n => { await ev(`setTracks(${Math.ceil(n / 2)}, ${Math.floor(n / 2)}); setView('tracker'); go('mixer'); cs.mixer.x = 0; cs.mixer.y = 1; cs.mixer.fv = false; draw(); 0`); await wait(900); };
  const ok = () => assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  return {...B, ev, wait, tracks, ok};
}
const read = p => p.evaluate(() => window.__seqTest.ev(`(() => { const g = grid.getBoundingClientRect(), box = e => e.getBoundingClientRect(), L = [...grid.querySelectorAll(':scope > .ln')], th = [...L[0].querySelectorAll('.th')].map(box),
  mt = [...grid.querySelectorAll('.mt')], bars = [...grid.querySelectorAll('.mfbar:not(.mobar)')].map(box), last = box(L[18]), tb = [...grid.querySelectorAll('.tgbox')].map(box);
  return {cls:document.body.classList.contains('ucmx'), n:mixN, first:mixL, width:grid.clientWidth, height:grid.clientHeight, right:th[th.length - 1].right - g.left, left:th[0].left - g.left, w:th[0].width, over:grid.scrollWidth - grid.clientWidth,
    bottom:last.bottom - g.top, rowsOver:last.bottom - g.bottom, overlap:th.some((r, i) => i && r.left < th[i - 1].right - 0.5), boxes:tb.length, text:mt.map(e => e.textContent.trim()).join(''),
    off:Math.max(...bars.map((b, i) => { const m = box(mt[i]); return Math.abs((b.left + b.right) - (m.left + m.right)) / 2; })), wide:Math.max(...bars.map((b, i) => b.width - box(mt[i]).width))}; })()`));
// The strips fill the pane both ways, every track is on screen or in the window, nothing overlaps or runs out.
function full(a, n, what, mob){
  const m = `${what}, ${n} tracks: ${JSON.stringify(a)}`;
  assert.ok(a.cls, 'the strips are up ' + m); assert.ok(a.n === n || a.n < n, m);
  assert.ok(a.right >= a.width - 24 && a.right <= a.width + 0.5 && a.over <= 1, 'filled across ' + m);
  assert.ok(a.bottom >= a.height - (mob ? a.height * 0.2 : 24) && a.rowsOver <= 1, 'filled down ' + m);   // (29 Dec: the unfolded phone's strips are capped, so some can be left under the master row)
  assert.ok(!a.overlap && a.boxes >= 1 && a.off < 1 && a.wide <= 0.5 && a.text === '', 'strips ' + m);
}
// A fader drag, MUTE and SOLO on the third strip shown, by touch or mouse.
async function hands(t, touch, what){
  const tr = await t.ev('mixL + 2'), at = s => t.page.evaluate(s => { const r = document.querySelector(s).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, s);
  const press = async s => { const [x, y] = await at(s); if (touch) await t.page.touchscreen.tap(x, y); else await t.page.mouse.click(x, y); await t.wait(700); };
  const [bx, by] = await at(`.mfbar[data-t="${tr}"]`), v0 = await t.ev(`S.mix[${tr}].vol`);
  if (touch){ const cd = await t.ctx.newCDPSession(t.page), send = (type, y) => cd.send('Input.dispatchTouchEvent', {type, touchPoints:type === 'touchEnd' ? [] : [{x:bx, y}]});
    await send('touchStart', by); for (let i = 1; i <= 5; i++) await send('touchMove', by + 8 * i); await send('touchEnd'); }
  else { await t.page.mouse.move(bx, by); await t.page.mouse.down(); await t.page.mouse.move(bx, by + 40, {steps:5}); await t.page.mouse.up(); }
  await t.wait(); assert.ok((await t.ev(`S.mix[${tr}].vol`)) < v0, 'fader drag ' + what); assert.equal(await t.ev('cs.mixer.x'), tr);
  for (const [y, k] of [[2, 'mute'], [3, 'solo']]){ const cell = `.tgrid span[data-x="${tr}"][data-y="${y}"]`;
    await press(cell); if (!(await t.ev(`!!S.mix[${tr}].${k}`))) await press(cell);   // (the first press may only move the cursor there)
    assert.equal(await t.ev(`!!S.mix[${tr}].${k}`), true, k + ' ' + what);
    await t.ev(`set${k === 'mute' ? 'Mute' : 'Solo'}(S.mix[${tr}], false); draw(); 0`); await t.wait(); }
}
// The cursor, moved to the last track by the arrows' own function, is brought into the window.
async function reach(t, n, what){
  await t.ev(`cs.mixer.y = 1; for (let i = 0; i < 40; i++) move(1, 0); 0`); await t.wait();
  const a = await read(t.page); assert.equal(a.first + a.n, n, 'the last strip ' + what);
  assert.ok(await t.page.evaluate(n => { const c = document.querySelector('.tgrid .cur'), g = document.querySelector('.tgrid').getBoundingClientRect(), r = c && c.getBoundingClientRect(); return !!c && +c.dataset.x === n - 1 && r.right <= g.right + 1 && r.left >= g.left; }, n), 'the cursor shows ' + what);
}
const LAYOUTS = [
  ['unfolded Current', 960, 690, mob, true], ['unfolded Current 843', 843, 543, mob, true], ['unfolded upright', 690, 960, mob, true], ['Flat grip', 843, 543, {...mob, 'thunderplus-unfold-v1':'1'}, true],
  ['half open (Flex)', 843, 900, mob, true, true], ['computer 1280x720', 1280, 720, desk], ['computer 1440x900', 1440, 900, desk], ['computer 1920x1080', 1920, 1080, desk]];
for (const [what, w, h, storage, mobile, flex] of LAYOUTS){
  test(what + ': the strips fill the pane at 8, 16, 24 and 32 tracks; fader, mute, solo; every track reachable', {skip, timeout:150000}, async () => {
    const t = await open(w, h, storage, !!mobile);
    try {
      if (flex){ await t.ev("setFlexArr(true); window.tpSetFold({posture:'half', orientation:'horizontal', top:440, bottom:460}); 0"); await t.wait(900); assert.equal(await t.ev('flxActive()'), true); }
      for (const n of [8, 16, 24, 32]){
        await t.tracks(n); full(await read(t.page), n, what, !!mobile);
        if (n === 8 || n === 24) await hands(t, !!mobile, `${what}, ${n}`);
        await reach(t, n, `${what}, ${n}`);
      }
      t.ok();
    } finally { await t.close(); }
  });
}
test('computer: MIXER SIZE, the fader\'s mouse rules (Alt-click, double-click, right-click, wheel) and the master OUT bar on the strips', {skip, timeout:120000}, async () => {
  const t = await open(1440, 900, desk, false);
  try {
    await t.tracks(8); const fs = () => t.ev('parseFloat(scr.style.fontSize)'), a = await fs();
    await t.ev('setMixScale(150); 0'); await t.wait(); assert.ok((await fs()) > a * 1.3, 'MIXER SIZE grows the text'); full(await read(t.page), 8, 'MIXER SIZE 150');
    await t.ev('setMixScale(100); 0'); await t.wait();
    const bar = () => t.page.evaluate(() => { const r = document.querySelector('.mfbar[data-t="2"]').getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; });
    const vol = () => t.ev('S.mix[2].vol');
    await t.ev('S.mix[2].vol = 100; draw(); 0'); await t.wait(); let [x, y] = await bar();
    await t.page.keyboard.down('Alt'); await t.page.mouse.click(x, y); await t.page.keyboard.up('Alt'); await t.wait(); assert.equal(await vol(), await t.ev('TRK_UNITY'), 'Alt-click resets');
    [x, y] = await bar(); await t.page.mouse.click(x, y, {button:'right'}); await t.wait(); assert.ok(await t.page.getByText('Type a value…').first().isVisible(), 'right-click menu'); await t.page.keyboard.press('Escape'); await t.wait();
    [x, y] = await bar(); await t.page.mouse.move(x, y); await t.wait(900); const v0 = await vol(); await t.page.mouse.wheel(0, 100); await t.wait(); assert.notEqual(await vol(), v0, 'wheel after rest');
    await t.wait(700); [x, y] = await bar(); await t.page.mouse.dblclick(x, y); await t.wait(); assert.equal(await t.page.locator('.ask[aria-label="Track 03 · VOL"]').count(), 1, 'double-click types'); await t.page.keyboard.press('Escape'); await t.wait();
    const o = await t.page.evaluate(() => { const r = document.querySelector('.mfbar.mobar').getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; });
    await t.page.mouse.move(o[0], o[1]); await t.page.mouse.down(); await t.page.mouse.move(o[0] - 200, o[1], {steps:5}); await t.page.mouse.up(); await t.wait(); assert.ok((await t.ev('S.mout')) < 255, 'OUT drags');
    t.ok();
  } finally { await t.close(); }
});
test('folded: the folded Mixer is its own, as before', {skip, timeout:60000}, async () => {
  const t = await open(475, 694, mob, true);
  try { for (const n of [8, 24]){ await t.tracks(n); assert.ok(await t.page.evaluate(() => document.body.classList.contains('fmob') && !document.body.classList.contains('ucmx') && !!document.querySelector('.tgrid span.mt').textContent)); } t.ok(); }
  finally { await t.close(); }
});
