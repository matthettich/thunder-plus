// AUDIT D9: the autosaved song and the file Save writes to are stored apart, so two tabs could leave one of each.
// Both now carry the project's link id; a remembered file is only taken back when the ids match.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
function cut(re, what) { const m = src.match(re); assert.ok(m, `index.html: could not find ${what}; the code moved or changed shape, so this test needs updating`); return m[0]; }

// One tab: the real songStore, projSet and the start-up "take the file back" line, over storage shared between tabs.
function tab(ls, kv, name) {
  const link = (src.match(/const PJK = [\s\S]*?\nfunction songStore\(/) || [''])[0].replace(/function songStore\($/, '');
  const c = vm.createContext({ console, JSON, Math, Date, Promise, String, Object,
    localStorage: { getItem: k => (k in ls ? ls[k] : null), setItem: (k, v) => { ls[k] = String(v); }, removeItem: k => { delete ls[k]; } },
    TK: 'thunderplus-song-v1', PPK: 'pp', DESK: null, canFS: true, START: { held: false }, S: { name }, songOut: s => ({ name: s.name }),
    storeWrite: (k, v) => { ls[k] = v; return true; }, kvGet: async k => kv[k], kvSet: async (k, v) => { kv[k] = v; return true; },
    projLooseSet() {}, recentAdd() {}, projLabel: () => '', msMeta() {}, dirtyShow() {}, tpLog() {} });
  vm.runInContext('let projFile = null, projPath = null;\n' + link + cut(/function songStore\(\)\{[^\n]*\n/, 'songStore') +
    cut(/function projSet\(path, handle\)\{[\s\S]*?\n\}\n/, 'projSet') + cut(/if \(!DESK && canFS\) [^\n]*kvGet\('cur'\)[^\n]*\n/, 'the start-up file line'), c);
  return { open(h) { c.__h = h; vm.runInContext('projSet(null, __h)', c); }, edit() { vm.runInContext('songStore()', c); }, another() { vm.runInContext('projLinkNew(); projSet(null, null)', c); }, file: () => vm.runInContext('projFile', c) };
}
const tick = () => new Promise(r => setTimeout(r, 10));
const song = ls => JSON.parse(ls['thunderplus-song-v1']).name;

test('tab B opens another file, tab A is edited last: after a reload Save does not target B’s file', async () => {
  const ls = {}, kv = {};
  const a = tab(ls, kv, 'song A'), b = tab(ls, kv, 'song B'); await tick();
  a.open({ name: 'a.thunder' }); b.open({ name: 'b.thunder' }); await tick(); a.edit();
  const again = tab(ls, kv, song(ls)); await tick();
  assert.equal(song(ls), 'song A'); assert.equal(again.file(), null, 'B’s file is not attached to A’s song');
});
test('the tab that opened the file last is also the last to write: its file comes back', async () => {
  const ls = {}, kv = {};
  const a = tab(ls, kv, 'song A'), b = tab(ls, kv, 'song B'); await tick();
  a.open({ name: 'a.thunder' }); a.edit(); b.open({ name: 'b.thunder' }); await tick();
  const again = tab(ls, kv, song(ls)); await tick();
  assert.equal(song(ls), 'song B', 'opening a file stores that song with it'); assert.equal(again.file().name, 'b.thunder');
});
test('one tab, edit after opening, reload: the file comes back; a handle stored by an older build does too', async () => {
  const ls = {}, kv = {};
  const a = tab(ls, kv, 'song A'); await tick(); a.open({ name: 'a.thunder' }); a.edit(); await tick();
  const again = tab(ls, kv, song(ls)); await tick(); assert.equal(again.file().name, 'a.thunder');
  const old = tab({}, { cur: { name: 'old.thunder' } }, 'x'); await tick(); assert.equal(old.file().name, 'old.thunder');
});
test('audit D2: saving the project to a local file keeps its Drive file; opening another project leaves it behind', async () => {
  const ls = {}, a = tab(ls, {}, 'song A'); await tick(); a.open({ name: 'a.thunder' });
  const K = 'thunderplus-drive-proj-v1'; ls[K] = JSON.stringify({ id: 'D1', f: 'F', k: ls['thunderplus-projlink-v1'] });
  a.open({ name: 'a.thunder' }); assert.equal(JSON.parse(ls[K]).k, ls['thunderplus-projlink-v1'], 'still this project’s');
  a.another(); assert.notEqual(JSON.parse(ls[K]).k, ls['thunderplus-projlink-v1']);
  assert.match(cut(/function setSong\(s, msg\)\{[^\n]*\n/, 'setSong'), /try \{ projLinkNew\(\); \} catch\(e\)\{\} try \{ projSet\(null, null\); \}/);
});
