// LABELS AND HEADERS (design build step 2, 24 Dec 2026): short row names on Tone drum, no engine title line, Random / Init by the first heading,
// named steppers, two-line pad names on a folded phone. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: display-only short labels, full names kept; engine buttons say "engine"', () => {
  for (const [l, s] of [['Tone wave', 'Wave'], ['Tone decay', 'Decay'], ['Tone level', 'Level'], ['Noise filter', 'Filter'], ['Noise freq', 'Freq'], ['Noise reso', 'Reso'], ['Noise sweep', 'Sweep'], ['Noise level', 'Level']])
    assert.ok(src.includes(`{l:'${l}', s:'${s}',`), l);
  assert.match(src, /el\('label', null, def\.s \|\| def\.l\)/);
  for (const [id, t] of [['bassRand', 'Random engine'], ['blipRand', 'Random engine'], ['xRand', 'Random engine'], ['bassInit', 'Init engine'], ['blipInit', 'Init engine'], ['xInit', 'Init engine'], ['voxInit', 'Init engine']])
    assert.ok(src.includes(`id="${id}" type="button" title="${t}" aria-label="${t}"`), id);
  const css = src.match(/\/\* ENGINE HEADER \(design step 2[\s\S]*?\/\* END DESIGN STEP 2 \*\//);
  assert.ok(css); assert.doesNotMatch(css[0], /#[0-9a-fA-F]{6}\b/, 'skin variables only');
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
async function open(o) {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot(o);
  await m.app(B.page, `setView('synth'); cur = 0; setEngine('tone'); refreshAll(); 0`); await B.page.waitForTimeout(1200);
  return { B, p: B.page, app: s => m.app(B.page, s), errors: () => m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)) };
}
const state = p => p.evaluate(() => {
  const vis = e => !!e && !!e.getClientRects().length;
  const card = [...document.querySelectorAll('.basscard')].find(c => vis(c));
  const rand = card.querySelector('[id$="Rand"]') || card.querySelector('#voxSay'), sec = rand.closest('.sec');
  return { card: card.id, title: vis(card.querySelector(':scope > header .ttl')), tag: vis(card.querySelector(':scope > header .famtag')), header: vis(card.querySelector(':scope > header')),
    head: sec ? sec.querySelector('h3').textContent : null, first: sec ? sec === [...card.querySelectorAll('.secs > .sec')].find(c => !c.hidden && c.querySelector('h3')) : null, rand: vis(rand) };
});
test('computer: Tone drum rows, full names elsewhere, buttons on the first heading of every engine card, named steppers', { skip, timeout: 180000 }, async () => {
  const t = await open({ width: 1440, height: 900, storage: {} }), p = t.p;
  try {
    const rows = await p.evaluate(() => ['tdec', 'nLev'].map(k => { const i = document.getElementById('r_xtone' + k); return [i.closest('.row').querySelector('label').textContent, i.getAttribute('aria-label'), i.closest('.row').querySelector('label').title]; }));
    assert.deepEqual(rows, [['Decay', 'Tone decay', 'Tone decay'], ['Level', 'Noise level', 'Noise level']]);
    assert.deepEqual([await t.app(`rowLabel('r_xtonetdec')`), await t.app(`rowLabel('r_xtonenLev')`)], ['Tone decay', 'Noise level'], 'MIDI messages use the full name');
    assert.deepEqual(await state(p), { card: 'xCard', title: false, tag: false, header: false, head: 'Tone', first: true, rand: true });
    assert.deepEqual(await p.$$eval('.vbar .stlab', x => x.filter(e => e.getClientRects().length).map(e => e.textContent).sort()), ['Engine', 'Preset']);
    assert.equal(await p.getAttribute('#vEngBtn', 'aria-label'), 'Engine: Tone drum');
    for (const [k, head] of [['acid', 'Oscillator'], ['sf', 'Font'], ['ppoly', 'Oscillator A'], ['chip', 'Voice'], ['bass', null], ['pkit', 'Drum'], ['tone', 'Tone']]) {
      await t.app(`setEngine('${k}'); refreshAll(); 0`); await p.waitForTimeout(900);
      const s = await state(p);
      assert.ok(s.rand && !s.title && !s.tag && s.first && !s.header, k + ' ' + JSON.stringify(s));
      if (head) assert.equal(s.head, head, k);
    }
    await t.app(`setEngine('vox'); refreshAll(); 0`); await p.waitForTimeout(900);
    assert.deepEqual(await state(p), { card: 'voxCard', title: false, tag: false, header: true, head: null, first: null, rand: true });
    assert.ok(await p.locator('#voxInit').isVisible());
    await t.app(`setEngine('acid'); refreshAll(); 0`); await p.waitForTimeout(700);
    assert.match(await t.app(`aboutTexts(document.getElementById('xCard'))[0]`), /ladder/, 'the tag line opens the ? text');
    await p.locator('#xRand').click(); await p.locator('#xInit').click();
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
for (const [w, h] of [[475, 694], [416, 657]]) {
  test(`folded ${w}x${h}: pad names on two lines inside the same pad, 40 px engine buttons, six Tone rows at 475`, { skip, timeout: 120000 }, async () => {
    const t = await open({ width: w, height: h, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-passport-v1': '1' } }), p = t.p;
    try {
      await t.app(`kit.voices[3].name = 'Hat closed'; kit.voices[4].name = 'Extraordinarily'; renderPads(); 0`); await p.waitForTimeout(300);
      const m = await p.evaluate(() => ({ pads: [3, 4].map(i => { const e = document.querySelectorAll('.pad')[i], n = e.querySelector('.pn'); return { h: Math.round(e.getBoundingClientRect().height), lines: Math.round(n.clientHeight / parseFloat(getComputedStyle(n).lineHeight)), inside: n.getBoundingClientRect().bottom <= e.getBoundingClientRect().bottom, cut: n.scrollWidth > n.clientWidth }; }),
        btn: ['xRand', 'xInit'].map(i => { const r = document.getElementById(i).getBoundingClientRect(); return r.width >= 39.5 && r.height >= 39.5; }),
        rows: [...document.querySelectorAll('#xSecs input[type=range]')].filter(i => i.closest('.row').getBoundingClientRect().bottom <= document.getElementById('dock').getBoundingClientRect().top + .5).length,
        step: [...document.querySelectorAll('.stlab')].filter(e => e.getClientRects().length).length }));
      assert.deepEqual(m.pads.map(x => [x.h, x.lines, x.inside]), [[46, 2, true], [46, 1, true]], JSON.stringify(m.pads));
      assert.equal(m.pads[1].cut, true, 'one long word still ends in …');
      assert.deepEqual(m.btn, [true, true], 'Random and Init are at least 40 x 40'); assert.equal(m.step, 0);
      if (w === 475) assert.ok(m.rows >= 6, 'Tone rows above the pads: ' + m.rows);
      assert.equal(await p.getAttribute('#vPre', 'aria-label'), 'Preset: Presets…');
      assert.deepEqual(t.errors(), []);
    } finally { await t.B.close(); }
  });
}
test('SoundFont: the panel redraw keeps Random focused, so Enter works again and again', { skip, timeout: 180000 }, async () => {
  const t = await open({ width: 1440, height: 900, storage: {} }), p = t.p;
  try {
    await t.app(`setEngine('sf'); refreshAll(); 0`);
    await p.waitForFunction(() => { const e = document.querySelector('#sfBox [aria-label="SoundFont preset"]'); return !!e && e.options.length > 1; }, null, { timeout: 90000 });
    await p.waitForTimeout(1000);
    await p.focus('#xRand');
    const names = [await t.app(`V().name`)];
    for (const [i, at] of [0.11, 0.37, 0.63].entries()) {
      await p.evaluate(() => { document.querySelector('#sfBox>h3').dataset.old = '1'; });
      await p.evaluate(v => { window.__rnd = Math.random; Math.random = () => v; }, at);
      await p.keyboard.press('Enter');
      await p.evaluate(() => { Math.random = window.__rnd; });
      await p.waitForFunction(() => { const h = document.querySelector('#sfBox>h3'); return !!h && !h.dataset.old; }, null, { timeout: 30000 });
      assert.equal(await p.evaluate(() => document.activeElement && document.activeElement.id), 'xRand', 'focus after Enter ' + (i + 1));
      names.push(await t.app(`V().name`));
    }
    assert.equal(new Set(names.slice(1)).size, 3, 'three randoms: ' + names);
    assert.deepEqual(t.errors(), []);
  } finally { await t.B.close(); }
});
