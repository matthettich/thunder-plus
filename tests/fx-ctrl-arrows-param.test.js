// CTRL / ⌘ + ◀▶ ON AN EFFECT PARAMETER (14 Dec 2026, owner, Windows: in the cut effect, Ctrl+◀▶ with HI CUT (and LOW CUT) selected stepped the effect's PRESETS instead of changing the value).
// The 19 Nov rule ("from anywhere in the slot") put a `pslot` on every parameter row of the page's own effects; pump effects' rows never had one, which is why TUNE worked.
// Now Ctrl/⌘+◀▶ step presets only on the › PRESET row and change the parameter on a parameter row, for every effect.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const src = H.read('index.html');

test('source: no parameter row carries pslot (the preset step lives on the › PRESET rows only)', () => {
  assert.ok(!/lfo:tgtRowId\(t, k, f, q\), pslot:/.test(src), 'the page effects\' parameter rows have no pslot');
  const rows = src.match(/\{l:'› PRESET'[^\n]*pstep:d => fxPresetStep\(t, k, d\)/g) || [];
  assert.equal(rows.length, 2, 'both › PRESET rows (effects and pump effects) keep pstep');
  assert.ok(/const r = rowsOf\(tv\)\[c\.y\]; if \(r && r\.pstep && !big\) return r\.pstep\(d\)/.test(src));
});
test('source: the help says where Ctrl/⌘+◀▶ step presets', () => {
  assert.ok(!src.includes('with the cursor anywhere in an effect slot’s controls'), 'the old "anywhere in the slot" wording is gone');
  assert.ok(src.includes('on a parameter row they change that parameter instead'));
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: Ctrl and ⌘ + ◀▶ change HI CUT, LOW CUT and another effect\'s parameter; on › PRESET they step the preset', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1400, height: 900 });
  try {
    const rowOf = async (label) => app(B.page, `rowsOf('fx').findIndex(r => r.l && r.l.trim().toUpperCase().startsWith(${JSON.stringify(label)}))`);
    const put = async (type) => app(B.page, `S.tfx[0][0] = freshTfx(${JSON.stringify(type)}); cFxS = 0; cFxT = 0; setView('tracker'); go('fx'); draw(); 0`);
    assert.equal(await app(B.page, `rowsOf('fx').length > 0`), true);
    for (const [type, key, label] of [['cut', 'high', 'HIGH CUT'], ['cut', 'low', 'LOW CUT'], ['compressor', 'thresh', 'THRESHOLD']]) {
      await put(type);
      for (const mod of ['Control', 'Meta']) {
        const y = await rowOf(label); assert.ok(y > 0, label + ' row found');
        await app(B.page, `cs.fx.y = ${y}; draw(); 0`);
        const v0 = await app(B.page, `S.tfx[0][0].${key}`), p0 = await app(B.page, `S.tfx[0][0].pname || ''`);
        let v1 = v0;   // (a value at its end only moves one way: LOW CUT starts at Off, HIGH CUT at its top)
        for (const dir of ['Left', 'Right']) { if (v1 !== v0) break; await B.page.keyboard.press(mod + '+Arrow' + dir); await B.page.waitForTimeout(150); v1 = await app(B.page, `S.tfx[0][0].${key}`); }
        assert.notEqual(v1, v0, `${mod}+arrow changed ${label}`); assert.equal(await app(B.page, `cs.fx.y`), y, 'the cursor stays on the parameter');
        assert.equal(await app(B.page, `S.tfx[0][0].pname || ''`), p0, 'no preset was loaded: the preset name is as it was');
      }
    }
    await put('cut'); const yp = await rowOf('› PRESET'); assert.ok(yp > 0); await app(B.page, `cs.fx.y = ${yp}; draw(); 0`);
    await B.page.keyboard.press('Control+ArrowRight'); await B.page.waitForTimeout(400);
    assert.ok(await app(B.page, `!!S.tfx[0][0].pname`), 'on the › PRESET row Ctrl+Right loads a preset');
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
