// MONO TRACKS / POLY TRACKS in the Quick rows of Settings (owner, 23 Dec 2026). Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
for (const [w, h] of [[960, 690], [480, 701]]) test(`quick rows: − and + change the track counts, one undo step (${w}x${h})`, { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: w, height: h, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad' } });
  try {
    const app = s => m.app(B.page, s), n = () => app(`[polyFrom(), ntr() - polyFrom()].join()`);
    await app(`setView('tracker'); 0`); await B.page.click('#bSet'); await B.page.waitForTimeout(800);
    const q = B.page.locator('#gsecQuick'), before = (await n()).split(',').map(Number);
    const tap = async (name, i) => { await q.getByRole('button', { name }).nth(i).click(); await B.page.waitForTimeout(400); };
    await tap('More', -2); assert.equal(await n(), [before[0] + 1, before[1]].join(), 'MONO +');
    await tap('Less', -2); assert.equal(await n(), before.join(), 'MONO −: the new track is empty, no question');
    await tap('More', -1); assert.equal(await n(), [before[0], before[1] + 1].join(), 'POLY +');
    await q.locator('input[type=range]').last().scrollIntoViewIfNeeded();
    fs.mkdirSync('/tmp/shots', { recursive: true }); await B.page.screenshot({ path: `/tmp/shots/883-quick-${w}.png` });
    await app(`undoStep(-1); 0`); await B.page.waitForTimeout(300);
    assert.equal(await n(), before.join(), 'undo takes back the last step');
    // the same warning as in Song settings: hiding a track that holds something asks first, Cancel keeps it
    const had = await n(); for (let i = 0; i < 8 && !(await B.page.getByRole('button', { name: 'Hide' }).isVisible()); i++) await tap('Less', -2);
    assert.ok(await B.page.getByRole('button', { name: 'Hide' }).isVisible(), 'asks before hiding notes'); await B.page.getByRole('button', { name: 'Cancel' }).last().click(); await B.page.waitForTimeout(300);
    assert.ok(Number((await n()).split(',')[0]) <= Number(had.split(',')[0]));
    assert.deepEqual(m.takeErrors(B.errors).filter(e => !/accounts\.google|gsi/.test(e)), []);
  } finally { await B.close(); }
});
