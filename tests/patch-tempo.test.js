// THE SONG OWNS THE TEMPO (code-quality audit, F4). A …waves or …chains patch saves a tempo of its own (its standalone editor's tempo box, 120 unless set), and inside
// …Thunder Plus that saved tempo used to replace the song's: waves pads rendered their synced LFOs, clocks and delays at the patch's tempo, a live pad fell back
// to it after a whole-patch reload, and a track's chain did after an undo, an import or when its node was made during play. These tests run the real engines
// (and the page's own render functions, taken out of index.html by name) and measure the tempo from what a Clock module puts out.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers'), X = require('./helpers/extract');
const SR = 48000, SONG = 140, PATCH = 90;
const TFX = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'waves/dsp/tfx.wasm'))), DSP = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'waves/dsp/thunder-dsp.wasm')));
const CTFX = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'chains/dsp/tfx.wasm'))), PUMP = new Uint8Array(fs.readFileSync(path.join(H.ROOT, 'pump/pump.wasm')));

/* The samples between a Clock's gates: the middle one of the gaps between rising edges (the first edge is left out: a render starts mid-gate). */
function period(a, from = 0, to = a.length) {
  const at = []; for (let i = Math.max(1, from); i < to; i++) if (a[i] >= .25 && a[i - 1] < .25) at.push(i);
  const d = []; for (let i = 2; i < at.length; i++) d.push(at[i] - at[i - 1]);
  assert.ok(d.length >= 3, 'the Clock made ' + at.length + ' gates: too few to measure');
  return d.sort((x, y) => x - y)[d.length >> 1];
}
const near = (got, want, what) => assert.ok(Math.abs(got - want) <= 2, `${what}: a gate every ${got} samples, expected ${want}`);
/* A Clock at 1/16 into the output; `tempo` is the patch's own saved tempo. */
const wavesDoc = tempo => ({ format: 'waves.patch', version: 1, transport: { tempo, lpb: 4, ticks: 6, swing: 0 },
  modules: [{ id: 'k', type: 'clock', params: { div: 3 } }, { id: 'o', type: 'out', params: { slot: 1, level: 1 } }], cables: [{ from: ['k', 'gate'], to: ['o', 'in'] }] });
const chainsDoc = tempo => ({ format: 'chains.patch', version: 1, st2: true, ti2: true, transport: { tempo, lpb: 4, ticks: 6, swing: 0 },
  modules: [{ id: 'k', type: 'clock', params: { div: 3 } }, { id: 'c', type: 'chainOut', params: { track: 1, level: 1 } }], cables: [{ from: ['k', 'gate'], to: ['c', 'in'] }] });

const wavesPage = () => { const ctx = H.freezeClock(H.pageScope()); H.load(ctx, 'waves/waves-worklet.js'); ctx.WavesDSP.wasmInit({ dspBytes: DSP, tfxBytes: TFX }); return ctx; };
const wavesWk = () => { const ctx = H.freezeClock(H.workletScope({ sampleRate: SR })); H.load(ctx, 'waves/waves-worklet.js'); return ctx; };
const chainsWk = () => { const ctx = H.freezeClock(H.workletScope({ sampleRate: SR })); H.load(ctx, 'chains/chains-worklet.js'); return ctx; };
/* What a Clock at this tempo does with nobody overriding anything: the yardstick the rest is measured against. */
const REF = (() => { const D = wavesPage().WavesDSP, o = {};
  for (const t of [PATCH, SONG, 120]) { const E = new D.WavesEngine(SR, { transport: { tempo: t } }); E.loadPatch(Object.assign(wavesDoc(t), { transport: undefined }));
    const a = new Float32Array(128 * 400); for (let b = 0; b < 400; b++) { E.process(128); a.set(E.bus(1), b * 128); } o[t] = period(a); }
  return o; })();

test('the yardstick: a Clock at 1/16 ticks faster at 140 than at 90, by the ratio of the tempos', () => {
  near(REF[PATCH], Math.round(SR * 60 / PATCH / 4), 'at 90'); near(REF[SONG], Math.round(SR * 60 / SONG / 4), 'at 140'); assert.ok(REF[PATCH] - REF[SONG] > 2000);
});

