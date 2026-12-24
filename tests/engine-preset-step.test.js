// ◀ ▶ after choosing an engine start at that engine's presets (owner, 23 Dec 2026). Browser checks opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: choosing an engine forgets the pad pick; granular delay is listed with the granular effects', () => {
  assert.equal((src.match(/  forgetPadPick\(\);/g) || []).length, 2);
  assert.match(src, /freeze \(Thunder original\)', tail:true, pad:true, track:true, group:'Spectral and granular'/);
  for (const f of ['chains/index.html', 'waves/index.html']) assert.match(require('./helpers').read(f), /'Granular and spectral', '#[0-9a-f]{6}', \['clouds', 'beads', 'gdelay',/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('choose an engine, then ◀ ▶ and the neighbours', { skip, timeout: 180000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const m = await import('./sweep/ui-lib.mjs');
  const B = await m.boot({ width: 960, height: 690, mobile: true, storage: { 'thunderplus-platform-v1': 'mobile', 'thunderplus-input-v1': 'pad' } });
  try {
    const app = s => m.app(B.page, s);
    await app(`setView('synth'); cur = 14; setEngine('layers'); refreshAll(); 0`);
    // an FM shortcut: the first step is a preset of that layer type, never the top of the list; choosing loads nothing
    for (const k of ['L:opl', 'L:nkopn2', 'L:ym-opz', 'L:ym-opn2']) {
      const r = await app(`(() => { layAt.set(cur + '|' + V().sel, {key:'f0:3', name:'x'}); setEngine('layers'); setEngine('${k}');
        const before = JSON.stringify(V().layers), t = Lc().type, picked = presetCurKey('layer', 'layer'); refreshAll();
        const same = JSON.stringify(V().layers) === before; presetStep(1); const a = layAt.get(cur + '|' + V().sel).key, ta = Lc().type;
        presetStep(1); const b = layAt.get(cur + '|' + V().sel).key; presetStep(-1); const c = layAt.get(cur + '|' + V().sel).key;
        return {t, ta, same, picked, a, b, c}; })()`);
      assert.ok(r.same && r.picked === null, k + ' ' + JSON.stringify(r));
      assert.equal(r.ta, r.t, k + ': first step keeps the engine type ' + JSON.stringify(r));
      assert.equal(r.c, r.a, k + ': ◀ goes back to the neighbour'); assert.notEqual(r.b, r.a);
    }
    // an engine with no presets: nothing is loaded over the sound
    assert.equal(await app(`(() => { setEngine('layers'); setEngine('L:fm4'); const b = JSON.stringify(V().layers); presetStep(1); return b === JSON.stringify(V().layers); })()`), true);
    // an engine with presets of its own: from the first after Init
    assert.equal(await app(`setEngine('layers'); setEngine('acid'); presetStep(1); presetCurKey('engine', 'x')`), 'e1');
    // every engine choice: one step never changes the engine
    const bad = await app(`(() => { const out = []; for (const [, es] of ENGINE_GROUPS) for (const [k] of es){ if (k === 'layers') continue; setEngine('layers'); setEngine(k); const a = engineKeyOf(V()); presetStep(1); const b = engineKeyOf(V()); if (a !== b) out.push(a + ' > ' + b); } return out; })()`);
    console.log('engine changed by one step:', JSON.stringify(bad));
    // (OPL and OPN have no presets of their own chip: the first step takes the same family's)
    assert.deepEqual(bad, ['L:ym-opl > L:ym-opl2', 'L:ym-opn > L:ym-opna']);
  } finally { await B.close(); }
});
