// IMPORTING PRESETS stops at what a song keeps of each kind (500 pad, 1000 layer, 500 engine, 100 a type of effect) and says how
// many were left out (audit F5, as D6 did for kit presets): the extras were imported, reported done, and dropped on the next load.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i >= 0 && j > i, 'moved: ' + a); return src.slice(i, j); };
function rig() {
  const c = { toasts: [], stored: [], toast(m) { c.toasts.push(m); }, saveSong() {}, console, sdbOk: true, smpStored: new Set(), smpHeld: new Map() };
  c.voiceFromJSON = j => ({ layers: j.layers || [] }); c.voiceToJSON = v => ({ layers: v.layers.map(l => ({ sample: l.sample && { id: l.sample.id } })) });
  c.smpId = () => 'id'; c.smpPut = smp => { c.stored.push(smp.name); return Promise.resolve(); };
  vm.createContext(c);
  vm.runInContext('var S = {presets:{voices:[], layers:[]}};\n' + cut('function normPresets(j){', 'async function pickDel(') + cut('function presetsByRef(P){', 'const fullKitPre') + cut('async function importPresetsFile(f){', '/* ===== FM PATCH IMPORT')
    + '\nthis.imp = importPresetsFile; this.norm = normPresets; this.S = S;', c);
  return c;
}
const list = (n, make) => Array.from({ length: n }, (_, i) => make('P' + i));
const pad = name => ({ name, v: { layers: [] } }), lay = name => ({ name, l: {}, vt: 0 }), eng = name => ({ name, engine: 'bass', p: {} }), fx = name => ({ name, f: {} });
const file = o => ({ text: async () => JSON.stringify(Object.assign({ app: 'thunder-presets', v: 1, voices: [], layers: [] }, o)) });
const reload = c => c.norm(JSON.parse(JSON.stringify(c.S.presets)));

for (const [what, cap, key, make, words] of [['pad', 500, 'voices', pad, 'pad presets'], ['layer', 1000, 'layers', lay, 'layer presets'], ['engine', 500, 'engines', eng, 'engine presets']]) {
  test(`${what} presets: what fits comes in, the rest is counted, nothing reported as imported is lost on reload`, async () => {
    const c = rig(); c.S.presets[key] = list(cap - 2, make);
    await c.imp(file({ [key]: list(5, make) }));
    assert.equal(c.S.presets[key].length, cap); assert.equal(reload(c)[key].length, cap);
    assert.ok(c.toasts[0].endsWith(`A song keeps up to ${cap} ${words}: 3 left out.`), c.toasts[0]);
  });
  test(`${what} presets: a file longer than the limit counts every one left out`, async () => {
    const c = rig(); await c.imp(file({ [key]: list(cap + 7, make) }));
    assert.equal(c.S.presets[key].length, cap); assert.ok(c.toasts[0].endsWith(`: 7 left out.`), c.toasts[0]);
  });
}
test('effect presets: 100 a type, each type counted on its own', async () => {
  const c = rig(); c.S.presets.fx = { dly: list(99, fx) };
  await c.imp(file({ fx: { dly: list(4, fx), rev: list(102, fx) } }));
  assert.equal(c.S.presets.fx.dly.length, 100); assert.equal(c.S.presets.fx.rev.length, 100); assert.equal(reload(c).fx.rev.length, 100);
  assert.ok(c.toasts[0].includes('Plus 101 engine, effect or kit presets.'), c.toasts[0]);
  assert.ok(c.toasts[0].includes('A song keeps up to 100 presets for each effect: 3 left out.') && c.toasts[0].endsWith(': 2 left out.'), c.toasts[0]);
});
test('within the limits nothing is said, and the samples of a left-out pad preset are not stored', async () => {
  const a = rig(); await a.imp(file({ voices: list(3, pad), layers: list(3, lay) })); assert.ok(!/left out/.test(a.toasts[0]), a.toasts[0]);
  const c = rig(); c.S.presets.voices = list(499, pad);
  await c.imp(file({ voices: list(2, name => ({ name, v: { layers: [{ sample: { name, b64: 'x', data: [1] } }] } })) }));
  assert.deepEqual(c.stored, ['P0']);
});