/* (a) THE PAGE'S OFFLINE RENDERS, as index.html has them: wavesPre (a waves layer) and wavesLiveRender (the waves live engine's render). */
function pageRender(scopeExtra) {
  const ctx = wavesPage(); Object.assign(ctx, scopeExtra);
  X.run('index.html', ['WV', 'wavesDoc', 'wavesPre', 'wavesLiveRender', 'songBpm'], ctx);
  ctx.WV.doc = wavesDoc(PATCH); return ctx;
}
const LAYER = { wBus: 1, tune: 0, fine: 0 }, VOICE = { tune: 0, gate: 500 };
test('waves layer render (wavesPre) on the page: the patch says 90, the song 140: the Clock runs at 140', () => {
  const ctx = pageRender({ tpSongNow: () => ({ bpm: SONG, lpb: 4 }) });   // the page: the song is behind tpSongNow, there is no S in this scope
  near(period(ctx.wavesPre(LAYER, VOICE, 3, 0, 1).data), REF[SONG], 'wavesPre');
});
test('waves layer render (wavesPre) in the render worker (its own S): 140 too', () => {
  const ctx = wavesPage(); H.load(ctx, 'waves/waves-worklet.js'); ctx.S = { bpm: SONG, lpb: 4 };
  X.run('index.html', ['WV', 'wavesDoc', 'wavesPre', 'songBpm'], ctx); ctx.WV.doc = wavesDoc(PATCH);
  near(period(ctx.wavesPre(LAYER, VOICE, 3, 0, 1).data), REF[SONG], 'wavesPre in the worker');
});
test('waves live render (wavesLiveRender): the tempo it is handed is the tempo, whatever the patch saved', () => {
  const ctx = pageRender({ tpSongNow: () => ({ bpm: SONG, lpb: 4 }) });
  near(period(ctx.wavesLiveRender({ bus: 1, tune: 0, vel: 100 }, SR, .5, VOICE, SONG)), REF[SONG], 'wavesLiveRender');
});
test('standalone (the option off): the patch\'s own tempo is still the tempo, in the engine and in the editor\'s processor', () => {
  const D = wavesPage().WavesDSP, E = new D.WavesEngine(SR, { transport: { tempo: SONG } }); E.loadPatch(wavesDoc(PATCH));
  const a = new Float32Array(128 * 400); for (let b = 0; b < 400; b++) { E.process(128); a.set(E.bus(1), b * 128); }
  near(period(a), REF[PATCH], 'WavesEngine without songTempo');
  const ctx = wavesWk(), P = new ctx.__registered.waves({ processorOptions: { transport: { tempo: 120 } } });   // waves/index.html on its own: no songTempo in the options
  P.port.onmessage({ data: { target: 'waves', op: 'patch', value: wavesDoc(PATCH) } });
  const L = new Float32Array(128 * 400); for (let b = 0; b < 400; b++) { const o = [[new Float32Array(128), new Float32Array(128)]]; P.process([], o); L.set(o[0][0], b * 128); }
  near(period(L), REF[PATCH], 'the standalone waves processor');
  const C = chainsWk(), Q = new C.__registered.chains({ processorOptions: { transport: { tempo: 120, playing: true } } });   // chains/index.html on its own
  Q.port.onmessage({ data: { op: 'patch', value: chainsDoc(PATCH) } });
  const M = new Float32Array(128 * 400); for (let b = 0; b < 400; b++) { const o = [[new Float32Array(128), new Float32Array(128)]]; Q.process([[]], o); M.set(o[0][0], b * 128); }
  near(period(M), REF[PATCH], 'the standalone chains processor');
});
test('the editor inside the app (processorOptions.songTempo): its engine keeps the tempo it is given through a patch load', () => {
  const ctx = wavesWk(), P = new ctx.__registered.waves({ processorOptions: { songTempo: true, transport: { tempo: SONG } } });
  P.port.onmessage({ data: { op: 'patch', value: wavesDoc(PATCH) } });
  const L = new Float32Array(128 * 400); for (let b = 0; b < 400; b++) { const o = [[new Float32Array(128), new Float32Array(128)]]; P.process([], o); L.set(o[0][0], b * 128); }
  near(period(L), REF[SONG], 'embedded waves processor');
  P.port.onmessage({ data: { op: 'transport', value: { tempo: PATCH } } });   // the host's tempo moved: that is still followed
  for (let b = 0; b < 400; b++) { const o = [[new Float32Array(128), new Float32Array(128)]]; P.process([], o); L.set(o[0][0], b * 128); }
  near(period(L), REF[PATCH], 'embedded waves processor after a transport message');
});

