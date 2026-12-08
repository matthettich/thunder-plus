// SWAP FADE, web engine (build 790; port of the native engine's #680, native/core/src/fx/fxhost.cpp). An effect slot whose TYPE changes while
// a song plays (the owner's case: a track's reverb changed to pump BOUNCE) was dropped and its successor started at full level in one
// block: a click. A live ThunderFx (the real one, cut out of index.html as fx-rest.test.js does, with the real tfx.wasm and pump.wasm)
// now keeps the retired slot as a ghost and crossfades over 5 ms. A render (processorOptions.shareX) swaps at once, bit for bit as before.
// Needs acorn.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const HTML = H.read('index.html'), SR = 48000, B = 128;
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
const meta = vm.createContext({}); meta.globalThis = meta; vm.runInContext(H.read('pump/pump-meta.js'), meta);
const PM = meta.PUMP_META, TFXWASM = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'chains/dsp/tfx.wasm'))), PUMPWASM = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'pump/pump.wasm')));
const pslot = (type, on, slot = 0) => { const fx = PM.fx[type]; return { key: slot + ':p' + type, pt: PM.types.indexOf(type), pv: fx.params.map(p => p.def), bi: fx.params.findIndex(p => p.s === 'bypass'), on, slot, sck: 0 }; };
const wslot = (t, slot = 0) => ({ key: slot + ':t' + t, t, p: new Array(12).fill(0.5), on: true, slot });   // a wasm effect (8 = Galactic reverb)
function mkNode(chain, shareX){
  const reg = {}, clk = {};
  for (const k of ['__pumpX', '__pumpMod', '__pumpBytes', '__tfxMod', '__tfxPool']) delete globalThis[k];
  new Function('AudioWorkletProcessor', 'registerProcessor', 'sampleRate', '__clk', 'let currentTime = 0; __clk.set = v => { currentTime = v; };\n' + tfxSrc())(class { constructor(){ this.port = { postMessage: () => {}, onmessage: null }; } }, (n, c) => { reg[n] = c; }, SR, clk);
  const node = new reg['thunder-tfx']({ processorOptions: { bytes: TFXWASM, pump: PUMPWASM, chain, shareX } });
  let blk = 0; const out = [];
  const P = () => { const p = { bp: new Float32Array(B).fill(-1), flx: Float32Array.of(-1), gat: Float32Array.of(-1), rtg: Float32Array.of(-1) }; for (let k = 0; k < 8; k++) p['sw' + k] = Float32Array.of(-1); return p; };
  const step = () => { clk.set(blk * B / SR); const a = new Float32Array(B); for (let k = 0; k < B; k++) a[k] = Math.fround(0.25 * Math.sin(2 * Math.PI * 220 * (blk * B + k) / SR));
    const o = [new Float32Array(B), new Float32Array(B)]; node.process([[a, a], [], []], [o], P()); out.push(o[0]); blk++; };
  const flat = () => { const f = new Float32Array(out.length * B); out.forEach((a, i) => f.set(a, i * B)); return f; };
  return { node, step, msg: m => node.port.onmessage({ data: m }), out: flat, blocks: () => blk };
}
const maxStep = (y, a, b) => { let m = 0; for (let i = Math.max(1, a); i < b; i++) m = Math.max(m, Math.abs(y[i] - y[i - 1])); return m; };
const secs = s => Math.ceil(s * SR / B);
// a Galactic reverb (wet 0.5) running on a steady tone, then the slot becomes pump BOUNCE
function run(shareX, to){
  const N = mkNode([wslot(8)], shareX);
  for (let b = 0; b < secs(1.5); b++) N.step();
  const at = N.blocks() * B; N.msg([to]);
  for (let b = 0; b < secs(0.5); b++) N.step();
  const y = N.out(); return { N, y, at, steady: maxStep(y, at - 24000, at), around: maxStep(y, at - 2, at + 4800) };
}

test('live: a slot that changes type while playing crossfades: no step beyond the steady output\'s own', skip, () => {
  const r = run(false, pslot('bounce', true));
  assert.ok(r.steady > 1e-4, 'the steady output moves (' + r.steady + ')');
  assert.ok(r.around <= r.steady * 1.05 + 0.002, 'no click: biggest step around the switch ' + r.around + ' against steady ' + r.steady);
  assert.equal(r.N.node.ghosts.length, 0, 'the ghost was dropped when its fade was over');
});
test('offline (shareX): the swap is at once as before, and it does jump', skip, () => {
  const r = run(true, pslot('bounce', true));
  assert.equal(r.N.node.ghosts.length, 0); assert.equal(r.N.node.live, false);
  assert.ok(r.around > r.steady * 1.5 + 0.002, 'the old hard swap steps ' + r.around + ' against steady ' + r.steady);
});
test('live: wasm effect to another wasm effect, a slot only added fades in, a slot only removed fades out; ghosts are capped', skip, () => {
  const a = run(false, wslot(20)); assert.ok(a.around <= a.steady * 1.05 + 0.002, 'type change among wasm effects: ' + a.around + ' vs ' + a.steady);
  const N = mkNode([wslot(8, 0)], false);
  for (let b = 0; b < secs(1.5); b++) N.step();
  N.msg([wslot(8, 0), wslot(20, 1)]); assert.equal(N.node.slots[1].xg, 0, 'the added slot starts at weight 0');
  for (let b = 0; b < secs(0.1); b++) N.step(); assert.equal(N.node.slots[1].xg, 1, 'and is in after 5 ms');
  N.msg([wslot(8, 0)]); assert.equal(N.node.ghosts.length, 1, 'the removed slot lingers as a ghost');
  N.step(); N.step(); N.step(); assert.equal(N.node.ghosts.length, 0, 'and goes after its 5 ms');
  const M = mkNode([wslot(8, 0)], false); for (let b = 0; b < secs(1); b++) M.step();
  const chain = []; for (let i = 0; i < 20; i++) chain.push(wslot(20, i)); M.msg(chain); M.step();
  M.msg([wslot(8, 0)]); assert.ok(M.node.ghosts.length <= 16, 'ghosts are capped at 16 (' + M.node.ghosts.length + ')');
});
test('a first commit, and a commit while asleep, swap at once (nothing to fade)', skip, () => {
  const N = mkNode([wslot(8)], false); assert.equal(N.node.slots[0].xg, 1);
  N.msg([pslot('bounce', true)]); assert.equal(N.node.ghosts.length, 0);
});
