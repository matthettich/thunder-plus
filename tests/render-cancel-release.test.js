// A CANCELLED PAGE RENDER IS LET GO (audit A3). An offline render can't be aborted, and one left suspended is never collected: its
// context and full-length buffer stayed, once per cancel. The real pass() and progress window, with a stand-in OfflineAudioContext.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const X = require('./helpers/extract');

const tick = () => new Promise(r => setImmediate(r));
const settle = async () => { for (let i = 0; i < 400; i++) await tick(); };

function make(){
  const all = [];
  const node = () => ({ gain:{value:1}, out:new Set(), connect(d){ this.out.add(d); }, disconnect(){ this.out.clear(); } });
  class OAC {   // renders only as far as it is resumed: each suspend point waits for resume(), as the browser's does
    constructor(ch, len, sr){ this.length = len; this.sampleRate = sr; this.destination = {}; this.stops = []; this.gains = []; this.started = this.done = false; all.push(this); }
    createGain(){ const g = node(); this.gains.push(g); return g; }
    suspend(at){ return new Promise(ok => this.stops.push({at, ok})); }
    resume(){ const r = this.go; this.go = null; if (r) r(); return Promise.resolve(); }
    startRendering(){ this.started = true; return (async () => {
      for (const s of this.stops.slice().sort((a, b) => a.at - b.at)){ await tick(); const w = new Promise(r => { this.go = r; }); s.ok(); await w; }
      this.done = true; return { getChannelData:() => new Float32Array(this.length) }; })(); }
  }
  const el = () => ({ style:{}, setAttribute(){}, append(){}, addEventListener(){}, remove(){}, querySelector:() => null });
  const c = vm.createContext({ console, window:{OfflineAudioContext:OAC}, document:{body:el(), addEventListener(){}, removeEventListener(){}}, el,
    S:{mst:null, mfx:[], master:255, mout:255, tfx:[[]], chainPatch:null, insts:[]}, NOWK:false,
    busClosure:k => k, pumpChainLatency:() => 0, pdcPlan:() => ({T:0}), safeLatency:() => 0, curve:() => 1, chainsFeed:() => false, fxAny:() => false,
    mwReady:async () => false, isLivePad:() => false, sfPrepare:async () => c.hold, hold:null,
    makePlayer:() => ({setMfx(){}, applyMix(){}, setFx(){}, pdcSync(){}, play(){}}), tfxChain:() => [], tfxErrAc:new WeakSet() });
  vm.runInContext(X.extract('index.html', ['RENDER_CANCEL', 'rprog', 'passProg', 'pass']), c);
  const seen = [];
  c.seen = seen;
  c.run = () => vm.runInContext(`rprog.open('t', 1); passProg = f => seen.push(f); pass([], new Set([0]), 48000 * 60, 48000, null, false, false)`, c);
  c.cancel = () => vm.runInContext('rprog.cancel()', c);
  return { c, all, seen };
}

test('cancel several renders part-way: each runs out unread, unplugged, and no progress is reported after it', async () => {
  const { c, all, seen } = make();
  for (let i = 0; i < 5; i++){
    const p = c.run(), out = assert.rejects(p, /render-cancelled/);
    for (let k = 0; k < 8; k++) await tick();
    const n = seen.length; assert.ok(n > 0 && !all[i].done, 'mid-render');
    c.cancel(); await out;   // the caller hears at once
    await settle();
    assert.equal(seen.length, n, 'no progress after Cancel');
    assert.equal(all[i].done, true, 'render ' + i + ' was not left suspended');
    assert.equal(all[i].gains[1].out.size, 0, 'the output is unplugged: nothing left to compute');
  }
  assert.equal(all.filter(o => o.started && !o.done).length, 0);
  assert.equal(vm.runInContext('rprog.halt', c), null, 'nothing holds the last context');
});
test('cancelled while the render is still being set up: it is never started', async () => {
  const { c, all } = make(); let go; c.hold = new Promise(r => { go = r; });
  const out = assert.rejects(c.run(), /render-cancelled/);
  await tick(); c.cancel(); go(); await out;
  assert.equal(all[0].started, false); assert.equal(all[0].stops.length, 0);
});
test('a render left to finish is unchanged and keeps no cancel hook', async () => {
  const { c, all } = make();
  const chs = await c.run();
  assert.equal(chs[0].length, 48000 * 60); assert.equal(all[0].done, true); assert.equal(all[0].gains[1].out.size, 1);
  assert.equal(vm.runInContext('rprog.halt', c), null);
});
