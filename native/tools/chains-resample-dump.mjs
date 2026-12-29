// C4 (Resample): THE REFERENCE OF THE …CHAINS RESAMPLE MODULE'S TAKES (exact, Node only): the real chains/chains-worklet.js run in Node, its ctx.engine.onResample captured.
//   node native/tools/chains-resample-dump.mjs --golden   writes native/tests/golden/chains_resample.json
//   node native/tools/chains-resample-dump.mjs --check    exits 1 if the committed file differs from what the JS gives now (ctest chains_resample_current)
//   node native/tools/chains-resample-dump.mjs            prints the cases (a quick look)
//
// WHY A FILE OF ITS OWN. tools/chains-dump.mjs already runs Resample (mod/resample/*, over/resample/*, nan/resample/*), but it records the AUDIO only: the module passes its input through, so those rows prove
// the copy and nothing of the take. What a Resample module is FOR is the take: when it starts (the next bar line of the module's own clock), how long it is (Bars bars, at most 32 s), what is in it (the input, from
// the first sample of the bar), what it reports (id, sr, bars, tempo, pad, slices) and when no second take comes (until Record goes back to Off). This file records exactly that, for each case:
//   takes: [{ block, frame, id, n, sr, bars, tempo, pad, slices, hashL, hashR }]   block / frame: the engine block (0-based) in which onResample fired and the engine frame that block started at;
//                                                                                  hashL / hashR: FNV-1a 32 of the take's float32 bytes (tests/helpers.js hashFloats)
//   out:   FNV-1a 32 of bus 1 L then R, the first `frames` samples of every block, one after the other (the pass-through)
// The C++ side (native/tests/test_chains_resample.cpp) replays the SAME description from the golden (the input formula, the block sizes, the events at their blocks) through chains::ChainsEngine and compares
// every field bit for bit (sr / tempo as doubles, the hashes as strings).
//
// THE INPUT. Not tests/helpers.js testSignal (it uses Math.sin, whose last bit is the platform's): a pure integer formula both sides compute exactly. xorshift32 from a seed, each sample
// Math.fround(((s >>> 8) / 16777216 - 0.5) * amp): an integer below 2^24 over 2^24 is exact in a double, minus 0.5 is exact, times amp (a power of two here) is exact, and fround is the one rounding.
// L uses seedL, R seedR (so a module that confused its two inputs would differ). The C++ test makes the same arrays with uint32_t and the same double arithmetic.
//
// THE EVENTS (applied BEFORE the block of that index renders, as the host's messages land between blocks):
//   { b, param: [id, name, value] }   E.setParam(id, name, value)          (the page's `param` op)
//   { b, transport: {...} }           E.setTransport({...})                 (the page's chainsTempo: Object.assign, startN + 1 when it starts playing)
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const require = createRequire(import.meta.url);
const H = require(path.join(ROOT, 'tests/helpers.js'));
const GOLD = path.join(ROOT, 'native/tests/golden/chains_resample.json');

function scope() { const ctx = H.freezeClock(H.workletScope()); H.load(ctx, 'chains/chains-worklet.js', ['soft']); return ctx; }

// xorshift32 noise, exact on both sides (see THE INPUT)
function signal(n, seed, amp) {
  const out = new Float32Array(n); let s = seed >>> 0 || 1;
  for (let i = 0; i < n; i++) { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; out[i] = Math.fround(((s >>> 8) / 16777216 - 0.5) * amp); }
  return out;
}

// trackIn (track 1) -> resample -> chainOut (track 1).
// mono: trackIn Left -> Atten (amount 1, offset 0: x * 1 + 0, exact) -> resample `in` only. Not trackIn -> `in` alone: the graph pairs a cable into `in` from a module that has `outR` with
// `inR` by itself (Graph's stereo pairing), so `inR` would still be linked. Atten has one output, so nothing reaches `inR`, linked(io, 'inR') is false and Right follows Left.
function patchOf(params, mono) {
  const cab = mono ? [{ from: ['a', 'out'], to: ['m', 'in'] }, { from: ['m', 'out'], to: ['rs1', 'in'] }] : [{ from: ['a', 'out'], to: ['rs1', 'in'] }, { from: ['a', 'outR'], to: ['rs1', 'inR'] }];
  cab.push({ from: ['rs1', 'out'], to: ['c', 'in'] }, { from: ['rs1', 'outR'], to: ['c', 'inR'] });
  const mods = [{ id: 'a', type: 'trackIn', scope: 'mono', params: { track: 1 } }];
  if (mono) mods.push({ id: 'm', type: 'atten', scope: 'mono', params: { amount: 1, offset: 0 } });
  mods.push({ id: 'rs1', type: 'resample', scope: 'mono', params }, { id: 'c', type: 'chainOut', scope: 'mono', params: { track: 1, level: 1 } });
  return { format: 'chains.patch', version: 1, modules: mods, cables: cab };
}

