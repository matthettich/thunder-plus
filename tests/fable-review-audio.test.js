// REVIEW (21 Dec): behaviour tests for the audio-thread fixes to the 15-21 Dec work. Each drives the real code, so a revert fails.
//   - idle gate: a note of NOTES FROM is input; only a quiet slot is gated (held / frozen loud sounds stay; self-noise effects are still gated)
//   - SPACE reverb dies away above 48 kHz (ThunderFx, …chains, …waves)
//   - waves live: a whole-patch reload while a note is held leaves no note on
//   - core: a step that throws in the RESUME replay / in PLAY / live
//   - chip live: a block that is not finite does not leave the node silent
// The ThunderFx parts need acorn (the rig of tests/idle-gate.test.js, with a sample rate and pump notes).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const HTML = H.read('index.html'), B = 128;
const ACORN = ['/opt/npm-tools/node_modules', path.join(H.ROOT, 'node_modules'), '/usr/lib/node_modules', '/usr/local/lib/node_modules'].find(d => fs.existsSync(path.join(d, 'acorn')));
const skip = { skip: !ACORN && 'needs acorn' };
const WK = ['rvMix', 'DegradeCore', 'VSampCore', 'ResonCore', 'PitchFxCore', 'clkSpb', 'FlexCore', 'StepGateCore', 'RetrigCore', 'beatLock', 'bkHash', 'GrainsCore', 'ScrambleCore', 'GlitchCore'];
let SRC = null;
function tfxSrc(){
  if (SRC) return SRC;
  const h = HTML, acorn = require(path.join(ACORN, 'acorn')), i0 = h.indexOf('<script>\n/* ===ENGINE START=== */'), s0 = i0 + 9, src = h.slice(s0, h.indexOf('\n</script>', s0));
  const ast = acorn.parse(src, { ecmaVersion: 'latest', sourceType: 'script', allowReturnOutsideFunction: true }), body = [...ast.body];
  for (const st of ast.body) { const c = st.type === 'ExpressionStatement' && st.expression.type === 'CallExpression' && st.expression.callee; if (c && c.body && c.body.body && c.end - c.start > 200000) body.push(...c.body.body); }
  const by = new Map(); for (const st of body) if ((st.type === 'FunctionDeclaration' || st.type === 'ClassDeclaration') && !by.has(st.id.name)) by.set(st.id.name, src.slice(st.start, st.end));
  const a = h.indexOf('const TFX_SRC = `') + 'const TFX_SRC = `'.length, b = h.indexOf('`;\nlet tfxBytes', a);
  return SRC = WK.map(n => by.get(n)).join('\n') + '\n' + new Function('return `' + h.slice(a, b) + '`')();
}
const bytes = f => new Uint8Array(fs.readFileSync(path.join(H.ROOT, f)));
const meta = vm.createContext({}); meta.globalThis = meta; vm.runInContext(H.read('pump/pump-meta.js'), meta);
const PM = meta.PUMP_META, TFXWASM = bytes('chains/dsp/tfx.wasm'), PUMPWASM = bytes('pump/pump.wasm');
const pslot = (type, over = {}, extra = {}) => { const fx = PM.fx[type]; return Object.assign({ key: '0:p' + type, pt: PM.types.indexOf(type), pv: fx.params.map(p => over[p.s] ?? p.def), bi: fx.params.findIndex(p => p.s === 'bypass'), on: true, slot: 0, sck: 0 }, extra); };
const wslot = (t, params, key = '0:x') => { const p = new Array(12).fill(0); params.forEach((v, i) => p[i] = v); return { key, t, p, on: true, slot: 0 }; };

