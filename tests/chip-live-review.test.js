// CHIP LIVE, review of 21 Dec: what the fixes promise, heard through the REAL worklet processor (ChipLiveProc.process) with the page's own clCfg.
// Node only, deterministic, writes no files, calls no git. (The page half, hand-played keys under the native engine, is in native-note-on.test.js.)
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path');

let Proc;
globalThis.sampleRate = 48000;
globalThis.AudioWorkletProcessor = class { constructor() { const sent = []; this.port = { sent, postMessage: m => sent.push(m), onmessage: null }; } };
globalThis.registerProcessor = (n, c) => { Proc = c; };
const G = require('../tools/engine-golden');
const E = G.engine();
require('../chiplive/chip-live-worklet.js');
const ROOT = path.resolve(__dirname, '..');
const load = f => new WebAssembly.Module(fs.readFileSync(path.join(ROOT, f)));
const M = { nk: load('nuked-opl3/nuked-opl3.wasm'), nko: load('nuked-opn2/nuked-opn2.wasm'), nkm: load('nuked-opm/nuked-opm.wasm'), ymf: load('ymfm/ymfm.wasm') };
const CHIPS = [['OPL3 (Nuked)', 'nkopl'], ['OPN2 (Nuked)', 'nkopn2'], ['OPM (Nuked)', 'nkopm'], ['OPL (ymfm)', 'ymopl', { yoC: 0 }], ['OPL2 (ymfm)', 'ymopl', { yoC: 1 }], ['OPL3 (ymfm)', 'ymopl', { yoC: 2 }],
  ['OPLL (ymfm)', 'ymopll'], ['OPN (ymfm)', 'ymopn', { ynC: 0 }], ['OPNA (ymfm)', 'ymopn', { ynC: 1 }], ['OPNB (ymfm)', 'ymopn', { ynC: 2 }], ['OPN2 (ymfm)', 'ymopn', { ynC: 3 }],
  ['OPM (ymfm)', 'ymopm', { ymC: 0 }], ['OPZ (ymfm)', 'ymopm', { ymC: 1 }]];
const [OPL3, OPN2, OPM] = CHIPS, OPN = CHIPS[7], YOPL3 = CHIPS[5], YOPM = CHIPS[11], OPZ = CHIPS[12];

function layer(type, ex) { const L = Object.assign({ type, a: 0, b: 0, on: true, level: 0.8, tune: 0, fine: 0 }, ex || {}); if (type === 'nkopn2') E.nkoEnsure(L); else if (type === 'nkopm') E.nkmEnsure(L); else if (type.startsWith('ym')) E.ymEnsure(L); return L; }
const cfgOf = L => E.clCfg({ tune: 0, level: 0 }, L);
/* the operator fields of a chip's family: o (OPL / OPLL), n (OPN), m (OPM / OPZ) */
const famOf = t => t === 'nkopn2' || t === 'ymopn' ? 'n' : t === 'nkopm' || t === 'ymopm' ? 'm' : 'o';
const ops = (L, o) => { const f = famOf(L.type); for (let k = 1; k <= 4; k++) for (const key in o) L[f + k + key] = o[key]; };
const fastRelease = L => ops(L, famOf(L.type) === 'o' ? { E: 1, S: 0, R: 15 } : { Q: 15 });
/* a patch that does not die away after its note-off ("Release 0 with sustain") */
const neverDies = L => ops(L, famOf(L.type) === 'o' ? { E: 1, S: 0, R: 0 } : { S: 0, E: 0, Q: 0 });
const nearSine = L => { const f = famOf(L.type); L.a = 1; L.b = 0; ops(L, { L: 127, A: 31, R: 0, S: 0 }); L[f + '4L'] = 0; L[f + '4M'] = 1; };   // algorithm 8, one carrier, no feedback

