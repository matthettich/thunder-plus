// STEREO RENDERS (15 Dec 2026): a pad whose engine has a stereo live twin (bass, acid, machine, the pump synths) renders both
// sides (the left as the result, the right as .r: the shape stereo samples use, which install() keeps as data2 and every player,
// the export and the native client already take). A mono engine renders one channel. Pad effects keep the image (they run once
// per side). Playback: stBuf makes a 2-channel buffer from data + data2.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const A = src.indexOf('/* ===ENGINE START=== */'), B = src.indexOf('/* ===ENGINE END=== */');
const ctx = vm.createContext({ console: { log() {}, warn() {}, error() {} }, Math, Float32Array, Float64Array, Int16Array, Int32Array, Uint8Array, Uint32Array, Array, Object,
  JSON, Map, Set, WeakMap, Number, String, Boolean, Error, Promise, setTimeout, clearTimeout, performance, WebAssembly, RegExp, Date, Symbol, isFinite, isNaN, parseInt, parseFloat });
ctx.globalThis = ctx; ctx.self = ctx;
vm.runInContext(H.read('pump/synth/pump-synth-meta.js'), ctx); vm.runInContext(H.read('pump/synth/pump-synth-engine.js'), ctx);
ctx.PsynCore.attachModule(new WebAssembly.Module(fs.readFileSync(H.ROOT + '/pump/synth/pump-synth.wasm')));
vm.runInContext('var S = {bpm:120, lpb:4};\n' + src.slice(A, B) + '\n;globalThis.__E = {renderVoice, mkVoice, XENG, FX, padFx, stereoTrim, normX};', ctx);
const E = ctx.__E, SR = 48000;
const xv = (engine, vals, o) => { const v = E.mkVoice('t', [], Object.assign({ len: 1, engine }, o)); v[engine] = Object.assign(E.XENG[engine].d(), vals || {}); return v; };
const diff = (a, b) => { let m = 0; for (let i = 0; i < a.length; i++) m = Math.max(m, Math.abs(a[i] - b[i])); return m; };
const peak = a => { let m = 0; for (const x of a) m = Math.max(m, Math.abs(x)); return m; };
const presetOf = (k, name) => ctx.PsynCore.xui()[k].pre.find(p => p[0] === name)[1];

test('a stereo pump synth renders two channels of the same length with L != R', () => {
  const d = E.renderVoice(xv('pcoil', presetOf('pcoil', 'Init')), SR, null, 0.5);
  assert.ok(d.r, 'the right channel rides on the left as .r');
  assert.equal(d.r.length, d.length);
  assert.ok(diff(d, d.r) > 1e-3, 'left and right differ');
  assert.ok(peak(d) > 0.01 && peak(d.r) > 0.01);
});

test('the bass engine renders stereo (its two sides were averaged to mono before); the mono sum is that old render', () => {
  const d = E.renderVoice(E.mkVoice('b', [], { engine: 'bass', len: 1 }), SR, null, 0.4);
  assert.ok(d.r && d.r.length === d.length && diff(d, d.r) > 1e-3);
});

test('a mono pump synth renders one channel (no .r, no extra memory)', () => {
  const d = E.renderVoice(xv('pmono', presetOf('pmono', 'Init')), SR, null, 0.5);
  assert.ok(!d.r, 'pmono has identical sides: one channel');
  assert.ok(peak(d) > 0.01);
});

test('a mono layers voice stays one channel', () => {
  const v = E.mkVoice('t', [{ type: 'sine', level: 0.8 }], { len: 1 });
  assert.ok(!E.renderVoice(v, SR, null, 0).r);
});

