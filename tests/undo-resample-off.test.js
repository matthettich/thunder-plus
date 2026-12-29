// UNDO AND AN ARMED RESAMPLE (audit F3): Record Armed was part of the song's undo states, so undo after a take set the …chains
// Resample to Armed again and the next bar recorded over the pad. The real undo code runs in a vm, with the real chains
// editor page (the stand-in DOM) as the open editor.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), { editorPage } = require('./helpers/editor-page');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i > 0 && j > i, 'could not find ' + a + ': the code moved, this test needs updating'); return src.slice(i, j); };
const line = a => { const i = src.indexOf(a); assert.ok(i > 0, 'could not find ' + a); return src.slice(i, src.indexOf('\n', i + 1) + 1); };
const code = [line('\nconst undo = {past:[]'), line('\nconst UNDO_MAX = '), line('\nfunction undoTrim(){'), line('\nfunction undoPush('),
  cut('function snap(){', 'const vUndo = '), cut('function undoStep(', 'setTimeout(kitUndoReset, 0);')].join('\n');

const clone = o => JSON.parse(JSON.stringify(o)), rec = d => d.modules.find(m => m.id === 'rs').params.rec;
const M = (id, type, x, params) => ({ id, type, scope: 'mono', pos: [x, 40], collapsed: false, params });
const PATCH = { format: 'chains.patch', version: 2, st2: 1, ti2: 1, meta: { name: 'P', created: 5, modified: 5 }, view: { x: 0, y: 0, zoom: 1, ui: 2 }, groups: [], custom: [], transport: { tempo: 120 },
  modules: [M('i', 'trackIn', 0, { track: 1, pre: 0 }), M('rs', 'resample', 200, { rec: 0, pad: 0 }), M('o', 'chainOut', 600, { track: 1, level: 1 })], cables: [] };

function rig() {
  const q = [], toasts = [], S = { name: 'a', song: [], chainPatch: clone(PATCH) };
  const E = editorPage('chains', { embed: { load: () => clone(PATCH), save: d => { S.chainPatch = d; }, mod() {}, param() {}, reload() {}, tracks: 32 } });
  const c = { console, JSON, Object, S, CH: { frame: true }, tp: {}, rt: null, cs: {}, last: {}, arrV: { top: 0 }, arrGrid: {}, workT: 0, recTake: false, undoHeld: false, undoWant: false, undoQuiet: false, kit: null,
    projPath: null, projFile: null, projUri: null, projLoose: null, queueMicrotask: f => q.push(f), performance: { now: () => 0 }, normSong: x => x, toast: m => toasts.push(m), tpLog: m => { throw new Error(m); },
    chApi: () => E.ctx.window.chainsEmbed, chainsDropFrame() {}, recEndTake() {}, kitFlush() {}, draw() {}, arrRows: () => 16, clamp: v => v, PumpFX: { _notifyAll() {} } };
  c.saveSong = () => vm.runInContext('snap()', c);
  vm.createContext(c);
  vm.runInContext(code.replace(/^(const|let) /gm, 'var ') + '\nundo.cur = JSON.stringify(S);', c);
  const flush = () => { while (q.length) q.shift()(); };
  const change = f => { f(c.S); c.saveSong(); flush(); };
  const setRec = v => change(s => { const p = clone(s.chainPatch); p.modules[1].params.rec = v; s.chainPatch = p; E.ctx.window.chainsEmbed.setDoc(p); });
  const step = d => { vm.runInContext(`undoStep(${d})`, c); flush(); };
  return { c, E, toasts, change, setRec, step, patchRec: () => rec(c.S.chainPatch), editorRec: () => rec(E.doc()) };
}
test('undo after a take never arms Resample again, in the song or the editor, and takes no empty step', () => {
  const r = rig();
  r.change(s => { s.name = 'b'; });
  r.setRec(1); r.setRec(0);   // armed, then the take: Record goes back to Off
  r.step(-1);
  assert.equal(r.patchRec(), 0); assert.equal(r.editorRec(), 0);
  assert.equal(r.c.S.name, 'a', 'the two Record-only steps change nothing, so one Undo reaches the change before them');
  r.step(1);
  assert.equal(r.c.S.name, 'b'); assert.equal(r.patchRec(), 0);
  r.step(1);
  assert.equal(r.patchRec(), 0); assert.equal(r.editorRec(), 0);
});
test('a take that also changed the song is undone, with Record left Off', () => {
  const r = rig();
  r.setRec(1);
  r.change(s => { const p = clone(s.chainPatch); p.modules[1].params.rec = 0; s.chainPatch = p; s.name = 'sliced'; r.E.ctx.window.chainsEmbed.setParam('rs', 'rec', 0); });
  r.step(-1);
  assert.equal(r.c.S.name, 'a'); assert.equal(r.patchRec(), 0); assert.equal(r.editorRec(), 0);
  r.step(1);
  assert.equal(r.c.S.name, 'sliced'); assert.equal(r.patchRec(), 0);
});
test('undo and redo of arming leave Record Off', () => {
  const r = rig();
  r.setRec(1); r.step(-1);
  assert.equal(r.patchRec(), 0); assert.equal(r.editorRec(), 0);
  r.step(1);
  assert.equal(r.patchRec(), 0); assert.equal(r.editorRec(), 0);
});
