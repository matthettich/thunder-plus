// AUTO MASTER AUDIT (build 755, owner 5 Dec): LEARN starts at once during playback (a lost start is sent again), the song's STOP ends a LEARN, the window
// draws at once when it is opened again, the Mixer's AUTO MASTER label opens on a double tap only, LEARN's stop button counts, and the tap that closes the
// window does not reach what is under it. Source pins always; the real-page runs (opt-in TP_BROWSER_TESTS=1, headless Chrome) drive the real window.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html'), kit = H.read('pump/ui/kit.js'), mst = H.read('pump/ui/master.js'), sw = H.read('sw.js');

test('source: PumpFX.hold says whether it posted, remembers a LEARN, and gives up on a native run unless the shell takes holds (build 769: caps.fxHold)', () => {
  const m = src.match(/    hold\(t, k, kind, a = 0, b = 0, c = 0, d = 0\)\{[\s\S]*?return true; \},/); assert.ok(m, 'hold');
  assert.match(m[0], /if \(!\(f && n\)\) return false;/); assert.match(m[0], /if \(NCON\(\) && \(tp\.nc \|\| !rt\) && !\(NC\(\)\.fxHoldOn && NC\(\)\.fxHoldOn\(\)\)\) return false;/, 'the native meter view takes a hold only with caps.fxHold');
  assert.match(m[0], /if \(kind === 3 && typeOf\(f\) === 'master'\)[\s\S]*?learnOn\.set\(lk, performance\.now\(\)\)[\s\S]*?learnOn\.delete\(lk\)/);
  assert.match(src, /endLearns\(\)\{[\s\S]*?this\.hold\([^)]*3, 2\)/, 'finish');
});
test('source: the song STOP ends a LEARN (not a quiet stop), and a new song forgets the old frames', () => {
  const m = src.match(/function tStop\(quiet\)\{[\s\S]*?\n\}\n/); assert.ok(m);
  assert.match(m[0], /if \(!quiet && !handing\) G\('auto master learn', \(\) => PumpFX\.endLearns\(\)\);/);
  assert.match(src, /function setSong\(s, msg\)\{[^\n]*PumpFX\.clearLast\(\)/);
});
test('source: a window opened again is handed the slot\'s last telemetry frame', () => {
  assert.match(src, /const last = lastFr\.get\(\(t >= NT \? 'M' : t\) \+ '\/' \+ s\.key\); if \(last\) queueMicrotask\(\(\) => \{ if \(subs\.has\(s\)\)[^\n]*cb\(Object\.assign\(\{rings:\[\]\}, last\)\)/);
  assert.match(src, /lastFr\.set\(lk, \{slot:fr\.slot, key:fr\.key, type:fr\.type, sr:fr\.sr, lat:fr\.lat, t:fr\.t\}\)/, 'no sound rings are kept');
});
test('source: the Mixer\'s AUTO MASTER label selects on a tap and opens on a second tap within 450 ms', () => {
  const m = src.match(/if \(tv === 'mixer' && y === 7\)\{ if \(x === 1\)\{[^\n]*/); assert.ok(m, 'the label\'s tap');
  assert.match(m[0], /dbl = mstTapT && now - mstTapT < 450 && c\.y === 7 && c\.mx === 1/); assert.match(m[0], /if \(dbl\)\{ mstTapT = 0; openMst\(\); \} else mstTapT = now; return;/);
  assert.ok(src.indexOf('let mstTapT = 0;') < src.indexOf('const gridDown = e =>'), 'declared before use');
  assert.match(src, /if \(tv === 'mixer'\)\{ if \(c\.y === 7 && c\.mx === 1\) return openMst\(\);/, 'Enter / EDIT on the selected label still opens it');
});
test('source (pump/ui/master.js): LEARN keeps a pending start, sends it again, counts, and says when no sound arrives', () => {
  assert.match(mst, /learnWant = \{at:performance\.now\(\), tries:1, seen:false\}/);
  assert.match(mst, /if \(lf\) learnWant = null;\n[^\n]*else if \(learnWant\)\{ if \(!learnWant\.seen && performance\.now\(\) - learnWant\.at > 150\)\{[^\n]*ui\.hold\(3, 1\)/);
  assert.match(mst, /learning = lf \|\| !!learnWant;/);
  assert.match(mst, /if \(learnWant\.tries >= 4\)\{[^\n]*LEARN did not start/); assert.match(mst, /learnBtn\.label = learning \? 'STOP ' \+ clock\(learnSec\)/);
  assert.match(mst, /NO SOUND YET/); assert.ok(mst.includes('PLAY THE SONG TO SEE THE DISPLAY')); assert.match(mst, /animating\(\)\{ return learning \|\|/);
  assert.match(mst, /const ok = ui\.hold\(3, 1\);[\s\S]*?if \(ok === false\)/, 'a refused hold is said, not shown as learning');
});
test('source (pump/ui/kit.js): the closing tap is swallowed; hold returns the host\'s answer', () => {
  assert.match(kit, /hold\(kind, a = 0, b = 0, c = 0, d = 0\)\{ return FX\.hold\(/);
  assert.match(kit, /function swallowAfterClose\(r, pid, down\)\{[\s\S]*?\['pointerup', 'pointercancel', 'mousedown', 'mouseup', 'click', 'dblclick', 'auxclick'\][\s\S]*?stopImmediatePropagation\(\)/);
  assert.match(kit, /if \(this\.ptrDown \|\| t0 - \(this\.upAt \|\| -1e9\) < 500\) swallowAfterClose\(this\.el\.getBoundingClientRect\(\), this\.ptrId, !!this\.ptrDown\)/);
  assert.match(kit, /this\.ptrDown = true; this\.ptrId = e\.pointerId;/); assert.match(kit, /this\.upAt = performance\.now\(\); this\.ptrDown = false;/);
});
test('source: the vendored files carry new ?v= numbers in the page and the service worker (kit 13 since build 856, master 5 since build 769), build 755 or later', () => {
  assert.match(src, /pump\/ui\/kit\.js\?v=13/); assert.match(src, /pump\/ui\/master\.js\?v=5/); assert.match(sw, /pump\/ui\/kit\.js\?v=13/); assert.match(sw, /pump\/ui\/master\.js\?v=5/);
  const b = +src.match(/const BUILD = (\d+);/)[1]; assert.ok(b >= 755, 'build 755 or later (later builds stack on it)'); assert.match(sw, new RegExp('thunderplus-v' + b)); assert.match(sw, new RegExp('seq-core\\.js\\?v=' + b + '-')); assert.match(src, /\n  \[755, '5 Dec', \[/);
});

// ---------------------------------------------------------------- the real page (computer 1300x850; touch for the closing tap)
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 };
const MK = `mstPumpSlots().find(k => S.mfx[k].type === 'pmaster')`;
async function rig(o = {}) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1300, height: 850, ...o }), P = B.page, ev = s => app(P, s);
  const learnBtn = async () => JSON.parse(await ev(`(() => { const w = PumpUI.windows()[0]; if (!w) return 'null'; const b = w.controls.find(c => c.label && /LEARN|STOP/.test(c.label)); const r = w.cv.getBoundingClientRect();
    return JSON.stringify({ label: b.label, x: r.left + (b.r.x + b.r.w / 2) * w.scale, y: r.top + (b.r.y + b.r.h / 2) * w.scale }); })()`));
  const press = async () => { const b = await learnBtn(); await P.mouse.click(b.x, b.y); };
  return { B, P, ev, learnBtn, press };
}
// every phold the master node is sent (kind, a), and optionally the first `drop` LEARN starts lost on the way
const dedupe = a => a.filter((p, i) => !(i && p[0] === a[i - 1][0] && p[1] === a[i - 1][1]));   // (a start sent again by the window's retry is the same start)
const spy = (ev, drop = 0) => ev(`(() => { const n = rt.mfx; window.__ph = []; window.__drop = ${drop}; const o = n.port.postMessage.bind(n.port);
  n.port.postMessage = m => { if (m && m.phold){ window.__ph.push([m.phold.kind, m.phold.a]); if (m.phold.kind === 3 && m.phold.a === 1 && window.__drop > 0){ window.__drop--; return; } } return o(m); }; return 1; })()`);

// the learn counter ticks when the audio thread reports: poll the button (up to 8 s) instead of a fixed wait, so a slow runner does not fail it; the label must still show a count
const waitCount = async (P, learnBtn, ms = 8000) => { const t0 = Date.now(); let l = await learnBtn(); while (!/^STOP 0:0[1-9]/.test(l.label) && Date.now() - t0 < ms) { await P.waitForTimeout(200); l = await learnBtn(); } return l; };
test('in a real page: LEARN pressed during playback starts at once, and a start lost on the way is sent again', opt, async () => {
  const { B, P, ev, learnBtn, press } = await rig();
  try {
    await ev(`tStart('song', {row: 0})`); await P.waitForTimeout(1200); await ev(`openMst()`); await P.waitForTimeout(1000);
    await spy(ev, 1);   // the first start never arrives
    await press();
    const l = await waitCount(P, learnBtn); assert.match(l.label, /^STOP 0:0[1-9]/, 'listening, and counting: ' + l.label);
    const starts = JSON.parse(await ev(`JSON.stringify(window.__ph.filter(p => p[0] === 3 && p[1] === 1))`)); assert.ok(starts.length >= 2, 'the start was sent again: ' + starts.length);
    assert.equal(await ev(`PumpFX.learning(NT, ${MK})`), true);
  } finally { await B.close(); }
});
test('in a real page: after switching an old song to pump mastering, LEARN during playback listens (the 5 Dec bug)', opt, async () => {
  const { B, P, ev, learnBtn, press } = await rig();
  try {
    await ev(`(() => { S.mstPump = false; S.mst.on = true; S.mfx = normFxSlots([]); saveSong(); draw(); return 1; })()`);
    await ev(`tStart('song', {row: 0})`); await P.waitForTimeout(1200);
    ev(`mstToPump()`); await P.waitForTimeout(400); await P.locator('button', { hasText: /^Switch$/ }).first().click(); await P.waitForTimeout(400);
    await press();
    assert.match((await waitCount(P, learnBtn)).label, /^STOP 0:0[1-9]/);
  } finally { await B.close(); }
});
test('in a real page: the song\'s STOP finishes a LEARN, window open or closed', opt, async () => {
  const { B, P, ev, learnBtn, press } = await rig();
  try {
    await ev(`tStart('song', {row: 0})`); await P.waitForTimeout(1000); await ev(`openMst()`); await P.waitForTimeout(800); await spy(ev);
    await press(); await P.waitForTimeout(800); assert.match((await learnBtn()).label, /^STOP/);
    await ev(`tStop()`); await P.waitForTimeout(300);
    assert.deepEqual(dedupe(JSON.parse(await ev(`JSON.stringify(window.__ph)`))), [[3, 1], [3, 2]], 'the start, then the finish from STOP');
    await P.waitForTimeout(1200); assert.match((await learnBtn()).label, /LEARN$/, 'the button is back');
    // window closed: LEARN started from the API, then STOP
    await ev(`PumpUI.closeAll()`); await ev(`window.__ph = []`); await ev(`PumpFX.hold(NT, ${MK}, 3, 1)`); await ev(`tStart('song', {row: 0})`); await P.waitForTimeout(900);
    assert.equal(await ev(`PumpFX.learning(NT, ${MK})`), true); await ev(`tStop()`); await P.waitForTimeout(200);
    assert.equal(await ev(`PumpFX.learning(NT, ${MK})`), false); assert.deepEqual(dedupe(JSON.parse(await ev(`JSON.stringify(window.__ph)`))), [[3, 1], [3, 2]]);
    // a quiet stop (a restart, a song change) leaves a LEARN alone
    await ev(`window.__ph = []`); await ev(`PumpFX.hold(NT, ${MK}, 3, 1)`); await ev(`tStop(true)`); assert.deepEqual(dedupe(JSON.parse(await ev(`JSON.stringify(window.__ph)`))), [[3, 1]]);
  } finally { await B.close(); }
});
test('in a real page: a window opened again draws at once even when no new telemetry arrives', opt, async () => {
  const { B, P, ev } = await rig();
  try {
    await ev(`openMst()`); await P.waitForTimeout(1500); await ev(`PumpUI.closeAll()`);
    // the audio thread sends nothing new (a sleeping engine): the window must not be left blank
    await ev(`(() => { const n = rt.mfx, o = n.port.postMessage.bind(n.port); n.port.postMessage = m => (m && m.ptel && m.ptel.on) ? undefined : o(m); return 1; })()`);
    await ev(`openMst()`); await P.waitForTimeout(1200);
    const px = JSON.parse(await ev(`(() => { const w = PumpUI.windows()[0], c = w.cv, g = c.getContext('2d'), s = w.scale * (c.width / (w.W * w.scale)), d = w.h && 0;
      const i = g.getImageData(0, 0, c.width, c.height).data; const k = c.width / w.W; const x0 = Math.round(60 * k), x1 = Math.round(700 * k), y0 = Math.round(120 * k), y1 = Math.round(300 * k); const seen = new Set();
      for (let y = y0; y < y1; y += 3) for (let x = x0; x < x1; x += 3){ const o = (y * c.width + x) * 4; seen.add(i[o] + ',' + i[o + 1] + ',' + i[o + 2]); } return JSON.stringify(seen.size); })()`));
    assert.ok(px > 40, 'the display holds the curve, the legend and the grid (distinct colours: ' + px + ')');
  } finally { await B.close(); }
});
test('in a real page: the Mixer\'s AUTO MASTER label selects on one tap and opens on a double tap', opt, async () => {
  const { B, P, ev } = await rig();
  try {
    await ev(`go('mixer'); draw(); 0`); await P.waitForTimeout(500);
    const cell = P.locator('.mstc').first(); await cell.click(); await P.waitForTimeout(150);
    assert.equal(await ev(`PumpUI.windows().length`), 0, 'a single tap opens nothing'); assert.equal(await ev(`cs.mixer.y === 7 && cs.mixer.mx === 1`), true, 'it selects the label');
    await P.waitForTimeout(700); await P.locator('.mstc').first().click(); await P.waitForTimeout(150); assert.equal(await ev(`PumpUI.windows().length`), 0, 'two slow taps are two selections');
    await P.locator('.mstc').first().dblclick(); await P.waitForTimeout(400); assert.equal(await ev(`PumpUI.windows().length`), 1, 'a double-click opens it');
  } finally { await B.close(); }
});
test('in a real page (touch): the tap that closes the window does not reach the button under it', opt, async () => {
  for (const kind of ['touch', 'mouse']) {
    const { B, P, ev } = await rig({ mobile: kind === 'touch' });
    try {
      await ev(`openMst()`); await P.waitForTimeout(1000);
      const pos = JSON.parse(await ev(`(() => { const w = PumpUI.windows()[0], b = w.closeBtn, r = w.cv.getBoundingClientRect(); return JSON.stringify([r.left + (b.r.x + b.r.w / 2) * w.scale, r.top + (b.r.y + b.r.h / 2) * w.scale]); })()`));
      await P.evaluate(([x, y]) => { const b = document.createElement('button'); b.style.cssText = 'position:fixed;z-index:5;left:' + (x - 40) + 'px;top:' + (y - 20) + 'px;width:80px;height:40px'; window.__pr = [];
        for (const n of ['mousedown', 'mouseup', 'click', 'pointerdown', 'pointerup']) b.addEventListener(n, () => window.__pr.push(n)); b.id = 'probe'; document.body.append(b); }, pos);
      if (kind === 'touch') await P.touchscreen.tap(pos[0], pos[1]); else await P.mouse.click(pos[0], pos[1]);
      await P.waitForTimeout(700);
      assert.equal(await ev(`PumpUI.windows().length`), 0, kind + ': the window closed');
      assert.deepEqual(await P.evaluate(() => window.__pr), [], kind + ': nothing reached the button under the ✕');
      await P.waitForTimeout(300); await P.mouse.click(pos[0], pos[1]);   // later taps there are the app's again
      assert.ok((await P.evaluate(() => window.__pr)).includes('click'), kind + ': a later tap passes');
    } finally { await B.close(); }
  }
});