function mkNode(chain, SR = 48000){
  delete globalThis.__pumpX; delete globalThis.__pumpMod; delete globalThis.__pumpBytes;
  const reg = {}, clk = {};
  new Function('AudioWorkletProcessor', 'registerProcessor', 'sampleRate', '__clk', 'let currentTime = 0; __clk.set = v => { currentTime = v; };\n' + tfxSrc())(class { constructor(){ this.port = { postMessage(){}, onmessage: null }; } }, (n, c) => { reg[n] = c; }, SR, clk);
  const node = new reg['thunder-tfx']({ processorOptions: { bytes: TFXWASM, pump: PUMPWASM, chain } });
  let blk = 0, sd = 12345; const rnd = () => { sd = (sd * 1664525 + 1013904223) >>> 0; return sd / 4294967296 - 0.5; };
  // amp: the input (a tone, or noise); 0: silence. play: the beat clock runs
  const step = (amp = 0, play = false, noise = false) => { clk.set(blk * B / SR); const a = new Float32Array(B); if (amp) for (let k = 0; k < B; k++) a[k] = Math.fround(noise ? 2 * amp * rnd() : amp * Math.sin((blk * B + k) * 0.05));
    const p = { bp: new Float32Array(B).fill(play ? blk * B / SR : -1), flx: Float32Array.of(-1), gat: Float32Array.of(-1), rtg: Float32Array.of(-1) }; for (let k = 0; k < 8; k++) p['sw' + k] = Float32Array.of(-1);
    const o = [new Float32Array(B), new Float32Array(B)]; node.process([[a, a], [], []], [o], p); blk++; let pk = 0; for (let k = 0; k < B; k++) pk = Math.max(pk, Math.abs(o[0][k]), Math.abs(o[1][k])); return pk; };
  const run = (s, amp, play, noise) => { let pk = 0; for (let b = 0, n = Math.ceil(s * SR / B); b < n; b++) pk = Math.max(pk, step(amp, play, noise)); return pk; };
  return { node, step, run, now: () => blk * B / SR, msg: m => node.port.onmessage({ data: m }) };
}

/* ── 1. a note of NOTES FROM is input ── */
test('idle gate: a note of NOTES FROM wakes a rested pump GRAIN, it is not gated while the note is held, and is again 21 s after the note-off', skip, () => {
  const g = freeze => [pslot('grain', { mix: 100, freeze, out_gain: -12 }, { cr: true })];   // (quiet: a frozen GRAIN below the -34 dB line, so it does rest)
  const N = mkNode(g(0)), s = N.node.slots[0];
  N.run(1, 0.03, false); N.msg(g(1));
  N.run(24, 0); assert.equal(s.gz, true, 'the slot rests before the note'); assert.equal(N.run(1, 0), 0);
  N.msg({ pmidi: [[0, N.now(), 0x90, 60, 100]] });
  N.run(0.1, 0); const after = N.run(1.9, 0); assert.ok(after > 0.005, 'the note sounds 0.1 - 2 s after it started: ' + after);
  N.run(22, 0); const held = N.run(1, 0); assert.equal(s.gz, false, 'held for 25 s: not gated'); assert.ok(held > 0.005, 'and still sounding: ' + held);
  N.msg({ pmidi: [[0, N.now(), 0x80, 60, 0]] });
  N.run(19, 0); assert.equal(s.gz, false, 'not yet 20 s after the note-off');
  N.run(4, 0); assert.equal(s.gz, true, 'gated after the note-off'); assert.equal(N.run(1, 0), 0);
});

