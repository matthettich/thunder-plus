// Stage 0 page fixes (docs/audits/2026-12-code-quality.md): F2 (IMPORT CHAINS keeps every module type …chains has), F8 (one scan says which tracks use a pad) and
// F9 (the preset picks are forgotten when the kit is replaced). The functions are taken out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const acorn = require('acorn'), walk = require('acorn-walk');
const H = require('./helpers'), X = require('./helpers/extract');
const src = H.read('index.html');

/* ---------- F2 ---------- */
const chainsCode = X.extract('index.html', ['CHAINS_TYPES', 'normalizeChainsImport', 'importChainsFile', 'macroLoad']);   // (macroLoad: the import hands the patch to it, macros M2; with no ThunderMacro in this scope it gives the patch back)
function mkImport() {
  const toasts = [];
  const ctx = vm.createContext({ S: {}, CH: {}, view: 'synth', toast: m => toasts.push(m), chainsDropFrame() {}, showChains() {}, saveSong() {}, chainsReload() {}, console });
  vm.runInContext(chainsCode, ctx);
  return { ctx, toasts, load: d => vm.runInContext('importChainsFile', ctx)({ name: 'x.json', text: async () => JSON.stringify(d) }) };
}
function editorTypes() {
  const keys = new Set();
  for (const m of H.read('chains/index.html').matchAll(/<script(?: type="module")?>([\s\S]*?)<\/script>/g)) {
    let ast; try { ast = acorn.parse(m[1], { ecmaVersion: 'latest', sourceType: 'module' }); } catch (e) { continue; }
    // every way the editor adds one: `const MODULES / SHARED_MODULES / PUMP_EDIT = {…}`, `Object.assign(SHARED_MODULES, {…})`, `SHARED_MODULES.x = …`
    const add = o => { for (const p of (o && o.properties) || []) if (p.key) keys.add(p.key.name || p.key.value); };
    const reg = n => n && n.type === 'Identifier' && (n.name === 'MODULES' || n.name === 'SHARED_MODULES');
    walk.simple(ast, {
      VariableDeclarator(n) { if (reg(n.id) || n.id.name === 'PUMP_EDIT') add(n.init); },
      CallExpression(n) { if (n.callee.type === 'MemberExpression' && n.callee.property.name === 'assign' && reg(n.arguments[0])) n.arguments.slice(1).forEach(add); },
      AssignmentExpression(n) { if (n.left.type === 'MemberExpression' && !n.left.computed && reg(n.left.object)) keys.add(n.left.property.name); }
    });
  }
  return [...keys].sort();
}
test('the page\'s list of …chains module types is the engine\'s and the editor\'s', () => {
  const E = H.freezeClock(H.workletScope()); H.load(E, 'chains/chains-worklet.js');
  const page = [...vm.runInContext('CHAINS_TYPES', mkImport().ctx)].sort();
  assert.deepEqual(page, Object.keys(E.ChainsDSP.MODULES).sort(), 'engine: update CHAINS_TYPES in index.html');
  assert.deepEqual(page, editorTypes(), 'editor: update CHAINS_TYPES in index.html');
});
const M = (id, type, params = {}) => ({ id, type, params });
test('a waves patch with shared types outside the old list imports whole, cables kept', async () => {
  const mods = [M('a', 'trackIn', { track: 2 }), M('b', 'filter'), M('c', 'spectral'), M('d', 'compressor'), M('e', 'ptube'), M('f', 'bytebeat'), M('o', 'out', { slot: 3 })];
  const cables = [['a', 'b'], ['b', 'c'], ['c', 'd'], ['d', 'e'], ['f', 'e'], ['e', 'o']].map(([x, y]) => ({ from: [x, 'out'], to: [y, 'in'] }));
  const r = mkImport(); assert.equal(await r.load({ format: 'waves.patch', meta: { name: 'W' }, modules: mods, cables }), true);
  const d = r.ctx.S.chainPatch;
  assert.equal(d.format, 'chains.patch');
  assert.equal(d.modules.map(m => m.type).join(), 'trackIn,filter,spectral,compressor,ptube,bytebeat,chainOut');
  assert.equal(d.modules[6].params.track, 3, 'Out became Chain Out on its slot\'s track');
  assert.equal(d.cables.length, cables.length);
  assert.equal(r.toasts.join(), 'Loaded “W”', 'nothing dropped: no note');
});
test('types …chains does not have are dropped with their cables, and the toast says how many', async () => {
  const r = mkImport();
  await r.load({ format: 'waves.patch', meta: { name: 'W' }, modules: [M('v', 'vco'), M('p', 'plaits'), M('f', 'filter'), M('o', 'out')], cables: [{ from: ['v', 'out'], to: ['f', 'in'] }, { from: ['p', 'out'], to: ['f', 'inR'] }, { from: ['f', 'out'], to: ['o', 'in'] }] });
  assert.equal(r.ctx.S.chainPatch.modules.map(m => m.id).join(), 'f,o'); assert.equal(r.ctx.S.chainPatch.cables.length, 1);
  assert.equal(r.toasts.join(), 'Loaded “W” · left out 2 modules that …chains doesn’t have');
});

