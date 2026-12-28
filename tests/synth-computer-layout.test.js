// COMPUTER SYNTH (design step 4, 24 Dec 2026): on a computer the Synth page's middle column is: name, One-shot | Held, Pad ⋯, Play, Audition; Engine and Preset, equal; the waveform across; Level beside Tune;
// the engine's card with sliders in two columns where there is room; the Pad summary as one line. Phones keep theirs. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: the rules are the computer\'s only, and the Shape panel\'s place is marked between Level / Tune and the engine\'s card', () => {
  const css = src.match(/\/\* COMPUTER SYNTH \(design step 4[\s\S]*?\/\* END COMPUTER SYNTH \*\//)[0].replace(/\/\*[\s\S]*?\*\//g, '');
  for (const rule of css.split('\n').filter(l => l.includes('{'))) assert.match(rule, /body:not\(\.mob\)/, 'gated to the computer: ' + rule.slice(0, 60));
  assert.match(src, /<div class="vrows" id="vRows"><\/div>\n\s*<!-- SHAPE PANEL \(design step 5/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
const open = async opts => { process.env.PLAYWRIGHT = PW; const m = await import('./sweep/ui-lib.mjs'), B = await m.boot(opts); await m.app(B.page, `setView('synth'); 0`); await B.page.waitForTimeout(900);
  return { B, p: B.page, app: c => m.app(B.page, c), errors: () => m.takeErrors(B.errors) }; };
const measure = p => p.evaluate(() => {
  const r = e => e.getBoundingClientRect(), id = i => r(document.getElementById(i)), m = document.getElementById('main');
  const box = e => { const q = r(e); return { l: q.left, t: q.top, r: q.right, b: q.bottom, w: q.width, h: q.height }; };
  const head = ['vName', 'vKindSeg', 'vMore', 'vPlay', 'vAud'].map(i => box(document.getElementById(i)));
  const steps = [...document.querySelectorAll('.vbar .enggrp')].map(box);
  const card = [...document.querySelectorAll('#bassWrap, #blipWrap, #xWrap, #voxWrap, #layerWrap')].filter(e => e.getClientRects().length);
  const fold = document.querySelector('.padfold .foldh'), sum = fold.querySelector('.fsum');
  // everything focusable in the column, in DOM (Tab) order
  const tab = [...document.querySelectorAll('.vbar input, .vbar button')].filter(e => e.getClientRects().length && !e.disabled).map(e => e.id || e.textContent);
  const out = [...m.querySelectorAll('button, input:not([type=range]), .row label, .row output, .stlab, .sec>h3')].filter(e => e.getClientRects().length && (r(e).right > r(m).right + 1 || r(e).left < r(m).left - 1)).map(e => e.id || e.textContent.slice(0, 20));
  return { head, steps, tab, out, over: m.scrollWidth - m.clientWidth, main: box(m), screen: box(document.querySelector('.vright .screen')), level: id('r_vlevel').toJSON(), tune: id('r_vtune').toJSON(),
    cardTop: Math.min(...card.map(e => r(e).top)), cardBot: Math.max(...card.map(e => r(e).bottom)), fold: box(fold), oneLine: getComputedStyle(sum).whiteSpace === 'nowrap' && r(sum).height < 24,
    cols: new Set([...document.querySelectorAll('#xWrap .secs>.sec')].map(e => Math.round(r(e).left))).size, dup: [...document.querySelectorAll('[id]')].map(e => e.id).filter((x, i, a) => a.indexOf(x) !== i) };
});

for (const [w, h, cols, names] of [[1024, 768, 2, true], [1100, 800, 1, false], [1180, 768, 1, false], [1280, 768, 2, true], [1440, 900, 2, true], [1920, 1080, 2, true]]) {
  test(`computer ${w}x${h}: two header rows, waveform, Level beside Tune, the card, the Pad line; nothing overflows`, { skip, timeout: 180000 }, async () => {
    const t = await open({ width: w, height: h, storage: {} });
    try {
      const m = await measure(t.p), [nm, kind, more, play, aud] = m.head;
      assert.equal(new Set(m.head.map(q => Math.round(q.t))).size, 1, 'row one: ' + m.head.map(q => q.t));
      assert.ok(nm.r <= kind.l && kind.r <= more.l && more.r <= play.l && play.r <= aud.l, 'name, One-shot | Held, Pad ⋯, Play, Audition');
      assert.ok(nm.w >= 100, 'the name has room: ' + nm.w);
      assert.equal(m.steps.length, 2); assert.deepEqual(m.steps.map(q => Math.round(q.h)), [40, 40]); assert.equal(Math.round(m.steps[0].t), Math.round(m.steps[1].t)); assert.ok(m.steps[0].t >= nm.b);
      assert.ok(Math.abs(m.steps[0].w - m.steps[1].w) <= 1, 'Engine and Preset equal: ' + m.steps.map(q => q.w));
      assert.ok(Math.abs(m.steps[1].r - aud.r) <= 1 && Math.abs(m.steps[0].l - nm.l) <= 1, 'row two spans row one');
      const low = h < 800;   // (GUI audit, 28 Dec) a short computer window: the waveform is drawn behind the Shape curves, its own box is gone
      assert.equal(await t.p.evaluate(() => document.getElementById('vRight').classList.contains('shwave')), low);
      if (!low) assert.ok(m.screen.t >= m.steps[0].b && Math.abs(m.screen.l - nm.l) <= 1 && Math.abs(m.screen.r - aud.r) <= 1, 'waveform across the column');
      assert.ok(Math.abs(m.level.top - m.tune.top) < 1 && m.level.right < m.tune.left && m.level.top >= (low ? m.steps[0].b : m.screen.b), 'Level beside Tune, under the waveform');
      assert.ok(m.cardTop >= m.level.bottom && m.fold.t >= m.cardBot, 'then the engine card, then the Pad line');
      assert.ok(m.oneLine, 'the Pad summary is one line');
      assert.equal(m.cols, cols, 'slider columns');
      assert.deepEqual(m.tab.slice(0, 6), ['vName', 'One-shot', 'Held', 'vMore', 'vPlay', 'vAud'], 'DOM order is the screen order');
      assert.deepEqual([m.over, m.out, m.dup], [0, [], []]);
      assert.equal(await t.p.evaluate(() => [...document.querySelectorAll('.vbar .stlab')].every(e => e.getClientRects().length > 0)), names, 'Engine / Preset names');
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
}

test('computer: Tab follows the screen; every engine keeps the order and stays inside the column; the header goes back for the phone and returns', { skip, timeout: 180000 }, async () => {
  const t = await open({ width: 1100, height: 800, storage: {} }), p = t.p;
  try {
    await p.focus('#vName'); const seen = [];
    for (let i = 0; i < 12; i++){ await p.keyboard.press('Tab'); seen.push(await p.evaluate(() => { const a = document.activeElement, q = a.getBoundingClientRect(); return [Math.round(q.top + q.height / 2), Math.round(q.left)]; })); }
    for (let i = 1; i < seen.length; i++) assert.ok(seen[i][0] > seen[i - 1][0] + 4 || (Math.abs(seen[i][0] - seen[i - 1][0]) <= 4 && seen[i][1] > seen[i - 1][1]), 'left to right, then down: ' + JSON.stringify(seen));
    for (const k of ['layers', 'acid', 'sf', 'ppoly', 'chip', 'bass', 'blip', 'pkit', 'vox', 'fm', 'tone']){
      await t.app(`setEngine('${k}'); refreshAll(); 0`); await p.waitForTimeout(700);
      const m = await measure(p);
      assert.deepEqual([m.over, m.out], [0, []], k); assert.ok(m.cardTop >= m.level.bottom && m.fold.t >= m.cardBot && m.oneLine, k + ' order');
    }
    const order = () => p.evaluate(() => [[...document.querySelector('.vbar .vid').children].map(e => e.id).join(), document.getElementById('vKindSeg').parentElement.className, document.querySelector('.padfold').previousElementSibling.id]);
    const desk = ['vName,vKindSeg,vMore,vPlay,vAud', 'vrow vid', 'layerWrap'];
    assert.deepEqual(await order(), desk);
    await t.app(`setPlatform('mobile'); 0`); await p.waitForTimeout(900);
    assert.deepEqual(await order(), ['vName,vPlay,vAud', 'vrow', 'fxWrap'], 'the phone\'s markup, as written');
    await t.app(`setPlatform('desktop'); 0`); await p.waitForTimeout(900);
    assert.deepEqual(await order(), desk);
    // a long preset name moves nothing
    const eg = () => p.evaluate(() => [...document.querySelectorAll('.vbar .enggrp, .vbar .enggrp *:not(.plab *)')].map(e => Math.round(e.getBoundingClientRect().left) + ':' + Math.round(e.getBoundingClientRect().width)));
    const a = await eg(); await t.app(`preAt.set(cur + '|voice', {key: 'k', name: 'Funky Bass Pad With A Very Long Preset Name That Goes On'}); vPreLabel(); 0`); await p.waitForTimeout(200); assert.deepEqual(await eg(), a);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('computer narrow windows (480, 560, 600): no control of row one is left alone on a line', { skip, timeout: 180000 }, async () => {
  const t = await open({ width: 600, height: 800, storage: {} }), p = t.p;
  try {
    for (const w of [600, 560, 480]){
      await p.setViewportSize({ width: w, height: 800 }); await p.waitForTimeout(600);
      const m = await measure(p), [nm, kind, more, play, aud] = m.head;
      assert.equal(new Set([kind, more, play, aud].map(q => Math.round(q.t))).size, 1, w + ': ' + m.head.map(q => Math.round(q.t)));
      assert.ok(kind.t >= nm.b && Math.abs(aud.r - nm.r) <= 1, w + ': the name on its own line, the rest fill the next');
      assert.deepEqual([m.over, m.out], [0, []], String(w));
    }
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});

test('Desktop → Flat grip phone → Desktop, twice: the four are in the top bar there and back in order here', { skip, timeout: 180000 }, async () => {
  const t = await open({ width: 843, height: 543, storage: { 'thunderplus-platform-v1': 'desktop', 'thunderplus-unfold-v1': '1' } }), p = t.p;
  try {
    const where = () => p.evaluate(() => ['vName', 'vPlay', 'vAud', 'vMore'].map(i => document.getElementById(i).closest('.top') ? 'top' : document.getElementById(i).closest('.vbar') ? 'bar' : 'lost'));
    const kids = () => p.evaluate(() => [...document.querySelector('.vbar .vid').children].map(e => e.id).join());
    for (let i = 0; i < 2; i++){
      await t.app(`setPlatform('mobile'); 0`); await p.waitForTimeout(900);
      assert.equal(await p.evaluate(() => document.documentElement.dataset.unfold), 'flatgrip');
      assert.deepEqual(await where(), ['top', 'top', 'top', 'top'], 'phone, round ' + i);
      await t.app(`setPlatform('desktop'); 0`); await p.waitForTimeout(900);
      assert.deepEqual(await where(), ['bar', 'bar', 'bar', 'bar'], 'computer, round ' + i);
      assert.equal(await kids(), 'vName,vKindSeg,vMore,vPlay,vAud');
    }
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