/* ── 2. only a quiet slot is gated ── */
// TapeDelay2's speed parameter for a time in ms, as index.html's FX.delay.map
const delay = (ms, fb) => wslot(9, [Math.pow((Math.max(1, Math.min(26, 88200 / (ms / 1000 * 48000))) - 1) / 25, 0.25), fb, 0.5, 0, 0, 1]);
for (const [name, chain, freeze] of [
  ['pump VERB frozen', f => [pslot('verb', { mix: 100, freeze: f })], true],
  ['pump ECHO frozen', f => [pslot('echo', { mix: 100, freeze: f })], true],
  ['Tape delay in self-oscillation', () => [delay(300, 1)], false]]) {
  test('idle gate: ' + name + ' (loud, silent input, clock stopped) is still sounding after 60 s', skip, () => {
    const N = mkNode(chain(0)); N.run(2, 0.5, true); if (freeze) N.msg(chain(1));
    N.run(56, 0); const pk = N.run(4, 0); assert.ok(pk > 0.02, 'still sounding: ' + pk); assert.equal(N.node.slots[0].gz, false);
  });
}
test('idle gate: a held sound that has fallen below -34 dB is faded and rested by about 21 s', skip, () => {
  const N = mkNode([pslot('verb', { mix: 100 })]), s = N.node.slots[0]; N.run(2, 0.003, true); N.msg([pslot('verb', { mix: 100, freeze: 1 })]);
  N.run(17, 0); const before = N.run(2, 0); assert.ok(before > 1e-4 && before < 0.02, 'a quiet frozen reverb at 19 s: ' + before); assert.equal(s.gz, false);
  N.run(3, 0); assert.equal(s.gz, true); assert.equal(N.run(1, 0), 0);
});
for (const [name, slot] of [['Degrade (t 99)', wslot(99, [8, 48000, 1, 0.5, 0, 0, 1])], ['Lo-fi (t 21)', wslot(21, [0.2, 0.05, 1, 1])]]) {
  test('idle gate: ' + name + ' is gated at about 21 s though its own noise is above -34 dB', skip, () => {
    const N = mkNode([slot]); N.run(0.5, 0.3); N.run(16.5, 0); const pk = N.run(2, 0); assert.ok(pk > 0.02, 'loud noise floor at 19 s: ' + pk);
    N.run(3, 0); assert.equal(N.node.slots[0].gz, true); assert.equal(N.run(1, 0), 0);
  });
}
test('idle gate: Tape delay 1800 ms, feedback 0.9: it rests only once the echoes are down, and later input brings no old echo back', skip, () => {
  const N = mkNode([delay(1800, 0.9)]), s = N.node.slots[0]; N.run(2, 0.8, true);
  for (let t = 0; !s.gz && t < 120; t++) N.run(1, 0);
  assert.equal(s.gz, true, 'it does rest');
  N.run(30, 0); N.step(1e-5); const back = N.run(8, 0); assert.ok(back < 0.03, 'old echoes after one block of input: ' + back);
});

/* ── 3. SPACE above 48 kHz ── */
const db = v => 20 * Math.log10(Math.max(v, 1e-12));
test('SPACE in a ThunderFx slot dies away (below -60 dB at 16 s) at 44.1, 48, 88.2 and 96 kHz, SIZE 0.5 and full', skip, () => {
  for (const sr of [44100, 48000, 88200, 96000]) for (const size of [0.5, 1]) {
    // (the page's map: size capped at SPACE_SIZE_MAX, fully wet; the clock runs, so the idle gate cannot be what silences it)
    const N = mkNode([wslot(20, [Math.min(size, 0.9), 0.55, 0.7, 0.4, 0.6, 0.2, 0.1, 1])], sr);
    const on = N.run(1, 0.25, true, true); assert.ok(on > 0.01, 'it sounds at ' + sr); N.run(15, 0, true);
    const tail = N.run(1, 0, true); assert.ok(db(tail) < -60, sr + ' Hz size ' + size + ': ' + db(tail).toFixed(1) + ' dB');
  }
});
for (const [file, dsp] of [['chains/chains-worklet.js', 'ChainsDSP'], ['waves/waves-worklet.js', 'WavesDSP']]) {
  test(file + ': its SPACE module dies away at 96 and 88.2 kHz', () => {
    const ctx = H.pageScope(); vm.runInContext(H.read(file), ctx, { filename: file }); const D = ctx[dsp];
    D.wasmInit({ tfxBytes: TFXWASM }); const def = D.MODULES.space; assert.ok(D.WASM.tfxX);
    for (const sr of [88200, 96000]) for (const size of [0.5, 1]) {
      const st = def.create(sr), p = {}; for (const k in def.params) p[k] = def.params[k][0]; p.size = size; p.mix = 1;
      const io = { in: { in: new Float32Array(B), inR: new Float32Array(B) }, out: { out: new Float32Array(B), outR: new Float32Array(B) }, p, linked: new Set() };
      const c = { sr, block: B, transport: { tempo: 120 } }; let sd = 7, on = 0, tail = 0;
      for (let b = 0, n = Math.ceil(17 * sr / B), one = sr / B; b < n; b++){
        for (let i = 0; i < B; i++){ sd = (sd * 1664525 + 1013904223) >>> 0; io.in.in[i] = io.in.inR[i] = b < one ? (sd / 4294967296 - 0.5) * 0.5 : 0; }
        def.process(st, io, c);
        for (let i = 0; i < B; i++){ const v = Math.max(Math.abs(io.out.out[i]), Math.abs(io.out.outR[i])); if (b < one) on = Math.max(on, v); else if (b >= 16 * one) tail = Math.max(tail, v); }
      }
      def.destroy(st);
      assert.ok(on > 0.01, 'it sounds'); assert.ok(db(tail) < -60, sr + ' Hz size ' + size + ': ' + db(tail).toFixed(1) + ' dB');
    }
  });
}

