// CODE REVIEW (18 Dec, build 855): audio-thread fixes found by the review sweep, each driven for real here so a revert fails.
//   - waves live: a VoicePool swap by _shed / _recover left lane rows pointing past the new pool: the next block threw (node dead)
//   - core: a throw from a song step / an event ended the core processor for good; now the song is handed back ('self')
//   - master: SUPPRESSOR / LIMITER switched back on replayed the audio held from when they went off
//   - chains / waves loadPatch: a malformed cable dropped every cable after it; the graph compiled once per module and cable
//   - chains: a module that is NaN block after block rests instead of being re-created every block
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');

const wdoc = { format: 'waves.patch', version: 1, modules: [{ id: 'h', type: 'hostIn', scope: 'poly', params: { transpose: 0 } }, { id: 'a', type: 'vco', scope: 'poly', params: { wave: 1, tune: 0, fine: 0 } },
  { id: 'ea', type: 'adsr', scope: 'poly', params: { a: .005, d: .2, s: .7, r: .05 } }, { id: 'ga', type: 'vca', scope: 'poly', params: { gain: 1 } }, { id: 'o1', type: 'out', scope: 'mono', params: { slot: 1, level: 1 } }],
  cables: [{ from: ['h', 'pitch'], to: ['a', 'pitch'] }, { from: ['h', 'gate'], to: ['ea', 'gate'] }, { from: ['a', 'out'], to: ['ga', 'in'] }, { from: ['ea', 'out'], to: ['ga', 'cv'] }, { from: ['ga', 'out'], to: ['o1', 'in'] }] };
const peak = a => { let m = 0; for (const v of a) m = Math.max(m, Math.abs(v)); return m; };

function wavesScope() {
  const ctx = H.freezeClock(H.workletScope()); vm.runInContext(H.read('waves/waves-worklet.js'), ctx, { filename: 'waves-worklet.js' });
  const dsp = path.join(H.ROOT, 'waves/dsp/thunder-dsp.wasm');
  if (ctx.WavesDSP && fs.existsSync(dsp)) try { ctx.WavesDSP.wasmInit({ dspBytes: new Uint8Array(fs.readFileSync(dsp)) }); } catch (e) { /* the vco here is plain JS */ }
  return ctx;
}

test('waves live: a held note survives the engine shedding a voice and getting it back (no throw, the note sounds again)', () => {
  const ctx = wavesScope(), p = new ctx.__registered['thunder-wlive']({ processorOptions: { doc: wdoc, p: { bus: 1 } } });
  const P = { bpm: [120] }; for (let j = 0; j < 4; j++) Object.assign(P, { ['r' + j]: [1], ['g' + j]: [j === 0 ? 1 : 0], ['t' + j]: [j === 0 ? 1 : 0], ['l' + j]: [0], ['v' + j]: [100] });
  const run = n => { let m = 0; for (let b = 0; b < n; b++){ const outs = [[new Float32Array(128), new Float32Array(128)]]; assert.notEqual(p.process([], outs, P), false); m = Math.max(m, peak(outs[0][0])); } return m; };
  assert.ok(run(20) > 1e-4, 'the held note sounds');
  const e = p.e, top = e.voices.max - 1;
  p.lane[0].row = top; e.voices.rows[top].gate = 1; e.voices.rows[top].lane = 0;   // the held note on the pool's last row: a smaller pool has no such row
  e._shed(); assert.equal(e.voices.max, top, 'one voice shed');
  assert.doesNotThrow(() => run(4));
  assert.ok(run(20) > 1e-4, 'the held note is struck again on the new pool');
  // back up: the pool only grows with no gate on, so the note is let go of first, then held again on the new pool
  P.g0 = [0]; run(10);
  const small = e.voices; e.voicesMax0 = e.voices.max + 1; e._calm = 99; e._recover(0);
  assert.notEqual(e.voices, small, 'the pool was swapped'); assert.equal(e.voices.max, top + 1);
  assert.doesNotThrow(() => run(4));
  P.g0 = [1]; P.t0 = [2]; assert.ok(run(20) > 1e-4, 'a note sounds on the grown pool');
});