test('pad effects in the render keep L/R: a stereo pump synth through Degrade stays stereo, same length, both sides processed', () => {
  const fx = { type: 'degrade', on: true }; for (const k in E.FX.degrade.rows) fx[k] = E.FX.degrade.rows[k].d;
  Object.assign(fx, { bits: 6, noise: 0 });
  // (pad effects apply to the engines that are only ever rendered; pfreeze is one)
  const rd = xv('pfreeze', presetOf('pfreeze', 'Init'), { fx: [fx], tail: 0.1 }), r0 = E.renderVoice(Object.assign({}, rd, { fx: [] }), SR, null, 0.5), r1 = E.renderVoice(rd, SR, null, 0.5);
  assert.ok(r0.r && r1.r, 'stereo in, stereo out');
  assert.equal(r1.r.length, r1.length);
  assert.ok(diff(r1, r0) > 1e-3 || r1.length !== r0.length, 'the left was processed');
  assert.ok(diff(r1.r, r0.r) > 1e-3 || r1.length !== r0.length, 'the right was processed');
  assert.ok(diff(r1, r1.r) > 1e-3, 'L != R after the effect');
});

test('padFx on a mono input is unchanged (no .r appears)', () => {
  const fx = { type: 'degrade', on: true }; for (const k in E.FX.degrade.rows) fx[k] = E.FX.degrade.rows[k].d;
  const x = new Float32Array(4800).map((_, i) => Math.sin(i * 0.05) * 0.5);
  const y = E.padFx({ fx: [fx], tail: 0 }, x, SR, null);
  assert.ok(!y.r);
});

test('stereoTrim: sides that match come back mono, sides that differ stereo, one common length and a fade', () => {
  const L = new Float32Array(1000), R = new Float32Array(1000); for (let i = 0; i < 500; i++) { L[i] = 0.5; R[i] = 0.5; }
  const m = E.stereoTrim(L, R, L, SR); assert.ok(!m.r); assert.equal(m.length, 500);
  for (let i = 0; i < 300; i++) R[i] = -0.5; for (let i = 500; i < 700; i++) R[i] = 0.3;   // the right rings on after the left stops
  const s = E.stereoTrim(L, R, L, SR); assert.ok(s.r); assert.equal(s.length, 700); assert.equal(s.r.length, 700);
  assert.ok(Math.abs(s.r[s.r.length - 1]) < 0.3, 'faded');
});

test('playback takes both channels: the page builds a 2-channel buffer from data + data2 (stBuf)', () => {
  const m = /function stBuf\(ac, d, d2, sr\)\{[^\n]*/.exec(src); assert.ok(m, 'stBuf');
  const made = []; const ac = { createBuffer: (n, len, sr) => { const ch = Array.from({ length: n }, () => new Float32Array(len)); const b = { numberOfChannels: n, copyToChannel: (d, c) => ch[c].set(d), ch }; made.push(b); return b; } };
  const f = vm.runInNewContext(m[0] + ';stBuf', { Float32Array });
  const d = E.renderVoice(xv('pcoil', presetOf('pcoil', 'Init')), SR, null, 0.5);
  const b = f(ac, d, d.r || null, SR);
  assert.equal(b.numberOfChannels, 2);
  assert.ok(diff(b.ch[0], b.ch[1]) > 1e-3, 'the two channels carry different audio');
  const mono = f(ac, E.renderVoice(xv('pmono', presetOf('pmono', 'Init')), SR, null, 0.5), null, SR);
  assert.equal(mono.numberOfChannels, 1);
});

test('every place that takes a render sends data2 along: install, the Worker, the core client, export', () => {
  assert.match(src, /install\(i, \{sr:padSR\(\), bpm:padBpm\(i\), data:d, data2:d\.r \|\| null, st\}\)/);
  assert.match(src, /data2:d2, st:sts/);
  assert.match(src, /chs = d\.r \? \[d, d\.r\] : \[d\]/);
  const cc = H.read('thunder-core-client.js'); assert.match(cc, /c\.data2 && c\.data2\.length === c\.data\.length \? 2 : 1/);
  assert.match(src, /monoOf\(renderVoice\(v, sr, null, hold\)\)/, 'MUT / GEN variations fold a stereo render to its mid');
});
