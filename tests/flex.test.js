// FLEX CHECK (3 Nov): every FLX pattern does what its name says; FLX values reach the effect unclamped; STARTS ON FLX /
// ON GAT keep the slot quiet until its command; the FX bar's pattern state. The code under test is cut out of index.html.
// The end-to-end check in a real browser, both sequencers, is tools/flex-check.mjs.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const src = H.read('index.html');
function cut(re, what) { const m = src.match(re); assert.ok(m, `index.html: could not find ${what}; the code moved or changed shape, so this test needs updating`); return m[0]; }
const clk = cut(/function clkSpb\(o, bp, n\)\{[\s\S]*?\n\}\n/, 'clkSpb');
const FC = new Function(clk + cut(/class FlexCore \{[\s\S]*?\n\}\n/, 'class FlexCore') + cut(/class StepGateCore \{[\s\S]*?\n\}\n/, 'class StepGateCore') + 'return {FlexCore, StepGateCore};')();
const { FlexCore, StepGateCore } = FC;
// a name's note value in beats: 1/16 → 0.25, 1/8T → 1/3, 3/16 → 0.75, BAR → 4
const beatsOf = s => { if (s === 'BAR') return 4; const m = /^(\d+)\/(\d+)(T?)$/.exec(s); assert.ok(m, 'not a note value: ' + s); return +m[1] / +m[2] * 4 * (m[3] ? 2 / 3 : 1); };
const near = (a, b, what) => assert.ok(Math.abs(a - b) < 1e-9, `${what}: ${a} vs ${b}`);

