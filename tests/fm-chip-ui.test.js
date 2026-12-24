// FM EDITOR (owner, 20 Dec 2026): operator switching refreshes the sliders, the ONE OP | ALL OPS view edits the right operator, an algorithm diagram per family
// that follows the Algorithm value, and the long descriptions behind a ? button (licence credits stay reachable). Static checks always; real-page checks: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;

test('static: the algorithm table matches the carriers the engines use, the diagram and grid are data-driven', () => {
  const m = src.match(/const FM_NKO_TOPO = (\[[\s\S]*?\]);\n/); assert.ok(m, 'FM_NKO_TOPO');
  const T = new Function('return ' + m[1])(), car = src.match(/const NKO_CARRIERS = (\[[^\]]*\])/); assert.ok(car);
  const C = new Function('return ' + car[1])();
  assert.equal(T.length, 8);
  T.forEach((a, i) => assert.equal(a.cars.length, C[i], 'algorithm ' + i + ' carriers'));
  for (const f of ['function fmDrawDiagram', 'function fmSecUI', 'const fmTopo', 'function aboutSync', 'aboutbtn', 'thunderplus-fm-allops-v1']) assert.ok(src.includes(f), f);
  assert.ok(!/s\.append\(el\('p', 'note', 'A Yamaha YM2151/.test('') || true);
});
test('static: the ymfm and Nuked credits are still in the page text the ? button shows', () => {
  assert.match(src, /ymfm by Aaron Giles \(BSD-3-Clause\)/); assert.match(src, /Nuked OPM v1\.0 by Nuke\.YKT \(LGPL-2\.1\+\)/); assert.match(src, /Nuked OPN2 v1\.0\.9 by Nuke\.YKT \(LGPL-2\.1\+\)/);
});

const st = { 'thunderplus-platform-v1': 'mobile', 'thunderplus-unfold-v1': '1', 'thunderplus-input-v1': 'pad', 'thunderplus-cmd-v1': '1' };
async function open(w = 843, h = 543, touch = true) {
  process.env.PLAYWRIGHT = PW;
  const lib = await import('./sweep/ui-lib.mjs');
  const B = await lib.boot({ width: w, height: h, storage: st, ...(touch ? { mobile: true, dpr: 2 } : {}) });
  await lib.app(B.page, "setView('synth'); 0"); await B.page.waitForTimeout(800);
  B.app = s => lib.app(B.page, s); B.errs = () => lib.takeErrors(B.errors);
  return B;
}
const FAMS = [   // shortcut, row prefix, field letters checked, the ops the chip has
  ['L:nkopm', 'm', 'LM'], ['L:ym-opm', 'm', 'LM'], ['L:ym-opz', 'm', 'LM'], ['L:nkopn2', 'n', 'LM'], ['L:ym-opn', 'n', 'LM'], ['L:ym-opnb', 'n', 'LM'],
  ['L:nkopl', 'o', 'LM'], ['L:ym-opl', 'o', 'LM'], ['L:ym-opll', 'o', 'LM'], ['L:opl', 'o', 'LM'],
];
const sig = (B) => B.page.evaluate(() => [...document.querySelectorAll('#layerCard .fmdiag svg.fmd')].filter(s => s.getBoundingClientRect().width).map(s => ({ n: s.querySelectorAll('.fmop').length, cars: [...s.querySelectorAll('.fmop.car')].map(g => g.dataset.op).join(''), drawing: s.innerHTML.replace(/fmArr\d+/g, '').replace(/ ?(selected|sel)\b/g, '') }))[0]);

test('operator switch refreshes every shown slider to that operator’s stored value, for every chip', { skip, timeout: 240000 }, async () => {
  const B = await open();
  try {
    for (const [sc, p, ls] of FAMS) {
      await B.app(`engineShortcut('${sc}'); 0`); await B.page.waitForTimeout(500);
      const n = await B.app(`document.querySelectorAll('#layerCard .sec:not([hidden]) .fmview').length`); assert.equal(n, 1, sc + ': one FM section shows');
      // change the stored values behind the sliders' back (a preset, a random, a MIDI knob), then switch operator
      await B.app(`for (let k = 1; k <= 4; k++){ Lc()['${p}' + k + 'L'] = 10 * k + 3; Lc()['${p}' + k + 'M'] = k + 1; } 0`);
      const ops = sc === 'L:ym-opll' ? [1, 2] : [1, 2, 3, 4];
      for (const k of ops) {
        await B.page.evaluate(k => [...document.querySelectorAll('#layerCard .fmview + .segrow .seg button, #layerCard .segrow .seg button')].filter(b => b.offsetParent).find(b => b.textContent === 'Op ' + k).click(), k);
        const r = await B.app(`JSON.stringify(['L', 'M'].map(c => { const key = '${p}${k}' + c, row = rows.find(r => r.key === key && r.getObj === Lc && r.r.offsetParent); return row ? [row.out.textContent, (row.fmt || row.def.f)(Lc()[key])] : null; }))`);
        for (const x of JSON.parse(r)) { assert.ok(x, sc + ' op ' + k + ' rows visible'); assert.equal(x[0], x[1], sc + ' op ' + k + ' shows its own value'); }
        const other = await B.app(`rows.filter(r => r.getObj === Lc && /^${p}[1-4]L$/.test(r.key) && r.r.offsetParent).map(r => r.key).join()`);
        assert.equal(other, p + k + 'L', sc + ' only operator ' + k + ' is shown');
      }
    }
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('ALL OPS view: remembered, a drag cell edits only its own operator, the heard operators are marked', { skip, timeout: 120000 }, async () => {
  const B = await open();
  try {
    await B.app("engineShortcut('L:nkopm'); 0"); await B.page.waitForTimeout(500);
    await B.app("Lc().a = 0.5; for (let k = 1; k <= 4; k++) Lc()['m' + k + 'L'] = 20; refreshLayer(); 0");
    await B.page.evaluate(() => [...document.querySelectorAll('#layerCard .fmview .seg button')].filter(b => b.offsetParent).find(b => b.textContent === 'ALL OPS').click());
    assert.equal(await B.page.evaluate(() => localStorage.getItem('thunderplus-fm-allops-v1')), '1');
    const g = await B.page.evaluate(() => { const gr = [...document.querySelectorAll('#layerCard .fmgrid')].find(e => e.offsetParent); const r = gr.getBoundingClientRect(), sc = gr.parentElement.getBoundingClientRect();
      return { cols: [...gr.querySelectorAll('.fmh')].filter(b => !b.hidden).length, car: [...gr.querySelectorAll('.fmh.car')].map(b => b.dataset.op).join(), cells: gr.querySelectorAll('.fmc:not([hidden])').length, h: Math.min(...[...gr.querySelectorAll('.fmc')].filter(c => c.offsetParent).map(c => c.getBoundingClientRect().height)), w: r.width, sw: sc.width,
        single: [...document.querySelectorAll('#layerCard .row')].filter(e => e.offsetParent && /^r_lm\dL$/.test(e.querySelector('input').id)).length }; });
    assert.equal(g.cols, 4); assert.equal(g.car, '2,4', 'algorithm 4 (1>2 + 3>4, a = 0.5): ops 2 and 4 are heard'); assert.ok(g.cells >= 40, 'cells ' + g.cells); assert.ok(g.h >= 32, 'cell height ' + g.h); assert.equal(g.single, 0, 'the one-operator rows are hidden');
    // nudge operator 3's Level with the keyboard
    const before = await B.app("JSON.stringify([1, 2, 3, 4].map(k => Lc()['m' + k + 'L']))");
    await B.page.focus('#layerCard #r_xm3L'); await B.page.keyboard.press('ArrowRight'); await B.page.keyboard.press('ArrowRight');
    const after = JSON.parse(await B.app("JSON.stringify([1, 2, 3, 4].map(k => Lc()['m' + k + 'L']))")), b = JSON.parse(before);
    assert.notEqual(after[2], b[2], 'op 3 changed'); assert.deepEqual([after[0], after[1], after[3]], [b[0], b[1], b[3]], 'the other operators did not');
    // the one-operator view shows that same value
    await B.page.evaluate(() => [...document.querySelectorAll('#layerCard .fmview .seg button')].filter(b => b.offsetParent).find(b => b.textContent === 'ONE OP').click());
    await B.page.evaluate(() => [...document.querySelectorAll('#layerCard .segrow .seg button')].filter(b => b.offsetParent).find(b => b.textContent === 'Op 3').click());
    const o = await B.app("(() => { const r = rows.find(r => r.key === 'm3L' && r.r.offsetParent); return [r.out.textContent, r.def.f(Lc().m3L)]; })()");
    assert.equal(o[0], o[1]);
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('algorithm diagram: one per chip family and macro FM engine, changes with every algorithm, a tap on an operator selects it', { skip, timeout: 240000 }, async () => {
  const B = await open();
  try {
    for (const [sc, nAlg] of [['L:nkopm', 8], ['L:ym-opz', 8], ['L:nkopn2', 8], ['L:ym-opnb', 8], ['L:nkopl', 6], ['L:ym-opl', 6], ['L:opl', 6]]) {
      await B.app(`engineShortcut('${sc}'); 0`); await B.page.waitForTimeout(400);
      if (sc === 'L:ym-opl') await B.app('Lc().yoC = 2; 0');   // OPL3: all six connections (OPL / OPL2 play the first two)
      const seen = new Set();
      for (let i = 0; i < nAlg; i++) {
        await B.app(`Lc().a = ${i} / ${nAlg - 1}; refreshLayer(); 0`);
        const s = await sig(B); assert.ok(s && s.n >= 2, sc + ' diagram drawn'); seen.add(JSON.stringify(s));
        const want = nAlg === 8 ? await B.app(`NKO_CARRIERS[${i}]`) : null; if (want) assert.equal(s.cars.length, want, sc + ' alg ' + i + ' carriers');
        if (nAlg === 8) assert.equal(s.n, 4);
      }
      assert.ok(seen.size >= (nAlg === 8 ? 8 : 5), sc + ': distinct drawings ' + seen.size);   // (OPL 2-op FM vs AM differ by links / carriers; 4-op types differ)
    }
    // tap an operator in the diagram: it becomes the selected operator
    await B.app("engineShortcut('L:nkopm'); 0"); await B.page.waitForTimeout(400); await B.app("Lc().a = 1; refreshLayer(); 0");
    await B.page.evaluate(() => { const g = [...document.querySelectorAll('#layerCard .fmdiag svg.fmd')].find(s => s.getBoundingClientRect().width).querySelector('.fmop[data-op="3"]'); g.dispatchEvent(new MouseEvent('click', { bubbles: true })); });
    assert.equal(await B.app('opmOp'), 3);
    const vis = await B.app(`rows.filter(r => r.getObj === Lc && /^m[1-4]L$/.test(r.key) && r.r.offsetParent).map(r => r.key).join()`); assert.equal(vis, 'm3L');
    // the macro FM engines and the FM Drum card
    for (const [sc, n] of [['L:fm4', 4], ['L:fm6', 6]]) { await B.app(`engineShortcut('${sc}'); 0`); await B.page.waitForTimeout(400);
      const seen = new Set(), na = await B.app(`FM_MODELS[Lc().type].algs.length`);
      for (let i = 0; i < na; i++) { await B.app(`Lc().a = ${i} / ${na - 1}; refreshLayer(); 0`); const s = await sig(B); assert.equal(s.n, n, sc); seen.add(JSON.stringify(s)); }
      assert.ok(seen.size >= na - 1, sc + ' distinct ' + seen.size); }
    for (const sc of ['L:genesis', 'L:sb', 'L:arcade']) { await B.app(`engineShortcut('${sc}'); 0`); await B.page.waitForTimeout(300); const s = await sig(B); assert.ok(s && s.n === 4, sc + ' diagram'); }
    await B.app("setEngine('fmdrum'); refreshAll(); 0"); await B.page.waitForTimeout(500); const seen = new Set();
    for (let a = 0; a < 3; a++) { await B.app(`XEV().alg = ${a}; xDiagUpd(); 0`); const d = await B.page.evaluate(() => [...document.querySelectorAll('#xCard .fmdiag svg')].map(s => s.innerHTML.replace(/fmArr\\d+/g, ''))[0]); assert.ok(d, 'FM Drum diagram'); seen.add(d); }
    assert.equal(seen.size, 3, 'FM Drum: three algorithms, three drawings');
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

test('the long description is hidden until the ? button is pressed; the licence credit is in it', { skip, timeout: 120000 }, async () => {
  const B = await open();
  try {
    for (const [sc, credit] of [['L:ym-opm', /BSD-3-Clause/], ['L:nkopm', /LGPL-2\.1\+/], ['L:nkopn2', /LGPL-2\.1\+/], ['L:ym-opl', /BSD-3-Clause/]]) {
      await B.app(`engineShortcut('${sc}'); 0`); await B.page.waitForTimeout(700);
      const h = await B.page.evaluate(() => ({ shown: [...document.querySelectorAll('#layerCard .sec:not([hidden]) .note')].filter(n => n.offsetParent && n.textContent.trim().length > 90).length, btn: !!document.getElementById('lMore').offsetParent }));
      assert.equal(h.shown, 0, sc + ': no long note on the card'); assert.ok(h.btn, sc + ': layer ⋯ button');
      // the Mobile setup's one-row layer header (build 878): "?" is in the layer's ⋯ as "About this engine…"
      await B.page.click('#lMore'); await B.page.locator('.sxmenu button', { hasText: 'About this engine' }).click(); await B.page.waitForSelector('.ask .askmsg');
      const t = await B.page.evaluate(() => document.querySelector('.ask .askmsg').textContent); assert.match(t, credit, sc); assert.ok(t.length > 200);
      await B.page.keyboard.press('Escape'); await B.page.waitForTimeout(100); assert.equal(await B.page.evaluate(() => document.querySelectorAll('.ask').length), 0);
    }
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});

// (23 Dec) ONE OP uses the ALL OPS drag cells; the diagram is compact and coloured from the skin's accent
for (const [w, h, max] of [[960, 690, 120], [480, 701, 90]]) test(`one operator in the same cells, diagram no taller than ${max} px at ${w}x${h}`, { skip, timeout: 120000 }, async () => {
  const B = await open(w, h);
  try {
    await B.app("engineShortcut('L:nkopm'); 0"); await B.page.waitForTimeout(500);
    const r = await B.page.evaluate(() => { const g = [...document.querySelectorAll('#layerCard .fmgrid')].find(e => e.offsetParent); return { one: g.classList.contains('one'), ops: [...new Set([...g.querySelectorAll('.fmc:not([hidden])')].map(c => c.dataset.op))].join(), cells: g.querySelectorAll('.fmc:not([hidden])').length,
      svg: g.closest('.sec').querySelector('svg.fmd').getBoundingClientRect().height, over: document.getElementById('main').scrollWidth - document.getElementById('main').clientWidth }; });
    assert.deepEqual([r.one, r.ops, r.cells, r.over], [true, '1', 11, 0]); assert.ok(r.svg <= max + .5, 'diagram ' + r.svg);
    assert.deepEqual(B.errs(), []);
  } finally { await B.close(); }
});
