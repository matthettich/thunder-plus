// MONO / POLY TRACKS sliders (build 886, owner: "the poly tracks slider moves when mono tracks is increased"): one fixed bar for both, the
// value held to today's limits. The real page, in Settings › Quick and Settings › Song (960x690, touch). Opt-in: TP_BROWSER_TESTS=1.
// Screenshots: /tmp/shots/886-*.png.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;

for (const [where, root] of [['quick', '#gsecQuick'], ['song', '.ssg']]) test(`track sliders (${where}): changing one count leaves the other thumb where it was; a bar stops at today's limit and says why`, { skip, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 960, height: 690, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1', 'thunderplus-menuhelp-v1': '1' } });
  // (the info line is checked with MENU HELP on in Song; Quick runs the limits with it off, the default, where only the value tip can say why)
  const help = where === 'song';
  const p = B.page, app = s => m.app(p, s), wait = t => p.waitForTimeout(t);
  try {
    await app(`setSong(freshSong(), ''); setMenuHelp(${help}); 0`);   // an empty song: hidden tracks hold nothing, so counts change without a question
    await app(`setView('tracker'); 0`); await p.click('#bSet'); await wait(800);
    if (where === 'song') { await p.getByRole('button', { name: 'Song settings' }).click(); await wait(800); }
    const bar = k => p.locator(`${root} input[type=range][data-fk="${k} TRACKS|range"]`);
    const row = k => p.locator(`${root} .tsr`).filter({ has: p.locator(`input[data-fk="${k} TRACKS|range"]`) });
    const info = k => row(k).locator('.tsi').textContent();
    const counts = () => app(`[polyFrom(), ntr() - polyFrom()]`);
    // the thumb's centre in page pixels, and the bar it runs on
    const thumb = k => bar(k).evaluate(r => { const b = r.getBoundingClientRect(); return { x: b.left + 4.5 + (+r.value - +r.min) / (+r.max - +r.min) * (b.width - 9), left: b.left, width: b.width, top: b.top, min: +r.min, max: +r.max, value: +r.value }; });
    const same = (a, b, what) => { for (const f of ['x', 'left', 'width']) assert.ok(Math.abs(a[f] - b[f]) < 0.5, `${what}: ${f} ${a[f]} -> ${b[f]}`); };
    const xOf = (t, v) => t.left + 4.5 + (v - t.min) / (t.max - t.min) * (t.width - 9);
    const answer = async () => { const h = p.getByRole('button', { name: 'Hide', exact: true }); if (await h.isVisible()) await h.click(); await wait(400); };
    await bar('POLY').scrollIntoViewIfNeeded(); await wait(200);
    for (const k of ['MONO', 'POLY']) { const t = await thumb(k); assert.equal(t.min, 1); assert.equal(t.max, 31, k + ': the fixed bar'); }

    // − and +
    for (const [k, other] of [['MONO', 'POLY'], ['POLY', 'MONO']]) for (const [name, d] of [['More', 1], ['More', 1], ['Less', -1]]) {
      const i = k === 'MONO' ? 0 : 1, was = await counts(), before = await thumb(other), own = await thumb(k);
      await row(k).getByRole('button', { name }).click(); await answer();
      assert.equal((await counts())[i], was[i] + d, k + ' ' + name); same(before, await thumb(other), `${k} ${name}: the ${other} thumb`);
      assert.ok(Math.sign((await thumb(k)).x - own.x) === d, k + ' thumb follows');
    }

    // a mouse drag, then a touch drag, of each bar
    const cdp = await B.ctx.newCDPSession(p);
    const touch = (type, x, y) => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: type === 'touchEnd' ? [] : [{ x, y }] });
    for (const how of ['mouse', 'touch']) for (const [k, other] of [['MONO', 'POLY'], ['POLY', 'MONO']]) {
      await bar(k).scrollIntoViewIfNeeded(); await wait(200);
      const i = k === 'MONO' ? 0 : 1, t = await thumb(k), to = t.value + (how === 'mouse' ? 5 : -3), y = t.top + (await bar(k).evaluate(r => r.getBoundingClientRect().height)) / 2;
      const before = await thumb(other);
      if (how === 'mouse') { await p.mouse.move(t.x, y); await p.mouse.down(); await p.mouse.move(xOf(t, to), y, { steps: 6 }); await wait(120); same(before, await thumb(other), k + ' dragging'); await p.mouse.up(); }
      else { await touch('touchStart', t.x, y); for (let n = 1; n <= 6; n++) await touch('touchMove', t.x + (xOf(t, to) - t.x) * n / 6, y); await wait(120); same(before, await thumb(other), k + ' dragging'); await touch('touchEnd'); }
      await answer();
      assert.equal((await counts())[i], to, `${how} drag of ${k}`); const after = await thumb(other);
      assert.equal(after.value, before.value); same({ ...before, top: 0 }, after, `${how} drag of ${k}: the ${other} thumb`);
    }
    // both bars: one left, one width, at any count; a count going from one digit to two does not resize its bar
    const bars = async () => { const a = await thumb('MONO'), b = await thumb('POLY'); assert.ok(Math.abs(a.left - b.left) < 0.5 && Math.abs(a.width - b.width) < 0.5, `bars ${a.left}/${a.width} and ${b.left}/${b.width}`); return a.width; };
    const widths = [];
    for (const [mono, poly] of [[8, 8], [24, 8], [9, 9], [10, 10], [1, 31]]) { await app(`setTracks(${mono}, ${poly}); buildProjKeep(); 0`); await wait(300); widths.push(await bars()); }
    assert.ok(Math.max(...widths) - Math.min(...widths) < 0.5, 'bar widths ' + widths);
    await app(`setTracks(8, 8); buildProjKeep(); 0`); await wait(300); await bar('POLY').scrollIntoViewIfNeeded();
    fs.mkdirSync('/tmp/shots', { recursive: true }); await p.screenshot({ path: `/tmp/shots/886-${where}.png` });

    const tipSays = async (why, num) => {
      const tip = p.locator('.sldtip'); assert.ok(await tip.isVisible(), 'the value tip is up'); assert.equal(await tip.textContent(), num + '\n' + why);
      const b = await tip.boundingBox(), v = p.viewportSize(); assert.ok(b.x >= 0 && b.y >= 0 && b.x + b.width <= v.width && b.y + b.height <= v.height, 'the tip is on screen ' + JSON.stringify(b));
    };

    // past a limit: held while still dragging, the line says why, the bar under the pointer does not move
    for (const [end, k] of [['most', 'MONO'], ['least', 'MONO'], ['most', 'POLY'], ['least', 'POLY']]) {
      await bar(k).scrollIntoViewIfNeeded(); await wait(200);
      const i = k === 'MONO' ? 0 : 1, other = k === 'MONO' ? 'POLY' : 'MONO';
      // (start each from 8 + 8, so there is room to drag both ways and the limits are 1 and 24)
      await app(`setTracks(8, 8); buildProjKeep(); 0`); if (where === 'song') assert.equal(await bar(k).count(), 1); await wait(400); await bar(k).scrollIntoViewIfNeeded();
      const t = await thumb(k), y = t.top + 2 + 4, limit = end === 'most' ? 24 : 1, past = end === 'most' ? t.left + t.width + 40 : t.left - 40, before = await thumb(other);
      await p.mouse.move(t.x, y); await p.mouse.down();
      for (let n = 1; n <= 5; n++) { await p.mouse.move(t.x + (past - t.x) * n / 5, y); const v = +(await bar(k).inputValue()); assert.ok(v >= 1 && v <= 24, `held: ${v}`); }
      await wait(250);
      const held = await thumb(k);
      assert.equal(held.value, limit, `${k} ${end}: held at the limit while dragging`); assert.equal((await counts())[i], 8, 'the song has not changed yet');
      assert.match(await info(k), end === 'most' ? /At the most/ : /At the least/);
      assert.equal(await row(k).locator('.tsi').isVisible(), help);
      await tipSays(end === 'most' ? `lower ${other} TRACKS for more` : 'at least one', `${limit} ${k.toLowerCase()}`);
      assert.equal(await row(k).locator('output').textContent(), `${limit} ${k.toLowerCase()}`);
      assert.ok(Math.abs(held.top - t.top) < 0.5 && Math.abs(held.left - t.left) < 0.5, `the bar under the pointer stays put (${t.top} -> ${held.top})`);
      same(before, await thumb(other), `${k} at the ${end}: the ${other} thumb`);
      if (end === 'most' && k === 'MONO') await p.screenshot({ path: where === 'song' ? '/tmp/shots/886-drag-limit.png' : '/tmp/shots/886-drag-limit-quick.png' });
      await p.mouse.up(); await answer();
      assert.equal((await counts())[i], limit, 'on release the count is the limit'); assert.match(await info(k), end === 'most' ? /At the most/ : /At the least/);
      same(before, await thumb(other), `${k} released at the ${end}: the ${other} thumb`);
    }

    // pushing on a limit already reached says why too, folded and unfolded
    for (const [w, h] of [[960, 690], [344, 748]]) {   // (folded last: the open menu is not placed again on a widening)
      await p.setViewportSize({ width: w, height: h }); await wait(600);
      for (const [k, other] of [['MONO', 'POLY'], ['POLY', 'MONO']]) for (const end of ['most', 'least']) {
        const mono = k === 'MONO', n = end === 'most' ? 24 : 1;
        await app(`setTracks(${mono ? n : 8}, ${mono ? 8 : n}); buildProjKeep(); 0`); await wait(300); await bar(k).scrollIntoViewIfNeeded(); await wait(200);
        const t = await thumb(k), y = t.top + 6;
        await p.mouse.move(t.x, y); await p.mouse.down(); await p.mouse.move(end === 'most' ? w - 1 : 1, y, { steps: 4 }); await wait(200);
        await tipSays(end === 'most' ? `lower ${other} TRACKS for more` : 'at least one', `${n} ${k.toLowerCase()}`);
        if (w === 344 && k === 'MONO' && end === 'most' && !help) await p.screenshot({ path: '/tmp/shots/886-tip-folded.png' });
        await p.mouse.up(); await wait(200); assert.equal(await p.locator('.sldtip').isVisible(), false);
      }
    }

    // the keys and the browser's own input are held too
    await app(`setTracks(8, 8); buildProjKeep(); 0`); await wait(400);
    assert.equal(await bar('MONO').evaluate(r => { r.value = '31'; r.dispatchEvent(new Event('input', { bubbles: true })); return r.value; }), '24');
    assert.match(await info('MONO'), /At the most/);
    assert.deepEqual(m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)), []);
  } finally { await B.close(); }
});