/* (b) THE LIVE WAVES NODE (thunder-wlive): one held note, the song at 140 on its `bpm` parameter. */
function wlive(doc) {
  const ctx = wavesWk(); ctx.WavesDSP = null;
  const P = new ctx.__registered['thunder-wlive']({ processorOptions: { p: { bus: 1, tune: 0, level: 0, drive: 0 }, doc } });
  const par = { bpm: new Float32Array([SONG]) }; for (let j = 0; j < 4; j++) { par['r' + j] = new Float32Array([1]); par['g' + j] = new Float32Array([j ? 0 : 1]); par['t' + j] = new Float32Array([j ? 0 : 1]); par['l' + j] = new Float32Array([0]); par['v' + j] = new Float32Array([100]); }
  for (let k = 1; k <= 8; k++) par['k' + k] = new Float32Array([-1]);
  const run = blocks => { const L = new Float32Array(128 * blocks); for (let b = 0; b < blocks; b++) { const o = [[new Float32Array(128), new Float32Array(128)]]; assert.equal(P.process([], o, par), true); L.set(o[0][0], b * 128); } return L; };
  return { P, run };
}
test('waves live: a new node plays the patch at the song\'s tempo, and still does after the whole patch is sent again ({doc})', () => {
  const { P, run } = wlive(wavesDoc(PATCH));
  near(period(run(400)), REF[SONG], 'a new node');
  P.port.onmessage({ data: { doc: wavesDoc(PATCH) } });
  near(period(run(400)), REF[SONG], 'after {doc}');
  assert.equal(P.e.transport.tempo, SONG);
  P.port.onmessage({ data: { doc: wavesDoc(60) } }); run(4);
  assert.equal(P.e.transport.tempo, SONG, 'and after another patch with another saved tempo');
});

/* (c) A TRACK'S CHAIN (thunder-chains). */
function chainNode(opts) {
  const ctx = chainsWk(), P = new ctx.__registered['thunder-chains']({ processorOptions: Object.assign({ track: 0, tfxBytes: CTFX }, opts) });
  const run = blocks => { const L = new Float32Array(128 * blocks); for (let b = 0; b < blocks; b++) { const o = [[new Float32Array(128), new Float32Array(128)], Array.from({ length: 8 }, () => new Float32Array(128))];
    assert.equal(P.process([[new Float32Array(128), new Float32Array(128)]], o, {}), true); L.set(o[0][0], b * 128); } return L; };
  return { P, run, msg: m => P.port.onmessage({ data: Object.assign({ target: 'chains-host' }, m) }) };
}
test('chains: a node made while the song plays runs its patch at the song\'s tempo from its first block', () => {
  const { P, run } = chainNode({ patch: chainsDoc(PATCH), transport: { tempo: SONG, lpb: 4, ticks: 6, playing: true } });
  assert.equal(P.engine.transport.tempo, SONG); assert.equal(P.engine.transport.playing, true);
  near(period(run(400)), REF[SONG], 'made during play');
});
test('chains: the `patch` message (undo, redo, import, un-bus, the first editor open) leaves the song\'s tempo alone', () => {
  const { P, run, msg } = chainNode({ patch: chainsDoc(120), transport: { tempo: 120, lpb: 4, ticks: 6, playing: false } });
  msg({ op: 'transport', value: { tempo: SONG, lpb: 4, ticks: 6, playing: true } }); run(8);
  const n = P.engine.transport.startN;
  msg({ op: 'patch', value: chainsDoc(PATCH) });
  assert.equal(P.engine.transport.tempo, SONG);
  near(period(run(400)), REF[SONG], 'after the patch op');
  assert.equal(P.engine.transport.playing, true); assert.equal(P.engine.transport.startN, n, 'the patch op does not restart the song for the modules');
  msg({ op: 'transport', value: { tempo: PATCH } });   // a tempo change is still a tempo change
  near(period(run(400)), REF[PATCH], 'after a transport message');
});
test('chains: an offline render is at the song\'s tempo, and playing, from the first sample, with no message at all', () => {
  // the page's own chainsNode builds the options (index.html); a stand-in AudioWorkletNode keeps them and the real processor is made from them
  let made = null;
  class OfflineAudioContext {} class AudioWorkletNode { constructor(ac, name, o) { made = { name, o }; this.port = { postMessage() {} }; } connect() {} }
  const ac = new OfflineAudioContext(); ac.createAnalyser = () => ({ fftSize: 0 });
  const S = { bpm: 120, lpb: 4, ticks: 6 };
  const page = X.run('index.html', ['chainsNode', 'isOfflineAc'], { OfflineAudioContext, AudioWorkletNode, S, TICKS: 6, tp: { on: false }, chnSync: new Set([ac]), irsOpt: () => undefined,
    busPlan: () => ({ feeds: new Map() }), chnTapList: () => [], chnClone: x => JSON.parse(JSON.stringify(x)), tfxModOpt: () => null, chnBin: () => CTFX, pumpModOpt: () => null, pumpBin: () => null, tfxErrAc: new Set(), performance, Float32Array, JSON, Object, Map });
  assert.ok(page.chainsNode(ac, 0, chainsDoc(PATCH), SONG, null)); assert.equal(made.name, 'thunder-chains');
  const { P, run } = chainNode(JSON.parse(JSON.stringify(Object.assign({}, made.o.processorOptions, { bytes: undefined }))));
  assert.equal(P.engine.transport.tempo, SONG, 'tempo before block 0'); assert.equal(P.engine.transport.playing, true, 'playing before block 0');
  const a = run(400);
  near(period(a), REF[SONG], 'the render');
  let first = -1; for (let i = 1; i < a.length && first < 0; i++) if (a[i] >= .25 && a[i - 1] < .25) first = i;
  let g0 = 0; while (a[g0] >= .25) g0++;   // the Clock opens its first gate at sample 0 and the second one a 1/16 at 140 later
  assert.ok(a[0] >= .25 && g0 > 0, 'the first gate is open at sample 0'); near(first, REF[SONG], 'the second gate');
  // live, stopped: the node says "not playing", as before
  const liveAc = { createAnalyser: () => ({ fftSize: 0 }) }; page.chnSync.add(liveAc); page.chainsNode(liveAc, 0, chainsDoc(PATCH), 120, null);
  assert.equal(made.o.processorOptions.transport.playing, false);
});