/* one processor node; lanes are driven by gate / t / legato / rate, k-rate unless `at` puts a change inside the next block */
function node(c, mut, sr = 48000) {
  globalThis.sampleRate = sr;
  const L = layer(c[1], c[2]); if (mut) mut(L); const cfg = cfgOf(L);
  const p = new Proc({ processorOptions: { module: M[cfg.mod], kernel: E.clKernel(sr, cfg.rate), cfg, nl: 18 } });
  const N = { p, L, cfg, sr, g: new Array(18).fill(0), t: new Array(18).fill(0), l: new Array(18).fill(0), r: new Array(18).fill(1), steps: [] };
  const P = { bpm: [120] }; for (let j = 0; j < 18; j++) for (const k of ['r', 'g', 't', 'l', 'v']) P[k + j] = [k === 'v' ? 100 : 0];
  const oL = new Float32Array(128), oR = new Float32Array(128), outs = [[oL, oR]];
  N.block = () => {
    for (let j = 0; j < 18; j++) { P['r' + j] = [N.r[j]]; P['g' + j] = [N.g[j]]; P['t' + j] = [N.t[j]]; P['l' + j] = [N.l[j]]; }
    for (const [key, j, val, frame] of N.steps) { const a = new Float32Array(128).fill(N[key][j]); a.fill(val, frame); P[key + j] = a; N[key][j] = val; }
    N.steps.length = 0;
    p.process([], outs, P); return oL;
  };
  N.at = (frame, key, j, val) => N.steps.push([key, j, val, frame]);
  N.run = sec => { const n = Math.max(1, Math.round(sec * sr / 128)), out = new Float32Array(n * 128); for (let i = 0; i < n; i++) out.set(N.block(), i * 128); return out; };
  N.on = (j, r = 1) => { N.g[j] = 1; N.t[j]++; N.r[j] = r; };
  N.off = j => { N.g[j] = 0; };
  N.send = d => p.port.onmessage({ data: d });
  N.edit = mut2 => { mut2(N.L); const cfg2 = cfgOf(N.L); N.send({ cfg: cfg2 }); return cfg2; };
  return N;
}
const rms = a => { let s = 0; for (const v of a) s += v * v; return Math.sqrt(s / a.length); };
const tail = (a, sec, sr = 48000) => a.subarray(a.length - Math.round(sec * sr));
const zcRate = (a, sr = 48000) => { let n = 0; for (let i = 1; i < a.length; i++) if (a[i - 1] <= 0 && a[i] > 0) n++; return n * sr / a.length; };
const asleep = N => N.p.quiet > N.sr;

test('C1: every chip: a chord of 3 lanes released is silent within 2 s (OPZ used to release only the last note keyed)', () => {
  for (const c of CHIPS) {
    const N = node(c, fastRelease);
    [1, 1.26, 1.5].forEach((r, j) => N.on(j, r)); const held = rms(tail(N.run(0.3), 0.2));
    assert.ok(held > 0.02, c[0] + ' chord sounds: ' + held);
    for (let j = 0; j < 3; j++) N.off(j);
    N.run(1.8); const after = rms(N.run(0.2));
    assert.ok(after < 1e-3, c[0] + ' silent 2 s after the release: ' + after);
  }
});

/* mean frequency of a near-sine between its first and last upward crossings (interpolated, with hysteresis against the DAC's small steps) */
function meanHz(x, sr = 48000) {
  let pk = 0; for (const v of x) pk = Math.max(pk, Math.abs(v));
  let armed = false, first = -1, last = -1, n = 0, cross = -1;
  for (let i = 1; i < x.length; i++) {
    if (x[i] < -0.3 * pk) { armed = true; cross = -1; }
    if (armed && x[i - 1] <= 0 && x[i] > 0) cross = i - 1 + -x[i - 1] / (x[i] - x[i - 1]);
    if (armed && cross >= 0 && x[i] > 0.3 * pk) { if (first < 0) first = cross; else { last = cross; n++; } armed = false; }
  }
  return n * sr / (last - first);
}
const bend = (x) => { let m = 0; for (let i = 2; i < x.length; i++) m = Math.max(m, Math.abs(x[i] - 2 * x[i - 1] + x[i - 2])); return m; };
/* 1 s of held notes after 0.25 s, the rate swung by +- 0.3 semitone at 5.859375 Hz (64 blocks a cycle) or left steady */
function held(c, ratios, vib) {
  const N = node(c, nearSine); ratios.forEach((r, j) => N.on(j, r)); N.run(0.25);
  const out = new Float32Array(384 * 128);
  for (let i = 0; i < 384; i++) { const v = vib ? Math.pow(2, 0.3 * Math.sin(2 * Math.PI * i / 64) / 12) : 1; ratios.forEach((r, j) => { N.r[j] = r * v; }); out.set(N.block(), i * 128); }
  return out;
}

