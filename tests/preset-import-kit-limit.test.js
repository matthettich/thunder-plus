// IMPORTING PRESETS stops at the 24 kit presets a song keeps and says how many were left out (audit D6): the extras used to be imported,
// reported as done, and dropped on the next load. importPresetsFile and normPresets are the real ones, cut out of index.html.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i >= 0 && j > i, 'moved: ' + a); return src.slice(i, j); };
function rig(have) {
  const c = { toasts: [], stored: [], toast(m) { c.toasts.push(m); }, saveSong() {}, console, sdbOk: false, smpStored: null, smpHeld: new Map() };
  c.voiceFromJSON = j => ({ layers: j.layers || [] }); c.voiceToJSON = v => ({ layers: v.layers.map(l => ({ sample: l.sample && { id: l.sample.id } })) });
  c.smpId = () => 'id'; c.smpPut = smp => { c.stored.push(smp.name); return Promise.resolve(); };
  vm.createContext(c);
  vm.runInContext('var S = {presets:{voices:[], layers:[]}};\n' + cut('function normPresets(j){', 'async function pickDel(') + cut('function presetsByRef(P){', 'const fullKitPre') + cut('async function importPresetsFile(f){', '/* ===== FM PATCH IMPORT')
    + '\nthis.imp = importPresetsFile; this.norm = normPresets; this.S = S;', c);
  if (have) c.S.presets.kits = Array.from({ length: have }, (_, i) => ({ name: 'Have ' + i, kit: { voices: [] } }));
  return c;
}
const file = (n, sample) => ({ text: async () => JSON.stringify({ app: 'thunder-presets', v: 1, voices: [], layers: [],
  kits: Array.from({ length: n }, (_, i) => ({ name: 'In ' + i, kit: { voices: sample ? [{ layers: [{ sample: { name: 'In ' + i, b64: 'x', data: [1] } }] }] : [] } })) }) });
const kits = c => (c.S.presets.kits || []).length;
// a reload reads the song's presets through normPresets: nothing that was reported as imported may go then
const reload = c => (c.norm(JSON.parse(JSON.stringify(c.S.presets))).kits || []).length;

test('20 kit presets and a file of 10: 4 come in, 6 are reported left out, and nothing is lost on reload', async () => {
  const c = rig(20); await c.imp(file(10));
  assert.equal(kits(c), 24); assert.equal(reload(c), 24); assert.equal(c.S.presets.kits[23].name, 'In 3');
  assert.match(c.toasts[0], /Plus 4 engine, effect or kit presets\. A song keeps up to 24 kit presets: 6 left out\.$/);
});
test('a full song takes none; a file longer than the limit counts every one left out', async () => {
  const c = rig(24); await c.imp(file(3)); assert.equal(kits(c), 24); assert.match(c.toasts[0], /: 3 left out\.$/);
  const d = rig(0); await d.imp(file(30)); assert.equal(kits(d), 24); assert.match(d.toasts[0], /: 6 left out\.$/);
});
test('within the limit: all come in and nothing is said about it', async () => {
  const c = rig(20); await c.imp(file(4)); assert.equal(kits(c), 24); assert.ok(!/left out/.test(c.toasts[0]), c.toasts[0]);
});
test('the samples of a left-out kit preset are not stored', async () => {
  const c = rig(23); c.sdbOk = true; c.smpStored = new Set(); await c.imp(file(3, true)); assert.deepEqual(c.stored, ['In 0']);
});
