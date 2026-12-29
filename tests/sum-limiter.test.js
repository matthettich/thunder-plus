// A5: the pads' limiter and the song's each hold their own path under the ceiling, then the two were added at `master` with nothing
// after: together they passed full scale and clipped. The same limiter now sits after the sum, and a single path goes through unchanged.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { workletScope, load, testSignal } = require('./helpers.js');
const { extract } = require('./helpers/extract');

function graph(){
  const S = {limiter:true}, ports = [], notes = [];
  const node = name => ({name, out:new Set(), connect(d){ this.out.add(d); }, disconnect(d){ if (d === undefined) this.out.clear(); else { if (!this.out.has(d)) throw new Error('not connected: ' + name); this.out.delete(d); } }});
  const ctx = {destination:node('destination')};
  const env = { ctx, S, tpLog:(w, e) => { throw e; }, sndNote:s => notes.push(s),
    AudioWorkletNode:class { constructor(ac, name, o){ Object.assign(this, node('sum')); this.proc = name; this.set = o.processorOptions.set; this.msgs = []; this.port = {postMessage:m => this.msgs.push(m)}; ports.push(this); } } };
  vm.createContext(env);
  vm.runInContext(extract('index.html', ['SUM_LIM', 'sumLim', 'sumMake', 'sumRoute']), env);
  const master = () => { const m = node('master'), tap = node('meter'); m.connect(ctx.destination); m.connect(tap); env.master = m; return {m, tap}; };
  return {env, ctx, S, ports, notes, master};
}
const names = n => [...n.out].map(d => d.name).sort().join();

test('the limiter goes between master and the device, once; the meter tap stays', () => {
  const {env, ports, master} = graph(), {m} = master();
  env.sumMake(); env.sumMake();   // the song's limiter and the pads' both report in
  assert.equal(ports.length, 1); assert.equal(ports[0].proc, 'thunder-master');
  assert.equal(names(m), 'meter,sum'); assert.equal(names(ports[0]), 'destination');
});
test('LIMITER off takes it out of the path, on puts it back', () => {
  const {env, S, ports, master} = graph(), {m} = master(); env.sumMake();
  S.limiter = false; env.sumRoute(); assert.equal(names(m), 'destination,meter');
  S.limiter = true; env.sumRoute(); assert.equal(names(m), 'meter,sum'); assert.equal(ports.length, 1);
});
test('a new master (Reset audio engine) gets a new one, and the old is told to stop', () => {
  const {env, ports, master} = graph(); master(); env.sumMake();
  const {m} = master(); env.sumMake();
  assert.equal(ports.length, 2); assert.equal(ports[0].msgs.length, 1); assert.equal(ports[0].msgs[0].dispose, true); assert.equal(names(m), 'meter,sum');
});
test('if its processor dies, master goes straight to the device again (not silence)', () => {
  const {env, ports, notes, master} = graph(), {m} = master(); env.sumMake();
  ports[0].onprocessorerror(); assert.equal(names(m), 'destination,meter'); assert.equal(notes.length, 1);
});

test('its settings: a path under full scale comes out bit for bit (one sample later); the sum of two is held at full scale, not clipped flat', () => {
  const {env, ports, master} = graph(); master(); env.sumMake();
  const run = input => {
    const s = workletScope(); load(s, 'master-worklet.js');
    const p = new s.__registered['thunder-master']({processorOptions:{set:ports[0].set, meters:false}}), out = [new Float32Array(input.length), new Float32Array(input.length)];
    for (let i = 0; i < input.length; i += 128){ const x = input.subarray(i, i + 128), o = [new Float32Array(128), new Float32Array(128)]; p.process([[x, x]], [o]); out[0].set(o[0], i); out[1].set(o[1], i); }
    return out[0];
  };
  const one = testSignal(9600).map(v => v * 1.4), y = run(one);   // peaks near the path's own ceiling
  let pk = 0; for (const v of one) pk = Math.max(pk, Math.abs(v)); assert.ok(pk > 0.8 && pk <= 1, 'signal peak ' + pk);
  assert.deepEqual(y.subarray(1), one.subarray(0, -1), 'unchanged, a sample late');
  const two = new Float32Array(9600).map((_, i) => 1.6 * Math.sin(i / 7)), z = run(two);
  let zp = 0, flat = 0; for (let i = 4800; i < 9600; i++){ zp = Math.max(zp, Math.abs(z[i])); if (Math.abs(z[i]) >= 0.99999) flat++; }
  assert.ok(zp <= 1 && zp > 0.95, 'peak ' + zp); assert.ok(flat < 4800 * 0.1, 'turned down, not squared off: ' + flat + ' samples at full scale');
});
test('the live limiters put it in place, and both routings follow LIMITER', () => {
  const src = require('./helpers.js').read('index.html');
  assert.match(src, /inp\._st = 'worklet'; if \(ac === ctx\) sumMake\(\);/);
  assert.match(src, /function padRoute\(\)\{[\s\S]{0,300}?sumRoute\(\);/);
  assert.match(src, /function rtRoute\(\)\{[\s\S]{0,900}?sumRoute\(\);\n  moApply\(\);/);
});