test('C2: Nuked OPN2 / OPM: vibrato plays at the right mean pitch and does not click', () => {
  for (const c of [OPN2, OPM]) {
    const f0 = cfgOf(layer(c[1])).f0, one = [220 / f0];
    const a = meanHz(held(c, one, false)), b = meanHz(held(c, one, true)), cents = 1200 * Math.log2(b / a);
    assert.ok(a > 200 && a < 240, c[0] + ' steady note near 220 Hz: ' + a);
    assert.ok(Math.abs(cents) < 3, c[0] + ' vibrato mean is ' + cents.toFixed(2) + ' cents off the steady note (' + a.toFixed(3) + ' -> ' + b.toFixed(3) + ' Hz)');
    const chord = [1, 1.26, 1.5, 2, 2.52, 3].map(r => r * one[0] / 2);
    const s = bend(held(c, chord, false)), v = bend(held(c, chord, true));
    assert.ok(v <= 2 * s, c[0] + ' 6 voices, largest second difference: steady ' + s.toFixed(4) + ', vibrato ' + v.toFixed(4));
  }
});

test('C3: OPM / OPZ with Noise on is one voice on the noise channel, and the first note is noise', () => {
  for (const c of [OPM, YOPM, OPZ]) {
    const N = node(c, L => { L.mNoi = 1; });
    assert.equal(N.cfg.nv, 1, c[0]); assert.deepEqual(Array.from(N.cfg.vmap), [7], c[0] + ' channel 8');
    const tone = node(c); tone.on(0); const t = zcRate(tail(tone.run(0.6), 0.5));
    N.on(0); const n = zcRate(tail(N.run(0.6), 0.5));
    assert.ok(t < 400, c[0] + ' tone: ' + t + ' crossings/s');
    assert.ok(n > 700 && n > 2.5 * t, c[0] + ' noise: ' + n + ' crossings/s against a tone\'s ' + t);
    N.on(1); const n2 = zcRate(tail(N.run(0.6), 0.5)); assert.ok(n2 > 700, c[0] + ' the next lane is noise too: ' + n2);
  }
});

test('C4: OPZ: a Feedback or Algorithm edit while a note is held does not key it off', () => {
  for (const [name, mut] of [['Feedback', L => { L.b = 5 / 7; }], ['Algorithm', L => { L.a = 4 / 7; }]]) {
    const N = node(OPZ); N.on(0); N.run(0.4);
    const cfg2 = N.edit(mut); assert.equal(cfg2.sig, N.cfg.sig, name + ': the same chip');
    const kept = rms(tail(N.run(0.4), 0.2));
    const F = node(OPZ, mut); F.on(0); const fresh = rms(tail(F.run(0.8), 0.2));
    assert.ok(fresh > 0.02, name + ' fresh note sounds: ' + fresh);
    assert.ok(Math.abs(kept - fresh) <= 0.5 * fresh, name + ': held note ' + kept.toFixed(4) + ', a fresh note of the edited patch ' + fresh.toFixed(4));
  }
});

const NEVER = [OPL3, OPN2, OPM];
/* a never-dying note, held 0.3 s */
function ringing(c) { const N = node(c, neverDies); N.on(0); const full = rms(tail(N.run(0.3), 0.2)); assert.ok(full > 0.02, c[0] + ' sounds: ' + full); return { N, full }; }
const hushed = (c, N) => { N.run(0.1); const r = rms(N.run(0.1)); assert.ok(r < 1e-4, c[0] + ' silent 100 ms after: ' + r); N.run(1.2); assert.ok(asleep(N), c[0] + ' asleep'); };

