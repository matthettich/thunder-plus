// COMPACT SYNTH HEADER (owner, 23 Dec 2026: the pad header took the whole phone screen). Mobile setup only; the desktop layout is as it was.
// Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: one CSS block scoped to the Mobile setup; layer ⋯, pinned strip and pad rows are in the page', () => {
  const css = src.match(/\/\* COMPACT SYNTH HEADER \(owner, 23 Dec[\s\S]*?\/\* END COMPACT SYNTH HEADER \*\//);
  assert.ok(css);
  assert.match(css[0], /#lMore, #synPin\{display:none\}/);
  assert.doesNotMatch(css[0], /#[0-9a-fA-F]{6}\b/, 'skin variables only');
  assert.match(src, /id="lMore" aria-haspopup="menu" aria-label="Layer menu"/);
  assert.match(src, /<div id="synPin">/);
  assert.match(src, /thunderplus-padrows-v1/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const mob = extra => ({ 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', ...extra });
async function open(width, height, storage = mob(), touch = true) {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width, height, storage, ...(touch ? { mobile: true, dpr: 2 } : {}) });
  await m.app(B.page, `setView('synth'); cur = 14; setEngine('layers'); { const v = kit.voices[cur]; v.layers[0].on = true; v.layers[1].on = true; v.sel = 0; } refreshAll(); 0`); await B.page.waitForTimeout(1200);
  return { B, p: B.page, app: s => m.app(B.page, s), errors: () => m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)) };
}
const measure = p => p.evaluate(() => {
  const box = s => { const e = document.querySelector(s); return e && e.getClientRects().length ? e.getBoundingClientRect().toJSON() : null; };
  const dock = box('#dock');
  return { hdr: box('.synhdr'), screen: box('.screen'), strip: box('#strip'), lhead: box('#layerCard>header'), dock, over: document.getElementById('main').scrollWidth - document.getElementById('main').clientWidth,
    rows: [...document.querySelectorAll('#secs input[type=range]')].filter(i => i.getClientRects().length && i.closest('.row').getBoundingClientRect().bottom <= dock.top + .5).length,
    small: [...document.querySelectorAll('.synhdr button, .synhdr #vName, #strip button, #layerCard>header button, #secTabs button, .vcell')].filter(e => e.getClientRects().length && e.getBoundingClientRect().height < 39.5).map(e => e.id || e.textContent),
    shown: ['vName', 'vPlay', 'vAud', 'vMore', 'vEngBtn', 'vPre', 'vKindSeg', 'layHead', 'lOn', 'bLoad', 'bRecSmp', 'lRand', 'lCopy', 'lClear', 'lMore'].filter(i => { const e = document.getElementById(i); return !!e && !!e.getClientRects().length; }),
    padfold: document.querySelector('.padfold').previousElementSibling.id, open: document.querySelector('.padfold').classList.contains('open') };
});
for (const [w, h, pp] of [[480, 701, '0'], [416, 657, '0'], [380, 850, '0'], [380, 850, '1']]) {
  test(`folded ${w}x${h}${pp === '1' ? ' (passport)' : ''}: short header, one-row layers and layer header, 40 px targets`, { skip, timeout: 120000 }, async () => {
    const t = await open(w, h, mob({ 'thunderplus-passport-v1': pp }));
    try {
      const m = await measure(t.p);
      assert.ok(m.hdr.height <= 220, 'header height ' + m.hdr.height);
      assert.ok(Math.abs(m.screen.height - 60) <= 1 && Math.abs(m.screen.width - w) <= 1, 'waveform strip ' + JSON.stringify(m.screen));
      assert.ok(m.strip.height <= 45 && m.lhead.height <= 45, 'one row each: ' + m.strip.height + ' / ' + m.lhead.height);
      assert.equal(m.over, 0, 'no sideways scroll');
      assert.deepEqual(m.small, []);
      assert.deepEqual(m.shown, ['vName', 'vPlay', 'vAud', 'vMore', 'vEngBtn', 'vPre', 'lOn', 'bLoad', 'lRand', 'lMore']);
      assert.deepEqual([m.padfold, m.open], ['fxWrap', false], 'the Pad fold is below the engine card, closed');
      if (w === 480) assert.ok(m.rows >= 3, 'layer sliders above the pads: ' + m.rows);
      assert.equal(await t.p.locator('#vMore').textContent(), '⋯'); assert.equal(await t.p.getAttribute('#vMore', 'aria-label'), 'Pad menu');
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
}
for (const [w, h, fg] of [[960, 690, '1'], [960, 690, '0'], [843, 700, '1'], [843, 700, '0'], [700, 900, '0']]) {
  test(`unfolded ${w}x${h}, Flat grip ${fg === '1' ? 'on: controls in the top bar, Engine + Preset' : 'off: one control row'}, then waveform + Level + Tune`, { skip, timeout: 120000 }, async () => {
    const t = await open(w, h, mob({ 'thunderplus-unfold-v1': fg }));
    try {
      const m = await measure(t.p);
      // design step 3 (24 Dec): in Flat grip name / Play / Audition / ⋯ are in the top bar, and the header is Engine + Preset over a 104 px waveform with Level over Tune
      assert.ok(m.hdr.height <= (fg === '1' ? 165 : 120), 'header height ' + m.hdr.height);
      assert.equal(m.over, 0); assert.deepEqual(m.small, []);
      assert.ok(m.shown.includes('bRecSmp') && m.shown.includes('lMore') && !m.shown.includes('vKindSeg') && !m.shown.includes('lCopy'), m.shown.join());
      const tops = await t.p.evaluate(() => ['vName', 'vPlay', 'vAud', 'vEngBtn', 'vPre', 'vMore'].map(i => Math.round(document.getElementById(i).getBoundingClientRect().top)));
      if (fg === '1'){ assert.equal(new Set([tops[0], tops[1], tops[2], tops[5]]).size, 1, 'top bar: ' + tops); assert.equal(tops[3], tops[4], 'Engine and Preset share row two: ' + tops); assert.ok(tops[3] > tops[0] + 39); }
      else assert.equal(new Set(tops).size, 1, 'one row: ' + tops);
      if (w === 960) {
        const vis = await t.p.evaluate(() => { const d = document.getElementById('dock').getBoundingClientRect().top; return [...document.querySelectorAll('#secs .sec>h3')].filter(e => e.getClientRects().length && e.getBoundingClientRect().bottom < d).map(e => e.textContent); });
        assert.ok(vis.includes('Source') && vis.includes('Pitch'), 'Source and Pitch above the pads: ' + vis);
      }
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
}
test('folded: pinned strip, ⋯ menus (One-shot | Held, Pad rows), drag cells', { skip, timeout: 180000 }, async () => {
  const t = await open(480, 701), p = t.p;
  try {
    const pin = () => p.evaluate(() => ({ on: !!document.querySelector('#synPin .pinbar').getClientRects().length, top: document.querySelector('.synhdr').getBoundingClientRect().top }));
    const a = await pin(); assert.equal(a.on, false);
    await p.evaluate(() => { document.getElementById('main').scrollTop = 420; }); await p.waitForTimeout(400);
    let b = await pin(); assert.equal(b.on, true); assert.ok(Math.abs(b.top - (a.top - 420)) <= 1, 'the strip shifts nothing');
    assert.match(await p.textContent('#pinName'), /^Pad 0E · /);
    assert.equal((await p.locator('#synPin .pinbar').boundingBox()).height, 48);
    const aud = await p.getAttribute('#vAud', 'aria-pressed'); await p.click('#pinAud'); await p.waitForTimeout(200);
    assert.notEqual(await p.getAttribute('#vAud', 'aria-pressed'), aud); assert.equal(await p.getAttribute('#pinAud', 'aria-pressed'), await p.getAttribute('#vAud', 'aria-pressed'));
    await p.evaluate(() => { document.getElementById('main').scrollTop = 0; }); await p.waitForTimeout(400); assert.equal((await pin()).on, false);
    // Pad ⋯
    const held = await t.app('isSyn(cur)');
    await p.click('#vMore'); await p.waitForTimeout(200);
    await p.locator('.sxmenu .sxseg button', { hasText: held ? 'One-shot' : 'Held' }).click(); await p.waitForTimeout(400);
    assert.equal(await t.app('isSyn(cur)'), !held); assert.equal(await p.getAttribute('#vNum', 'data-kind'), held ? 'One-shot' : 'Held');
    const h2 = (await p.locator('#dock').boundingBox()).height;
    await p.click('#vMore'); await p.locator('.sxmenu .sxseg button', { hasText: /^1$/ }).click(); await p.waitForTimeout(300);
    const one = await p.evaluate(() => { const d = document.getElementById('dock').getBoundingClientRect(), s = document.querySelector('#pads .pad.sel').getBoundingClientRect(); return { h: d.height, in: s.top >= d.top - .5 && s.bottom <= d.bottom + .5, st: localStorage.getItem('thunderplus-padrows-v1') }; });
    assert.ok(one.h < h2 - 40 && one.in && one.st === '1', JSON.stringify(one));
    // the layer ⋯
    await p.click('#lMore'); await p.waitForTimeout(200);
    assert.deepEqual(await p.$$eval('.sxmenu button', x => x.map(e => e.textContent)), ['Record…', 'Copy layer', 'Paste layer', 'Clear layer']);
    await p.keyboard.press('Escape');
    // Level: a sideways drag moves it, the fill follows, a double tap types
    const box = await p.locator('#vRows .vcell').first().boundingBox(), v0 = await t.app('V().level');
    await p.mouse.move(box.x + box.width / 2, box.y + 20); await p.mouse.down(); await p.mouse.move(box.x + box.width / 2 - 50, box.y + 20, { steps: 5 }); await p.mouse.up();
    assert.ok(await t.app('V().level') < v0, 'dragged down');
    assert.equal(await p.evaluate(() => parseFloat(document.querySelector('.vcell').style.getPropertyValue('--p'))), await p.evaluate(() => document.getElementById('r_vlevel').value / 10));
    await p.waitForTimeout(500); await p.touchscreen.tap(box.x + 30, box.y + 20); await p.waitForTimeout(100); await p.touchscreen.tap(box.x + 30, box.y + 20); await p.waitForTimeout(300);
    assert.equal(await p.locator('.vcell input.vtype').count(), 1, 'double tap types'); await p.keyboard.press('Escape');
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
test('every engine shows its card without sideways scroll', { skip, timeout: 180000 }, async () => {
  const t = await open(380, 850);
  try {
    for (const js of [`setEngine('tone')`, `setEngine('bass')`, `setEngine('sf')`, `setEngine('layers'); V().layers[0] = freshLayer(); V().layers[0].type = 'ymopm'; refreshAll()`, `V().layers[0].type = 'sample'; refreshAll()`]) {
      await t.app(js + '; 0'); await t.p.waitForTimeout(700);
      assert.equal(await t.p.evaluate(() => document.getElementById('main').scrollWidth - document.getElementById('main').clientWidth), 0, js);
    }
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
test('folding, unfolding and Mobile / Desktop move things and put them back; the computer has its own layout', { skip, timeout: 180000 }, async () => {
  const t = await open(480, 701), p = t.p;
  try {
    const st = () => p.evaluate(() => ({ fold: document.querySelector('.padfold').previousElementSibling.id, more: document.getElementById('vMore').textContent, lab: document.getElementById('vMore').getAttribute('aria-label'), lm: !!document.getElementById('lMore').getClientRects().length, pin: !!document.getElementById('synPin').getClientRects().length, head: !!document.getElementById('layHead').getClientRects().length }));
    await p.setViewportSize({ width: 960, height: 690 }); await p.waitForTimeout(800);
    assert.deepEqual(await st(), { fold: 'fxWrap', more: 'Pad ⋯', lab: null, lm: true, pin: false, head: false });
    await p.setViewportSize({ width: 480, height: 701 }); await p.waitForTimeout(800);
    assert.equal((await st()).more, '⋯');
    await p.setViewportSize({ width: 1440, height: 900 }); await t.app(`setPlatform('desktop'); 0`); await p.waitForTimeout(800);
    assert.deepEqual(await st(), { fold: 'layerWrap', more: 'Pad ⋯', lab: null, lm: false, pin: false, head: true });   // design step 4: the computer's Pad line is under the engine's card
    assert.equal(await p.evaluate(() => ['lCopy', 'lClear', 'bRecSmp'].every(i => !!document.getElementById(i).getClientRects().length)), true);
    await t.app(`setPlatform('mobile'); 0`); await p.setViewportSize({ width: 480, height: 701 }); await p.waitForTimeout(800);
    assert.deepEqual([(await st()).fold, (await st()).more], ['fxWrap', '⋯']);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
test('folded 416x657: ⋯ menu items are finger sized and the menus fit; off layers are not faded; an engine card’s ? is a square', { skip, timeout: 120000 }, async () => {
  const t = await open(416, 657), p = t.p;
  try {
    assert.deepEqual(await p.$$eval('#strip .lcell.off', x => [...new Set(x.map(e => getComputedStyle(e).opacity))]), ['1']);
    for (const id of ['#vMore', '#lMore']) {
      await p.click(id); await p.waitForTimeout(300);
      const m = await p.evaluate(() => { const e = document.querySelector('.sxmenu'), r = e.getBoundingClientRect(); return { top: r.top, bottom: r.bottom, h: innerHeight, scroll: getComputedStyle(e).overflowY, min: Math.min(...[...e.querySelectorAll('button')].map(b => b.getBoundingClientRect().height)) }; });
      assert.ok(m.min >= 39.5 && m.top >= 0 && m.bottom <= m.h && m.scroll === 'auto', id + ' ' + JSON.stringify(m));
      await p.keyboard.press('Escape'); await p.waitForTimeout(200);
    }
    await t.app(`setEngine('bass'); 0`); await p.waitForTimeout(700);
    const q = await p.locator('#bassCard .aboutbtn').boundingBox(), r = await p.locator('#bassRand').boundingBox();
    assert.ok(Math.abs(q.width - 40) <= 1 && Math.abs(q.height - 40) <= 1 && Math.abs(q.y - r.y) <= 1, JSON.stringify([q, r]));   // design step 2 (24 Dec): no card header; ? Random Init are 40 px beside the first heading
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
test('narrow widths (320, 360 folded; 600, 650 unfolded): every header control, ⋯ included, stays on screen', { skip, timeout: 240000 }, async () => {
  const t = await open(320, 700), p = t.p;
  try {
    for (const [w, h] of [[320, 700], [360, 780], [600, 800], [650, 800]]) {
      await p.setViewportSize({ width: w, height: h }); await p.waitForTimeout(900);
      for (const js of [`setEngine('layers')`, `setEngine('LL:ym')`]) {
        await t.app(js + '; 0'); await p.waitForTimeout(700);
        const bad = await p.evaluate(() => [...document.querySelectorAll('.synhdr button, .synhdr #vName, .synhdr .screen, .synhdr .vcell, #strip button, #layerCard>header button, #layerCard>header select')]
          .filter(e => e.getClientRects().length).map(e => [e.id || e.className, e.getBoundingClientRect()]).filter(([, r]) => r.left < -.5 || r.right > innerWidth + .5).map(([n, r]) => n + ' ' + Math.round(r.right)));
        assert.deepEqual(bad, [], `${w}x${h} ${js}`);
        assert.ok(await p.locator('#vMore').isVisible());
      }
      await t.app(`setEngine('layers'); 0`);
    }
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
test('computer 1440 (effects in the right column) → Mobile setup → computer: the Pad fold is visible and in place each time', { skip, timeout: 180000 }, async () => {
  const t = await open(1440, 900, { 'thunderplus-platform-v1': 'desktop' }, false), p = t.p;
  try {
    const st = () => p.evaluate(() => { const b = document.querySelector('.padfold'); return { prev: b.previousElementSibling.id, inMain: b.parentElement.id === 'main' || !!b.closest('#main'), seen: b.getClientRects().length > 0 && b.getBoundingClientRect().height > 20, right: document.body.classList.contains('sdesk') }; });
    for (let i = 0; i < 2; i++) {
      assert.deepEqual(await st(), { prev: 'layerWrap', inMain: true, seen: true, right: true }, 'computer, round ' + i);   // design step 4: under the engine's card
      await t.app(`setPlatform('mobile'); 0`); await p.waitForTimeout(900);
      assert.deepEqual(await st(), { prev: 'fxWrap', inMain: true, seen: true, right: false }, 'Mobile, round ' + i);
      await t.app(`setPlatform('desktop'); 0`); await p.waitForTimeout(900);
    }
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

for (const [w, h, max] of [[480, 701, 220], [960, 690, 125]]) {
  test(`a fresh open on Synth ${w}x${h} (the screen saved last time): the short header and Song button without a screen change first`, { skip, timeout: 120000 }, async () => {
    process.env.PLAYWRIGHT = PW;
    const m = await import('./sweep/ui-lib.mjs'), VK = src.match(/\bVK *= *'(thunder[^']+)'/)[1];
    const B = await m.boot({ width: w, height: h, storage: mob({ [VK]: 'synth' }), mobile: true, dpr: 2 });
    try {
      const r = await B.page.evaluate(() => { const c = document.getElementById('wave'), b = c.getBoundingClientRect(); return { synv: document.body.classList.contains('synv'), hdr: document.querySelector('.synhdr').getBoundingClientRect().height,
        song: !!document.getElementById('tSong').getClientRects().length, wave: Math.abs(c.height / c.width - b.height / b.width) }; });
      assert.ok(r.synv); assert.ok(r.hdr > 0 && r.hdr <= max, 'header height ' + r.hdr); assert.ok(r.song, 'Song button'); assert.ok(r.wave < .02, 'the waveform is drawn at its own size');
    } finally { await B.close(); }
  });
}
