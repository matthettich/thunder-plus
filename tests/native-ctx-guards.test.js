// NATIVE RUN: the page's own AudioContext is not what is heard (build 797; owner's Fold 8: the page clock ran 1.25x wall time while the native engine played).
// glitchScan() must not count the page context's underruns when tp.nc; with tp.nc false it counts exactly as before. ncCtxClk() records a clock that disagrees with
// performance.now() by more than 2% once per native run. The pieces are cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const gs = src.match(/function glitchScan\(\)\{[\s\S]*?\n\}\n/), ck = src.match(/const ncCk = \{[^\n]*\n(?:function ncCtxClk\(\)\{[\s\S]*?\n\}\n)/);
assert.ok(gs, 'glitchScan not found'); assert.ok(ck, 'ncCtxClk not found');

function rig(nc, ev) {
  const c = { tp: { nc, on: true }, glitch: { n: 0, t: -1e9, rb: false, base: null, off: null }, document: { hidden: false }, added: 0, noted: 0, logs: [], now: 0,
    ctx: { state: 'running', currentTime: 0, sampleRate: 48000, playbackStats: { underrunEvents: ev || 0 } }, PB: { stopT: 0 },
    glitchBusy: () => true, glitchAdd: k => { c.added += k; }, dropNote: () => { c.noted++; }, pbLog: s => c.logs.push(s),
    NC: () => ({ clockInfo: () => ({ sr: 48000 }) }), performance: { now: () => c.now * 1000 } };
  vm.createContext(c); vm.runInContext(gs[0] + ck[0], c); return c;
}
const run = (c, code) => vm.runInContext(code, c);

test('web run: underruns are counted as before (glitch.n, glitchAdd, dropNote, glitch.t)', () => {
  const c = rig(false, 0); run(c, 'glitchScan()'); assert.equal(c.glitch.n, 0);
  c.ctx.playbackStats.underrunEvents = 3; c.now = 5; run(c, 'glitchScan()');
  assert.equal(c.glitch.n, 3); assert.equal(c.added, 3); assert.equal(c.noted, 1); assert.ok(c.glitch.t >= 0);
});
test('native run: the page context\'s underruns are not counted and glitch.t stays put', () => {
  const c = rig(true, 0); run(c, 'glitchScan()');
  c.ctx.playbackStats.underrunEvents = 9; run(c, 'glitchScan()'); run(c, 'glitchScan()');
  assert.equal(c.glitch.n, 0); assert.equal(c.added, 0); assert.equal(c.noted, 0); assert.equal(c.glitch.t, -1e9);
});
test('native run then web run: underruns from the native stretch are not charged to the page afterwards', () => {
  const c = rig(true, 0); run(c, 'glitchScan()'); c.ctx.playbackStats.underrunEvents = 9; run(c, 'glitchScan()');
  c.tp.nc = false; run(c, 'glitchScan()'); assert.equal(c.glitch.n, 0, 'rebased');
  c.ctx.playbackStats.underrunEvents = 10; run(c, 'glitchScan()'); assert.equal(c.glitch.n, 1);
});
test('the psFallback idle check is guarded by tp.nc, and the tooltip hides the count on a native run', () => {
  assert.match(src, /if \(psLive\.off \|\| aset\.psLive === 'render' \|\| !rt \|\| !rt\.pl \|\| !tp\.on \|\| tp\.nc \|\|/);
  assert.match(src, /\(glitch\.n && !tp\.nc \? ' Dropouts since/);
});
test('display spots use heardNow() on a native run and the page context otherwise', () => {
  assert.match(src, /fxcBeat\(at != null \? at : tp\.nc \? heardNow\(\) : ctx\.currentTime \+ 0\.01 - heardLat\(\) - moFxLat\(\) - phOff \/ 1000\)/);
  assert.match(src, /Math\.floor\(\(tp\.nc \? heardNow\(\) : ctx\.currentTime\) \* bpm \/ 60 \* 4\) % N/);
  assert.match(src, /at = tp\.nc \? heardNow\(\) : ctx \? ctx\.currentTime - lat : 0;/);
});

// the diagnostic: ctx advancing 1.25 s per wall second
function tick(c, secs, rate) { for (let i = 0; i < secs; i++) { c.now += 1; c.ctx.currentTime += rate; run(c, 'ncCtxClk()'); } }
test('native run, page clock 1.25x wall: one report line with both sample rates, once per run', () => {
  const c = rig(true); c.now = 100; tick(c, 20, 1.25);
  assert.equal(c.PB.ctxClk, 'page ctx clock 1.25x wall (sr 48000; native sr 48000)'); assert.equal(c.logs.length, 1);
});
test('native run, healthy clock (within 2%): no line', () => {
  const c = rig(true); c.now = 100; tick(c, 20, 1.01); assert.ok(!c.PB.ctxClk); assert.equal(c.logs.length, 0);
});
test('web run: the diagnostic never runs; a new native run starts clean', () => {
  const c = rig(false); c.now = 100; tick(c, 20, 1.25); assert.ok(!c.PB.ctxClk);
  c.tp.nc = true; tick(c, 7, 1.25); assert.ok(c.PB.ctxClk);
  c.tp.nc = false; run(c, 'ncCtxClk()'); c.PB.stopT = 1; c.tp.nc = true; tick(c, 2, 1); assert.equal(c.PB.ctxClk, '', 'cleared at the next native run');
});
