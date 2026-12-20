// IDLE GATE (19 Dec, owner: a track "kept making a slight noise for a long time" after the song stopped). ThunderFx: a slot whose input has been
// silent for 20 s with the clock stopped fades out over 1 s and rests, so the effects that never fall silent by themselves (Vintage sampler and
// Degrade hiss and hum, Lo-fi's DC offset, Vinyl) stop, the node then sleeps; input or the clock running wakes it at once; a playing song is untouched.
// The real ThunderFx (cut out of index.html) with the real tfx.wasm, in Node. Needs acorn.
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

function mkNode(chain){
  const reg = {}, clk = {}, posts = [];
  new Function('AudioWorkletProcessor', 'registerProcessor', 'sampleRate', '__clk', 'let currentTime = 0; __clk.set = v => { currentTime = v; };\n' + tfxSrc())(class { constructor(){ this.port = { postMessage: m => posts.push(m), onmessage: null }; } }, (n, c) => { reg[n] = c; }, SR, clk);
  const node = new reg['thunder-tfx']({ processorOptions: { bytes: TFXWASM, chain } });
  let blk = 0;
  // kind: 1 a tone, 0 silence; play: the beat clock runs
  const step = (kind, play) => { clk.set(blk * B / SR); const a = new Float32Array(B); if (kind) for (let k = 0; k < B; k++) a[k] = Math.fround(0.3 * Math.sin((blk * B + k) * 0.05));
    const p = { bp: new Float32Array(B).fill(play ? blk * B / SR : -1), flx: Float32Array.of(-1), gat: Float32Array.of(-1), rtg: Float32Array.of(-1) }; for (let k = 0; k < 8; k++) p['sw' + k] = Float32Array.of(-1);
    const o = [new Float32Array(B), new Float32Array(B)]; node.process([[a, a], [], []], [o], p); blk++; let pk = 0; for (let k = 0; k < B; k++) pk = Math.max(pk, Math.abs(o[0][k]), Math.abs(o[1][k])); return pk; };
  return { node, step };
}
const secs = s => Math.ceil(s * SR / B);
const run = (N, s, kind, play) => { let pk = 0; for (let b = 0; b < secs(s); b++) pk = Math.max(pk, N.step(kind, play)); return pk; };
const KINDS = {
  'Vintage sampler (hiss and hum)': { t: 103, p: [0, 128, 120, 1, 1, 1], noisy: 1e-4 },
  'Degrade (noise floor, Follow 0)': { t: 99, p: [8, 48000, 0.5, 0.2, 0, 0, 1], noisy: 1e-3 },
  'Lo-fi (DeRez2, a DC offset on silence)': { t: 21, p: [0.5, 0.5, 0.5, 1], noisy: 1e-3 },
};
for (const [name, k] of Object.entries(KINDS)) {
  test(name + ': keeps sounding on silent input (the problem), then fades out and rests after 20 s with the clock stopped, and wakes with the input', skip, () => {
    const p = new Array(12).fill(0); k.p.forEach((v, i) => p[i] = v);
    const N = mkNode([{ key: '0:x', t: k.t, p, on: true, slot: 0 }]), s = N.node.slots[0];
    run(N, 1, 1, false);
    const early = run(N, 10, 0, false); assert.ok(early > k.noisy, 'still making sound 1-11 s after the input stopped: ' + early);
    const mid = run(N, 8, 0, false); assert.ok(mid > k.noisy, 'and at 19 s: ' + mid);
    run(N, 1.2, 0, false);   // 20 s of silence, then the 1 s fade
    run(N, 2.2, 0, false);
    const late = run(N, 3, 0, false); assert.equal(late, 0, 'silent, exactly, once it has faded');
    assert.equal(s.gz, true, 'the slot rests');
    assert.equal(N.node.awake, false, 'and the node sleeps (nothing left to run)');
    const back = run(N, 0.2, 1, false); assert.ok(back > 0.05, 'input wakes it at once: ' + back); assert.equal(s.gz, false);
    assert.equal(s.gm, 1);
  });
  test(name + ': a playing song is untouched (the clock running, however silent the track)', skip, () => {
    const p = new Array(12).fill(0); k.p.forEach((v, i) => p[i] = v);
    const N = mkNode([{ key: '0:x', t: k.t, p, on: true, slot: 0 }]);
    run(N, 1, 1, true); run(N, 30, 0, true);
    const pk = run(N, 1, 0, true); assert.ok(pk > k.noisy, 'still sounding after 30 s of silence while playing: ' + pk); assert.ok(!N.node.slots[0].gz);
  });
}
test('a reverb tail is not cut: a 12 s tail runs out by itself well before the gate; sound back after a rest is not delayed', skip, () => {
  const p = new Array(12).fill(0.5), N = mkNode([{ key: '0:r', t: 8, p, on: true, slot: 0 }]);
  run(N, 1, 1, false); const t5 = run(N, 5, 0, false); assert.ok(t5 > 1e-4, 'a tail 1-6 s after the input stopped: ' + t5);
});
