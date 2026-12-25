// SHAPE PANEL (design build step 5, 24 Dec): the Tone drum's curves with handles. The maths is pure (cut from index.html); the real-page checks are opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path'), PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const html = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
const src = html.slice(html.indexOf('/* SHAPE MATHS BEGIN'), html.indexOf('/* SHAPE MATHS END */'));
const { shapePts, shapePick, shapeRange, shapeBend, shapeBendSt } = new Function(src + '; return {shapePts, shapePick, shapeRange, shapeBend, shapeBendSt};')();
const base = { pitch: 55, bend: 24, bendT: 30, tdec: 450, tLev: 0.85, nDec: 160, nLev: 0 };
const all = G => [...G.pitch, ...G.tone, ...(G.noise || []), ...G.handles.map(k => [k.x, k.y]), ...G.ticks.map(k => [k.x, G.base])];

test('the formulas it draws are ToneDrum.render\'s', () => {
  assert.match(html, /const t = i \/ sr, fe = Math\.exp\(-t \/ bt\), f = f0 \* Math\.pow\(2, p\.bend \* fe \/ 12\)/);
  assert.match(html, /aT = Math\.exp\(-t \/ td \* 1\.0\)/);
  assert.match(html, /nz \* Math\.exp\(-t \/ nd\) \* p\.nLev/);
});
test('extremes: no NaN, everything inside the box', () => {
  for (const [w, h] of [[640, 100], [740, 176], [120, 60]])
    for (const tdec of [1, 4000]) for (const bendT of [1, 800]) for (const bend of [-24, 0, 48]) for (const nLev of [0, 1]) for (const tLev of [0, 1]) for (const pitch of [20, 4000]) {
      const G = shapePts({ ...base, pitch, bend, bendT, tdec, tLev, nLev, nDec: 3000 }, w, h, { pad: 20 });
      for (const [x, y] of all(G)) assert.ok(Number.isFinite(x) && Number.isFinite(y) && x >= 0 && x <= w && y >= 0 && y <= h, `${x},${y} in ${w}x${h} ${[tdec, bendT, bend, nLev, tLev, pitch]}`);
    }
  for (const [x, y] of all(shapePts({ pitch: 'x', bend: NaN, tdec: undefined }, 300, 90))) assert.ok(Number.isFinite(x) && Number.isFinite(y));
});
test('the knee sits at t = tdec with 1/e of the start; the noise knee likewise, and noise hides at level 0', () => {
  const G = shapePts({ ...base, nLev: 0.6 }, 700, 176);
  const [ls, lk, nk] = ['ls', 'lk', 'nk'].map(id => G.handles.find(k => k.id === id));
  assert.ok(Math.abs(lk.x - (G.x0 + Math.sqrt(450 / G.T) * (G.x1 - G.x0))) < 1e-9, 'square-root time axis');
  assert.ok(Math.abs((G.base - lk.y) / (G.base - ls.y) - 1 / Math.E) < 1e-9);
  assert.ok(G.tone.some(q => q[0] === lk.x && q[1] === lk.y), 'the handle is on the curve');
  assert.ok(Math.abs((G.base - nk.y) - 0.6 / Math.E * G.amp) < 1e-9);
  const pk = G.handles.find(k => k.id === 'pk'); assert.ok(G.pitch.some(q => q[0] === pk.x && q[1] === pk.y));
  assert.ok(G.tone.length >= 5 && G.tone.length <= 7, 'about six points');
  const Q = shapePts(base, 700, 176); assert.equal(Q.noise, null); assert.ok(!Q.handles.some(k => k.id === 'nk'));
  assert.ok(shapePts(base, 700, 176, { noise: true }).handles.some(k => k.id === 'nk'), 'kept while a drag holds it');
});
test('range from the longest time, frozen on request; negative bend starts below and rises', () => {
  assert.ok(Math.abs(shapeRange(base) - 1500) < 1e-9);
  assert.ok(shapeRange({ ...base, nDec: 3000 }) === shapeRange(base), 'a silent noise does not stretch the axis');
  assert.ok(shapeRange({ ...base, nDec: 3000, nLev: 0.5 }) > 9000);
  assert.equal(shapePts({ ...base, tdec: 4000 }, 700, 176, { range: 1500 }).T, 1500);
  const down = shapePts({ ...base, bend: -12, pitch: 400 }, 700, 176).pitch; assert.ok(down[0][1] > down[down.length - 1][1]);
  for (const b of [-24, -1, 0, 7, 48]) for (const bf of [0.25, 0.55]) assert.ok(Math.abs(shapeBendSt(shapeBend(b, bf), bf) - b) < 1e-9);
});
test('every bend from -24 to +48 has its own place at every pitch, inside the box (review: it pinned from about +26 and below -6)', () => {
  for (const pitch of [20, 55, 160, 1000, 4000]) for (const [w, h] of [[640, 100], [740, 176]]){
    let last = Infinity;
    for (let bend = -24; bend <= 48; bend++){
      const G = shapePts({ ...base, pitch, bend }, w, h), y = G.handles[0].y;
      assert.ok(y < last - 0.05 && y >= G.top - 1e-9 && y <= G.base + 1e-9, `${pitch} Hz ${bend} st: ${y} after ${last}`); last = y;
    }
  }
});
test('ticks: the decay with its unit, no two crowded', () => {
  const G = shapePts(base, 640, 100);
  assert.ok(G.ticks.some(k => k.label === '450 ms') && G.ticks.some(k => k.label === '30') && G.ticks.some(k => k.label === '1 s'));
  const xs = G.ticks.map(k => k.x).sort((a, b) => a - b); for (let i = 1; i < xs.length; i++) assert.ok(xs[i] - xs[i - 1] >= 36);
});
test('overlapping handles: the nearest wins, a tie goes to the one last used, outside every square nothing', () => {
  const H = [{ id: 'ps', x: 20, y: 20 }, { id: 'ls', x: 20, y: 30 }];
  assert.equal(shapePick(H, 20, 22, 20, '').id, 'ps');
  assert.equal(shapePick(H, 20, 28, 20, 'ps').id, 'ls');
  assert.equal(shapePick(H, 20, 25, 20, 'ls').id, 'ls');
  assert.equal(shapePick(H, 20, 25, 20, 'ps').id, 'ps');
  assert.equal(shapePick(H, 200, 25, 20, 'ps'), null);
});

