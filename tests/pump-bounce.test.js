// PUMP BOUNCE (29 Nov 2026): the real pump.wasm's type 25. Default TAPS mode turns one impulse into a train of repeats whose gaps shrink; every factory preset
// runs to finite output; the app's effect lists carry it as pbounce. (Plugin-side DSP tests live in pump's tests/test_bounce.cpp.)
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const meta = vm.createContext({}); meta.globalThis = meta; vm.runInContext(H.read('pump/pump-meta.js'), meta);
const PM = meta.PUMP_META, SR = 48000, T = PM.types.indexOf('bounce'), fx = PM.fx.bounce;
function pump(){
  const z = () => 0, x = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(H.ROOT, 'pump/pump.wasm'))), {wasi_snapshot_preview1:{fd_close:z, fd_seek:z, fd_write:z, proc_exit:z}}).exports;
  if (x._initialize) x._initialize(); return x;
}
function run(x, over, seconds, impulse){
  const st = new Float32Array(x.memory.buffer, x.pump_stage(), 512);
  fx.params.forEach((p, i) => st[i] = p.s in over ? over[p.s] : p.def);
  const h = x.pump_new(T, SR); assert.ok(h >= 0, 'bounce starts'); const out = [];
  for (let b = 0; b < Math.ceil(seconds * SR / 128); b++){
    let io = [0, 1].map(c => new Float32Array(x.memory.buffer, x.pump_io(c), 128));
    io[0].fill(0); io[1].fill(0); if (b === 0 && impulse){ io[0][0] = 0.8; io[1][0] = 0.8; }
    x.pump_process(h, 128, 0);
    io = [0, 1].map(c => new Float32Array(x.memory.buffer, x.pump_io(c), 128)); for (let k = 0; k < 128; k++) out.push(io[0][k]);
  }
  x.pump_free(h); return out;
}
test('pump BOUNCE: type 25 in the wasm, its meta sits second to last (WARBLE follows)', () => {
  const x = pump(); assert.equal(T, 25); assert.equal(x.pump_types(), 27); assert.equal(x.pump_nparams(T), fx.params.length);
  assert.equal(fx.name, 'BOUNCE'); assert.ok(fx.about.length > 20 && fx.presets.length > 5);
});
test('pump BOUNCE: TAPS mode makes several repeats of an impulse, the gaps shrinking', () => {
  const x = pump(), out = run(x, {mix:100, time:200, bounces:8}, 1.2, true), at = [];
  for (let i = 1; i < out.length; i++) if (Math.abs(out[i]) > 0.02 && (!at.length || i - at[at.length - 1] > 200)) at.push(i);
  assert.ok(at.length >= 4, 'repeats found: ' + at.join(','));
  const gaps = at.slice(1).map((v, i) => v - at[i]); assert.ok(gaps[gaps.length - 1] < gaps[0], 'gaps shrink: ' + gaps.join(','));
});
test('pump BOUNCE: every factory preset renders finite audio', () => {
  const x = pump();
  for (const pr of fx.presets){ const out = run(x, Object.assign({mix:100}, pr.v), 0.4, true); assert.ok(out.every(Number.isFinite), pr.n + ': finite'); }
});
test('pump BOUNCE: the page lists it as a track effect', () => {
  const html = H.read('index.html');
  assert.ok(/const PUMP_CREATIVE = new Set\(\[[^\]]*'bounce'/.test(html), 'in PUMP_CREATIVE'); assert.ok(/bounce:'pBNCE'/.test(html), 'short name');
  assert.ok(/bounce:'Delays'/.test(html), 'picker group');
});
