// PUMP WARBLE (1 Dec 2026, build 720): the real pump.wasm's type 26 (appended last, 27 types), its 22 parameters in the order of pump's tests/data/param_ids.txt, 21.5 ms of latency (PDC),
// the BLOOM button edge-counted like BOUNCE's Drop, and VERB's three new pitched modes (12 Aura, 13 Infinite, 14 Fifths). (Plugin-side DSP tests live in pump's tests/test_warble.cpp and test_verb.cpp.)
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const meta = vm.createContext({}); meta.globalThis = meta; vm.runInContext(H.read('pump/pump-meta.js'), meta);
const PM = meta.PUMP_META, SR = 48000, T = PM.types.indexOf('warble'), fx = PM.fx.warble;
// pump's tests/data/param_ids.txt, the WARBLE lines (index symbol): never reordered, only appended
const IDS = ['wow', 'wow_rate', 'sync', 'wow_note', 'flutter', 'flutter_rate', 'drift', 'drift_speed', 'stereo', 'saturation', 'tone', 'hiss', 'dropouts', 'age', 'bloom_on', 'bloom', 'bloom_time', 'stop', 'stop_time', 'mix', 'out_gain', 'bypass'];
function pump(){
  const z = () => 0, x = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(H.ROOT, 'pump/pump.wasm'))), {wasi_snapshot_preview1:{fd_close:z, fd_seek:z, fd_write:z, proc_exit:z}}).exports;
  if (x._initialize) x._initialize(); return x;
}
function make(x, over){
  const st = new Float32Array(x.memory.buffer, x.pump_stage(), 512);
  fx.params.forEach((p, i) => st[i] = p.s in over ? over[p.s] : p.def);
  return x.pump_new(T, SR);
}
function run(x, h, blocks, each){   // a 220 Hz sine through the slot; each(b) may change values (pump_values + pump_commit) before block b
  const out = [];
  for (let b = 0; b < blocks; b++){
    if (each) each(b);
    const io = [0, 1].map(c => new Float32Array(x.memory.buffer, x.pump_io(c), 128));
    for (let k = 0; k < 128; k++){ const v = 0.3 * Math.sin(2 * Math.PI * 220 * (b * 128 + k) / SR); io[0][k] = v; io[1][k] = v; }
    x.pump_process(h, 128, 0);
    const o = new Float32Array(x.memory.buffer, x.pump_io(0), 128); for (let k = 0; k < 128; k++) out.push(o[k]);
  }
  return out;
}
const rms = a => Math.sqrt(a.reduce((s, v) => s + v * v, 0) / a.length);
test('pump WARBLE: type 26 of 27 in the wasm, 22 parameters in pump\'s param_ids.txt order', () => {
  const x = pump(); assert.equal(T, 26); assert.equal(PM.types.length, 27); assert.equal(x.pump_types(), 27);
  assert.equal(x.pump_nparams(T), 22); assert.deepEqual([...fx.params.map(p => p.s)], IDS);
  assert.equal(fx.name, 'WARBLE'); assert.ok(fx.about.length > 20); assert.equal(fx.presets.length, 12);
});
test('pump WARBLE: reports 21.5 ms of latency (PDC), whatever the settings', () => {
  const x = pump(); let h = make(x, {}); assert.equal(x.pump_latency(h), 1032, '21.5 ms at 48 kHz'); x.pump_free(h);
  h = make(x, {wow:100, flutter:100, mix:0}); assert.equal(x.pump_latency(h), 1032); x.pump_free(h);
});
test('pump WARBLE: every factory preset renders finite audio', () => {
  const x = pump();
  for (const pr of fx.presets){ const h = make(x, pr.v); assert.ok(h >= 0, pr.n); const out = run(x, h, 200); assert.ok(out.every(Number.isFinite), pr.n + ': finite'); x.pump_free(h); }
});
test('pump WARBLE: BLOOM is edge-counted like BOUNCE\'s Drop (a rising edge fires it once; holding it high does not fire again)', () => {
  const x = pump(), iB = IDS.indexOf('bloom'), base = {bloom_on:1, bloom_time:1, wow:50, mix:100};
  const go = fire => { const h = make(x, base), V = new Float32Array(x.memory.buffer, x.pump_values(h), 22);
    const o = run(x, h, 400, b => { if (fire && b === 50){ V[iB] = 1; x.pump_commit(h); } if (fire && b === 60){ V[iB] = 0; x.pump_commit(h); } }); x.pump_free(h); return o; };
  const idle = go(false), fired = go(true);
  assert.ok(Math.abs(rms(idle.slice(300 * 128)) - rms(fired.slice(300 * 128))) > 0.03, 'firing changes the output (the bloom ran its course)');
  assert.ok(rms(idle.slice(0, 40 * 128)) === rms(fired.slice(0, 40 * 128)), 'nothing differs before the edge');
  const h = make(x, base), V = new Float32Array(x.memory.buffer, x.pump_values(h), 22);   // held high: one edge only, so the same as one press
  const held = run(x, h, 400, b => { if (b === 50){ V[iB] = 1; x.pump_commit(h); } if (b > 50 && b % 20 === 0){ V[iB] = 1; x.pump_commit(h); } }); x.pump_free(h);
  assert.ok(Math.abs(rms(held.slice(300 * 128)) - rms(fired.slice(300 * 128))) < 0.01, 'a held button does not restart the bloom');
});
test('pump VERB: 15 modes (12 Aura, 13 Infinite, 14 Fifths), the existing modes in place, 36 presets (six new)', () => {
  const v = PM.fx.verb, mode = v.params.find(p => p.s === 'mode');
  assert.equal(mode.max, 14); assert.equal(mode.ch.length, 15); assert.deepEqual([...mode.ch.slice(11)], ['Shimmer', 'Aura', 'Infinite', 'Fifths']);
  assert.deepEqual([...mode.ch.slice(0, 4)], ['Hall', 'Room', 'Chamber', 'Plate']); assert.equal(v.presets.length, 36);
  assert.equal(v.presets.filter(p => p.v.mode >= 12).length, 6, 'six presets use the new modes');
});
test('pump WARBLE and VERB: the chains editor and the page know them', () => {
  const html = H.read('index.html'), chains = H.read('chains/index.html'), cw = H.read('chains/chains-worklet.js');
  assert.ok(/const PUMP_CREATIVE = new Set\(\[[^\]]*'warble'/.test(html), 'in PUMP_CREATIVE'); assert.ok(/warble:'pWARB'/.test(html), 'short name'); assert.ok(/warble:'Modulation'/.test(html), 'picker group');
  assert.ok(!/const PUMP_NOTES = new Set\(\[[^\]]*'warble'/.test(html), 'WARBLE takes no MIDI notes');
  for (const s of [chains, cw]) assert.ok(/"pverb":\{[^]{0,400}?\["mode",0,"v",0,14,"lin",1,0,1\]/.test(s), 'VERB mode runs 0-14 in the chains module');
});