test('C5 (a): STOP after the note-off: a patch that never dies away is silent within 100 ms, the node sleeps, the next note is at full level', () => {
  for (const c of NEVER) {
    const { N, full } = ringing(c); N.off(0);
    const ring = rms(tail(N.run(1), 0.2)); assert.ok(ring > 0.2 * full, c[0] + ' the patch does ring on by itself: ' + ring);
    N.send({ quiet: 1 }); hushed(c, N);
    N.on(0); const again = rms(tail(N.run(0.3), 0.2));
    assert.ok(Math.abs(again - full) < 0.2 * full, c[0] + ' the new note: ' + again + ' against ' + full);
  }
});

test('C5 (b): STOP while a note is held waits for the gate to fall', () => {
  for (const c of NEVER) {
    const { N, full } = ringing(c); N.send({ quiet: 1 });
    const still = rms(tail(N.run(1), 0.2)); assert.ok(still > 0.6 * full, c[0] + ' the held note goes on: ' + still + ' against ' + full);
    N.off(0); hushed(c, N);
  }
});

test('C5 (c): STOP arriving in the same block as the gate falls still hushes', () => {
  for (const c of NEVER) { const { N } = ringing(c); N.send({ quiet: 1 }); N.off(0); hushed(c, N); }
});

test('C5 (d): with no STOP the node is silent by 21 s after the gate fell', () => {
  for (const c of NEVER) {
    const { N, full } = ringing(c); N.off(0);
    const early = rms(tail(N.run(19), 0.2)); assert.ok(early > 0.05 * full, c[0] + ' still ringing at 19 s: ' + early);
    N.run(2); const late = rms(N.run(0.1)); assert.ok(late < 1e-4, c[0] + ' silent after 21 s: ' + late);
    N.run(1.2); assert.ok(asleep(N), c[0] + ' asleep');
  }
});

test('C5 (e): a note during the 30 ms fade plays normally', () => {
  for (const c of NEVER) {
    const { N, full } = ringing(c); N.off(0); N.run(0.2); N.send({ quiet: 1 }); N.run(0.012);
    assert.ok(N.p.fq > 0 && N.p.fq < 1, c[0] + ' the fade is under way: ' + N.p.fq);
    N.on(0); const x = N.run(0.3), again = rms(tail(x, 0.2));
    assert.ok(Math.abs(again - full) < 0.2 * full, c[0] + ' the new note: ' + again + ' against ' + full);
    const later = rms(tail(N.run(0.5), 0.2)); assert.ok(later > 0.5 * full, c[0] + ' and it stays: ' + later);
  }
});

test('C6: a note-off and a note-on on one frame: the freed channel is taken, no held note is stolen', () => {
  const N = node(OPN); assert.equal(N.cfg.nv, 3);
  [15, 16, 17].forEach((j, i) => N.on(j, 1 + i / 4)); N.run(0.1);
  N.at(5, 'g', 17, 0); N.at(5, 'g', 0, 1); N.at(5, 't', 0, 1); N.block();
  const chip = N.p.chip;
  assert.equal(chip.steals, 0); assert.equal(chip.held(), 3);
  assert.ok(chip.laneV[15] >= 0, 'lane 15 (the oldest) keeps its channel'); assert.ok(chip.laneV[16] >= 0); assert.ok(chip.laneV[0] >= 0); assert.equal(chip.laneV[17], -1);
});

test('C7 (a): an edit that resets the chip (2-op to 4-op, the OPM chip switch) strikes the held note again', () => {
  for (const [c, name, mut] of [[OPL3, 'OPL3 4-op', L => { L.a = 3 / 5; }], [OPM, 'OPM chip switch', L => { L.mChp = 1; }]]) {
    const N = node(c); N.on(0); N.run(0.2);
    const cfg2 = N.edit(mut); assert.notEqual(cfg2.sig, N.cfg.sig, name + ': a fresh chip');
    const x = rms(tail(N.run(0.3), 0.2));
    assert.equal(N.p.chip.held(), 1, name); assert.ok(x > 0.02, name + ' sounds with no new trigger: ' + x);
  }
});