/* (d) WHICH RENDERED PADS FOLLOW THE TEMPO (padBpm): a waves pad whose patch has something tempo-synced. */
function padScope(doc, voices) {
  const ctx = wavesPage(); let now = 1000, bpm = SONG;
  Object.assign(ctx, { kit: { voices }, performance: { now: () => now }, tp: { on: false }, songBpm: () => bpm, songLpb: () => 4, isLxV: () => false, LxrCore: { synced: () => false }, WV: { doc } });
  X.run('index.html', ['padBpm', 'wvTempoDoc', 'wvTempoV', 'usesWaves', 'isWlV', 'lnTempo', 'lnT', 'LN_QUIET', 'LN_TOL', 'voiceLines', 'voiceSynced'], ctx);
  return { ctx, tempo: v => { bpm = v; }, wait: ms => { now += ms; } };
}
const WL = { engine: 'wavesl', layers: [] }, LAY = { engine: 'osc', layers: [{ on: true, type: 'waves', level: 1 }] }, PLAIN = { engine: 'osc', layers: [{ on: true, type: 'sine', level: 1 }] };
const lfoDoc = (params, cables = []) => ({ modules: [{ id: 'h', type: 'hostIn', params: {} }, { id: 'v', type: 'vco', params: {} }, { id: 'l', type: 'lfo', params }, { id: 'o', type: 'out', params: { slot: 1 } }],
  cables: [{ from: ['v', 'out'], to: ['o', 'in'] }, { from: ['l', 'out'], to: ['v', 'p:fine'] }].concat(cables) });
