// Build 765 (5 Dec): on a phone (no file handle, no path) Save suggests the song's file name, remembered across a relaunch; a shell that reports the picked name is followed.
// The real functions are cut out of index.html and run in a vm with a fake storage, song and shell.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const line = start => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); return src.slice(i, src.indexOf('\n', i)); };
const block = (start, end) => { const i = src.indexOf(start); assert.ok(i >= 0, 'missing: ' + start); const j = src.indexOf(end, i); assert.ok(j > i, 'missing end: ' + end); return src.slice(i, j); };
const code = [
  line('const safe = s =>'),
  line('const songNameDefault ='), line('const fileSongName ='),
  'let projLoose = null;', block('let projUri = null;', 'const PLK ='),
  line('const PLK ='), line('function projLooseSet('), line('try { const o = JSON.parse(localStorage.getItem(PLK)'),
  line('const projName = () =>'),
  line('function adoptFileName('),
  line('const shellSaves ='), line('const shellReports ='),
  block('let saveWaitEnd = null', 'async function writeOut('),
  block('async function deliverProj()', 'async function writeTo('),
].join('\n');
function rig(store = {}, { reports = true, report = null } = {}) {
  const calls = [], delivered = [];
  const ctx = vm.createContext({ Promise, JSON, String, localStorage: { getItem: k => (k in store ? store[k] : null), setItem: (k, v) => { store[k] = String(v); }, removeItem: k => { delete store[k]; } },
    S: { name: 'Song 1' }, tpLog() {}, saveSong() {}, draw() {}, msMeta: () => calls.push('msMeta'), dirtyShow() {}, projBlob: () => 'blob',
    window: reports ? { ThunderDl: { begin() {}, reportsResult: () => true } } : {}, projFile: null });
  ctx.deliver = async (name, blob) => { delivered.push(name); if (reports) setImmediate(() => ctx.window.__tpSaveDone && ctx.window.__tpSaveDone(report ? report(name) : name, 'saved', '')); };
  vm.runInContext(code + '\nthis.api = {projName, projLooseSet, deliverProj, adoptFileName, getLoose: () => projLoose};', ctx);
  return { ctx, api: ctx.api, calls, delivered, store };
}

test('a file opened without a handle: Save suggests the file name, even when the song has its own other name', () => {
  const R = rig(); R.ctx.S.name = 'My Tune'; R.api.projLooseSet('acid.thunder');
  assert.equal(R.api.projName(), 'acid.thunder'); assert.ok(R.calls.includes('msMeta'), 'the notification title is refreshed');
});
test('once the song is renamed, the song name wins', () => {
  const R = rig(); R.api.projLooseSet('acid.thunder'); R.ctx.S.name = 'Other'; assert.equal(R.api.projName(), 'Other.thunder');
});
test('a relaunch keeps it: the stored file name is read back at start-up', () => {
  const a = rig(); a.ctx.S.name = 'acid'; a.api.projLooseSet('acid.thunder');
  const b = rig(a.store); b.ctx.S.name = 'acid'; assert.deepEqual(JSON.parse(JSON.stringify(b.api.getLoose())), { f: 'acid.thunder', s: 'acid' });
  assert.equal(b.api.projName(), 'acid.thunder');
});
test('no file name known: the song name, as before (desktop / browser unchanged)', () => {
  const R = rig(); R.ctx.S.name = 'Demo'; assert.equal(R.api.projName(), 'Demo.thunder');
  R.api.projLooseSet(null); assert.equal(R.api.getLoose(), null); assert.equal(R.store['thunderplus-projloose-v1'], undefined);
});
test('Save by download remembers the name it saved under', async () => {
  const R = rig(); R.ctx.S.name = 'Beat'; assert.equal(await R.api.deliverProj(), true);
  assert.deepEqual(R.delivered, ['Beat.thunder']); assert.equal(R.api.projName(), 'Beat.thunder'); assert.ok(R.store['thunderplus-projloose-v1']);
});
test('a shell that reports the name picked in the dialog: the song takes it when it still had a default name, and the next Save suggests it', async () => {
  const R = rig({}, { report: () => 'Night Drive.thunder' });
  assert.equal(await R.api.deliverProj(), true);
  assert.equal(R.ctx.S.name, 'Night Drive'); assert.equal(R.api.projName(), 'Night Drive.thunder');
});
test('a cancelled save remembers nothing', async () => {
  const R = rig(); R.ctx.deliver = async () => { setImmediate(() => R.ctx.window.__tpSaveDone('x', 'cancelled', '')); };
  assert.equal(await R.api.deliverProj(), false); assert.equal(R.api.getLoose(), null);
});
test('page wiring: loading a file with no handle stores its name; New project and the media title use it', () => {
  assert.match(src, /if \(where && where\.file && !where\.path && !where\.h && name\) projLooseSet\(name\);/);
  assert.match(src, /projLooseSet\(null\); setDirty\(false\); \}\)\(\); \}/);
  assert.match(src, /const projTitle = \(\) => projLabel\(\) \|\| \(projLoose && projLoose\.s === S\.name \? projLoose\.f : ''\);/);
  assert.equal((src.match(/deliverSaved\(projName\(\)/g) || []).length, 0, 'every project save goes through deliverProj');
});