test('FLX values reach the effect unclamped (the tfx params go to 255; were 64: FLX 41–FF all played 40 on the Page sequencer)', () => {
  const d = cut(/static get parameterDescriptors\(\)\{ const k = \(name, d\) => \(\{name, defaultValue:d, minValue:-1, maxValue:(\d+)/, 'the thunder-tfx parameterDescriptors');
  assert.ok(+/maxValue:(\d+)/.exec(d)[1] >= 255);
});

test('FLX names say note values and match the patterns (every family, 11–FF)', () => {
  const T = FlexCore.SPEC(), N = FlexCore.NAMES; let n = 0;
  for (let k = 17; k < 256; k++) {
    const o = T[k], nm = N[k]; assert.ok(o && nm && nm === o.n, 'pattern ' + k.toString(16)); let m;
    switch (o.f) {
      case 'roll': m = /^ROLL (\S+) FROM BEAT ([\d.]+)$/.exec(nm); near(beatsOf(m[1]), o.L, nm); near(+m[2] - 1, o.s, nm); break;
      case 'stut': m = /^STUTTER (\S+) EVERY (\S+)$/.exec(nm); near(beatsOf(m[1]), o.L, nm); near(beatsOf(m[2]), o.C, nm); break;
      case 'build': m = /^(?:BUILD|SLOW DOWN) ([\d/T ]+?)(?: FROM BEAT ([\d.]+))?$/.exec(nm); m[1].split(' ').forEach((x, i) => near(beatsOf(x), o.sg[i][1], nm)); near(m[2] ? +m[2] - 1 : 0, o.sg[0][0], nm); break;
      case 'rev': m = /^REVERSE (?:EVERY OTHER |HALF SPEED |RANDOM )?(\S+?)S?(?: IN BEAT 4)?$/.exec(nm); near(beatsOf(m[1] === 'BAR' ? 'BAR' : m[1]), o.C, nm); break;
      case 'down': case 'up': m = /^(?:DOWN|UP) ([-+]\d+) EVERY (\S+)/.exec(nm); assert.equal(+m[1], Math.round(12 * Math.log2(o.s)), nm); near(beatsOf(m[2]), o.C, nm); break;
      case 'scr': m = /^(?:SCRATCH|CHIRP|TRANSFORM) (\S+) ×(\d+)$/.exec(nm); near(beatsOf(m[1]), o.C, nm); assert.equal(+m[2], o.k, nm); break;
      case 'echo': m = /^FADE REPEAT (\S+) EVERY (\S+)$/.exec(nm); near(beatsOf(m[1]), o.L, nm); near(beatsOf(m[2]), o.C, nm); break;
      case 'jug': m = /^JUGGLE (?:ALL )?(\S+)/.exec(nm); near(beatsOf(m[1]), o.G, nm); break;
      case 'chaos': m = /^CHAOS (\S+)/.exec(nm); near(beatsOf(m[1]), o.G, nm); break;
      case 'swing': m = /^SWING (\S+)/.exec(nm); near(beatsOf(m[1]), o.C, nm); break;
      case 'pump': m = /^PUMP (\S+)$/.exec(nm); near(beatsOf(m[1]), o.C, nm); break;
      case 'gate': {   // the named length is the gate's whole period (as GATE 1/16, pattern 0B): on half, off half
        m = /^GATE (\S+)$/.exec(nm); const P = beatsOf(m[1]), f = new FlexCore(48000);
        for (let i = 0; i < 64; i++) { const p = (i + 0.5) / 64 * 4; f.ext(k, p, 0); assert.equal(f.pg, (p % P) < P / 2 ? 1 : 0, nm + ' at ' + p); } break; }
      case 'filt': if ((m = /WOBBLE (\S+)$/.exec(nm))) near(beatsOf(m[1]), 1 / (o.lpw ? o.lpw[0] : 1), nm); break;
    }
    n++;
  }
  assert.equal(n, 239);
});

test('the first sixteen FLX patterns do what they are called', () => {
  const f = new FlexCore(48000), r = (k, p) => f.pat(k, p, 0), P = [0.1, 0.6, 1.3, 2.2, 2.9, 3.4, 3.8];
  for (const p of P.filter(p => p < 3)) near(r(1, p + 1), r(1, p), 'REPEAT 1/4 repeats a beat');
  for (const p of P) assert.ok(r(1, p) < 1, 'REPEAT 1/4 plays the first beat');
  for (const p of P) near(r(2, p), Math.floor(p) + p % 0.5, 'REPEAT 1/8');
  for (const p of P) near(r(3, p), p < 3 ? p : 3 + (p - 3) % 0.25, 'FILL 1/16: a 16th roll in beat 4');
  for (const p of P) near(r(5, p), p / 2, 'HALF SPEED');
  for (const p of P) { f.pat(11, p, 0); assert.equal(f.pg, p % 0.25 < 0.125 ? 1 : 0, 'GATE 1/16'); }
  for (const p of P) near(r(7, p), Math.floor(p) - p % 1, 'REVERSE BEATS: the beat before, backwards');
  for (const p of P) near(r(15, p) - (Math.floor(p) - 1), 2 * (p % 1), 'OCTAVE UP: the beat before at double speed');
});

// run a block of a steady signal through an effect with the clock running, return how far the output is from the input
function runFx(cls, dp, tr, blocks = 40) {
  const fx = new cls(48000), n = 128; let e = 0, a = 0, beat = 0;
  for (let b = 0; b < blocks; b++) {
    const L = new Float32Array(n), R = new Float32Array(n), bp = new Float32Array(n);
    for (let i = 0; i < n; i++) { const s = b * n + i; L[i] = R[i] = Math.sin(s * 0.05) * 0.5 + ((s * 7) % 200) / 400; bp[i] = beat % 16; beat += 2 / 48000 * 8; }   // 480 BPM: bars go by fast
    const L0 = L.slice(); fx.process(L, R, n, dp, Object.assign({ bp }, tr));
    if (b > blocks / 2) for (let i = 0; i < n; i++) { e += (L[i] - L0[i]) ** 2; a += L0[i] ** 2; }
  }
  return e / a;
}
test('STARTS ON FLX: a Flex plays nothing until an FLX (or FXO on); AT PLAY plays its PATTERN as before', () => {
  const dp = { pat: 5, mix: 1, xf: 2, wait: 1 };
  assert.ok(runFx(FlexCore, dp, { flx: -1, sw: -1 }) < 1e-9, 'waiting: the sound as it is');
  assert.ok(runFx(FlexCore, dp, { flx: 5, sw: -1 }) > 1e-3, 'an FLX: the pattern');
  assert.ok(runFx(FlexCore, dp, { flx: 0, sw: -1 }) < 1e-9, 'FLX 00: off');
  assert.ok(runFx(FlexCore, dp, { flx: -1, sw: 1 }) > 1e-3, 'FXO on: its own PATTERN');
  assert.ok(runFx(FlexCore, Object.assign({}, dp, { wait: 0 }), { flx: -1, sw: -1 }) > 1e-3, 'AT PLAY: its PATTERN from PLAY');
});
test('STARTS ON GAT: a Step gate stays open until a GAT (or FXO on)', () => {
  const dp = { pat: 2, m1: 0, m2: 0, div: 1, len: 0.5, depth: 1, smooth: 1, wait: 1 };
  assert.ok(runFx(StepGateCore, dp, { gat: -1, sw: -1 }) < 1e-9, 'waiting: open');
  assert.ok(runFx(StepGateCore, dp, { gat: 3, sw: -1 }) > 1e-2, 'a GAT: gating');
  assert.ok(runFx(StepGateCore, dp, { gat: -1, sw: 1 }) > 1e-2, 'FXO on: its PATTERN');
  assert.ok(runFx(StepGateCore, Object.assign({}, dp, { wait: 0 }), { gat: -1, sw: -1 }) > 1e-2, 'AT PLAY');
});

test('STARTS: new Flex / Step gate slots wait, slots from older songs keep playing from PLAY; old FLX 11–FF are written 10', () => {
  assert.match(cut(/flex:\{n:'FLEX'[\s\S]*?map:f => [^\n]*/, 'TFX.flex'), /EN\('wait', 'STARTS', 1, \['AT PLAY', 'ON FLX'\]\)[\s\S]*f\.wait \| 0\]/);
  assert.match(cut(/sgate:\{n:'SGAT'[\s\S]*?map:f => [^\n]*/, 'TFX.sgate'), /EN\('wait', 'STARTS', 1, \['AT PLAY', 'ON GAT'\]\)[\s\S]*f\.wait \| 0\]/);
  const nt = cut(/function normTfx\(o\)\{[\s\S]*?\n\}\n/, 'normTfx');
  const TFX = { flex: { ps: [{ k: 'pat', d: 1, min: 0, max: 255 }, { k: 'wait', d: 1, min: 0, max: 1 }] }, eq: { ps: [{ k: 'g', d: 3, min: 0, max: 9 }] } };
  const f = new Function('TFX', 'clamp', 'int', 'pumpNorm1', 'freshTfx', nt + 'return normTfx;')(TFX, (v, a, b) => Math.max(a, Math.min(b, v)), (v, d) => Number.isFinite(+v) && v !== null && v !== '' ? Math.round(+v) : d, null,
    type => { const o = { type, on: true }; for (const p of TFX[type].ps) o[p.k] = p.d; return o; });
  assert.equal(f({ type: 'flex', pat: 3 }).wait, 0, 'a saved slot without STARTS: AT PLAY');
  assert.equal(f({ type: 'flex', pat: 3, wait: 1 }).wait, 1);
  assert.equal(f({ type: 'flex', pat: 3, wait: 0 }).wait, 0);
  assert.match(cut(/else if \(!j\.flx256\)\{[^\n]*\n[^\n]*/, 'normSong FLX'), /r\[m \+ 1\] > 16\)\{ r\[m \+ 1\] = 16; n\+\+; \}/);
  // the event v the sequencer sends (flxCap): the value as written, unless the song has the old flag
  const cap = cut(/const flxCap = [^\n]*/, 'flxCap'); const g = new Function('S', cap + ';return flxCap;');
  assert.equal(g({})(0x92), 0x92); assert.equal(g({ flxOld: true })(0x92), 16);
});

test('FX bar: the pattern a Flex / Step gate / Retrigger slot plays now (command, its own, waiting, FXO)', () => {
  const fn = cut(/function dkFxPatState\(f, k, t, at\)\{[\s\S]*?\n\}\n/, 'dkFxPatState');
  const mk = vals => new Function('fxcNow', 'FlexCore', 'StepGateCore', 'RetrigCore', 'hx', fn + 'return dkFxPatState;')(
    (t, p) => (vals[p] ?? -1), FlexCore, StepGateCore, { NAMES: ['1/4', '1/8', '1/16'] }, v => v.toString(16).toUpperCase().padStart(2, '0'));
  let s = mk({})({ type: 'flex', on: true, pat: 5, wait: 1 }, 0, 0, 0); assert.equal(s.wait, true); assert.equal(s.p, 0); assert.equal(s.src, 'WAITS FOR FLX');
  s = mk({ flx: 0x2a })({ type: 'flex', on: true, pat: 5, wait: 1 }, 0, 0, 0); assert.equal(s.p, 0x2a); assert.equal(s.src, 'FLX'); assert.match(s.name, /^FLX 2A · STUTTER 1\/16 EVERY 1\/2$/);
  s = mk({ sw0: 1 })({ type: 'flex', on: false, pat: 5, wait: 1 }, 0, 0, 0); assert.equal(s.on, true); assert.equal(s.p, 5, 'FXO on: its own pattern');
  s = mk({})({ type: 'flex', on: true, pat: 5, wait: 0 }, 0, 0, 0); assert.equal(s.p, 5); assert.equal(s.src, 'PATTERN');
  s = mk({})({ type: 'sgate', on: true, pat: 3, wait: 1 }, 0, 0, 0); assert.equal(s.name, 'OPEN');
  s = mk({ gat: 4 })({ type: 'sgate', on: true, pat: 3, wait: 1 }, 0, 0, 0); assert.equal(s.p, 4);
  s = mk({})({ type: 'retrig', on: true, mode: 0, div: 2 }, 0, 0, 0); assert.equal(s.src, 'WAITS FOR RTG');
  s = mk({ rtg: 2 })({ type: 'retrig', on: true, mode: 0, div: 2 }, 0, 0, 0); assert.equal(s.name, 'REPEATING 1/8');
});

// FLY (5 Nov): Flex's second bank, k 257–511 on the same param (256 + the FLY value; FLY 00 is 0, off).
test('FLY: every pattern 01–FF has a name, and 01–0F are one of each family 1–F', () => {
  const T = FlexCore.SPEC(), N2 = FlexCore.NAMES2;
  assert.equal(N2.length, 256); assert.equal(N2[0], 'OFF');
  for (let v = 1; v < 256; v++) { assert.ok(T[256 + v] && N2[v] && N2[v] !== 'OFF', 'FLY ' + v.toString(16)); assert.equal(N2[v], T[256 + v].n); }
  for (let v = 1; v < 16; v++) assert.ok(T.slice(256 + v * 16, 256 + v * 16 + 16).includes(T[256 + v]), `FLY 0${v.toString(16)} is a pattern of family ${v.toString(16)}`);
  const d = cut(/\{\.\.\.k\('flx', -1\), maxValue:(\d+)\}/, "the flx param's FLY range"); assert.ok(+/maxValue:(\d+)/.exec(d)[1] >= 511);
});

test('FLY: no pattern plays ahead of the song (reads only what has played), none gives NaN, none is mostly silent', () => {
  const f = new FlexCore(48000);
  for (let v = 1; v < 256; v++) { let g = 0, n = 0;
    for (let bar = 0; bar < 4; bar++) for (let i = 0; i < 2000; i++) { const p = i / 500, r = f.ext(256 + v, p, bar); n++; g += f.pg;
      assert.ok(Number.isFinite(r) && Number.isFinite(f.pg) && Number.isFinite(f.plp) && Number.isFinite(f.php) && Number.isFinite(f.pcr), `FLY ${v.toString(16)} at ${p}`);
      assert.ok(p - r > -1e-9, `FLY ${v.toString(16)} ${FlexCore.NAMES2[v]} reads ahead at bar ${bar}, ${p}: ${r}`); }
    assert.ok(g / n > 0.15, `FLY ${v.toString(16)} is mostly silent`); }
});

test('FLY: names match the patterns (lengths in note values, percentages, semitones)', () => {
  const T = FlexCore.SPEC(), N2 = FlexCore.NAMES2; let m;
  for (let v = 16; v < 256; v++) { const o = T[256 + v], nm = N2[v];
    switch (o.f) {
      case 'proll': m = /^PITCH ROLL (\S+) ([-+][\d.]+)(?: FROM BEAT ([\d.]+)| BAR)$/.exec(nm); near(beatsOf(m[1]), o.L, nm); near(+m[2], o.s, nm); near(m[3] ? +m[3] - 1 : 0, o.a, nm); break;
      case 'euc': m = /^EUCLID (REPEAT )?(\d+)\/(\d+)/.exec(nm); assert.equal(+m[2], o.k, nm); assert.equal(+m[3], o.N, nm); assert.equal(!!m[1], !!o.h, nm); break;
      case 'prob': case 'skip': case 'sted': case 'tex': case 'chaos2': m = /(\d+\/\d+T?|BAR)(?: ×\d+)? (\d+)%/.exec(nm); near(beatsOf(m[1]), o.G, nm); assert.equal(+m[2], Math.round((o.c ?? o.d) * 100), nm); break;
      case 'poly': m = /^POLYMETER (\S+(?: BEAT)?)/.exec(nm); if (!/BEAT/.test(m[1])) near(beatsOf(m[1]), o.M, nm); break;
      case 'warp': m = /^WARP \S+ (\S+)$/.exec(nm); near(beatsOf(m[1]), o.G, nm); break;
      case 'mut': m = /^MUTATE (\S+) (\d+)%/.exec(nm); near(beatsOf(m[1]), o.G, nm); assert.equal(+m[2], Math.round(o.m * 100), nm); break;
    } }
});

test('FLY reaches the Flex: FLY v books the flx param at 256 + v (00 off), after FLX on the same row', () => {
  const ev = cut(/if \(fx\.FLY != null\)\{[^\n]*/, 'the FLY event');
  assert.match(ev, /p:'flx', v:fx\.FLY \? 256 \+ fx\.FLY : 0/);
  assert.match(src, /const FX_NEEDS = \{[^}]*FLY:'flex'/);
  assert.match(cut(/const FXC = \[[\s\S]*?\];/, 'FXC'), /'JMP','FLY','ATK','REL','TCH','SKP','CHD'[,\]]/);   // on the end: saved songs keep their command numbers
});

test('FLX and FLY on one row: the rightmost plays, and the FX bar can show FLY', () => {
  const src = H.read('index.html');
  assert.match(src, /if \(q\.c === 'FLX'\)\{ delete fx\.FLY; delete fx\.FLZ; \} else if \(q\.c === 'FLY'\)\{ delete fx\.FLX; delete fx\.FLZ; \} else if \(q\.c === 'FLZ'\)\{ delete fx\.FLX; delete fx\.FLY; \}/, 'column order decides');
  assert.match(src, /const p = c >= 0 \? Math\.min\(767, Math\.round\(c\)\)/, 'the bar keeps FLY values');
});

// FLX CHECK 3 (18 Nov): two ways FlexCore put a NaN into the output (found measuring FLX 76 on the master, tools in /home/claude/progress/flx).
test('FLX E8 (5-tuplet feel): a position a hair under a beat does not index past the table (was tup[-1]: NaN)', () => {
  const f = new FlexCore(48000);
  for (const d of [1e-10, 3e-10, 9e-10, 2e-9, 0]) for (let beat = 1; beat <= 4; beat++) for (const k of [0xE8, 0xE6, 0xE7]) {
    const p = Math.min(3.9999999, beat - d), r = f.ext(k, p, 0);
    assert.ok(Number.isFinite(r) && Number.isFinite(f.pg), `pattern ${k.toString(16)} at p = ${p}: r = ${r}`);
    assert.ok(r <= p + 1e-6, `pattern ${k.toString(16)} reads ahead at p = ${p}: r = ${r}`);
  }
});

test('FlexCore.rd: a delay of 1e-12 samples at buffer index 0 reads b[0], not b[N] (was undefined: a NaN sample)', () => {
  const f = new FlexCore(48000), N = f.N, b = new Float32Array(N).fill(0.5);
  for (const D of [0, 1e-12, 1e-11, 1e-10, 5e-11, 1, 3.5]) assert.ok(Number.isFinite(f.rd(b, 0, D)), 'D = ' + D);
  assert.equal(f.rd(b, 0, 1e-12), 0.5);
});

// FLZ (23 Nov): Flex's third bank, k 513–767 (512 + the FLZ value), each a chain of FLX / FLY stages (FlexCore.FLZ_LIST).
test('FLZ: every pattern 01–FF has a name and valid stages, and 01–0F are one of each family 1–F', () => {
  const T = FlexCore.SPEC(), N3 = FlexCore.NAMES3, L = FlexCore.FLZ_LIST;
  assert.equal(L.length, 255); assert.equal(N3.length, 256); assert.equal(N3[0], 'OFF');
  const seen = new Set();
  for (let v = 1; v < 256; v++) { const o = T[512 + v];
    assert.ok(o && o.f === 'chain' && N3[v] && N3[v] !== 'OFF', 'FLZ ' + v.toString(16)); assert.equal(N3[v], o.n);
    assert.ok(o.n.length <= 30, `FLZ ${v.toString(16)} name too long: ${o.n}`);
    assert.ok(o.S.length >= 2 && o.S.length <= 3, `FLZ ${v.toString(16)} has ${o.S.length} stages`);
    for (const k of o.S) assert.ok(Number.isInteger(k) && ((k >= 17 && k <= 255) || (k >= 257 && k <= 511)) && T[k], `FLZ ${v.toString(16)} stage ${k}`);
    if (v >= 16) { assert.ok(!seen.has(o.n), 'duplicate name ' + o.n); seen.add(o.n); } }
  for (let v = 1; v < 16; v++) assert.ok(T.slice(512 + v * 16, 512 + v * 16 + 16).some(o => o.n === T[512 + v].n && o.S.join() === T[512 + v].S.join()), `FLZ 0${v.toString(16)} is a pattern of family ${v.toString(16)}`);
  const d = cut(/\{\.\.\.k\('flx', -1\), maxValue:(\d+)\}/, "the flx param's FLZ range"); assert.ok(+/maxValue:(\d+)/.exec(d)[1] >= 767);
});

test('FLZ: no pattern plays ahead of the song, reads at most 8 beats back, gives no NaN, and none is mostly silent', () => {
  const f = new FlexCore(48000);
  for (let v = 1; v < 256; v++) { let g = 0, n = 0;
    for (let bar = 0; bar < 4; bar++) for (let i = 0; i < 2000; i++) { const p = i / 500, r = f.ext(512 + v, p, bar); n++; g += f.pg;
      assert.ok(Number.isFinite(r) && Number.isFinite(f.pg) && Number.isFinite(f.plp) && Number.isFinite(f.php) && Number.isFinite(f.pcr), `FLZ ${v.toString(16)} at ${p}`);
      assert.ok(p - r > -1e-9, `FLZ ${v.toString(16)} ${FlexCore.NAMES3[v]} reads ahead at bar ${bar}, ${p}: ${r}`);
      assert.ok(p - r <= 8, `FLZ ${v.toString(16)} ${FlexCore.NAMES3[v]} reads ${p - r} beats back at bar ${bar}, ${p}`); }
    assert.ok(g / n > 0.15, `FLZ ${v.toString(16)} ${FlexCore.NAMES3[v]} is mostly silent`); }
});

test('FLZ reaches the Flex: FLZ v books the flx param at 512 + v (00 off)', () => {
  const ev = cut(/if \(fx\.FLZ != null\)\{[^\n]*/, 'the FLZ event');
  assert.match(ev, /p:'flx', v:fx\.FLZ \? 512 \+ fx\.FLZ : 0/);
  assert.match(src, /const FX_NEEDS = \{[^}]*FLZ:'flex'/);
  assert.match(cut(/const FXC = \[[\s\S]*?\];/, 'FXC'), /'FLZ'(?:\s*,\s*'(?:RST|RUP|RDN|MUL|SWP|GTO|SPK|PUL|HLD|RLF|L[DS][1-8])')*\s*\]/);   // on the end (the step components of 28 Nov follow it): saved songs keep their command numbers
    assert.match(src, /const p = c >= 0 \? Math\.min\(767, Math\.round\(c\)\)/, 'the bar keeps FLZ values');
});

// CodeRabbit on #297: a chain stage that reads into the bar before must not give a later stage a negative phase (FLZ 08: a pump's gain went −0.75).
test('FLZ: no chain gives a negative gain (each stage sees a phase in 0–4 of the right bar)', () => {
  const f = new FlexCore(48000);
  for (let v = 1; v < 256; v++) for (let bar = 0; bar < 4; bar++) for (let i = 0; i < 2000; i++) { f.ext(512 + v, i / 500, bar); assert.ok(f.pg >= 0, `FLZ ${v.toString(16)} gain ${f.pg} at ${i / 500}`); }
});