function coreScope() {
  let time = 0; const reg = {}, posts = [];
  const ctx = { console, Math, Float32Array, Float64Array, Int32Array, Uint32Array, Uint8Array, Map, Set, JSON, Date, Number, String, Object, Array, isFinite, parseInt, parseFloat,
    AudioWorkletProcessor: class { constructor() { this.port = { postMessage: m => posts.push(m), onmessage: null }; } }, registerProcessor: (n, c) => { reg[n] = c; }, sampleRate: 48000 };
  Object.defineProperty(ctx, 'currentTime', { get: () => time }); ctx.globalThis = ctx; vm.createContext(ctx); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' });
  return { ctx, proc: new reg['thunder-core']({}), posts, setTime: t => { time = t; } };
}
const outsFor = () => Array.from({ length: 40 }, () => [new Float32Array(128), new Float32Array(128)]);

test('core: a song step that throws hands the song back to the page (self) and the processor lives on', () => {
  const { proc, posts } = coreScope();
  proc.seq = { alive: () => true, time: 0, base: 0, step() { throw new Error('bad song'); } };
  let r; assert.doesNotThrow(() => { r = proc.process([], outsFor()); });
  assert.notEqual(r, false, 'still running');
  assert.equal(proc.seq, null);
  const self = posts.find(m => m.op === 'self'); assert.ok(self, 'the page is told'); assert.match(self.why, /^error: bad song/);
  assert.doesNotThrow(() => proc.process([], outsFor()));
});
test('core: one event that throws is skipped (reported once), the rows still go up', () => {
  const { proc, posts } = coreScope(); let n = 0;
  proc.seq = { alive: () => n < 2, time: 0, base: 0, bpm: 120, step() { n++; this.time += 0.01; return { t: this.time, evs: [{ type: 'boom' }], pos: null }; } };
  proc.ev = () => { throw new Error('x'); };
  assert.doesNotThrow(() => proc.process([], outsFor()));
  assert.equal(posts.filter(m => m.op === 'error').length, 1);
  assert.ok(posts.some(m => m.op === 'rows'));
});
test('core: a live node the page dropped is let go of', () => {
  const { ctx, proc } = coreScope(), node = { port: { postMessage() {} } };
  ctx.__tcNodes = new Map([['0:0:bass', node]]); proc.kv[0] = { lk: { kind: 'bass' } };
  const L = proc.lnode(0, 0, 0); assert.equal(L.proc, node); assert.equal(proc.lnodes.size, 1); assert.ok(proc.engL[0].has(L));
  ctx.__tcNodes.delete('0:0:bass');
  assert.equal(proc.lnode(0, 0, 0), null); assert.equal(proc.lnodes.size, 0, 'its entry is gone'); assert.equal(proc.engL[0].size, 0, 'and from the engine targets');
});
test('core: an override timeline the node never declares is pruned', () => {
  const { ctx, setTime } = coreScope(), node = {}, ov = ctx.tcOver(node), A = ctx.tcParam(ov, 'cCut', 0), P = { bpm: [120] };
  for (let i = 0; i < 500; i++) A.set(i, i * 0.001);
  setTime(1); for (let b = 0; b < 64; b++) ctx.__tcOv(node, P, 128);
  assert.ok(A.ev.length <= 1, 'events left: ' + A.ev.length); assert.equal(A.v0 === 499 || A.ev[0].v === 499, true, 'the last value is kept');
});
test('page: a dead core processor is noticed (processorerror)', () => {
  assert.match(H.read('index.html'), /n\.onprocessorerror = \(\) => \{ tpLog\('core processor'[^\n]*coreFail\(\{why:'processor error'\}\); else coreDrop\(\); \};/);
});

test('master: SUPPRESSOR and LIMITER switched back on start empty (no replay of the audio from when they went off)', () => {
  const ctx = H.workletScope(); vm.runInContext(H.read('master-worklet.js'), ctx, { filename: 'master-worklet.js' });
  const p = new ctx.__registered['thunder-master']({ processorOptions: { set: { sup: { on: true }, lim: { on: true } } } });
  const blk = v => { const a = new Float32Array(128).map((_, i) => v * Math.sin(i * 0.3)); const outs = [[new Float32Array(128), new Float32Array(128)]]; p.process([[a, a]], outs); return outs[0][0]; };
  for (let i = 0; i < 80; i++) blk(0.9);
  p.apply({ sup: { on: false }, lim: { on: false } });
  for (let i = 0; i < 80; i++) blk(0);
  p.apply({ sup: { on: true }, lim: { on: true } });
  let m = 0; for (let i = 0; i < 40; i++) m = Math.max(m, peak(blk(0)));
  assert.ok(m < 1e-6, 'silence in, silence out after switching on: ' + m);
});

function chainsEngine(file) {
  const ctx = H.freezeClock(H.workletScope()); vm.runInContext(H.read(file), ctx, { filename: file });
  return vm.runInContext('(typeof ChainsEngine !== "undefined" ? ChainsEngine : typeof WavesEngine !== "undefined" ? WavesEngine : null)', ctx) && ctx;
}
for (const file of ['chains/chains-worklet.js', 'waves/waves-worklet.js']) test(file + ': loadPatch skips a malformed cable and compiles the graph once', () => {
  const src = H.read(file);
  assert.match(src, /for \(const c of doc\.cables \|\| \[\]\) if \(c && Array\.isArray\(c\.from\) && Array\.isArray\(c\.to\)\) this\.connect/);
  assert.match(src, /\} finally \{ this\.graph\.hold = false; this\.graph\.compile\(\); \}/);
  assert.match(src, /compile\(\)\{\n    if \(this\.hold\)\{ this\.dirty = true; return; \}/);   // (macros M1: a held compile is noted, so a batch compiles only when an edit asked)
  const ctx = H.freezeClock(H.workletScope()); vm.runInContext(src, ctx, { filename: file });
  const name = file.startsWith('chains') ? 'chains' : 'waves', P = new ctx.__registered[name]({ processorOptions: {} }), E = P.engine, Graph = E.graph.constructor; let n = 0; const c0 = Graph.prototype.compile; Graph.prototype.compile = function () { if (!this.hold) n++; return c0.call(this); };
  const doc = JSON.parse(JSON.stringify(wdoc)); doc.cables.unshift(null, { from: ['h', 'gate'] });
  n = 0; assert.doesNotThrow(() => E.loadPatch(doc));
  if (name === 'waves') assert.equal(E.graph.cables.length, wdoc.cables.length, 'the cables after the bad ones are kept');   // (…chains has no such modules: nothing to wire, but nothing throws)
  assert.ok(n <= 3, 'compiled ' + n + ' times');
});
test('chains: a module NaN block after block rests a second instead of being re-created every block', () => {
  const ctx = H.freezeClock(H.workletScope()); vm.runInContext(H.read('chains/chains-worklet.js'), ctx, { filename: 'chains-worklet.js' });
  const E = new ctx.__registered.chains({ processorOptions: {} }).engine, def = ctx.ChainsDSP.MODULES.vca, create = def.create, process = def.process;
  let made = 0; def.create = sr => { made++; return create.call(def, sr); }; def.process = (st, io) => { for (const k in io.out) io.out[k].fill(NaN); };
  E.addModule('v', 'vca'); for (let b = 0; b < 2000; b++) E.process(128);
  def.create = create; def.process = process;
  assert.ok(made >= 8 && made <= 28, 'made ' + made + ' times in 2000 blocks (4 a rested second)');
});
test('chains: the tempo effects\' beat buffer grows with the block', () => {   // (source only: no engine here runs a block over 128)
  assert.match(H.read('chains/chains-worklet.js'), /if \(!st\.bp \|\| st\.bp\.length < ctx\.block\)\{ st\.bp = new Float32Array\(Math\.max\(ctx\.block, BLOCK\)\)/);
});
test('native client: a late answer to a superseded song ask does not overwrite the fit', () => {
  assert.match(H.read('thunder-core-client.js'), /if \(v === verdict && !\(reasons\[0\] === 'no-verdict'/);
});
