// A kit change throws the …waves editor away; removing its frame fires its pagehide, which saved its own (now old) patch over the
// new kit's (audit M7). The host's thunderWaves and setKit's drop are cut out of index.html; the editor is the whole waves page
// (tests/helpers/editor-page.js), and its frame's remove() fires pagehide, as the browser does.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const { editorPage } = require('./helpers/editor-page.js');

const src = H.read('index.html');
const cut = (from, to) => { const a = src.indexOf(from), b = src.indexOf(to, a); assert.ok(a >= 0 && b > a, from); return src.slice(a, b); };
const patch = name => ({ format: 'waves.patch', version: 1, meta: { name }, modules: [{ id: 'm1', type: 'vco', pos: [20, 20], params: {} }], cables: [] });

test('setKit: the discarded …waves editor cannot write the old patch, or an old edit, over the new kit', () => {
  const host = { kit: { waves: patch('old kit') }, mods: [], idleFadeWake() {}, tpLog() {}, undo: {}, performance: { now: () => 1e6 }, patchKey: d => JSON.stringify(d && d.modules), undoPush() {}, wavesChanged() {}, wvLiveMod: m => host.mods.push(m), console };
  host.window = host; vm.createContext(host);
  vm.runInContext('const WV = { frame:null, doc:null, born:0 };\n' + cut('window.thunderWaves = {', 'const wvApi = ') + '\nglobalThis.WV = WV;', host);
  const E = editorPage('waves', { embed: host.thunderWaves }); E.tick(); E.tick();
  E.ev(`doc.meta.name = 'old kit, unsaved edit'; store.touch()`);   // not handed over yet (1.2 s)
  host.WV.frame = { remove() { E.ctx.dispatchEvent({ type: 'pagehide' }); host.thunderWaves.mod({ op: 'param' }); } };
  // what setKit does with the new kit
  host.kit = { waves: patch('new kit') };
  const line = /WV\.doc = kit\.waves \|\| null; ([^\n]*?) cur = 0;/.exec(src); assert.ok(line, 'setKit drops the frame');
  vm.runInContext(line[1], host);
  assert.equal(host.kit.waves.meta.name, 'new kit');
  assert.equal(host.mods.length, 0, 'nor do its last live edits reach the new patch');
  assert.equal(host.WV.frame, null);
  // the next editor saves as before
  host.thunderWaves.save(patch('edited in the new editor')); assert.equal(host.kit.waves.meta.name, 'edited in the new editor');
  host.thunderWaves.mod({ op: 'param' }); assert.equal(host.mods.length, 1);
});