/* ── 4. waves live: a whole-patch reload while a note is held ── */
const wdoc = tune => ({ format: 'waves.patch', version: 1, modules: [{ id: 'h', type: 'hostIn', scope: 'poly', params: { transpose: 0 } }, { id: 'a', type: 'vco', scope: 'poly', params: { wave: 0, tune, fine: 0 } },
  { id: 'ea', type: 'adsr', scope: 'poly', params: { a: .005, d: .2, s: .7, r: .05 } }, { id: 'ga', type: 'vca', scope: 'poly', params: { gain: 1 } }, { id: 'o1', type: 'out', scope: 'mono', params: { slot: 1, level: 1 } }],
  cables: [{ from: ['h', 'pitch'], to: ['a', 'pitch'] }, { from: ['h', 'gate'], to: ['ea', 'gate'] }, { from: ['a', 'out'], to: ['ga', 'in'] }, { from: ['ea', 'out'], to: ['ga', 'cv'] }, { from: ['ga', 'out'], to: ['o1', 'in'] }] });
function waves(){
  const ctx = H.freezeClock(H.workletScope()); vm.runInContext(H.read('waves/waves-worklet.js'), ctx, { filename: 'waves-worklet.js' });
  const p = new ctx.__registered['thunder-wlive']({ processorOptions: { doc: wdoc(0), p: { bus: 1 } } });
  const run = (n, gate) => { let pk = 0, up = 0, last = 0; const P = { bpm: [120] }; for (let j = 0; j < 4; j++) Object.assign(P, { ['r' + j]: [1], ['g' + j]: [j === 0 ? gate : 0], ['t' + j]: [j === 0 ? 1 : 0], ['l' + j]: [0], ['v' + j]: [100] });
    for (let b = 0; b < n; b++){ const o = [[new Float32Array(128), new Float32Array(128)]]; p.process([], o, P); for (const v of o[0][0]){ pk = Math.max(pk, Math.abs(v)); if (last <= 0 && v > 0) up++; last = v; } } return { pk, up }; };
  return { p, run, gated: () => p.e.voices.rows.filter(r => r.gate).length };
}
test('waves live: {doc} while a note is held, then gate off: no row stays gated and it goes silent', () => {
  const W = waves(); assert.ok(W.run(50, 1).pk > 0.01);
  W.p.port.onmessage({ data: { doc: wdoc(0) } }); W.run(5, 1);
  W.run(375, 0); assert.equal(W.gated(), 0, 'no gated rows'); const end = W.run(100, 0); assert.ok(end.pk < 1e-4, 'silent: ' + end.pk);
});
test('waves live: a note still held after {doc} sounds on the new patch', () => {
  const W = waves(); W.run(100, 1); const a = W.run(375, 1);
  W.p.port.onmessage({ data: { doc: wdoc(12) } }); W.run(100, 1); const b = W.run(375, 1);
  assert.ok(b.pk > 0.01, 'sounds: ' + b.pk); assert.equal(W.gated(), 1, 'one gated row, not two');
  assert.ok(b.up / a.up > 1.9 && b.up / a.up < 2.1, 'an octave up, the new patch: ' + a.up + ' -> ' + b.up);
});

