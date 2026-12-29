// AUDIT D4: "Don't save" said a backup is kept, then replaced the project even when none was written.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
function cut(re, what) { const m = src.match(re); assert.ok(m, `index.html: could not find ${what}; the code moved or changed shape, so this test needs updating`); return m[0]; }

// The real okToLeave and backup, over a fake store. o.fail: 'set' | 'index' | 'loading'; answers: one per time the dialog shows.
function world(o = {}) {
  const kv = new Map(), asked = [];
  let n = 0;
  const c = vm.createContext({ console, JSON, Math, Date, Set, Map, Error, String, Array, Object, Promise,
    projDirty: true, smpNew: false, S: { name: 'Song', irs: [] }, projLabel: () => '', saveProj: async () => { c.saved = true; return true; },
    askPick: async (m, l) => { asked.push({ m, l: Array.from(l) }); if (o.between) o.between(o, n); return o.answers[n++]; },
    bkDirty: false, flushSong() {}, presetSmpFill: async () => {}, smpSaveGate: async () => o.fail !== 'loading', sdbOk: false, smpStored: null, projText: () => '{}',
    kvGet: async k => kv.get(k), kvDel: async k => kv.delete(k), kvSet: async (k, v) => { if (o.fail === 'set' || (o.fail === 'index' && k === 'bkIndex')) return false; kv.set(k, v); return true; },
    tpLog() {}, toastErr() {} });
  vm.runInContext(cut(/async function okToLeave\(what\)\{[\s\S]*?\n\}\n/, 'okToLeave') + cut(/const BK_N = 10, BK_MS = 180000;[^\n]*\n/, 'BK_N') +
    cut(/async function backupNow\(force\)\{[^\n]*\n/, 'backupNow') + cut(/async function backupNow0\(force\)\{[\s\S]*?\n\}\n/, 'backupNow0'), c);
  return { c, kv, asked, leave: () => vm.runInContext("okToLeave('opening another project')", c) };
}

test('“Don’t save” goes on once the backup is written', async () => {
  const w = world({ answers: [1] });
  assert.equal(await w.leave(), true); assert.equal(w.asked.length, 1); assert.equal(w.kv.get('bkIndex').length, 1);
});
for (const fail of ['set', 'index', 'loading']) {
  test(`“Don’t save” does not go on when the backup was not written (${fail}): it says so and asks again`, async () => {
    const w = world({ fail, answers: [1, -1] });
    assert.equal(await w.leave(), false); assert.equal(w.asked.length, 2);
    assert.match(w.asked[1].m.title, /No backup/i); assert.deepEqual(w.asked[1].l, ['Save project', 'Try the backup again', 'Go on without a backup']);
  });
}
test('after a failed backup, Save project saves, and the second choice tries the backup again', async () => {
  const s = world({ fail: 'set', answers: [1, 0] });
  assert.equal(await s.leave(), true); assert.equal(s.c.saved, true);
  const r = world({ fail: 'set', answers: [1, 1], between: (o, n) => { if (n === 1) o.fail = null; } });
  assert.equal(await r.leave(), true); assert.equal(r.kv.get('bkIndex').length, 1);
});
test('after a failed backup, going on without one is a choice said in words, never the default', async () => {
  const w = world({ fail: 'set', answers: [1, 2] });
  assert.equal(await w.leave(), true); assert.equal(w.asked.length, 2); assert.equal(w.kv.get('bkIndex'), undefined);
});
