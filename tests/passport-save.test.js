// SAVE on the Passport layout's command bar (owner, 27 Dec): in the empty place after redo, on every Tracker screen; not shown in any other layout. Real page: opt-in, TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');

test('source: SAVE is File → Save project, and waits for the finished tap (a file picker needs one)', () => {
  assert.match(src, /if \(c === 'save'\) return void saveProj\(false\);/);
  assert.match(src, /if \(b\.dataset\.c !== 'save'\) cmdAction\(b\.dataset\.c\);/);
  assert.match(src, /b\.dataset\.c === 'save' \|\| performance\.now\(\) - cmdDown > 800/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('real page: one SAVE after redo on every screen, two rows, one save per tap; hidden in the other layouts', { skip, timeout: 240000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  for (const [name, width, height, pp] of [['passport', 476, 1010, '1'], ['folded', 374, 900, '0'], ['unfolded', 960, 690, '1']]){
    const B = await m.boot({ width, height, mobile: true, dpr: 2, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad', 'thunderplus-welcome-v1': '1', 'thunderplus-unfold-v1': '1', 'thunderplus-passport-v1': pp, 'thunderplus-view-v1': 'tracker' } });
    const p = B.page, A = s => m.app(p, s);
    try {
      for (const v of ['song', 'phrase', 'inst', 'mixer', 'fx', 'mod', 'project']){
        await A(`go('${v}'); draw(); 0`); await p.waitForTimeout(200);
        const L = await A(`[...document.querySelectorAll('#tCmd button')].filter(b => b.offsetWidth).map(b => { const r = b.getBoundingClientRect(); return [b.dataset.c, Math.round(r.left), Math.round(r.top), Math.round(r.right)]; })`);
        const at = L.findIndex(b => b[0] === 'save');
        if (name !== 'passport'){ assert.equal(at, -1, name + ' ' + v); continue; }
        assert.ok(at > 0, v); assert.equal(L[at - 1][0], 'redo', v); assert.equal(L[at][2], L[at - 1][2], v + ': beside redo');
        assert.equal(new Set(L.map(b => b[2])).size, 2, v + ': still two rows'); assert.ok(L.every(b => b[3] <= width), v);
        for (let i = 1; i < L.length; i++) assert.ok(L[i][2] > L[i - 1][2] || L[i][1] >= L[i - 1][3], v + ': no overlap at ' + L[i][0]);
      }
      if (name === 'passport'){
        await A(`window.__s = []; saveProj = async as => { __s.push([as, navigator.userActivation.isActive]); return true; }; 0`);
        await p.tap('#tCmd button[data-c=save]'); await p.waitForTimeout(300);
        assert.deepEqual(await A(`__s`), [[false, true]], 'one save, from a real tap');
      }
    } finally { await B.close(); }
  }
});