/* ── 5. core: a step that throws ── */
function core(){
  const reg = {}, posts = [];
  const ctx = { console, Math, Float32Array, Float64Array, Int32Array, Uint32Array, Uint8Array, Map, Set, JSON, Date, Number, String, Object, Array, isFinite, parseInt, parseFloat,
    AudioWorkletProcessor: class { constructor(){ this.port = { postMessage: m => posts.push(m), onmessage: null }; } }, registerProcessor: (n, c) => { reg[n] = c; }, sampleRate: 48000, currentTime: 0 };
  ctx.globalThis = ctx; vm.createContext(ctx); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' });
  return { ctx, proc: new reg['thunder-core']({}), posts };
}
const outs = () => Array.from({ length: 40 }, () => [new Float32Array(128), new Float32Array(128)]);
const bad = () => ({ alive: () => true, time: 0, base: 0, step(){ throw new Error('bad song'); } });
test('core: a RESUME replay run from process() that throws does not end the processor', () => {
  const { proc } = core(); proc.chase = { key: 'k', rs: { ref: 0, row: 1, step: 0 }, g: 0, first: null, done: false, seq: bad() };
  let r; assert.doesNotThrow(() => { r = proc.process([], outs()); }); assert.notEqual(r, false); assert.equal(proc.chase, null);
});
test('core: a PLAY whose replay throws posts self with the play\'s gen and leaves no sequencer', () => {
  const { proc, posts } = core(); const d = { op: 'play', gen: 7, t0: 0.1, mode: 'song', o: {}, rs: { ref: 0, row: 1, step: 0 } };
  proc.chase = { key: proc.chaseKey(d), rs: d.rs, g: 0, first: null, done: false, seq: bad() };
  proc.port.onmessage({ data: d });
  const self = posts.filter(m => m.op === 'self'); assert.equal(self.length, 1, JSON.stringify(posts)); assert.equal(self[0].gen, 7); assert.match(self[0].why, /^error: bad song/);
  assert.equal(proc.seq, null); assert.ok(!posts.some(m => m.op === 'started'));
  assert.doesNotThrow(() => proc.process([], outs()));
});
test('core: after a live step throws, no rows are posted for that block', () => {
  const { proc, posts } = core(); let n = 0;
  proc.seq = { alive: () => true, time: 0, base: 0, bpm: 120, step(){ if (n++) throw new Error('second step'); this.time = 0.01; return { t: 0, evs: [], pos: null }; } };
  proc.process([], outs());
  assert.equal(n, 2, 'one good step, then the throw, in one block'); assert.ok(posts.some(m => m.op === 'self')); assert.ok(!posts.some(m => m.op === 'rows'), 'no rows after self');
});

/* ── 6. chip live: a block that is not finite ── */
test('chip live: a non-finite block resets the AC coupling, so the next block is finite and sounds', () => {
  const E = require('../tools/engine-golden').engine();
  const L = { type: 'nkopn2', a: 0, b: 0, on: true, level: 0.8, tune: 0, fine: 0 }; E.nkoEnsure(L);
  const cfg = E.clCfg({ tune: 0, level: 0 }, L), ctx = H.workletScope(); vm.runInContext(H.read('chiplive/chip-live-worklet.js'), ctx, { filename: 'chip-live-worklet.js' });
  const p = new ctx.__registered['thunder-chiplive']({ processorOptions: { module: new WebAssembly.Module(bytes('nuked-opn2/nuked-opn2.wasm')), kernel: E.clKernel(48000, cfg.rate), cfg } });
  const P = { bpm: [120] }; for (let j = 0; j < 18; j++) Object.assign(P, { ['r' + j]: [1], ['g' + j]: [j ? 0 : 1], ['t' + j]: [j ? 0 : 1], ['l' + j]: [0], ['v' + j]: [100] });
  const blk = () => { const o = [[new Float32Array(128), new Float32Array(128)]]; assert.equal(p.process([], o, P), true); return o[0][0]; };
  const loud = n => { let pk = 0; for (let b = 0; b < n; b++) for (const v of blk()){ assert.ok(Number.isFinite(v)); pk = Math.max(pk, Math.abs(v)); } return pk; };
  assert.equal(p.failed, false); assert.ok(loud(50) > 0.01, 'the note sounds');
  const x = p.chip.x; let poison = true;
  p.chip.x = Object.assign({}, x, { nk_render: m => { x.nk_render(m); if (poison) new Float32Array(x.memory.buffer, x.nk_out(), 2 * m).fill(NaN); } });
  assert.ok(blk().every(v => v === 0), 'the bad block is silence'); poison = false;
  assert.ok(loud(50) > 0.01, 'and it sounds again'); assert.equal(p.nBad, 1); assert.equal(p.failed, false);
});