test('C7 (b): a slide into a lane whose channel was stolen strikes the note', () => {
  const N = node(OPN, fastRelease);
  for (let j = 0; j < 4; j++) { N.on(j, 1 + j / 4); N.run(0.05); }
  assert.equal(N.p.chip.laneV[0], -1, 'lane 0 lost its channel');
  for (let j = 1; j < 4; j++) N.off(j);
  N.run(1); const gap = rms(N.run(0.1)); assert.ok(gap < 1e-3, 'silent before the slide: ' + gap);
  N.l[0] = 1; N.t[0]++; N.r[0] = 1.5;   // the gate stays up
  const x = rms(tail(N.run(0.3), 0.2));
  assert.ok(N.p.chip.laneV[0] >= 0); assert.ok(x > 0.02, 'the slid note sounds: ' + x);
});

test('C8: the Nuked OPL3 sleeps 2 s after a released note has died away (both DAC settings)', () => {
  for (const oDac of [0, 1]) {
    const N = node(OPL3, L => { L.oDac = oDac; }); N.on(0); N.run(0.3); N.off(0);
    let t = 0; while (t < 10 && rms(N.run(0.25)) > 1e-3) t += 0.25;
    assert.ok(t < 10, 'the note dies away');
    N.run(2); assert.ok(asleep(N), 'DAC ' + oDac + ' asleep: quiet for ' + N.p.quiet + ' frames');
  }
});

test('C9: at 192 kHz no retrigger is lost, at 60 different phases (OPL3 Nuked and ymfm)', () => {
  const pluck = L => ops(L, { A: 15, D: 7, S: 15, E: 0, R: 15 });
  for (const c of [OPL3, YOPL3]) {
    const N = node(c, pluck, 192000); N.on(0);
    const first = rms(tail(N.run(0.04), 0.02, 192000)), lost = [];
    for (let k = 0; k < 60; k++) {
      const before = rms(tail(N.run(0.25), 0.02, 192000));
      N.at(k, 't', 0, N.t[0] + 1); const after = rms(tail(N.run(0.04), 0.02, 192000));
      if (!(after > 0.5 * first && after > 3 * before)) lost.push(k);
    }
    assert.ok(first > 0.02, c[0] + ' sounds: ' + first);
    assert.deepEqual(lost, [], c[0] + ' retriggers lost at these frames');
  }
  globalThis.sampleRate = 48000;
});

const failedMsgs = N => N.p.port.sent.filter(m => m.failed);
test('C11: a patch with a NaN level is only silent (the node does not fail); the next good patch plays', () => {
  for (const key of ['out', 'gain']) {
    const N = node(OPM); N.on(0); const full = rms(tail(N.run(0.2), 0.1));
    N.send({ cfg: Object.assign({}, N.cfg, { [key]: NaN }) });
    N.run(0.1); const x = rms(N.run(20 * 128 / 48000)); assert.ok(x < 1e-6, key + ' NaN: silence once the AC coupling has settled: ' + x);
    assert.deepEqual(failedMsgs(N), [], key);
    N.send({ cfg: N.cfg }); const y = rms(tail(N.run(0.2), 0.1));
    assert.ok(y > 0.5 * full, key + ' plays again: ' + y + ' against ' + full);
  }
});
test('C11: a node that did fail on non-finite blocks starts afresh on the next patch', () => {
  const N = node(OPM); N.on(0); const full = rms(tail(N.run(0.2), 0.1));
  const chip = N.p.chip; chip.mix = (out, a, b) => out.fill(NaN, a, b);   // force the failure
  N.run(10 * 128 / 48000); assert.equal(failedMsgs(N).length, 1); assert.equal(N.p.failed, true);
  delete chip.mix; N.send({ cfg: N.cfg }); const y = rms(tail(N.run(0.2), 0.1));
  assert.equal(N.p.failed, false); assert.ok(y > 0.5 * full, 'plays again, the held note included: ' + y + ' against ' + full);
});