/* ---------- the real page ---------- */
const flat = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
async function open(w, h, touch, storage) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: w, height: h, ...(storage ? { storage } : {}), ...(touch ? { mobile: true, dpr: 2 } : {}) });
  await app(B.page, "loadElectro(); setView('synth'); 0"); await B.page.waitForTimeout(1200);
  return { ...B, app: c => app(B.page, c), errs: () => takeErrors(B.errors) };
}
const P0 = 'JSON.parse(JSON.stringify(V().tone))';
const handle = (B, id) => B.page.locator(`#shPlot .shhit[data-h="${id}"]`).boundingBox().then(q => q && { x: q.x + q.width / 2, y: q.y + q.height / 2, w: q.width });

test('computer: drag the decay handle: the handle lands under the pointer, the slider follows, one Undo; menu, typing, engine switch, outside changes', { skip, timeout: 180000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(600);
    const p0 = await B.app(P0), a = await handle(B, 'lk');
    const T = await B.app('shGeo.T'), x0 = await B.app('shGeo.x0'), x1 = await B.app('shGeo.x1');
    await P.mouse.move(a.x, a.y); await P.mouse.down();
    for (let i = 1; i <= 8; i++){ await P.mouse.move(a.x + 10 * i, a.y + i); await P.waitForTimeout(60); }   // (longer than the undo's 350 ms settle, pointer down)
    await P.waitForTimeout(500);
    const mid = await B.app(P0), b = await handle(B, 'lk');
    assert.ok(mid.tdec > p0.tdec + 50, 'longer: ' + mid.tdec); assert.ok(Math.abs(b.x - (a.x + 80)) < 2, 'under the pointer ' + (b.x - a.x));
    assert.equal(await B.app('shGeo.T'), T, 'the range holds still during the drag');
    const u = Math.sqrt(p0.tdec / T) + 80 / (x1 - x0); assert.ok(Math.abs(mid.tdec - T * u * u) <= 2, 'the time of the axis there');
    await P.mouse.up(); await P.waitForTimeout(700);
    assert.ok(await B.app('shGeo.T') > T, 're-ranged on release');
    assert.match(await P.locator('#r_xtonetdec').evaluate(e => e.closest('.row').querySelector('output').textContent), new RegExp(String(mid.tdec >= 1000 ? (mid.tdec / 1000).toFixed(1) : mid.tdec)));
    assert.equal(await P.locator('#r_xtonetdec').evaluate(e => +e.value), await B.app("Math.round(toPos(XUI.tone.rows.tdec, V().tone.tdec) * 1000)"), 'the slider moved too');
    assert.deepEqual({ ...mid, tdec: 0 }, { ...p0, tdec: 0 }, 'a sideways drag changes nothing else');
    await B.app('undoStep(-1); 0'); await P.waitForTimeout(500);
    assert.equal((await B.app(P0)).tdec, p0.tdec, 'one Undo puts it back');
    // Shift is ten times finer
    let c = await handle(B, 'lk'); await P.keyboard.down('Shift'); await P.mouse.move(c.x, c.y); await P.mouse.down(); await P.mouse.move(c.x + 60, c.y, { steps: 6 }); await P.mouse.up(); await P.keyboard.up('Shift'); await P.waitForTimeout(200);
    c = { d: (await handle(B, 'lk')).x }; assert.ok((await B.app(P0)).tdec > p0.tdec && (await B.app(P0)).tdec < p0.tdec * 1.2);
    // up and down: Bend and Tone level follow
    const s = await handle(B, 'ps'); await P.mouse.move(s.x, s.y); await P.mouse.down(); await P.mouse.move(s.x, s.y + 30, { steps: 5 }); await P.mouse.up(); await P.waitForTimeout(200);
    assert.ok((await B.app(P0)).bend < p0.bend);
    // double-click types; right-click is the slider's menu
    const k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); await P.locator('#shPlot .shtype input').fill('900'); await P.keyboard.press('Enter'); await P.waitForTimeout(200);
    assert.equal((await B.app(P0)).tdec, 900); assert.equal(await P.locator('#shPlot .shtype').count(), 0);
    const k2 = await handle(B, 'lk'); await P.mouse.click(k2.x, k2.y, { button: 'right' });
    assert.deepEqual(await P.locator('.sxmenu button').allTextContents(), ['Reset to default', 'Type a value…', 'Learn a MIDI knob for it']);
    await P.locator('.sxmenu button', { hasText: 'Reset' }).click(); assert.equal((await B.app(P0)).tdec, 320);
    // a change from outside (slider) redraws; noise shows with its level; another engine brings the waveform back
    await P.locator('#r_xtonenLev').evaluate(e => { e.value = 600; e.dispatchEvent(new Event('input', { bubbles: true })); }); await P.waitForTimeout(200);
    assert.ok(await P.locator('#shSvg .sh-noise').count() === 1 && await P.locator('#shPlot .shhit[data-h="nk"]').isVisible());
    assert.match(await P.locator('#shSvg').getAttribute('aria-label'), /noise level 60%/);
    await B.app('select(2); 0'); await P.waitForTimeout(400);
    assert.equal(await P.locator('#vShape').isVisible(), await B.app("V().engine === 'tone'"));
    await B.app("kit.voices[cur] = mkVoice('x', [{type:'sine'}]); afterVoiceSwap(); 0"); await P.waitForTimeout(400);
    assert.equal(await P.locator('#vShape').isVisible(), false); assert.ok(await P.locator('#wave').isVisible());
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('843x543 touch Flat grip: the Shape is in the waveform\'s box beside Level / Tune; a finger on a handle drags, a swipe off it scrolls; five rows stay', { skip, timeout: 180000 }, async () => {
  const B = await open(843, 543, true, flat), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(600);
    const r = await P.evaluate(() => { const q = id => document.getElementById(id).getBoundingClientRect(), dock = q('dock').top;
      return { inScreen: document.getElementById('vShape').parentNode.classList.contains('screen'), wave: q('wave').width, sh: q('vShape'), lv: q('vRows'),
        rows: [...document.querySelectorAll('#xSecs .sec:first-child .row')].filter(e => { const b = e.getBoundingClientRect(); return b.height && b.bottom <= dock + 0.5; }).length }; });
    assert.ok(r.inScreen && r.wave === 0, 'in place of the waveform'); assert.ok(r.sh.right <= r.lv.left && Math.abs(r.sh.top - r.lv.top) < 6, 'beside Level / Tune');
    assert.ok(r.rows >= 5, 'five rows above the pads: ' + r.rows);
    const a = await handle(B, 'lk'); assert.equal(a.w, 40);
    const cdp = await B.ctx.newCDPSession(P), tch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y, id: 1 }] });
    const drag = async (x, y, dx, dy) => { await tch('touchStart', x, y); for (let i = 1; i <= 10; i++){ await tch('touchMove', x + dx * i / 10, y + dy * i / 10); await P.waitForTimeout(30); } await tch('touchEnd'); await P.waitForTimeout(600); };
    const p0 = await B.app(P0), top = () => P.evaluate(() => document.getElementById('main').scrollTop);
    await drag(a.x, a.y, 80, 3);
    const p1 = await B.app(P0); assert.ok(p1.tdec > p0.tdec + 50, 'dragged: ' + p1.tdec); assert.equal(await top(), 0, 'the page stayed');
    await B.app('undoStep(-1); 0'); await P.waitForTimeout(500); assert.equal((await B.app(P0)).tdec, p0.tdec, 'one Undo');
    // a swipe up that starts off a handle scrolls the page and changes nothing
    const s = await P.locator('#vShape').boundingBox(); await drag(s.x + s.width * 0.8, s.y + 25, 0, -90);
    assert.ok(await top() > 20, 'scrolled: ' + await top()); assert.deepEqual(await B.app(P0), p0);
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('computer, review fixes: a text box lets go on a handle press, the type box goes with its pad, travel stops at the row\'s end', { skip, timeout: 180000 }, async () => {
  const B = await open(1440, 900, false), P = B.page;
  try {
    await P.waitForSelector('#shPlot .shhit[data-h="lk"]'); await P.waitForTimeout(600);
    const drag = async (id, dx) => { const a = await handle(B, id); await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x + dx, a.y, { steps: 6 }); await P.mouse.up(); await P.waitForTimeout(600); };
    // 1: the pad name doesn't keep the keys
    await P.locator('#vName').fill('Kik'); await P.waitForTimeout(600); const t0 = (await B.app(P0)).tdec;
    await drag('lk', 80); assert.notEqual(await P.evaluate(() => document.activeElement.id), 'vName');
    await P.keyboard.press('Control+z'); await P.waitForTimeout(500);
    assert.equal((await B.app(P0)).tdec, t0, 'Ctrl+Z undid the drag'); const nm = await P.locator('#vName').inputValue(); await P.keyboard.press('x'); assert.equal(await P.locator('#vName').inputValue(), nm, 'keys no longer type into the name');
    // ... and an open type box commits and closes
    let k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); await P.locator('#shPlot .shtype input').fill('900'); await drag('ps', 0);
    assert.equal(await P.locator('.shtype').count(), 0); assert.equal((await B.app(P0)).tdec, 900);
    // 2: another pad (Layers, then another engine or not) takes the box with it, and nothing is written
    const lay = await B.app("kit.voices.findIndex((v, i) => i && (!v.engine || v.engine === 'layers'))");
    await B.app(`if (${lay} < 0) kit.voices[2] = mkVoice('x', [{type:'sine'}]); 0`);
    k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); await P.locator('#shPlot .shtype input').fill('777');
    await B.app(`select(${lay < 0 ? 2 : lay}); 0`); await P.waitForTimeout(400);
    assert.equal(await P.locator('.shtype').count(), 0); await B.app('select(0); 0'); await P.waitForTimeout(400);
    assert.equal((await B.app(P0)).tdec, 900); assert.equal(await P.locator('.shtype').count(), 0);
    k = await handle(B, 'lk'); await P.mouse.dblclick(k.x, k.y); assert.equal(await P.locator('#shPlot .shtype input').count(), 1, 'typing works again'); await P.keyboard.press('Escape');
    // 4: 120 px past full, then 60 back: it answers at once (Tone level)
    const a = await handle(B, 'ls'); await P.mouse.move(a.x, a.y); await P.mouse.down(); await P.mouse.move(a.x, a.y - 120, { steps: 6 }); assert.equal((await B.app(P0)).tLev, 1);
    await P.mouse.move(a.x, a.y - 60, { steps: 4 }); assert.ok((await B.app(P0)).tLev < 0.7, 'back at once: ' + (await B.app(P0)).tLev); await P.mouse.up();
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('475x694 folded: no Shape, the waveform stays', { skip, timeout: 120000 }, async () => {
  const B = await open(475, 694, true, { ...flat, 'thunderplus-passport-v1': '1' });
  try {
    assert.equal(await B.page.locator('#vShape').isVisible(), false); assert.ok(await B.page.locator('#wave').isVisible());
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});