test('padBpm: a waves pad with a Clock in its patch reports the song\'s tempo; other pads of the same kit do not', () => {
  const { ctx } = padScope(wavesDoc(PATCH), [WL, LAY, PLAIN]);
  assert.equal(ctx.padBpm(0), SONG, 'the waves live engine'); assert.equal(ctx.padBpm(1), SONG, 'a waves layer'); assert.equal(ctx.padBpm(2), 0, 'a pad that does not play the patch');
});
test('padBpm: a patch with nothing synced never re-renders for the tempo; Sync on (or a cable into Sync) does', () => {
  assert.equal(padScope(lfoDoc({ sync: 0, rate: 2 }), [WL, LAY]).ctx.padBpm(0), 0, 'a free LFO');
  assert.equal(padScope(lfoDoc({ sync: 0, rate: 2 }), [WL, LAY]).ctx.padBpm(1), 0, 'a free LFO, as a layer');
  assert.equal(padScope(lfoDoc({ rate: 2 }), [WL]).ctx.padBpm(0), 0, 'Sync left at its default (off)');
  assert.equal(padScope(lfoDoc({ sync: 1, rate: 2 }), [WL]).ctx.padBpm(0), SONG, 'a synced LFO');
  assert.equal(padScope(lfoDoc({ sync: 0 }, [{ from: ['v', 'out'], to: ['l', 'p:sync'] }]), [WL]).ctx.padBpm(0), SONG, 'a cable into Sync');
  assert.equal(padScope(null, [WL]).ctx.padBpm(0), 0, 'no patch'); assert.equal(padScope({ modules: [{ id: 'x', type: 'no-such-module' }, null] }, [WL]).ctx.padBpm(0), 0, 'a module this build does not know');
});
test('padBpm: the tempo a waves pad reports waits for the tempo to settle (the lines envelopes\' rule), then moves once', () => {
  const { ctx, tempo, wait } = padScope(wavesDoc(PATCH), [WL]);
  assert.equal(ctx.padBpm(0), 140);
  for (let b = 141; b <= 150; b++) { tempo(b); wait(50); assert.equal(ctx.padBpm(0), 140, 'still dragging at ' + b); }
  wait(350); assert.equal(ctx.padBpm(0), 150, 'settled');
});
test('the 100 ms timer that re-renders after the tempo settles runs for a kit whose only tempo pads are waves pads', () => {
  const src = H.read('index.html'), m = /setInterval\(\(\) => \{ try \{ if \(document\.hidden && !tp\.on\) return; if \([^\n]*\}, 100\);/.exec(src); assert.ok(m, 'the timer');
  const go = (wv, lines) => { let cb, n = 0; const c = { setInterval: f => { cb = f; }, document: { hidden: false }, tp: { on: false }, kit: { voices: [{}] }, voiceLines: () => lines, wvTempoV: () => wv, lnT: { gen: 0 }, tpLog() {}, prerender() { n++; } };
    c.lnTempo = () => { c.lnT.gen++; }; require('vm').runInNewContext(m[0], c); cb(); return n; };
  assert.equal(go(true, false), 1, 'a tempo-synced waves pad'); assert.equal(go(false, true), 1, 'a lines envelope, as before'); assert.equal(go(false, false), 0, 'neither: nothing to do');
});

/* (e) THE TEMPO FLAG: every module is rendered at 90 and at 140 through the real engine. One whose sound differs must carry `tempo` on its definition (true, or the
   parameter that turns the tempo on, which must then be on); one without the flag, or with its parameter at 0, must sound the same at both tempos. */
const defaults = m => { const p = {}; for (const [k, d] of Object.entries(m.params || {})) p[k] = d[0]; return p; };
const switches = m => { const p = defaults(m); for (const [k, d] of Object.entries(m.params || {})) if (d[2] - d[1] === 1 && d[3] === 1 && k !== 'mute') p[k] = d[2]; return p; };
const flagOn = (m, p) => m.tempo === true || (typeof m.tempo === 'string' && p[m.tempo] > 0);
const flagSet = m => { const p = defaults(m); if (typeof m.tempo === 'string') p[m.tempo] = m.params[m.tempo][2]; return p; };
function flagCheck(name, MODULES, types, render, quiet) {
  const missing = [], idle = [];
  for (const type of types) {
    const m = MODULES[type], d = defaults(m), sw = switches(m), cfgs = [['defaults', d]]; let moved = false;
    if (JSON.stringify(sw) !== JSON.stringify(d)) cfgs.push(['switches on', sw]);
    if (m.tempo) cfgs.push(['flag on', Object.assign(flagSet(m), FLAG_ON[type])]);
    for (const [cfg, p] of cfgs) {
      const a = render(type, p, PATCH), b = render(type, p, SONG); if (a === b) continue;
      if (flagOn(m, p)) { moved = true; continue; }
      if (render(type, p, PATCH) !== a) continue;   // not the same twice at ONE tempo (state the wasm keeps between renders): this harness cannot judge it
      missing.push(type + ' (' + cfg + ')');
    }
    if (m.tempo && !moved && !quiet.has(type)) idle.push(type);
  }
  assert.deepEqual(missing, [], name + ': these modules sound different at another tempo and have no `tempo` flag (or their flag names the wrong parameter)');
  assert.deepEqual(idle, [], name + ': these modules carry the `tempo` flag and sounded the same at 90 and 140 in every setting tried');
}
/* What a flagged module needs, besides its flag, to be heard following the tempo in these harnesses. */
const FLAG_ON = { blipdrum: { dly: .6, ddiv: 2 }, life: { b0: 255, b1: 129, b2: 255, b3: 36, b4: 255, b5: 129, b6: 255, b7: 66 } };   // the drum machine's delay needs level (and hits: TRIG); Life needs cells drawn
const TRIG = { blipdrum: 't1' };   // a gate input that must be played for the module to sound: a free LFO (square, 3 Hz) is cabled to it
test('TEMPO FLAG, waves: every module whose sound follows the transport tempo says so', () => {
  const ctx = wavesPage(), D = ctx.WavesDSP, vm = require('vm');
  const { patchFor } = X.run('tests/waves.test.js', ['patchFor'], {});
  const render = (type, params, tempo) => {
    vm.runInContext('(' + String(reseed) + ')()', ctx);
    const E = new D.WavesEngine(SR, { maxVoices: 4, quality: 'full', seed: 7, costCeiling: Infinity, transport: { tempo, lpb: 4, ticks: 6, playing: true } }); const doc = patchFor(D.MODULES, type, params);
    if (TRIG[type]) { doc.modules.push({ id: 'k', type: 'lfo', scope: 'mono', params: { rate: 3, shape: 1, sync: 0, depth: 1 } }); doc.cables.push({ from: ['k', 'out'], to: ['b', TRIG[type]] }); }
    E.loadPatch(doc);
    const L = new Float32Array(128 * 420), R = new Float32Array(128 * 420);
    for (let b = 0; b < 420; b++) { if (b === 0) { E.noteOn(60, 1); E.noteOn(67, .7); } if (b === 200) E.noteOff(60); E.process(128); L.set(E.bus(1), b * 128); R.set(E.busR(1), b * 128); }
    E.dispose(); return H.hashFloats([L, R]);
  };
  const types = Object.keys(D.MODULES).filter(t => !['hostIn', 'out', 'send', 'recv'].includes(t));
  const flagged = types.filter(t => D.MODULES[t].tempo);
  for (const t of ['lfo', 'seq', 'clock', 'steps', 'euclid', 'life', 'marbles', 'tides', 'tgate', 'flex', 'sgate', 'retrig', 'sdelay', 'pingpong', 'bbd', 'gdelay', 'reverse', 'phaser', 'autopan', 'pump', 'filter', 'blipdrum']) assert.ok(flagged.includes(t), t + ' carries the flag');
  flagCheck('waves', D.MODULES, types, render, WAVES_QUIET);
});
test('TEMPO FLAG, chains: every module whose sound follows the transport tempo says so', () => {
  const ctx = chainsWk(), D = ctx.ChainsDSP, vm = require('vm'); D.wasmInit({ tfxBytes: CTFX }); ctx.__pumpBytes = PUMP;
  const sig = H.testSignal(128 * 420);
  const render = (type, params, tempo) => {
    vm.runInContext('(' + String(reseed) + ')()', ctx);
    const m = D.MODULES[type], E = new D.ChainsEngine(SR, { focus: 0, quality: 'full', transport: { tempo, lpb: 4, ticks: 6, playing: true } });
    const aIn = Object.keys(m.inputs || {}).filter(n => m.inputs[n] === 'audio'), cab = [];
    if (aIn.includes('in')) cab.push({ from: ['a', 'out'], to: ['b', 'in'] }); if (aIn.includes('inR')) cab.push({ from: ['a', 'outR'], to: ['b', 'inR'] });
    if ('gate' in (m.inputs || {}) || TRIG[type]) cab.push({ from: ['k', 'out'], to: ['b', TRIG[type] || 'gate'] });   // a free-running LFO as a gate (Repeat only reads the tempo while it is held)
    Object.keys(m.outputs || {}).slice(0, 2).forEach((p, i) => cab.push({ from: ['b', p], to: ['c', ['in', 'inR'][i]] }));
    E.loadPatch({ modules: [{ id: 'a', type: 'trackIn', params: { track: 1 } }, { id: 'k', type: 'lfo', params: { rate: 3, shape: 1, sync: 0, depth: 1 } }, { id: 'b', type, params }, { id: 'c', type: 'chainOut', params: { track: 1, level: 1 } }], cables: cab });
    const L = new Float32Array(128 * 420), R = new Float32Array(128 * 420);
    for (let b = 0; b < 420; b++) { const s = sig.subarray(b * 128, (b + 1) * 128); E.setTrackInputs(s, s); E.process(128); L.set(E.bus(1), b * 128); R.set(E.busR(1), b * 128); }
    E.dispose(); return H.hashFloats([L, R]);
  };
  const types = Object.keys(D.MODULES).filter(t => !['trackIn', 'chainOut', 'send', 'recv'].includes(t));
  for (const t of ['lfo', 'repeat', 'clock', 'tgate', 'sdelay', 'pecho']) assert.ok(D.MODULES[t].tempo, t + ' carries the flag');
  flagCheck('chains', D.MODULES, types, render, CHAINS_QUIET);
});
/* Flagged modules that this harness cannot make sound different, each with its reason (the flag is still right: their code takes the tempo). */
const WAVES_QUIET = new Set([]);
// resample: the tempo sets how many samples a bar is, so how long it records; what it passes through is the same at any tempo.
// the …pump effects: every one is handed the tempo and the song position (pump_transport); these ones' own code, inside pump.wasm, makes nothing of it at these settings.
const CHAINS_QUIET = new Set(['resample', 'ptube', 'psnap', 'pspring', 'pverb', 'pgrain', 'pvox', 'ptune', 'pcrush', 'ptwang']);
/* Runs inside the engine's scope before every render: the same Math.random sequence each time, so two renders differ only by what they were given. */
function reseed() { let s = 0x9e3779b9; Math.random = () => { s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0; return s / 4294967296; }; }

/* (f) THE …WAVES EDITOR INSIDE THE APP: its own preview engine follows the song's tempo (thunderWaves.tempo()), told through the bridge. */
test('embedded waves editor: followTempo sends the host\'s tempo to its engine when it changes, and nothing on its own', () => {
  let host = SONG; const sent = [], bridge = { setTransport: t => sent.push(t.tempo) };
  const ed = X.run('waves/index.html', ['hostTempo', 'followTempo', 'sentTempo'], { EMBED: true, TW: { tempo: () => host }, bridge });
  assert.equal(ed.hostTempo(), SONG); ed.followTempo(); ed.followTempo(); assert.deepEqual(sent, [SONG], 'once per tempo');
  host = 150; ed.followTempo(); assert.deepEqual(sent, [SONG, 150]);
  host = 0; ed.followTempo(); assert.deepEqual(sent, [SONG, 150], 'no tempo from the host: nothing sent');
  const alone = X.run('waves/index.html', ['hostTempo', 'followTempo', 'sentTempo'], { EMBED: false, TW: null, bridge });
  assert.equal(alone.hostTempo(), 0); alone.followTempo(); assert.deepEqual(sent, [SONG, 150], 'waves on its own keeps its tempo box');
  const old = X.run('waves/index.html', ['hostTempo'], { EMBED: true, TW: {} }); assert.equal(old.hostTempo(), 0, 'a host without tempo(): as before');
  assert.equal(X.run('chains/index.html', ['hostTempo'], { EMBED: true, TW: { tempo: () => SONG } }).hostTempo(), SONG, 'the chains editor reads it too (its Patch tab)');
});
test('embedded waves editor: the engine it starts is told the host owns the tempo (songTempo in the processor options), standalone is not', async () => {
  const made = [];
  class AudioContext { constructor() { this.audioWorklet = { addModule: () => Promise.resolve() }; this.destination = {}; } }
  class AudioWorkletNode { constructor(c, name, o) { made.push(o.processorOptions); this.port = { postMessage() {}, onmessage: null }; } connect() {} }
  const ed = X.run('waves/index.html', ['WavesBridge'], { window: { AudioContext }, AudioWorkletNode, PROTOCOL: 2, TARGET: 'waves', fetch: () => Promise.resolve({ ok: false }), Promise, Object });
  await ed.WavesBridge.standalone({ transport: { tempo: SONG }, songTempo: true }); await ed.WavesBridge.standalone({ transport: { tempo: PATCH } });
  assert.equal(made[0].songTempo, true); assert.equal(made[0].transport.tempo, SONG); assert.equal(made[1].songTempo, false);
});
