// SAVEABLE PRESETS AT EVERY SCOPE (owner, 19 Dec 2026): Engine (S.presets.engines), Effect (S.presets.fx[type]) and Kit (S.presets.kits),
// besides Pad and Layer; optional song-file keys (older builds ignore them); in preset export / import. Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: normPresets adds the optional keys only when something is saved, and export / import / project carry them', () => {
  assert.match(src, /if \(e\.length\) o\.engines = e;/); assert.match(src, /o\.fx = f;/); assert.match(src, /if \(k\.length\) o\.kits = k;/);
  assert.match(src, /for \(const k of \['engines', 'fx', 'kits'\]\) if \(fp\[k\]\) out\[k\] = fp\[k\];/);
  assert.match(src, /if \(P\.engines && P\.engines\.length\) o\.engines = P\.engines;/);
  assert.match(src, /for \(const p of P\.kits \|\| \[\]\) for \(const v of p\.kit\.voices/);
});
test('source: the browser has Pad | Engine | Layer | Kit and a Presets button on every pad effect', () => {
  assert.match(src, /\['layer', 'Layer'\], \['kit', 'Kit'\]\]/);
  assert.match(src, /mk\('Presets', \(\) => fxPresetMenu\(f\)/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('in a real page: save / load an engine, an effect and a kit preset; export and import carry them; an old file has no new keys', { skip, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1440, height: 900 }), p = B.page;
  try {
    await app(p, `setView('synth'); 0`); await p.waitForTimeout(500);
    assert.deepEqual(await app(p, `Object.keys(normPresets({voices:[], layers:[]}))`), ['voices', 'layers'], 'an old-shape file gains no keys');
    await app(p, `setEngine('bass'); 0`); await p.waitForTimeout(400);
    // engine
    await app(p, `(async () => { askSheet = async (m, o) => o.list ? globalThis.__pick : o.text !== undefined ? globalThis.__txt : true; globalThis.__txt = 'Mine'; V().bass.cut = 123; await onEnginePreset('save'); V().bass.cut = 777; return 0; })()`);
    assert.equal(await app(p, `SP().engines.length + ':' + SP().engines[0].engine + ':' + SP().engines[0].p.cut`), '1:bass:123');
    assert.equal(await app(p, `applyEnginePreset(SP().engines[0]); V().bass.cut`), 123);
    assert.match(await app(p, `$('vPre').textContent`), /Engine: Mine/);
    await p.click('#vPre'); await p.waitForTimeout(400);
    await p.locator('.pscope .seg button', { hasText: 'Engine' }).click(); await p.waitForTimeout(300);
    assert.ok(await p.locator('.pbs .pcat', { hasText: 'This song' }).count(), 'the song group lists it');
    await p.keyboard.press('Escape');
    // effect
    const fxT = await app(p, `const t = Object.keys(FX)[0]; V().fx = [freshFx(t)]; renderFx(); t`);
    await app(p, `(async () => { globalThis.__pick = 0; globalThis.__txt = 'FXA'; await fxPresetMenu(V().fx[0]); return 0; })()`);
    assert.equal(await app(p, `SP().fx['${fxT}'].length + SP().fx['${fxT}'][0].name`), '1FXA');
    await app(p, `(async () => { globalThis.__pick = 1; await fxPresetMenu(V().fx[0]); return 0; })()`);
    // kit
    await app(p, `(async () => { globalThis.__txt = 'KitA'; await onKitPreset('save'); V().name = 'CHANGED'; await applyKitPreset(SP().kits[0]); return 0; })()`);
    assert.notEqual(await app(p, `V().name`), 'CHANGED', 'the kit preset replaced the pads');
    // export / import
    const out = await app(p, `(async () => { let got = null; deliver = async (n, b) => { got = await b.text(); }; await exportPresets(); return got; })()`);
    const j = JSON.parse(out); assert.ok(j.engines.length === 1 && j.fx && j.kits.length === 1, 'export carries engines, fx and kits');
    await app(p, `(async () => { await importPresetsFile({text: async () => ${JSON.stringify(out)}}); return 0; })()`);
    assert.equal(await app(p, `SP().engines.length + ':' + SP().kits.length`), '2:2'); assert.equal(await app(p, `SP().engines[1].name`), 'Mine 2');
    assert.equal(B.errors.filter(e => /pageerror/.test(e)).length, 0, B.errors.join('\n'));
  } finally { await B.close(); }
});
