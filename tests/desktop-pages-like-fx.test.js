// COMPUTER INST / MOD / PROJECT ROWS (owner, 30 Dec: "on desktop, let's make inst, mod, and project match the look of fx"): FX's ruled rows (its row height, rules, ink top line and
// cursor tint) on the other list screens, the computer only. Source pins always; real page opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 200000 };
test('source: the rows are the computer\'s only, and share FX\'s row spec', () => {
  assert.match(src, /const lr = \(tv === 'inst' \|\| tv === 'project'\) && !isMobile\(\);/);
  assert.match(src, /if \(!isMobile\(\)\)\{ L\[0\]\.lrh = true; for \(let y = 0; y < PLFO_MAX; y\+\+\)/);
  for (const [, sel] of src.matchAll(/^(.*\.ln\.(?:lrow|lrh)[^{]*)\{/gm)) assert.match(sel, /body:not\(\.mob\)/, sel);
  for (const k of ['height:var(--rw-h)', 'background:var(--rw-sel)']){
    assert.ok(src.includes('.ln.fxrow{display:flex; align-items:center; box-sizing:border-box; ' + k) || src.includes('.ln.fxrow.fxsel{' + k), 'FX: ' + k);
    assert.ok(src.includes('.ln.lrow{display:flex; align-items:center; box-sizing:border-box; ' + k) || src.includes('.ln.lrow.lrsel{' + k), 'rows: ' + k);
  }
});
async function open(width, height, mobile) {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width, height, mobile, storage: { 'thunderplus-platform-v1': mobile ? 'mobile' : 'desktop' } });
  const ev = s => app(B.page, s), wait = () => B.page.waitForTimeout(500);
  await ev("loadElectro(); 0"); await B.page.waitForTimeout(1200);
  await ev("setView('tracker'); S.tfx[0].fill(null); S.tfx[0][0] = freshTfx('eq'); fxChanged(0); S.perf.lfo = {0:[{id:'vol:0', sh:0, rt:3, dp:128}, {id:'pan:1', sh:2, rt:5, dp:90}]}; 0");
  return { B, ev, wait, takeErrors };
}
const LOOK = sel => `JSON.stringify([...grid.querySelectorAll('${sel}')].map(l => { const c = getComputedStyle(l); return [Math.round(l.getBoundingClientRect().height * 10) / 10, c.borderBottomWidth, c.borderBottomColor, c.borderTopWidth, c.borderTopColor, c.backgroundColor, l.className]; }))`;
const OVER = `(() => { const s = $('tStage'); if (s.hidden) return 'no stage'; const x = s.getBoundingClientRect().left;
  return JSON.stringify([...grid.querySelectorAll('*')].filter(e => { const c = getComputedStyle(e), r = e.getBoundingClientRect();
    return r.width && r.right > x + .5 && (c.backgroundColor !== 'rgba(0, 0, 0, 0)' || parseFloat(c.borderTopWidth) || parseFloat(c.borderBottomWidth)); }).map(e => e.className)); })()`;
for (const [w, h] of [[1280, 720], [1920, 1080]]) test(`${w}x${h}: INST, MOD and PROJECT rows have FX's height, rules and cursor tint; a click anywhere on a row hits a cell; nothing paints under the stage`, opt, async () => {
  const { B, ev, wait, takeErrors } = await open(w, h);
  try {
    await ev("go('fx'); cFxT = 0; cs.fx.y = 1; draw(); 0"); await wait();
    const fx = JSON.parse(await ev(LOOK('.ln.fxrow')));
    assert.equal(fx.length, 8);
    const [fh, fbw, fbc] = fx[1], top = fx[0], sel = fx.find(r => / fxsel/.test(r[6]));
    for (const [scr, setup, min] of [['inst', "cInst = 0; go('inst'); cs.inst.y = 2", 15], ['project', "go('project'); cs.project.y = 1", 20], ['mod', "go('mod'); cFxT = 0; cs.mod.y = 1; cs.mod.x = 0", 8]]) {
      await ev(setup + '; draw(); 0'); await wait();
      const R = JSON.parse(await ev(LOOK('.ln.lrow')));
      assert.ok(R.length >= min, scr + ' rows: ' + R.length);
      for (const r of R){ assert.ok(Math.abs(r[0] - fh) <= 0.6, `${scr}: height ${r[0]} vs FX ${fh}`); assert.equal(r[1], fbw, scr); assert.equal(r[2], fbc, scr + ' rule colour'); }
      const t = R.filter(r => / lrtop/.test(r[6])); assert.ok(t.length >= 1, scr + ' a section top');
      for (const r of t){ assert.equal(r[3], top[3], scr + ' top line'); assert.equal(r[4], top[4], scr + ' top line colour'); }
      const s = R.filter(r => / lrsel/.test(r[6])); assert.equal(s.length, 1, scr + ' one cursor row'); assert.equal(s[0][5], sel[5], scr + ' cursor tint');
      // the whole row is a target: its left edge and its top edge land on a cell of that row
      const miss = await ev(`(() => { const out = []; grid.querySelectorAll('.ln.lrow').forEach((l, i) => { const r = l.getBoundingClientRect(), g = grid.getBoundingClientRect(); if (r.top < g.top || r.bottom > g.bottom) return;
        const x0 = l.classList.contains('lrt') ? l.querySelector('[data-x="0"]').getBoundingClientRect().left + 3 : r.left + 3;   // (MOD's LFO number has never been a cell: its TARGET cell)
        for (const [x, y] of [[x0, r.top + r.height / 2], [x0 + 5, r.top + 2], [x0 + 5, r.bottom - 2]]){ const e = document.elementFromPoint(x, y), c = e && e.closest && e.closest('[data-y]');
          if (!c || c.closest('.ln') !== l) out.push(i + '@' + Math.round(x - r.left) + ',' + Math.round(y - r.top)); } }); return out.join(' '); })()`);
      assert.equal(miss, '', scr + ': points that hit no cell');
      for (const anim of ['1', '0']){ await ev(`animOn = ${anim === '1'}; stageLayout(); draw(); 0`); await wait(); const o = await ev(OVER); if (o !== 'no stage') assert.equal(o, '[]', scr + ' anim ' + anim); }
    }
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
for (const [w, h] of [[475, 694], [843, 674]]) test(`a phone keeps its rows (${w}x${h})`, opt, async () => {
  const { B, ev, wait } = await open(w, h, true);
  try { for (const s of ['inst', 'project', 'mod']){ await ev(`go('${s}'); draw(); 0`); await wait(); assert.deepEqual(await ev("[isMobile(), grid.querySelectorAll('.lrow, .lrh').length]"), [true, 0], s); } } finally { await B.close(); }
});