// M2's own patches: TAP(modules, cables as ['from.port', 'to.port'])
const T1 = { id: 'a', type: 'trackIn', params: { track: 1 } }, AT = { id: 'm', type: 'atten', params: { amount: 0.5, offset: 0 } }, OUT = t => ({ id: 'c', type: 'chainOut', params: { track: t, level: 1 } }), RS1 = params => ({ id: 'rs1', type: 'resample', params });
const TAP = (modules, cables) => ({ format: 'chains.patch', version: 1, ti2: 1, st2: 1, modules, cables: cables.map(([a, b]) => ({ from: a.split('.'), to: b.split('.') })) });
// The cases. sr: the engine's rate; tempo / playing: the engine's starting transport; blocks: the block sizes, cycled; nb: how many blocks; events: see above.
// bar = Math.max(1, Math.round(4 * 60 / Math.max(20, tempo) * sr)) samples (the module's own arithmetic), noted per case for the reader.
const CASES = [
  { name: 'bar1/120/start', note: 'Record on from the start: the first bar line is frame 0 (ceil(0 / bar) * bar = 0), one bar (96000) is taken at once; pad 5, 16 slices; then nothing more (done) though Record stays on',
    params: { rec: 1, bars: 0, pad: 5, slices: 3 }, sr: 48000, tempo: 120, playing: true, blocks: [128], nb: 2000, events: [] },
  { name: 'bar2/133/armed-late', note: 'Record set to Armed in block 300 (mid-bar): it waits for the next bar line (bar 86617 at 133 BPM), takes 2 bars; 4 slices, pad 0',
    params: { rec: 0, bars: 1, pad: 0, slices: 1 }, sr: 48000, tempo: 133, playing: true, blocks: [128], nb: 2400, events: [{ b: 300, param: ['rs1', 'rec', 1] }] },
  { name: 'bar4/174/odd-blocks/44k1', note: 'block sizes 37, 128, 64, 1, 100 in turn at 44.1 kHz (the bar line falls inside a short block; from = off); 4 bars at 174 BPM; armed in block 50',
    params: { rec: 0, bars: 2, pad: 31, slices: 4 }, sr: 44100, tempo: 174, playing: true, blocks: [37, 128, 64, 1, 100], nb: 5200, events: [{ b: 50, param: ['rs1', 'rec', 1] }] },
  { name: 'stop-mid/restart', note: '8 bars at 240 BPM (bar 48000): the transport stops in block 1000 (the take is dropped, Record stays armed), plays again in block 1100 (startN + 1: the clock restarts at 0, the bar line is that block) and the take completes',
    params: { rec: 1, bars: 3, pad: 9, slices: 2 }, sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 4400,
    events: [{ b: 1000, transport: { playing: false } }, { b: 1100, transport: { playing: true } }] },
  { name: 'cap32s/20bpm', note: 'tempo 20 (bar 576000), 8 bars would be 4608000 samples: the take is held to sr * 32 = 1536000 (32 s)',
    params: { rec: 1, bars: 3, pad: 1, slices: 0 }, sr: 48000, tempo: 20, playing: true, blocks: [128], nb: 12100, events: [] },
  { name: 'floor20/10bpm', note: 'tempo 10 is floored to 20 in the bar length (Math.max(20, tempo)) but reported as 10 in the take; 1 bar',
    params: { rec: 1, bars: 0, pad: 2, slices: 1 }, sr: 48000, tempo: 10, playing: true, blocks: [128], nb: 4600, events: [] },
  { name: 'rec-toggle/second-take', note: 'one take, then Record stays on (no second take), goes Off in block 1700 and Armed again in block 1750: the second take starts at the next bar line',
    params: { rec: 1, bars: 0, pad: 3, slices: 3 }, sr: 48000, tempo: 150, playing: true, blocks: [128], nb: 3200,
    events: [{ b: 1700, param: ['rs1', 'rec', 0] }, { b: 1750, param: ['rs1', 'rec', 1] }] },
  { name: 'mono/right-follows-left', note: 'only Left is cabled: the take and the pass-through have Left on both sides', mono: true,
    params: { rec: 1, bars: 0, pad: 7, slices: 3 }, sr: 48000, tempo: 128, playing: true, blocks: [128], nb: 900, events: [] },
  { name: 'tempo-during-take', note: 'the tempo moves to 90 in block 400, while 2 bars at 120 BPM are being taken: the length was fixed when the take started, the take reports the tempo at its END (tr.tempo then)',
    params: { rec: 1, bars: 1, pad: 4, slices: 2 }, sr: 48000, tempo: 120, playing: true, blocks: [128], nb: 1600, events: [{ b: 400, transport: { tempo: 90 } }] },
  { name: 'stopped/no-take', note: 'the transport never plays: Record armed, no take, the sound passes',
    params: { rec: 1, bars: 0, pad: 0, slices: 0 }, sr: 48000, tempo: 120, playing: false, blocks: [128], nb: 900, events: [] },
  { name: 'stopped-then-play', note: 'starts stopped; plays from block 333 (startN 1: the module clock is 0 there, so that block is a bar line); 1 bar at 100 BPM',
    params: { rec: 1, bars: 0, pad: 6, slices: 4 }, sr: 48000, tempo: 100, playing: false, blocks: [64, 128], nb: 2000, events: [{ b: 333, transport: { playing: true } }] },
  { name: 'fractional-bars/odd-blocks', note: 'Bars 1.6 (| 0: 2 bars), Pad 12.7 (| 0: 12), Slices 2.2 (| 0: 8 slices) as raw values; block sizes 128, 77, 128, 3',
    params: { rec: 1, bars: 1.6, pad: 12.7, slices: 2.2 }, sr: 48000, tempo: 160, playing: true, blocks: [128, 77, 128, 3], nb: 3000, events: [] },
  // ---- web audit M2: Resample as a SIDE TAP (inputs patched, outputs going nowhere). `patch`: the case's own; `focus`: the node's track from 0 (0 when absent); `bus`: the output that is recorded (1 when absent) ----
  { name: 'tap/running-chain', note: 'Track In 1 -> Atten (0.5) -> Chain Out 1, and the Atten into a Resample that goes nowhere: it runs with the chain and takes what the Atten gives; the chain plays as without it',
    patch: TAP([T1, AT, OUT(1), RS1({ rec: 1, bars: 0, pad: 5, slices: 3 })], [['a.out', 'm.in'], ['m.out', 'c.in'], ['m.out', 'rs1.in']]), sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 900, events: [] },
  { name: 'tap/running-chain-track-2', note: 'the chain ends in Chain Out 2: the tap runs in the node of track 2, where the chain does (bus 2)', focus: 1, bus: 2,
    patch: TAP([T1, AT, OUT(2), RS1({ rec: 1, bars: 1, pad: 6, slices: 2 })], [['a.out', 'm.in'], ['m.out', 'c.in'], ['a.out', 'rs1.in'], ['m.out', 'rs1.inR']]), sr: 48000, tempo: 240, playing: true, blocks: [128, 50], nb: 1300, events: [] },
  { name: 'tap/track-in', note: 'only Track In 1 -> Resample, no Chain Out at all: this node\'s own Track In is upstream, so it records (armed in block 100); nothing is heard',
    patch: TAP([T1, RS1({ rec: 0, bars: 0, pad: 3, slices: 4 })], [['a.out', 'rs1.in'], ['a.outR', 'rs1.inR']]), sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 1000, events: [{ b: 100, param: ['rs1', 'rec', 1] }] },
  { name: 'tap/through-a-pair', note: 'Track In 1 -> Chain Out 1 and a Send; its Receive -> Resample',
    patch: TAP([T1, OUT(1), { id: 's', type: 'send', params: { lab: 1 } }, { id: 'r', type: 'recv', params: { lab: 1 } }, RS1({ rec: 1, bars: 0, pad: 1, slices: 0 })], [['a.out', 'c.in'], ['a.out', 's.in'], ['a.outR', 's.inR'], ['r.out', 'rs1.in'], ['r.outR', 'rs1.inR']]),
    sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 700, events: [] },
  { name: 'tap/unpatched', note: 'nothing cabled into the Resample: it does not run, no take', patch: TAP([T1, OUT(1), RS1({ rec: 1, bars: 0, pad: 0, slices: 0 })], [['a.out', 'c.in']]), sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 700, events: [] },
  { name: 'tap/reaches-nothing-running', note: 'an LFO -> VCA -> Resample, none of which reaches a Chain Out: it does not run, no take',
    patch: TAP([T1, OUT(1), { id: 'l', type: 'lfo', params: {} }, { id: 'v', type: 'vca', params: {} }, RS1({ rec: 1, bars: 0, pad: 0, slices: 0 })], [['a.out', 'c.in'], ['l.out', 'v.in'], ['v.out', 'rs1.in']]), sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 700, events: [] },
  { name: 'tap/another-tracks-track-in', note: 'Track In 1 -> Resample in the node of track 2: not this node\'s Track In, no take here', focus: 1, bus: 2,
    patch: TAP([T1, RS1({ rec: 1, bars: 0, pad: 0, slices: 0 }), { id: 'b', type: 'trackIn', params: { track: 1 } }, OUT(2)], [['a.out', 'rs1.in'], ['b.out', 'c.in']]), sr: 48000, tempo: 240, playing: true, blocks: [128], nb: 700, events: [] },
];

