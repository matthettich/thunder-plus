// GUI AUDIT, 28 Dec (owner-approved mockup): FLEX WITH ARRANGE, half open with a horizontal hinge, on Synth: controls lay on the crease. The page ends above the hinge (and scrolls there, in two columns), the band is
// empty, the pads fill the half below, 8 across, names on up to three lines. Flat again is as before. Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: the split comes from the hinge variables alone', () => {
  assert.match(src, /:root\[data-flex="arrange"\] body\.mob\.synv \.main\{margin-bottom:var\(--hinge-h, 0px\)\}/);
  assert.match(src, /:root\[data-flex="arrange"\] body\.mob\.synv \.dock\{[^}]*height:max\(120px, calc\(100dvh - var\(--hinge-top, 50dvh\) - var\(--hinge-h, 0px\)\)\)/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('half open: page above the hinge, pads below, every kind of engine; flat and half again mid-edit', {skip, timeout:200000}, async () => {
  process.env.PLAYWRIGHT = PW; const {boot, app} = await import('./sweep/ui-lib.mjs');
  const B = await boot({width:690, height:960, mobile:true, dpr:2, storage:{'thunderplus-platform-v1':'mobile', 'thunderplus-flexarr-v1':'1'}}), p = B.page;
  const fold = st => p.evaluate(s => window.tpSetFold(s), st), HALF = {posture:'half', orientation:'horizontal', top:470, bottom:490}, FLAT = {posture:'flat', orientation:'horizontal', top:480, bottom:480};
  const read = () => p.evaluate(() => { const r = s => document.querySelector(s).getBoundingClientRect(), m = document.getElementById('main'), pads = [...document.querySelectorAll('#pads .pad')];
    const cols = [...m.querySelectorAll('.secs')].filter(e => e.offsetWidth).map(e => getComputedStyle(e).gridTemplateColumns.split(' ').length);
    return {main:r('#main').bottom, dock:r('#dock').top, over:m.scrollWidth - m.clientWidth, cols, across:pads.filter(x => Math.abs(x.getBoundingClientRect().top - pads[1].getBoundingClientRect().top) < 12).length, pad:pads[0].getBoundingClientRect().height,
      lines:getComputedStyle(pads[0].querySelector('.pn')).webkitLineClamp, wave:r('.vright .screen').bottom, level:r('.vright .row.vcell').bottom}; });
  try {
    await app(p, `setView('synth'); 0`); await p.waitForTimeout(600); await fold(FLAT); await p.waitForTimeout(500); const flat = await read();
    await fold(HALF); await p.waitForTimeout(600);
    for (const e of ['tone', 'layers', 'bass', 'vox', 'blip', 'sf', 'wavesl', 'mach', 'pbreakl', 'ep']){
      await app(p, `setEngine('${e}'); 0`); await p.waitForTimeout(500); const a = await read();
      assert.ok(a.main <= 470.5 && a.dock >= 489.5, `${e}: nothing in the hinge band ${a.main} ${a.dock}`); assert.ok(a.over <= 1, `${e}: no sideways scroll ${a.over}`); assert.ok(a.wave <= 470 && a.level <= 470, e);
      assert.ok(a.cols.every(n => n === 2), `${e}: two columns ${a.cols}`); assert.equal(a.across, 8, `${e}: pads across ${a.across} ${await p.evaluate(() => JSON.stringify([document.body.className, [...document.querySelectorAll('#pads .pad')].slice(0, 10).map(x => { const r = x.getBoundingClientRect(); return [x.className, Math.round(r.left), Math.round(r.top), Math.round(r.width)]; })]))}`); assert.ok(a.pad >= 130, 'pads fill the half: ' + a.pad); assert.equal(a.lines, '3');
    }
    await app(p, `setEngine('tone'); 0`); await p.waitForTimeout(400);
    await app(p, `document.getElementById('main').scrollTop = 200; 0`); await fold(FLAT); await p.waitForTimeout(600); const b = await read();
    assert.equal(Math.round(b.dock), Math.round(flat.dock), 'flat again: the dock as before'); assert.equal(Math.round(b.pad), Math.round(flat.pad)); assert.ok(b.main > 470);
    await fold(HALF); await p.waitForTimeout(600); const c = await read(); assert.ok(c.main <= 470.5 && c.dock >= 489.5);
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
