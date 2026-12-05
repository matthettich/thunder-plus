// MOD (5 Dec, build 751): the TARGET column has one fixed width, so a long name never moves the other columns; the cell cuts it, the status line has it in full.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
test('source: fixed MOD_TW, modCell cuts with an ellipsis and shortens the track prefix, the status line names the full target', () => {
  assert.match(src, /const MOD_TW = 18;/);
  assert.match(src, /tw = MOD_TW,/, 'the rows use the fixed width, not the longest name');
  assert.doesNotMatch(src, /tw = Math\.max\(6, \.\.\.labs/);
  assert.match(src, /const modCell = L => \{[^\n]*T\$1 [^\n]*slice\(0, MOD_TW - 1\) \+ '…'/);
  assert.match(src, /· TARGET \$\{tgtLabel\(M\.id\)\} · \$\{modShLong\(M\)\}/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1 (needs Chrome and playwright)' : !PW ? 'playwright not found' : false;
async function run(opts, w, h){
  process.env.PLAYWRIGHT = PW; const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot(opts), P = B.page;
  try {
    await P.waitForTimeout(1500);
    // rows: a short and a long target; the column x of SHAPE / RATE must be the same in every row, and the same with only short names
    const pos = () => app(P, `(() => [...grid.querySelectorAll(':scope > .ln')].slice(1, 9).map(l => [1, 2, 3].map(x => { const e = l.querySelector('[data-x="' + x + '"]'); return e ? Math.round(e.getBoundingClientRect().left) : -1; })))()`);
    const setup = ids => app(P, `(() => { S.perf.lfo = {0:${JSON.stringify(ids)}.map((id, i) => ({id, sh:i % 6, rt:3, dp:128}))}; go('mod'); cFxT = 0; cs.mod.x = 0; cs.mod.y = 0; draw(); })()`);
    const short = ['vol:0', 'pan:0', 'vol:0', 'pan:0', 'vol:0', 'pan:0', 'vol:0', 'pan:0'];
    await setup(short); await P.waitForTimeout(300); const a = await pos();
    await setup(['vol:0', 'pan:0', 'vol:1', 'res:1', 'atk:2', 'env:0', 'vol:' + 4, 'pan:' + 5]); await P.waitForTimeout(300); const b = await pos();
    const near = (x, y, m) => x.forEach((v, i) => assert.ok(Math.abs(v - y[i]) <= 2, m + ' ' + x + ' vs ' + y));   // (2 px: sub-pixel rounding)
    for (const r of b.slice(1)) near(r, b[0], 'every row has the same column x');
    near(b[0], a[0], 'a long / other-track target does not move the columns');
    const g = await app(P, `({sw:grid.scrollWidth, cw:grid.clientWidth, txt:[...grid.querySelectorAll(':scope > .ln')].slice(1, 9).map(l => l.querySelector('[data-x="0"]').textContent)})`);
    assert.ok(g.sw <= g.cw + 1, 'fits ' + JSON.stringify(g));
    assert.ok(g.txt.every(t => t.length <= 18), 'cells at most 18 wide: ' + g.txt);
    await app(P, `(() => { cs.mod.x = 0; cs.mod.y = 2; draw(); })()`);
    assert.match(await app(P, `info()`), /TARGET TRACK 02 · VOL/, 'the status line has the full target'); assert.match(g.txt[2], /^T02 VOL/, 'the cell has the short form');
  } finally { await B.close(); }
}
test('browser: folded 380 x 800: columns fixed whatever the target names', { skip, timeout: 90000 }, async () => { await run({ width: 380, height: 800, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile' } }); });
test('browser: desktop 1200 x 900: columns fixed whatever the target names', { skip, timeout: 90000 }, async () => { await run({ width: 1200, height: 900 }); });
