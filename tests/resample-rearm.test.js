// M1: after a …chains Resample take the app puts Record back to Off; the chains editor must hear it, or its next save arms it again.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { extract } = require('./helpers/extract'), { editorPage } = require('./helpers/editor-page');
const clone = o => JSON.parse(JSON.stringify(o)), rec = d => d.modules.find(m => m.id === 'rs').params.rec;
const M = (id, type, x, params) => ({ id, type, scope: 'mono', pos: [x, 40], collapsed: false, params });
const PATCH = { format: 'chains.patch', version: 2, st2: 1, ti2: 1, meta: { name: 'P', created: 5, modified: 5 }, view: { x: 0, y: 0, zoom: 1, ui: 2 }, groups: [], custom: [], transport: { tempo: 120 },
  modules: [M('i', 'trackIn', 0, { track: 1, pre: 0 }), M('rs', 'resample', 200, { rec: 1, pad: 0 }), M('o', 'chainOut', 600, { track: 1, level: 1 })], cables: [] };

test('a later edit in the chains editor keeps Resample Off after a take', () => {
  const S = { chainPatch: clone(PATCH) };
  const E = editorPage('chains', { embed: { load: () => clone(PATCH), save: d => { S.chainPatch = d; }, mod() {}, param() {}, reload() {}, tracks: 32 } });
  assert.equal(rec(E.doc()), 1, 'the editor opened it Armed');
  const env = { S, rt: null, saveSong() {}, chApi: () => E.ctx.window.chainsEmbed, toast() {} };
  vm.createContext(env); vm.runInContext(extract('index.html', ['resampleApply']), env);
  env.resampleApply({ id: 'rs', peak: 0 });   // (a silent take: Record goes Off the same way, and nothing else is touched)
  assert.equal(rec(S.chainPatch), 0);
  assert.equal(rec(E.doc()), 0, 'the editor shows Off');
  E.ev('store.snapshot(); store.touch(); store.save();');   // any later edit
  assert.equal(rec(S.chainPatch), 0, 'the hand-off did not put Armed back');
});
