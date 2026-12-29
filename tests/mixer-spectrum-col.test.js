// MIXER SPECTRUM COLUMN (owner, 29 Dec): on computers the master spectrum is a column at the right of the Mixer. Collapsed by default to a narrow strip; one click opens it, one closes it,
// kept per device (thunderplus-mixspec-v1). Phones have none. Closed, nothing is drawn. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = require('./helpers').read('index.html');
test('source: a per-device key, a control in the tracker screen, and the one spectrum', () => {
  assert.match(src, /'thunderplus-mixspec-v1'/);
  assert.match(src, /<button type="button"[^>]*id="tMixSpec"/);
  assert.equal(src.match(/function stageSpec\(/g).length, 1);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs', path.join(__dirname, '../node_modules/playwright/index.mjs')].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = {'thunderplus-platform-v1':'mobile', 'thunderplus-mobile-chains-v1':'1', 'thunderplus-mobile-waves-v1':'1'}, desk = {'thunderplus-platform-v1':'desktop'};
async function open(w, h, storage, mobile){
  process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
  const B = await boot({width:w, height:h, storage, mobile, dpr:mobile ? 2 : 1});
  const ev = s => app(B.page, s), wait = ms => B.page.waitForTimeout(ms || 500);
  await ev('loadElectro(); 0'); await wait(1200);
  const tracks = async n => { await ev(`setTracks(${Math.ceil(n / 2)}, ${Math.floor(n / 2)}); setView('tracker'); go('mixer'); draw(); 0`); await wait(900); };
  const ok = () => assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  return {...B, ev, wait, tracks, ok};
}
// The pane, the strips' span, the control and the spectrum.
const read = t => t.page.evaluate(() => window.__seqTest.ev(`(() => { const box = e => e.getBoundingClientRect(), sc = box(scr), g = box(grid), th = [...grid.querySelector(':scope > .ln').querySelectorAll('.th')].map(box),
  b = document.getElementById('tMixSpec'), br = b && box(b), st = $('tStage'), cv = box($('tStageC')), sr = box(st);
  return {shown:!!br && br.width > 0 && br.height > 0, bw:br ? br.width : 0, bh:br ? br.height : 0, bRight:br ? sc.right - br.right : -1, bx:br ? br.x + br.width / 2 : 0, by:br ? br.y + br.height / 2 : 0, expanded:b && b.getAttribute('aria-expanded'),
    paneW:sc.width, paneH:sc.height, gridW:g.width, gridRight:g.right, strips:th.length ? th[th.length - 1].right - th[0].left : 0, stripsRight:th.length ? th[th.length - 1].right : 0, n:mixN, first:mixL,
    spec:!st.hidden && stgKindNow === 'spec', kind:stgKindNow, cw:st.hidden ? 0 : cv.width, ch:st.hidden ? 0 : cv.height, stLeft:sr.left, stRight:sr.right, bLeft:br ? br.left : 0, key:localStorage.getItem('thunderplus-mixspec-v1')}; })()`));
const press = async t => { const a = await read(t); await t.page.mouse.click(a.bx, a.by); await t.wait(900); return read(t); };
// The strips fill the grid's width.
const filled = (a, what) => assert.ok(a.stripsRight <= a.gridRight + 0.5 && a.stripsRight >= a.gridRight - 24, what + ' ' + JSON.stringify(a));
function closed(a, what){
  const m = what + ' ' + JSON.stringify(a);
  assert.ok(a.shown && a.bw >= 24 && a.bw <= 40 && a.bh >= a.paneH - 2 && Math.abs(a.bRight) <= 1, 'a narrow strip at the right ' + m);
  assert.ok(!a.spec && a.kind === '' && a.expanded === 'false', 'closed ' + m);
  assert.ok(a.gridW >= a.paneW - 60, 'the grid has the pane ' + m); filled(a, what);
}
function opened(a, was, what){
  const m = what + ' ' + JSON.stringify(a);
  assert.ok(a.spec && a.cw >= 140 && a.ch >= 150 && a.expanded === 'true', 'the spectrum is there ' + m);
  assert.ok(a.strips < was.strips - 100, 'the strips are narrower ' + m); filled(a, what);
  assert.ok(a.stLeft >= a.gridRight && a.stRight <= a.bLeft + 0.5, 'beside the strips, not over them or the control ' + m);
}
// Counts the spectrum's draws over a stretch of playing and redrawing.
async function draws(t){
  await t.ev('window.__spec = 0; if (!window.__specWrap){ const f = stageSpec; stageSpec = (...a) => { window.__spec++; return f(...a); }; window.__specWrap = 1; } 0');
  await t.ev("tStart('song', {row:0}); 0"); await t.wait(900); await t.ev('draw(); stageLayout(); stageCanvas(true); 0'); await t.wait(400); await t.ev('tStop(true); draw(); 0'); await t.wait(400);
  return t.ev('window.__spec');
}
for (const [w, h] of [[1280, 720], [1920, 1080]]) test(`computer ${w}x${h}: closed by default, one click opens and closes, the choice is kept over a reload, nothing drawn while closed`, {skip, timeout:400000}, async () => {
  const t = await open(w, h, desk);
  try {
    await t.tracks(8); const a = await read(t); closed(a, 'default'); assert.equal(a.key, null); assert.equal(a.n, 8);
    assert.equal(await draws(t), 0, 'closed: the spectrum is not drawn');
    const b = await press(t); opened(b, a, 'one click'); assert.equal(b.key, 'open'); assert.equal(b.n, 8);
    assert.ok(await draws(t) > 0, 'open: drawn');
    t.page.removeAllListeners('dialog'); t.page.on('dialog', d => d.accept().catch(() => {}));   // (the app asks before leaving with changes)
    await t.page.reload(); await t.wait(2500); await (await import('./sweep/ui-lib.mjs')).dismissTour(t.page); await t.ev('loadElectro(); 0'); await t.wait(1200); await t.tracks(8);
    const r = await read(t); opened(r, a, 'after a reload');
    const c = await press(t); closed(c, 'one click closes'); assert.equal(c.key, 'closed'); assert.ok(Math.abs(c.strips - a.strips) < 1, 'the strips are back');
    assert.equal(await draws(t), 0, 'closed again: not drawn');
    if (w > 1280){ t.ok(); return; }   // (the rest once is enough: it is slow headless)
    await t.tracks(32); await press(t); const m = await read(t); assert.ok(m.spec && m.n < 32 && m.n >= 4, 'more tracks than fit: a window ' + JSON.stringify(m)); filled(m, '32 tracks');
    await t.ev('cs.mixer.y = 1; for (let i = 0; i < 40; i++) move(1, 0); 0'); await t.wait(); const e = await read(t); assert.equal(e.first + e.n, 32, 'the cursor reaches the last strip');
    // the column is the Mixer's alone, and STAGE off does not take it away
    await t.ev("go('phrase'); 0"); await t.wait(900); let p = await read(t); assert.ok(!p.shown && p.kind !== 'spec', 'not on PHRASE ' + JSON.stringify(p));
    await t.ev("setStage('off'); go('mixer'); 0"); await t.wait(900); p = await read(t); assert.ok(p.shown && p.spec, 'STAGE off: the column is its own ' + JSON.stringify(p));
    t.ok();
  } finally { await t.close(); }
});
for (const [name, w, h, extra] of [['folded', 475, 694, {}], ['unfolded Current', 932, 778, {}], ['unfolded Flex', 932, 778, {'thunderplus-unfold-v1':'flex'}], ['unfolded Flat grip', 932, 778, {'thunderplus-unfold-v1':'flatgrip'}]])
  test(`phone ${name}: no column, even with it stored open`, {skip, timeout:60000}, async () => {
    const t = await open(w, h, {...mob, ...extra, 'thunderplus-mixspec-v1':'open'}, true);
    try { await t.tracks(8); const a = await read(t); assert.ok(!a.shown && !a.spec, JSON.stringify(a)); assert.ok(a.gridW >= a.paneW - 40, JSON.stringify(a)); t.ok(); }
    finally { await t.close(); }
  });
