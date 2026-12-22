// File sources for ZIP, PRISM (A and B) and BREAK (build 791, needs pump #16's wasm: psyn_file_slot): the pad's own sounds, kept as samples on layers that never
// play (FREEZE 7, ZIP 6, PRISM A 5 / B 4, BREAK 3), played by the live nodes (processorOptions.files and the {file} message with a slot) and by the renders.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');

function load() {
  const c = { console: { warn() {}, log() {} }, Math, Float32Array, Uint8Array, WebAssembly, Object, Array, Set, Map, JSON, String, Number, isFinite };
  c.globalThis = c; c.self = c; vm.createContext(c);
  vm.runInContext(H.read('pump/synth/pump-synth-meta.js'), c); vm.runInContext(H.read('pump/synth/pump-synth-engine.js'), c);
  c.PsynCore.attachModule(new WebAssembly.Module(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth.wasm'))));
  return c.PsynCore;
}
const P = load(), XE = P.xeng(), SR = 48000;
const pad = (k, o) => Object.assign(XE[k].d(), { tune: 0, level: 0, drive: 0 }, o || {});
const pk = d => { let m = 0; for (const v of d) m = Math.max(m, Math.abs(v)); return m; };
const diff = (a, b) => { const n = Math.min(a.length, b.length); let e = 0, t = 1e-9; for (let i = 0; i < n; i++) { e += Math.abs(a[i] - b[i]); t += Math.abs(a[i]); } return e / t; };
// a short synthetic sample: a few harmonics of f0 with a decay, plus a click every quarter second (so BREAK has something to slice)
const sample = (f0, secs) => { const n = Math.round(SR * secs), d = new Float32Array(n);
  for (let i = 0; i < n; i++) { const t = i / SR; d[i] = (0.4 * Math.sin(2 * Math.PI * f0 * t) + 0.2 * Math.sin(2 * Math.PI * f0 * 3 * t) + 0.1 * Math.sin(2 * Math.PI * f0 * 5.01 * t)) * (0.5 + 0.5 * Math.exp(-(t % 0.25) * 12)); if (i % (SR / 4) < 200) d[i] += 0.5 * (1 - (i % (SR / 4)) / 200); }
  return d; };
const LAYERS = { pfreeze: [7], pzip: [6], pprism: [5, 4], pbreak: [3] };
// a pad as the page keeps it: eight layers, the files on their layers, V.fileL (V.frzL for FREEZE)
const voice = (k, files) => { const V = { layers: Array.from({ length: 8 }, () => ({ on: false, type: 'sine' })) };
  files.forEach((d, slot) => { if (d) V.layers[LAYERS[k][slot]] = { on: false, type: 'sample', sample: { data: d, sr: SR, name: 'test' } }; });
  if (k === 'pfreeze') V.frzL = 7; else V.fileL = { [k]: LAYERS[k] }; return V; };
const A = sample(220, 3), B = sample(330, 3), BRK = sample(110, 8);

test('file sources: the page\'s file layers and rows (fileSpec, fileOf, rows un-hidden)', () => {
  assert.equal(JSON.stringify(['pfreeze', 'pzip', 'pprism', 'pbreak'].map(k => P.fileSpec(k).layers)), '[[7],[6],[5,4],[3]]');
  assert.equal(P.fileSpec('pzipl').layers[0], 6, 'a live twin uses its engine\'s layers');
  assert.equal(P.fileSpec('pmono'), null);
  const ui = P.xui();
  assert.ok(ui.pzip.rows.root, 'ZIP: ROOT is shown'); assert.ok(ui.pbreak.rows.file_bars, 'BREAK: FILE LENGTH is shown');
  assert.equal(ui.pzip.rows.source.min, 0, 'ZIP: File is a choice'); assert.equal(ui.pprism.rows.source_a.min, 0, 'PRISM: File A is a choice');
  assert.equal(ui.pbreak.rows.source.max, 14, 'BREAK: File is the last choice');
  assert.equal(ui.pprism.rows.source_b.f(1), 'File B', 'PRISM: B 1 reads File B');
  const f = P.fileOf('pprisml', voice('pprism', [A, B])); assert.equal(f.length, 2); assert.equal(f[0].data, A); assert.equal(f[1].data, B);
  assert.equal(JSON.stringify(P.fileOf('pzip', voice('pzip', [null]))), '[null]', 'no sample: none');
});

test('file sources: renders play the pad\'s file, differ from the built-in source, and are silent with no file', () => {
  const cases = [
    ['pzip', { source: 0 }, { source: 1 }, [A]],
    ['pprism', { source_a: 0, source_b: 0 }, { source_a: 1, source_b: 0 }, [A, null]],
    ['pbreak', { source: 14 }, { source: 0 }, [BRK]],
  ];
  for (const [k, file, built, fl] of cases) {
    const r = P.render(k, pad(k, file), SR, 1, voice(k, fl), 120), b = P.render(k, pad(k, built), SR, 1, null, 120), none = P.render(k, pad(k, file), SR, 1, null, 120);
    assert.ok(pk(r) > 0.01, k + ': the file plays (' + pk(r).toFixed(4) + ')');
    assert.ok(diff(r, b) > 0.2, k + ': differs from the built-in source (' + diff(r, b).toFixed(2) + ')');
    assert.ok(pk(none) < 1e-6, k + ': File with no file is silent');
  }
  // PRISM's second slot: File B on top of a built-in A, and a different file B is a different sound
  const a1 = pad('pprism', { source_a: 1, source_b: 1 }), withB = P.render('pprism', a1, SR, 1, voice('pprism', [null, B]), 120), withB2 = P.render('pprism', a1, SR, 1, voice('pprism', [null, A]), 120),
    off = P.render('pprism', pad('pprism', { source_a: 1, source_b: 0 }), SR, 1, null, 120);
  assert.ok(diff(withB, off) > 0.05, 'PRISM: File B is heard'); assert.ok(diff(withB, withB2) > 0.05, 'PRISM: B follows its own file');
  const both = P.render('pprism', pad('pprism', { source_a: 0, source_b: 1 }), SR, 1, voice('pprism', [A, B]), 120);
  assert.ok(pk(both) > 0.01 && diff(both, P.render('pprism', pad('pprism', { source_a: 0, source_b: 0 }), SR, 1, voice('pprism', [A, B]), 120)) > 0.05, 'PRISM: A and B together');
  // BREAK: FILE LENGTH changes the slicing
  const f1 = P.render('pbreak', pad('pbreak', { source: 14, file_bars: 0, kd: 2 }), SR, 1, voice('pbreak', [BRK]), 120), f2 = P.render('pbreak', pad('pbreak', { source: 14, file_bars: 2, kd: 2 }), SR, 1, voice('pbreak', [BRK]), 120);
  assert.ok(diff(f1, f2) > 0.05, 'BREAK: FILE LENGTH (1 bar / 4 bars) cuts the file differently');
});

// a live node, as pump-synth.test.js makes one (the wasm bytes in processorOptions), with files (processorOptions.files) if given
function liveNode(kind, over, files) {
  const c = H.workletScope({ Date }); H.load(c, 'pump/synth/pump-synth-worklet.js');
  const Proc = c.__registered['thunder-psyn'], bytes = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth.wasm')));
  const node = new Proc({ processorOptions: Object.assign({ p: pad(kind, over), bytes, files: files || [] }, P.liveSpec(kind)) });
  return { c, node };
}
const lanes = o => { const r = {}; for (let j = 0; j < 4; j++) { r['r' + j] = [1]; r['g' + j] = [0]; r['t' + j] = [0]; r['l' + j] = [0]; r['v' + j] = [100]; } for (const k in o) r[k] = o[k]; for (const k in r) r[k] = Float32Array.from(r[k]); return r; };
function play(node, blocks) { node.__t = (node.__t || 0) + 1; const out = new Float32Array(blocks * 128); for (let b = 0; b < blocks; b++) { const o = [[new Float32Array(128), new Float32Array(128)]]; node.process([], o, lanes({ t0: [node.__t], g0: [1] })); out.set(o[0][0], b * 128); } return out; }
function spy(c, name, log) { const X = c.__psynX; c.__psynX = Object.assign({}, X, { [name]: (...a) => { log.push(a); return X[name](...a); } }); }
const fmsg = (d, slot) => ({ d, sr: SR, slot });

test('file sources: live nodes play the file from processorOptions.files, and a {file} message with a slot loads one later', () => {
  const cases = [['pzipl', { source: 0 }, { source: 1 }, [fmsg(A, 0)], 'psyn_file_slot'], ['pprisml', { source_a: 0, source_b: 0 }, { source_a: 1, source_b: 0 }, [fmsg(A, 0)], 'psyn_file_slot'],
    ['pbreakl', { source: 14 }, { source: 0 }, [fmsg(BRK, 0)], 'psyn_file_slot'], ['pfreezel', { source: 0 }, { source: 1 }, [fmsg(A, 0)], 'psyn_file']];
  for (const [k, file, built, files] of cases) {
    const live = liveNode(k, file, files), got = play(live.node, 300), bi = play(liveNode(k, built).node, 300), none = play(liveNode(k, file).node, 300);
    assert.ok(pk(got) > 0.01, k + ': the file plays live (' + pk(got).toFixed(4) + ')'); assert.ok(diff(got, bi) > 0.2, k + ': differs from the built-in source');
    assert.ok(pk(none) < 1e-6, k + ': File with no file is silent');
    // later, by message: the node that was silent now plays; the analysis ran once (the wasm call is made once per file, not per block)
    const late = liveNode(k, file), log = []; play(late.node, 4); spy(late.c, files[0].slot || k === 'pfreezel' ? (k === 'pfreezel' ? 'psyn_file' : 'psyn_file_slot') : 'psyn_file_slot', log);
    late.node.port.onmessage({ data: { file: files[0] } }); const after = play(late.node, 300); play(late.node, 100);
    assert.ok(pk(after) > 0.01, k + ': a file sent by message plays'); assert.equal(log.length, 1, k + ': loaded once, not per block (' + log.length + ' calls)');
    if (k !== 'pfreezel') assert.deepEqual([log[0][1], log[0][3]], [0, SR], k + ': slot 0 and its rate');
  }
  // PRISM's B: slot 1
  const { c, node } = liveNode('pprisml', { source_a: 1, source_b: 1 }), log = []; play(node, 4); spy(c, 'psyn_file_slot', log);
  const off = play(liveNode('pprisml', { source_a: 1, source_b: 0 }).node, 300);
  node.port.onmessage({ data: { file: fmsg(B, 1) } }); const withB = play(node, 300);
  assert.equal(log.length, 1); assert.equal(log[0][1], 1, 'slot 1 is File B'); assert.ok(diff(withB, off) > 0.05, 'File B is heard live');
  // and removing it ({d:null}) clears the slot
  node.port.onmessage({ data: { file: { d: null, slot: 1 } } }); play(node, 4); assert.equal(log.length, 2); assert.deepEqual([log[1][1], log[1][2]], [1, 0], 'slot 1 cleared (n = 0)');
});

test('file sources: a saved and loaded pad keeps its files (the samples on their layers, V.fileL)', () => {
  const src = H.read('index.html'), cut = (re, w) => { const m = src.match(re); assert.ok(m, 'index.html: ' + w); return m[0]; };
  const code = [/function smpToJSON\(smp\)\{[\s\S]*?\nfunction smpB64\(d\)\{[\s\S]*?\n\}\n/, /function smpFromJSON\(j\)\{[\s\S]*?\nfunction smpUnB64\(b\)\{[\s\S]*?\n\}\n/,
    /function layerToJSON\(L, noSmp\)\{[^\n]*\n/, /function layerFromJSON\(j\)\{[^\n]*\n/, /function voiceToJSON\(v, noSmp\)\{[^\n]*\n/, /function voiceFromJSON\(j\)\{[^\n]*\n/,
    /function freshLayer\(o\)\{[\s\S]*?\n\}\n/, /function mkVoice\(name, layers, o\)\{[\s\S]*?\n\}\n/].map((re, i) => cut(re, 'voice block ' + i)).join('\n');
  const c = vm.createContext({ Math, Object, Array, Number, JSON, Float32Array, Int16Array, Uint8Array, String, Map, Set, Error, let: 0,
    btoa: s => Buffer.from(s, 'binary').toString('base64'), atob: b => Buffer.from(b, 'base64').toString('binary'),
    clamp: (v, a, b) => Math.min(b, Math.max(a, v)), TYPE: new Proxy({}, { get: () => true }), smpId: () => 'id' });
  vm.runInContext('var _seed = 1000;\n' + code.replace(/^const /gm, 'var ').replace(/^function (\w+)/gm, 'var $1 = function $1') + '\nthis.rt = v => voiceFromJSON(JSON.parse(JSON.stringify(voiceToJSON(v, false))));', c);
  for (const [k, fl, file, built] of [['pzip', [A], { source: 0 }, { source: 1 }], ['pprism', [A, B], { source_a: 0, source_b: 1 }, { source_a: 1, source_b: 0 }], ['pbreak', [BRK], { source: 14 }, { source: 0 }], ['pfreeze', [A], { source: 0 }, { source: 1 }]]) {
    const v = voice(k, fl), v2 = c.rt(v); v2.layers.forEach(L => { L.sample && (L.sample.data = Float32Array.from(L.sample.data)); });
    const f = P.fileOf(k, v2); assert.equal(f.length, fl.length);
    f.forEach((s, i) => { assert.ok(s && s.data.length === fl[i].length, k + ': file ' + i + ' kept (' + (s && s.data.length) + ')'); assert.equal(s.sr, SR); });
    assert.equal(JSON.stringify(v2.fileL), JSON.stringify(v.fileL)); assert.equal(v2.frzL, v.frzL);
    const r = P.render(k, pad(k, file), SR, 1, v2, 120); assert.ok(pk(r) > 0.01, k + ': the loaded pad plays its file'); assert.ok(diff(r, P.render(k, pad(k, built), SR, 1, null, 120)) > 0.2, k + ': and not the built-in source');
  }
});

test('file sources: the page wires them (Load sound… per slot, files in processorOptions, a file message per changed slot, 791 entries)', () => {
  const html = H.read('index.html'), sw = H.read('sw.js'), wk = H.read('pump/synth/pump-synth-worklet.js');
  assert.match(html, /function frzPanel\(\)/); assert.match(html, /\{files:fileMsgs\(V\)\}/, 'live nodes are made with their files');
  assert.match(html, /b\.node\.port\.postMessage\(\{file:fs\[sl\] \? \{d:fs\[sl\]\.data, sr:fs\[sl\]\.sr, slot:sl\}/, 'a changed file goes by message with its slot');
  assert.match(html, /w\.fileL = o/, 'the layer indices are kept on the pad');
  assert.match(wk, /psyn_file_slot/); assert.match(html, /\[791, '8 Dec'/); assert.match(html, /const BUILD = \d+;/); assert.match(sw, /thunderplus-v\d+/);
  assert.ok(/pump-synth\.wasm\?v=13/.test(html) && sw.includes('pump-synth.wasm?v=13'));
});