function run(c) {
  const ctx = scope();
  const E = new ctx.ChainsDSP.ChainsEngine(c.sr, { focus: c.focus || 0, quality: 'full', transport: { tempo: c.tempo, lpb: 4, ticks: 6, playing: c.playing } });
  const patch = c.patch || patchOf(c.params, !!c.mono), bus = c.bus || 1; E.loadPatch(JSON.parse(JSON.stringify(patch)));
  const takes = []; let curBlock = 0, curFrame = 0;
  // (audit M3, build 925: the worklet hands over its 32 s buffers and says the take's length in v.len; the page cuts them to it, so this does too)
  E.onResample = v => { const n = v.len > 0 && v.len < v.L.length ? v.len : v.L.length, L = v.L.subarray(0, n), R = v.R.subarray(0, n);
    takes.push({ block: curBlock, frame: curFrame, id: v.id, n, sr: v.sr, bars: v.bars, tempo: v.tempo, pad: v.pad, slices: v.slices, hashL: H.hashFloats([L]), hashR: H.hashFloats([R]) }); };
  let total = 0; for (let b = 0; b < c.nb; b++) total += c.blocks[b % c.blocks.length];
  const inL = signal(total, 0x1234567, 0.5), inR = signal(total, 0x89abcdef, 0.25);
  const outL = new Float32Array(total), outR = new Float32Array(total);
  for (let b = 0; b < c.nb; b++) {
    for (const ev of c.events) if (ev.b === b) { if (ev.param){ E.setParam(ev.param[0], ev.param[1], ev.param[2]); if (E._rsPrep) E._rsPrep(); /* the page's param op goes through handleMessage, which prepares Resample's buffers after it (audit M3) */ } if (ev.transport) E.setTransport(ev.transport); }
    const n = c.blocks[b % c.blocks.length];
    curBlock = b; E.setTrackInputs(inL.subarray(curFrame, curFrame + n), inR.subarray(curFrame, curFrame + n)); E.process(n);
    outL.set(E.bus(bus).subarray(0, n), curFrame); outR.set(E.busR(bus).subarray(0, n), curFrame);
    curFrame += n;
  }
  if (E.quality !== 'full') throw new Error('engine shed to draft quality in ' + c.name);
  return { name: c.name, note: c.note, mono: !!c.mono, ...(c.focus ? { focus: c.focus } : {}), ...(bus > 1 ? { bus } : {}), patch, sr: c.sr, tempo: c.tempo, playing: c.playing, blocks: c.blocks, nb: c.nb, events: c.events,
    input: { seedL: 0x1234567, ampL: 0.5, seedR: 0x89abcdef, ampR: 0.25 }, takes, out: H.hashFloats([outL, outR]) };
}

const doc = { tool: 'native/tools/chains-resample-dump.mjs', worklet: 'chains/chains-worklet.js', cases: CASES.map(run) };
const text = JSON.stringify(doc, null, 1) + '\n';
if (process.argv.includes('--golden')) { fs.writeFileSync(GOLD, text); console.log(`wrote ${path.relative(ROOT, GOLD)}: ${doc.cases.length} cases, ${doc.cases.reduce((a, c) => a + c.takes.length, 0)} takes`); }
else if (process.argv.includes('--check')) {
  const old = fs.existsSync(GOLD) ? fs.readFileSync(GOLD, 'utf8').replace(/\r\n/g, '\n') : '';   // (a Windows checkout may turn the file's line ends into CRLF)
  if (old !== text) { console.error('chains_resample.json is not what chains/chains-worklet.js gives now: run node native/tools/chains-resample-dump.mjs --golden and look at the diff'); process.exit(1); }
  console.log('chains_resample.json is current');
} else for (const c of doc.cases) console.log(c.name, 'takes', JSON.stringify(c.takes.map(t => [t.block, t.n, t.bars, t.tempo, t.pad, t.slices])), 'out', c.out);