/* ---------- F8 ---------- */
const useCode = X.extract('index.html', ['padTracks', 'padUsedText', 'padUseC', 'padUseMap', 'padUseState']);
// rows: [note, I column]; `on` says which tracks each phrase is on the song for
function mkUse({ insts, phrases, on, vtrk = false, parts }) {
  const S = { insts, parts, phrases: phrases.map(p => p.map(([note, ic]) => [note, -1, -1, -1, -1, ic])) };
  const ctx = vm.createContext({ S, songVer: 1, IC: 5, FX0: 6, RW: 6, NCOL: 1, NI: 64, FXC: {}, vtrk, voiceForTrack: t => t, isNoteV: v => v >= 0, plen: p => S.phrases[p].length,
    phraseTracks: () => new Map(on.map((ts, p) => [p, new Set(ts)]).filter(x => x[1].size)), tName: () => '', d2: n => String(n).padStart(2, '0'), Map, Set, Array });
  vm.runInContext(useCode, ctx);
  return { line: i => vm.runInContext('padUsedText(' + i + ')', ctx), state: i => vm.runInContext('padUseState(' + i + ')', ctx) };
}
test('a kit slot per track: the line names the track that picks the pad, as the outline does', () => {
  const r = mkUse({ vtrk: true, insts: [{ pad: 0 }, { pad: 9 }], phrases: [[[48, 1]]], on: [[2, 4]] });
  assert.equal(r.line(2), 'Track 03'); assert.equal(r.line(4), 'Track 05'); assert.equal(r.state(2), 1);
  assert.equal(r.line(9), 'unused', 'the instrument\'s own pad is not played'); assert.equal(r.state(9), 0);
});
test('a blank I column plays the phrase\'s last instrument, else 00: the line and the outline agree', () => {
  const r = mkUse({ insts: [{ pad: 3 }, { pad: 8 }], phrases: [[[48, -1]], [[-1, 1], [48, 1], [50, -1]]], on: [[0], [6]] });
  assert.equal(r.line(3), 'Track 01', 'no I column anywhere: instrument 00'); assert.equal(r.state(3), 1);
  assert.equal(r.line(8), 'Track 07'); assert.equal(r.state(8), 1);
});
test('a PERFORM part\'s pad counts for both', () => {
  const r = mkUse({ insts: [{ pad: 0 }], parts: [{ insts: [{ pad: 5 }] }], phrases: [[[48, 0]]], on: [[1]] });
  assert.equal(r.line(5), 'Track 02'); assert.equal(r.state(5), 1);
});

/* ---------- F9 ---------- */
function mkKit() {
  const code = X.extract('index.html', ['preAt', 'preKey', 'prePick', 'layAt', 'forgetPresetPicks', 'setKit']);
  const nop = () => {};
  const ctx = vm.createContext({ engUserAt: new Map(), Map, undo: { past: [] }, WV: {}, cur: 0, dirty: [], cache: [], setTimeout: nop, markChange: nop, kitFlush: nop, kitUndoJSON: () => '', undoTrim: nop,
    kitUndoBase: nop, resolveSamples: nop, sfPrepare: nop, livePush: nop,
    kitSlots: () => 16, nslots: () => 16, syncHeld: nop, growKit: nop, instFit: nop, NCON: () => false, buildPads: nop, refreshAll: nop, saveKit: nop, slotsUI: nop, V: () => ({ engine: 'bass' }) });
  vm.runInContext('let kit = {voices:[]}, NSLOT = 16;\n' + code, ctx);
  const run = s => vm.runInContext(s, ctx);
  const pick = () => run("prePick('bass', 4); layAt.set('0|1', {key:'f0:1'}); preAt.set('0|voice', {key:'k', name:'Old'}); engUserAt.set('1|vox', 'Mine')");
  return { run, pick, size: () => run('preAt.size + layAt.size + engUserAt.size') };
}
test('replacing the kit (load, project, factory, clear) and undoing a kit swap forget the preset picks', () => {
  for (const noUndo of ['false', 'true']) {
    const r = mkKit(); r.pick(); assert.equal(r.size(), 4);
    r.run('setKit({voices:Array.from({length:16}, () => ({}))}, ' + noUndo + ')');
    assert.equal(r.size(), 0, 'noUndo ' + noUndo);
  }
});
test('only a kit replacement forgets them: nothing else calls forgetPresetPicks', () => {
  assert.equal(src.match(/forgetPresetPicks\(\)/g).length, 2, 'the definition and setKit');
});
