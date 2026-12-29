// A6: one failed load of an effects module was cached for good: track effects stayed silent until a reload, and the toast blamed the
// browser. A failed load is now forgotten after a short back-off, the next use tries again, and the toast says what happened.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('vm');
const { extract } = require('./helpers/extract');

const tick = () => new Promise(r => setImmediate(r)), settle = async () => { for (let i = 0; i < 20; i++) await tick(); };
function make(o = {}){
  const calls = {add:[], fetch:[], toast:[], fx:0, sync:0}, timers = [], fail = {add:o.add || 0, fetch:o.fetch || 0};
  let n = 0;
  const ac = {audioWorklet:{addModule:async u => { calls.add.push(u); if (fail.add > 0){ fail.add--; throw new Error('AbortError'); } }}};
  const env = { ctx:ac, NOWK:false, window:{AudioWorkletNode:class {}}, wkOff:() => false, wkNote(){}, tpLog(){},
    fetch:async u => { calls.fetch.push(u); const bad = fail.fetch > 0; if (bad) fail.fetch--; return {ok:!bad, status:bad ? 503 : 200, text:async () => 'src'}; },
    Blob:class {}, URL:{createObjectURL:() => 'blob:' + (++n), revokeObjectURL(){}}, addModuleSrc:(a, src) => a.audioWorklet.addModule('blob:src'),
    tfxLoad:Promise.resolve(), tfxModLoad:Promise.resolve(), chnBin:() => true, tfxBin:() => true, TFX_SRC:'',
    setTimeout:(f, ms) => { timers.push({f, ms}); return 0; },
    S:{tfx:[[{}]], mfx:[], chainOn:[true], mst:{on:false}}, fxCount:a => a.length, rtPending:p => p, toastErr:m => calls.toast.push(m), safeLims:new Set(), mstNeedsWk:() => true, mstSync:() => calls.sync++,
    rt:{fxAsk:false, chnAsk:false, fxOk:false, chnOk:false}, chnSync:new WeakSet(), rtAllFx:() => { calls.fx++; env.wkAgain && env.wkAgain(); } };
  for (const f of ['rvMix', 'DegradeCore', 'VSampCore', 'StemCore', 'ResonCore', 'PitchFxCore', 'clkSpb', 'FlexCore', 'StepGateCore', 'RetrigCore', 'beatLock', 'bkHash', 'GrainsCore', 'ScrambleCore', 'GlitchCore']) env[f] = function(){};
  vm.createContext(env);
  vm.runInContext(extract('index.html', ['WK_RETRY_MS', 'wkRetry', 'tfxURL', 'tfxLoaded', 'chnURL', 'chnLoaded', 'chainsReady', 'tfxReady', 'rtTfxLoad', 'rtChnLoad', 'wkAgain', 'MW_URL', 'mwLoad', 'mwAgain', 'mwAdd', 'mwReady']), env);
  const backOff = () => timers.splice(0).forEach(t => { assert.ok(t.ms >= 1000 && t.ms <= 10000, 'a short back-off: ' + t.ms); t.f(); });
  return {env, ac, calls, backOff};
}

test('a failed effects load: said once, nothing retried during the back-off, the next use after it loads', async () => {
  const {env, calls, backOff} = make({add:2});   // chains, then the track effects
  env.rtTfxLoad(); await settle();
  assert.equal(env.rt.fxOk, false); assert.equal(env.rt.chnOk, false);
  assert.ok(calls.toast.includes('Track effects didn’t load: will try again.'), calls.toast.join('|'));
  assert.ok(calls.toast.includes('chains didn’t load: will try again.'), calls.toast.join('|'));
  assert.ok(!calls.toast.some(m => /newer browser/.test(m)));
  const n = calls.add.length, said = calls.toast.length;
  env.wkAgain(); await settle(); assert.equal(calls.add.length, n, 'inside the back-off: not asked again'); assert.equal(calls.toast.length, said);
  backOff(); env.wkAgain(); await settle();
  assert.equal(env.rt.fxOk, true); assert.equal(env.rt.chnOk, true); assert.equal(calls.toast.length, said);
  assert.equal(new Set(calls.add).size, calls.add.length, 'a new address each try: the browser keeps a failed one');
});
test('a chains fetch that answers with an error page is not kept as the module', async () => {
  const {env, ac, calls, backOff} = make({fetch:1});
  assert.equal(await env.chainsReady(ac), false); assert.equal(calls.add.length, 0, 'the error page never reaches the audio thread');
  backOff(); assert.equal(await env.chainsReady(ac), true); assert.equal(calls.fetch.length, 2);
});
test('the mastering / limiter module: tries again after the back-off, from a fresh copy', async () => {
  const {env, ac, calls, backOff} = make({add:1});
  assert.equal(await env.mwReady(ac), false); assert.equal(await env.mwReady(ac), false); assert.equal(calls.add.length, 1);
  backOff(); assert.equal(await env.mwReady(ac), true);
  assert.equal(calls.add.length, 2); assert.notEqual(calls.add[1], calls.add[0], 'not the address that failed');
});
test('a browser with no worklets is still told so, and is not asked again and again', async () => {
  const {env, calls, backOff} = make(); env.ctx.audioWorklet = null;
  env.rtTfxLoad(); await settle(); backOff(); env.wkAgain(); await settle();
  assert.deepEqual(calls.toast.sort(), ['Track effects need a newer browser here.', 'chains needs a newer browser here.']);
});
test('effect edits, PLAY, the pads and the limiters all count as a next use', () => {
  const src = require('./helpers.js').read('index.html');
  assert.match(src, /function rtFx\(t\)\{\n  if \(!rt\) return; wkAgain\(\);/);
  assert.match(src, /rtInit\(\); wkAgain\(\); const live = /);
  assert.match(src, /padRoute\(\); if \(padBus\.lim\._again\) padBus\.lim\._again\(\); return padBus\.in;/);
  assert.match(src, /inp\._again = \(\) => \{ if \(failed && !mwLoad\.has\(ac\)\)/);
});
