// INSTRUMENT NAMES FROM PRESETS: an instrument shows its pad's name. A Pad or Engine preset (not a Layer preset) renames the pad unless the user typed the
// name (voice.nmU: 1 typed, 0 set by a preset, absent = judged by the name). Browser check opt-in: TP_BROWSER_TESTS=1.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs');
const src = require('./helpers').read('index.html');
test('source: a Pad preset and the SoundFont picks keep a typed name; typing sets the flag, clearing drops it', () => {
  assert.match(src, /if \(nameIsAuto\(old\)\) v\.nmU = 0; else \{ v\.name = old\.name; v\.nmU = 1; \}/);
  assert.match(src, /if \(v\.name\.trim\(\)\) v\.nmU = 1; else delete v\.nmU;/);
  assert.doesNotMatch(src, /V\(\)\.name = pr\.name/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
const skip = !process.env.TP_BROWSER_TESTS || !PW ? 'opt-in: TP_BROWSER_TESTS=1' : false;
test('in a real page: pick, step, type, clear, engine / layer preset, old song, reload, undo', { skip, timeout: 600000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1440, height: 900 }), p = B.page;
  const label = () => app(p, `instLabel(S.insts.findIndex(I => I.pad === cur))`), name = () => app(p, `V().name`);
  const type = async t => { await p.fill('#vName', t); await p.waitForTimeout(100); };
  const pick = (gi, i) => app(p, `onVoicePreset('f${gi}:${i}'); 0`);
  const nm = (gi, i) => app(p, `fvp()[${gi}][1][${i}][1]().name`);
  try {
    await app(p, `setView('synth'); select(1); 0`); await p.waitForTimeout(600);
    assert.equal(await app(p, `V().nmU === undefined && nameIsAuto(V())`), true, 'the factory kit name is automatic');
    const a = await nm(0, 1), b = await nm(1, 2);
    await pick(0, 1); assert.equal(await name(), a); assert.ok((await label()).endsWith(' ' + a));
    assert.equal(await app(p, `V().nmU`), 0);
    // ◀ ▶ on the pad presets (the stepping an engine without presets of its own uses)
    await app(p, `vPreStep(1); 0`); const s1 = await name(); assert.equal(await app(p, `V().nmU`), 0);
    assert.equal(s1, await app(p, `preAt.get(cur + '|voice') && fvp().flatMap((g, gi) => g[1].map((it, i) => ['f' + gi + ':' + i, it])).find(x => x[0] === preAt.get(cur + '|voice').key)[1][1]().name`));
    await app(p, `vPreStep(1); 0`); assert.equal(await app(p, `V().nmU`), 0);
    // typed: kept; cleared: automatic again
    await type('My hit'); await pick(1, 2); assert.equal(await name(), 'My hit'); assert.ok((await label()).endsWith(' My hit'));
    await app(p, `vPreStep(1); 0`); assert.equal(await name(), 'My hit');
    await app(p, `$('vInit').click(); 0`); await pick(0, 1); assert.equal(await name(), 'My hit', 'Init keeps the typed name and its flag');
    await type(''); assert.equal(await app(p, `V().nmU === undefined`), true); await pick(1, 2); assert.equal(await name(), b);
    // layer presets do not rename
    await app(p, `onLayerPreset('f0:1'); 0`); assert.equal(await name(), b);
    // engine presets: ◀ ▶ and a pick from the list rename an automatic name and keep a typed one
    await app(p, `setEngine('bass'); 0`); await p.waitForTimeout(300); assert.equal(await name(), b, 'choosing an engine does not rename');
    const eng = () => app(p, `BASS_PRE[preAt.get(preKey('bass'))][0].slice(0, 24)`), listPick = i => app(p, `enginePresetEntries('bass').groups.find(g => g[0] === 'Bass')[1][${i}].apply(); 0`);
    await app(p, `presetStep(1); 0`); assert.equal(await name(), await eng()); assert.ok((await label()).endsWith(' ' + await eng()));
    await app(p, `presetStep(1); 0`); assert.equal(await name(), await eng(), 'stepping keeps renaming');
    await listPick(4); assert.equal(await name(), await eng());
    await type('My bass'); await app(p, `presetStep(1); 0`); await listPick(2); assert.equal(await name(), 'My bass');
    await type('');
    // a user's own preset: named after it, and still automatic afterwards
    await app(p, `SP().voices.push({name:'Own one', v:voiceToJSON(V(), 'ref')}); saveSong(); onVoicePreset('u' + (SP().voices.length - 1)); 0`);
    assert.equal(await name(), 'Own one'); await pick(0, 1); assert.equal(await name(), a);
    // an old song (no flag) with a custom name keeps it
    await app(p, `const j = kitToJSON('ref'); j.voices[cur].name = 'Gran’s tin'; delete j.voices[cur].nmU; setKit(kitFromJSON(JSON.parse(JSON.stringify(j)))); select(1); 0`);
    await p.waitForTimeout(400); await pick(1, 2); assert.equal(await name(), 'Gran’s tin');
    // the flag survives save and reload
    await app(p, `const k = JSON.parse(JSON.stringify(kitToJSON('ref'))); setKit(kitFromJSON(k)); select(1); 0`); await p.waitForTimeout(400);
    assert.equal(await app(p, `V().nmU`), 1);
    // one undo step brings back the sound and the name
    await type(''); await pick(0, 1); await p.waitForTimeout(1500);
    const was = await app(p, `JSON.stringify([V().name, V().layers.map(L => [L.on, L.type, L.dec])])`);
    await pick(1, 2); await p.waitForTimeout(1500); assert.equal(await name(), b);
    await app(p, `undoStep(-1); 0`); await p.waitForTimeout(800);
    assert.equal(await app(p, `JSON.stringify([V().name, V().layers.map(L => [L.on, L.type, L.dec])])`), was);
    // an engine preset is one undo step too: sound and name together
    await app(p, `setEngine('bass'); 0`); await p.waitForTimeout(1500); await type(''); await listPick(3); await p.waitForTimeout(1500);
    const e0 = await app(p, `JSON.stringify([V().name, V().bass])`); await listPick(5); await p.waitForTimeout(1500);
    assert.notEqual(await app(p, `JSON.stringify([V().name, V().bass])`), e0);
    await app(p, `undoStep(-1); 0`); await p.waitForTimeout(800); assert.equal(await app(p, `JSON.stringify([V().name, V().bass])`), e0);
    assert.deepEqual(B.errors.filter(e => e.startsWith('pageerror')), []);
  } finally { await B.close(); }
});
