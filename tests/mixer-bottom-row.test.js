// MIXER BOTTOM ROW (owner, 29 Dec: "make the mastering stuff fit on one line below ... cramped"): on the strips MASTER, FX, AUTO MASTER, OUT (a name over its value) and the L / R meter share
// one row under a rule. Nothing runs out of the pane, and each control still takes its edit. The folded phone keeps its own Mixer. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: the strips build the master row as name / value pairs', () => {
  assert.match(src, /\{t:'MASTER', cls:'lb'\}, mas, \{t:'FX', cls:'lb'\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs', path.join(__dirname, '../node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = {'thunderplus-platform-v1':'mobile', 'thunderplus-mobile-chains-v1':'1', 'thunderplus-mobile-waves-v1':'1'}, desk = {'thunderplus-platform-v1':'desktop'};
async function open(w, h, storage, mobile, dpr){
  process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
  const B = await boot({width:w, height:h, storage, mobile, dpr:dpr || (mobile ? 2 : 1)});
  const ev = s => app(B.page, s), wait = ms => B.page.waitForTimeout(ms || 500);
  await ev('loadElectro(); 0'); await wait(1200);
  await ev(`setTracks(8, 8); setView('tracker'); go('mixer'); cs.mixer.x = 0; cs.mixer.y = 1; cs.mixer.fv = false; draw(); 0`); await wait(900);
  const ok = () => assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  return {...B, ev, wait, ok};
}
const read = t => t.page.evaluate(() => window.__seqTest.ev(`(() => { const box = e => e.getBoundingClientRect(), g = box(grid), L = [...grid.querySelectorAll(':scope > .ln')], M = box(L[16]), l = box(L[17]), r = box(L[18]),
  cells = [...L[16].children].map(box), mm = [...L[17].querySelectorAll('.mm')], mr = [...L[18].querySelectorAll('.mm')], meterTop = box(mm[0]).top, frames = [...grid.querySelectorAll('.tgbox')].map(box);
  return {names:cells.filter((c, i) => !(i % 2)).map(c => c.top), values:cells.filter((c, i) => i % 2).map(c => c.top), meterTop, meterBottom:box(mr[0]).bottom, rowTop:M.top, rowBottom:M.bottom,
    cellsRight:Math.max(...cells.map(c => c.right)), meterLeft:l.left, peakRight:Math.max(box(mm[4]).right, box(mr[4]).right), lineRight:Math.max(l.right, r.right), right:g.left + grid.clientWidth, bottom:g.top + grid.clientHeight,
    meters:(() => { const m = [...grid.querySelectorAll('.mt')]; return (box(m[m.length - 1]).bottom - box(m[0]).top) / grid.clientHeight; })(), frames:Math.max(...frames.map(f => f.bottom)), over:grid.scrollWidth - grid.clientWidth, barCells:mmW, peak:mm[4].textContent}; })()`));
function oneRow(a, what){
  const m = what + ' ' + JSON.stringify(a), near = (x, y) => Math.abs(x - y) <= 2;
  assert.ok(a.names.every(y => near(y, a.names[0])) && a.values.every(y => near(y, a.values[0])), 'the controls are side by side ' + m);
  assert.ok(a.meterTop >= a.names[0] - 2 && a.meterTop <= a.values[0] && a.meterBottom <= a.rowBottom + 2 && a.meterLeft >= a.cellsRight - 0.5, 'L / R beside them, in the same row ' + m);
  assert.ok(a.peakRight <= a.right + 0.5 && a.lineRight <= a.right + 0.5 && a.over <= 1 && a.rowBottom <= a.bottom - 2 && a.meterBottom <= a.bottom, 'inside the pane, with room under it ' + m);
  assert.ok(a.frames <= a.rowTop + 0.5 && a.barCells >= 6, 'clear of the strips, a meter to read ' + m);
}
const centre = (t, s) => t.page.evaluate(s => { const r = document.querySelector(s).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2, r.height]; }, s);
const OPEN = "PumpUI.windows().length > 0 || !$('mstWin').hidden";
const cell = mx => `.tgrid span${mx === 1 ? '.mstc' : '.v'}[data-x="${mx}"][data-y="7"]`;   // the value (AUTO MASTER's name is a cell too)
// the name above a value: its centre and its right-hand end (" MASTER" is drawn by CSS, inside the same box)
const label = (t, mx) => t.page.evaluate(s => { const e = document.querySelector(s).previousElementSibling, r = e.getBoundingClientRect(); return [[r.x + r.width / 2, r.y + r.height / 2], [r.right - 3, r.y + r.height / 2]]; }, cell(mx));
async function drag(t, touch, x, y, dx, dy){
  if (!touch){ await t.page.mouse.move(x, y); await t.page.mouse.down(); await t.page.mouse.move(x + dx, y + dy, {steps:6}); await t.page.mouse.up(); }
  else { const cd = await t.ctx.newCDPSession(t.page), send = (type, i) => cd.send('Input.dispatchTouchEvent', {type, touchPoints:type === 'touchEnd' ? [] : [{x:x + dx * i / 6, y:y + dy * i / 6}]});
    await send('touchStart', 0); for (let i = 1; i <= 6; i++) await send('touchMove', i); await send('touchEnd', 6); }
  await t.wait();
}
async function edits(t, touch, what){
  const press = async (x, y) => { if (touch) await t.page.touchscreen.tap(x, y); else await t.page.mouse.click(x, y); await t.wait(700); };
  // a tap on a control's name is the control too (both lines of the pair)
  for (const mx of [0, 1, 2]) for (const i of [0, 1]){ await t.ev('cs.mixer.y = 1; draw(); 0'); await t.wait(700); const [x, y] = (await label(t, mx))[i]; await press(x, y); assert.deepEqual(await t.ev('[cs.mixer.y, cs.mixer.mx]'), [7, mx], `name of ${mx}, ${i ? 'right end' : 'centre'} ${what}`); }
  await t.ev('S.master = 128; S.mout = 200; draw(); 0'); await t.wait();
  let x, y;
  if (!touch){ [x, y] = await centre(t, cell(0)); await drag(t, touch, x, y, 0, -60); assert.ok((await t.ev('S.master')) > 128, 'MASTER drags ' + what);
    [x, y] = await centre(t, cell(2)); await drag(t, touch, x, y, 0, -60); assert.ok((await t.ev('S.mout')) > 200, 'OUT drags ' + what); }
  for (const [mx, key] of [[0, 'master'], [2, 'mout']]){ const was = await t.ev('S.' + key); await t.ev(`cs.mixer.y = 7; cs.mixer.mx = ${mx}; bump(1, true); draw(); 0`); assert.ok((await t.ev('S.' + key)) > was, 'the pad edits ' + key + ' ' + what); }
  const v = await t.ev('S.mout'); [x, y] = await centre(t, '.mfbar.mobar'); await drag(t, touch, x, y, -30, 0); assert.ok((await t.ev('S.mout')) < v, 'the OUT bar on the meter drags ' + what);
  const on = await t.ev('mstOn()'); await t.ev('cs.mixer.y = 7; cs.mixer.mx = 1; bump(mstOn() ? -1 : 1); draw(); 0'); await t.wait(); assert.equal(await t.ev(`document.querySelector('.mstc').textContent`), on ? 'OFF' : 'ON', what);
  await t.wait(700); [x, y] = await centre(t, cell(1)); await press(x, y); assert.equal(await t.ev(OPEN), false, 'one tap only selects ' + what);
  // (the two taps are sent from inside the page: headless under load can take longer than the 450 ms a double tap allows)
  await t.wait(700); await t.ev(`for (let i = 0; i < 2; i++) document.querySelector('.tgrid .mstc').dispatchEvent(new PointerEvent('pointerdown', {bubbles:true, cancelable:true, button:0, pointerType:'${touch ? 'touch' : 'mouse'}'})); 0`);
  await t.wait(1500); assert.equal(await t.ev(OPEN), true, 'two taps open AUTO MASTER ' + what);
}
const LAYOUTS = [['Fold 8 unfolded, Flat grip', 933, 600, {...mob, 'thunderplus-unfold-v1':'1'}, true, 2.625], ['unfolded Current', 932, 700, mob, true], ['unfolded upright', 690, 900, mob, true],
  ['computer 1280x720', 1280, 720, desk], ['computer 1920x1080', 1920, 1080, desk]];
for (const [what, w, h, storage, mobile, dpr] of LAYOUTS)
  test(what + ': one master row, inside the pane, every control takes its edit', {skip, timeout:400000}, async () => {
    const t = await open(w, h, storage, !!mobile, dpr);
    try {
      const a = await read(t); oneRow(a, what);
      if (mobile) assert.ok(a.meters <= 0.6 && a.meters >= 0.4, 'shorter strips on the unfolded phone ' + a.meters);
      else assert.ok(a.meters > 0.57, 'the computer keeps its tall strips ' + a.meters);   // (0.6 until 1 Jan: the faders' room under SC takes half a meter line and 8 px)
      // (the engine made here if no press has yet; the peak held, so the meter loop cannot decay it before it is read)
      await t.ev(`rtInit(); rt.mpk = [1, 1]; rt.mpt = [Infinity, Infinity]; draw(); paintMeters(); 0`); await t.wait();
      const c = await read(t); assert.match(c.peak, /CLIP/, what + ': CLIP is shown'); oneRow(c, what + ', a clip');
      // OUT muted puts the meter's OUT bar at its left end: a press anywhere across the OUT value is still the value's
      await t.ev('S.mout = 0; cs.mixer.y = 1; draw(); 0'); await t.wait(700);
      assert.deepEqual(await t.page.evaluate(s => { const v = document.querySelector(s), r = v.getBoundingClientRect(), bad = [];
        for (let x = r.left + 0.5; x < r.right; x += 1) for (const y of [r.top + 2, r.top + r.height / 2, r.bottom - 2]){ const e = document.elementFromPoint(x, y); if (e !== v) bad.push([Math.round(r.right - x), e && e.className]); }
        return bad.slice(0, 4); }, cell(2)), [], what + ': OUT muted, the value is touchable across its width');
      // the peak / CLIP at both ends of MIXER SIZE (and the default between)
      for (const size of [60, 150, 200, 100]){
        await t.ev(`setMixScale(${size}); rt.mpk = [1, 1]; rt.mpt = [Infinity, Infinity]; draw(); paintMeters(); 0`); await t.wait(900);
        const p = await t.page.evaluate(() => window.__seqTest.ev(`(() => { const g = grid.getBoundingClientRect(), L = [...grid.querySelectorAll(':scope > .ln')];
          return [L[17], L[18]].map(l => { const e = l.querySelectorAll('.mm')[4], r = e.getBoundingClientRect(), b = l.getBoundingClientRect();
            return {text:e.textContent.trim(), w:r.width, inLine:b.right - r.right, inPane:g.left + grid.clientLeft + grid.clientWidth - r.right, below:g.top + grid.clientHeight - r.bottom,
              seen:document.elementFromPoint(r.right - 2, r.top + r.height / 2) === e}; }); })()`));
        for (const q of p) assert.ok(q.text === 'CLIP' && q.w > 0 && q.inLine >= -0.5 && q.inPane >= -0.5 && q.below >= 0 && q.seen, what + ': CLIP visible at MIXER SIZE ' + size + ' ' + JSON.stringify(p));
      }
      await t.ev('S.mout = 255; draw(); 0'); await t.wait();
      await edits(t, !!mobile, what); t.ok();
    } finally { await t.close(); }
  });
test('folded: its own master row, as before', {skip, timeout:200000}, async () => {
  const t = await open(475, 694, mob, true);
  try { assert.ok(await t.page.evaluate(() => /^AUTO MASTER (ON|OFF)$/.test(document.querySelector('.mstc').textContent) && !document.querySelector('.mxa'))); t.ok(); } finally { await t.close(); }
});
