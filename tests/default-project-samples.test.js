// Audit D3: the saved default project keeps preset samples and Song IRs as {ref} only, so both "in use" sets (smpTidy's stored audio and
// the once-a-minute trim of held audio) must read it, or New project comes up silent. The real code is cut out of index.html.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
function cut(re, what) { const m = src.match(re); assert.ok(m, 'index.html: could not find ' + what); return m[0]; }
const DEF = JSON.stringify({ name: 'Default', presets: { voices: [{ v: { layers: [{ sample: { ref: 'presetSmp' } }] } }], kits: [{ kit: { voices: [{ layers: [{ sample: { ref: 'kitPreSmp' } }] }] } }] }, irs: [{ L: { ref: 'irL' }, R: { ref: 'irR' } }] });
function world(code, extra) {
  const ls = { 'thunderplus-default-song-v1': DEF };
  const c = vm.createContext(Object.assign({ JSON, Set, Map, Array, Promise, Object, setTimeout, KEY: 'thunderplus-kit-v1', TK: 'thunderplus-song-v1', DSK: 'thunderplus-default-song-v1', KIT_RESCUE: 'thunderplus-kit-rescue-v1',
    localStorage: { getItem: k => ls[k] || null }, kit: { voices: [] }, S: { presets: {}, irs: [] }, smpStored: new Set(), IRDATA: new Map(), tpLog: (w, e) => { throw e; } }, extra));
  vm.runInContext(code, c); return c;
}
const IDS = ['presetSmp', 'kitPreSmp', 'irL', 'irR', 'orphan'];
test('smpTidy keeps every sample the saved default project names', async () => {
  const del = [];
  const c = world(cut(/function smpTidy\(\)\{[\s\S]*?\n\}\n/, 'smpTidy'), { smpHeld: new Map(), smbRecent: () => [], otherTabs: async () => false, kvGet: async () => [],
    smpDb: async () => ({ transaction: () => { const q = {}; const st = { getAllKeys: () => { setImmediate(() => { q.result = IDS; q.onsuccess(); }); return q; }, delete: k => del.push(k) }; return { objectStore: () => st }; } }) });
  c.smpTidy(); await new Promise(r => setTimeout(r, 30));
  assert.deepEqual(del, ['orphan']);
});
test('the once-a-minute trim keeps the held audio and IR data the default project names', () => {
  let tick;
  const c = world(cut(/setInterval\(\(\) => \{\n  try \{\n    if \(\(typeof tp[\s\S]*?\n\}, 60000\);/, 'the held-sample trim'), { setInterval: f => { tick = f; }, undo: { past: [], future: [] },
    smpHeld: new Map(IDS.concat('a', 'b', 'c').map(i => [i, {}])) });
  c.IRDATA.set('irL', 1).set('irR', 1).set('orphan', 1); tick();
  assert.deepEqual([...c.smpHeld.keys()], ['presetSmp', 'kitPreSmp', 'irL', 'irR']);
  assert.deepEqual([...c.IRDATA.keys()], ['irL', 'irR']);
});
test('DSK is declared with the other storage keys, above anything that can tidy at start-up', () => {
  assert.ok(src.indexOf("DSK = 'thunderplus-default-song-v1'") < src.indexOf('let kit = loadSaved()'));
});
