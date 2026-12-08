/* pump/synth/pump-synth-worklet.js: the …pump instruments played live (Mono live, Poly live, Coil live and the rest), as an
 * AudioWorklet processor. One node per track and pad; one pump-synth.wasm instance per audio thread, shared by the nodes
 * (each node is a handle in it), compiled from the bytes the first node brings.
 *
 * Notes arrive the way the other live engines' do (Bass, Acid, Machine): AudioParam automation, so a render in an
 * OfflineAudioContext (song export) plays them at the same samples as live. Four lanes (a poly track's four notes; a mono
 * track uses lane 0), each with r (playback rate against the pad's pitch, as for a rendered pad), g (gate), t (a counter
 * that steps on every note), l (legato: a slide into this note), v (velocity, 1-127).
 *
 * Here they become MIDI for the plugin: a lane's note on is the note nearest its pitch (60 + the pad's Tune + 12 log2 r,
 * so C-4 plays the plugin's 60, as the rendered engines do), with a legato note sent before the old one's note off (MONO
 * then doesn't retrigger); the pitch between notes (slides, bends, vibrato, arpeggios, Tune's fraction) is pitch bend
 * from the lane that played last, over ±24 semitones (COIL: ±12, its most). Bend is one per instrument in MIDI, so on a
 * poly track the chord bends together, as the tracker's pitch commands move a whole track.
 */
const LANES = 4;
const WASI = {wasi_snapshot_preview1:{fd_close:() => 0, fd_seek:() => 0, fd_write:() => 0, proc_exit:() => 0}};
/* ENGINE TARGETS (docs/mod/ENGINE-TARGETS-DESIGN.md sections 2-4): per instrument type (the wasm's type id), the plugin's own
 * symbols for the seven targets, as [symbol, min, max] from pump-synth-meta.js (cutoff in Hz, res / sustain in %, the amp
 * times in ms, filter_env in % (WOB: octaves)). A type that is not here (the kits, FOLD, PHASE: no cutoff or
 * envelope of their own) ignores the twelve parameters. tests/eng-targets-pump.test.js checks this table against the meta. */
const TARGETS = ['cut', 'res', 'env', 'atk', 'dec', 'sus', 'rel'];
const TMAP = {
  0:{cut:['cutoff', 20, 20000], res:['res', 0, 100], env:['filter_env', -100, 100], atk:['a_a', 0.5, 10000], dec:['a_d', 1, 10000], sus:['a_s', 0, 100], rel:['a_r', 1, 15000]},    // MONO
  1:{cut:['cutoff', 20, 20000], res:['res', 0, 100], env:['filter_env', -100, 100], atk:['a_a', 0.5, 10000], dec:['a_d', 1, 10000], sus:['a_s', 0, 100], rel:['a_r', 1, 15000]},    // POLY
  3:{cut:['cutoff', 30, 18000], res:['reso', 0, 100], env:['env_cut', -100, 100], atk:['attack', 0.5, 5000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 10000]},   // ORBIT
  5:{cut:['cutoff', 30, 20000], res:['res', 0, 100], env:['filter_env', -100, 100], atk:['attack', 0.5, 3000], dec:['decay', 5, 5000], sus:['sustain', 0, 100], rel:['release', 2, 5000]},   // GLOSS
  2:{dec:['decay', 0.1, 15, 1], rel:['release', 0.02, 8, 1]},   // COIL: the springs' ring and release, in seconds (a fourth number: units per second); no cutoff, resonance, filter envelope, attack or sustain
  6:{atk:['attack', 1, 8000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 12000]},   // TRACT: the amp envelope only
  11:{atk:['attack', 1, 8000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 12000]},   // FREEZE: the amp envelope only
  12:{cut:['cutoff', 20, 16000], res:['res', 0, 100], env:['filter_env', -4, 8], atk:['attack', 0.5, 5000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 10000]},   // WOB
  13:{cut:['cutoff', 40, 12000], res:['res', 0, 100], env:['env_mod', 0, 100]},   // ACID: cutoff, resonance, envelope amount. No DEC (its Decay is the filter envelope's), and its attack / sustain / release do nothing in the plugin's played-live sound (checked 7 Dec: the output is bit-identical across their whole range), so they are not targets
  15:{dec:['decay', 0.05, 20, 1], rel:['damp', 0.02, 10, 1]},   // MODAL: the modes' ring time and the key-up damping, in seconds (as COIL); no cutoff, resonance, attack or sustain
  17:{atk:['attack', 0.5, 5000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 10000]},   // PRISM: the amp envelope only
  18:{cut:['cutoff', 30, 18000], res:['reso', 0, 100], env:['env_cut', -100, 100], atk:['attack', 0.5, 5000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 10000]},   // VECTOR: the amp envelope (the filter's own f_* stay the pad's)
  19:{cut:['cutoff', 20, 20000], res:['reso', 0, 100], env:['env_amt', -100, 100], atk:['attack', 1, 8000], dec:['decay', 1, 10000], sus:['sustain', 0, 100], rel:['release', 1, 12000]},   // ZIP
};
const WARM_TYPE = {17:1, 19:1, 20:1};   // PRISM, ZIP, BREAK: instruments with built-in sounds made a slice at a time (FREEZE, 11, has its own line below)
const CUT_K = 18000 / 30, ENV_D = 4 / 0.008, COMMIT_EVERY = 1;   // COMMIT_EVERY: a modulated value is committed at most every Nth quantum
const clamp = (v, lo, hi) => v < lo ? lo : v > hi ? hi : v;
// per-block helpers made once (a closure `at` (now psAt), a closure in modRead / lane.some and the lane parameters' names ('t' + j …) were rebuilt every block)
const psAt = (A, i) => A.length > 1 ? A[i] : A[0];
const LN_R = [], LN_G = [], LN_T = [], LN_L = [], LN_V = [];
for (let j = 0; j < LANES; j++){ LN_R.push('r' + j); LN_G.push('g' + j); LN_T.push('t' + j); LN_L.push('l' + j); LN_V.push('v' + j); }
function modG(P, k, d){ const a = P[k]; const v = a ? a[0] : d; return typeof v === 'number' && v === v ? v : d; }   // modRead's reader of a k-rate value
function psynX(){   // __psynMod: the page's compiled module (WASM_PRECOMPILE); else the bytes are compiled here
  const g = globalThis; if (g.__psynX) return g.__psynX; if ((!g.__psynMod && !g.__psynBytes) || g.__psynFailed) return null;
  try { const x = new WebAssembly.Instance(g.__psynMod || new WebAssembly.Module(g.__psynBytes), WASI).exports; if (x._initialize) x._initialize(); g.__psynX = x; return x; }
  catch (e){ g.__psynFailed = true; return null; }
}
/* ANY BLOCK LENGTH (10 Nov): Chrome is adding a render size hint, so a block need not be 128 frames. tcChunks runs one (a function of the code
   written for at most B frames) over a longer block in chunks of at most B, on views of the same buffers (no copy). Thunder
   Core's parameter overrides are made once for the whole block, then off for the chunks, and its post gain / pan runs once at
   the end. A block longer than 4096 fails soft: silence, and one {failed:'block size N'} to the page. (A block of 128 or less
   never comes here: it takes the old path unchanged.) */
function tcChunks(self, ins, outs, P, B, one){
  const N = outs[0][0].length;
  if (N > 4096){ for (const g of outs) for (const c of g) c.fill(0); if (!self.__bsFail){ self.__bsFail = 1; self.port.postMessage({failed:'block size ' + N}); } return true; }
  if (self.__ov && globalThis.__tcOv) P = globalThis.__tcOv(self, P, N);
  const ov = self.__ov; self.__ov = null; let ok = true;   // (read after: __tcOv lets go of an expired override)
  try { for (let a = 0; a < N && ok; a += B){ const e = Math.min(a + B, N), v = c => c.subarray(a, e), Q = {};
      for (const k in P){ const A = P[k]; Q[k] = A.length > 1 ? v(A) : A; }
      ok = one.call(self, ins.map(g => g.map(v)), outs.map(g => g.map(v)), Q) !== false; } }
  finally { self.__ov = ov; }
  if (ok && ov && globalThis.__tcPost) globalThis.__tcPost(self, outs[0]);
  return ok;
}
// BUILT-IN SEQUENCER: beats per step for seq_rate 0..4 (1/32, 1/16T, 1/16, 1/8T, 1/8), and the most catch-up frames played per audio block
const SEQ_BEATS = [0.125, 1 / 6, 0.25, 1 / 3, 0.5], CATCH_MAX = 2048;
class PsynProc extends AudioWorkletProcessor {
  static get parameterDescriptors(){
    const d = [];
    for (let j = 0; j < LANES; j++) d.push(
      {name:'r' + j, defaultValue:1, minValue:0, maxValue:256, automationRate:'a-rate'},
      {name:'g' + j, defaultValue:0, minValue:0, maxValue:1, automationRate:'a-rate'},
      {name:'t' + j, defaultValue:0, automationRate:'a-rate'},
      {name:'l' + j, defaultValue:0, minValue:0, maxValue:1, automationRate:'a-rate'},
      {name:'v' + j, defaultValue:100, minValue:1, maxValue:127, automationRate:'a-rate'});
    d.push({name:'bpm', defaultValue:120, minValue:10, maxValue:999, automationRate:'k-rate'});   // the song's tempo (WOB's wobble)
    d.push({name:'sq', defaultValue:0, minValue:0, maxValue:1, automationRate:'k-rate'}, {name:'sqAt', defaultValue:-1, minValue:-1, maxValue:1e9, automationRate:'k-rate'});   // BUILT-IN SEQUENCER (ACID, BREAK): 1 while the song plays, and the time it started (see below)
    for (const n of ['cCut', 'cRes', 'cDec', 'cAtk', 'cRel']) d.push({name:n, defaultValue:-1, minValue:-1, maxValue:255, automationRate:'k-rate'});   // a commanded value (tracker byte), -1 = the pad's own
    for (const n of ['oCut', 'oRes', 'oEnv', 'oAtk', 'oDec', 'oSus', 'oRel']) d.push({name:n, defaultValue:0, minValue:-255, maxValue:255, automationRate:'k-rate'});   // a modulation offset (signed byte units)
    return d;
  }
  constructor(o){
    super();
    const op = o.processorOptions || {};
    const __op = op; if (__op.cid){ this.__cid = __op.cid; (globalThis.__tcNodes || (globalThis.__tcNodes = new Map())).set(__op.cid, this); }
    if (op.bytes && !globalThis.__psynBytes) globalThis.__psynBytes = op.bytes;
    if (op.module && !globalThis.__psynMod) globalThis.__psynMod = op.module;   // the page's compiled module (WASM_PRECOMPILE)
    this.type = op.type | 0; this.syms = op.syms || []; this.fixed = op.fixed || {}; this.p = op.p || {}; this.trim = op.trim || 1;   // trim: as the render's (POLY +3.5 dB)
    this.nb = op.nb || 60;   // the MIDI note C-4 plays (60; a drum kit's first drum)
    this.range = op.range || (this.type === 2 ? 12 : 24);   // the bend range the instance is set to (COIL's Bend goes to 12, ORBIT's is ±2)
    this.h = -1; this.dirty = false; this.dead = false;
    // engine targets: the staged index of each target's symbol (-1 = this type has none); ef: this quantum's effective values (NaN = the pad's own), last: those last committed
    const tm = TMAP[this.type]; this.tm = null; this.modOn = false; this.mq = 0; this.ef = new Float64Array(7); this.last = new Float64Array(7); this.ix = new Int32Array(7).fill(-1);
    if (tm){ TARGETS.forEach((k, i) => { this.ix[i] = tm[k] ? this.syms.indexOf(tm[k][0]) : -1; }); if (this.ix.some(i => i >= 0)) this.tm = tm; }
    this.lane = Array.from({length:LANES}, () => ({note:-1, lt:0, lg:false}));
    this.bl = 0; this.sent = 8192; this.quiet = 1e9; this.ms = 0; this.fr = 0;
    this.seqFree = op.seqFree | 0; this.run = false; this.catchN = 0;   // seqFree: the plugin's seq_mode for FREE (0: this instrument has no built-in sequencer here); run: the song is playing
    this.files = [null, null]; this.fileDirty = 0;   // the pad's own sounds (FREEZE, ZIP, PRISM A and B, BREAK): slot 0 and 1, a bit each in fileDirty
    for (const f of (op.files || []).concat(op.file ? [op.file] : [])) if (f && f.d){ this.files[f.slot | 0] = f; this.fileDirty |= 1 << (f.slot | 0); }
    this.port.onmessage = e => { const d = e.data || {}; if (d.set){ this.p = d.set; this.dirty = true; } if (d.file){ const sl = d.file.slot | 0; this.files[sl] = d.file.d ? d.file : null; this.fileDirty |= 1 << sl; } if (d.dispose){ if (this.__cid && globalThis.__tcNodes && globalThis.__tcNodes.get(this.__cid) === this) globalThis.__tcNodes.delete(this.__cid); } if (d.dispose) this.dead = true; };
  }
  values(arr){
    for (let i = 0; i < this.syms.length; i++){ const s = this.syms[i], f = this.fixed[s], v = f != null ? f : this.p[s]; if (typeof v === 'number' && isFinite(v)) arr[i] = v; }
    // BUILT-IN SEQUENCER: the plugin's FREE mode while the pad's Sequencer is On and the song plays, else Off (its SONG mode needs a host transport, which the wasm doesn't have)
    if (this.seqFree){ const q = this.syms.indexOf('seq_mode'); if (q >= 0) arr[q] = this.run && this.p.seqon >= 0.5 ? this.seqFree : 0; }
  }
  // the pad's own value of target i (the fixed value first, as values() does), NaN when there is none
  own(i){ const sy = this.tm[TARGETS[i]][0], f = this.fixed[sy], v = f != null ? f : this.p[sy]; return typeof v === 'number' && isFinite(v) ? v : NaN; }
  // read the twelve k-rate parameters (once a quantum); fills this.ef with the effective values (section 3) and returns true when any is off its default
  modRead(P){
    const cCut = modG(P, 'cCut', -1), cRes = modG(P, 'cRes', -1), cDec = modG(P, 'cDec', -1), cAtk = modG(P, 'cAtk', -1), cRel = modG(P, 'cRel', -1);
    const oCut = modG(P, 'oCut', 0), oRes = modG(P, 'oRes', 0), oEnv = modG(P, 'oEnv', 0), oAtk = modG(P, 'oAtk', 0), oDec = modG(P, 'oDec', 0), oSus = modG(P, 'oSus', 0), oRel = modG(P, 'oRel', 0);
    const ef = this.ef, ix = this.ix; ef.fill(NaN);
    if (!(cCut >= 0 || cRes >= 0 || cDec >= 0 || cAtk >= 0 || cRel >= 0 || oCut !== 0 || oRes !== 0 || oEnv !== 0 || oAtk !== 0 || oDec !== 0 || oSus !== 0 || oRel !== 0)) return false;
    const tm = this.tm;
    if (ix[0] >= 0 && (cCut >= 0 || oCut !== 0)){ const own = this.own(0), m = tm.cut; if (own === own || cCut >= 0){ const base = cCut < 0 ? own : 30 * Math.pow(CUT_K, cCut / 255); ef[0] = clamp(base * Math.pow(CUT_K, oCut / 255), m[1], m[2]); } }
    if (ix[1] >= 0 && (cRes >= 0 || oRes !== 0)){ const own = this.own(1), m = tm.res, span = m[2] - m[1]; if (own === own || cRes >= 0){ const b = cRes < 0 ? (own - m[1]) / span : cRes / 255; ef[1] = m[1] + clamp(b + oRes / 255, 0, 1) * span; } }
    if (ix[2] >= 0 && oEnv !== 0){ const own = this.own(2), m = tm.env; if (own === own) ef[2] = clamp(own + (oEnv / 255) * (m[2] - m[1]), m[1], m[2]); }
    this.modT(3, cAtk, oAtk); this.modT(4, cDec, oDec);
    if (ix[5] >= 0 && oSus !== 0){ const own = this.own(5), m = tm.sus, span = m[2] - m[1]; if (own === own) ef[5] = m[1] + clamp((own - m[1]) / span + oSus / 255, 0, 1) * span; }
    this.modT(6, cRel, oRel);
    return true;
  }
  // seconds-based envelope time (stored as ms) for target i (a method: it was a closure made every block)
  modT(i, c, o){
    const ix = this.ix, tm = this.tm, ef = this.ef;
    if (ix[i] < 0 || (c < 0 && o === 0)) return; const own = this.own(i), m = tm[TARGETS[i]]; if (own !== own) return;
    const u = m[3] || 1000, base = c < 0 ? own / u : 0.008 * Math.pow(ENV_D, Math.min(c, 254) / 254);
    ef[i] = clamp(base * Math.pow(ENV_D, o / 254), m[1] / u, m[2] / u) * u;
  }
  // the staged-values view of the wasm memory, kept (remade when the memory grew or the handle moved it): a new Float32Array on every commit while MOD moves a value was garbage
  vv(X){ const b = X.memory.buffer, q = X.psyn_values(this.h), n = this.syms.length; let v = this.vw; if (!v || v.buffer !== b || v.byteOffset !== q || v.length !== n) v = this.vw = new Float32Array(b, q, n); return v; }
  modDiff(){ const a = this.ef, b = this.last; for (let i = 0; i < 7; i++){ const x = a[i], y = b[i]; if (x !== y && (x === x || y === y)) return true; } return false; }
  open(X){
    const st = new Float32Array(X.memory.buffer, X.psyn_stage(), 512);
    for (let i = 0; i < this.syms.length; i++) st[i] = 0;
    this.values(st);
    this.h = X.psyn_new(this.type, sampleRate); this.dirty = false; this.fileDirty = (this.files[0] ? 1 : 0) | (this.files[1] ? 2 : 0);
  }
  semis(r){ return (+this.p.tune || 0) + 12 * Math.log2(r > 1e-6 ? r : 1e-6); }
  bendOf(r, note){ const b = this.nb + this.semis(r) - note, k = Math.max(-1, Math.min(1, b / this.range)); return Math.max(0, Math.min(16383, Math.round(8192 + k * 8191))); }
  bend(X, i, r, note){ const v = this.bendOf(r, note); if (v !== this.sent){ X.psyn_midi(this.h, i, 0xE0, v & 127, v >> 7); this.sent = v; } }
  /* GUARDED (10 Nov): a wasm trap (or any throw) in a block would leave process() for good (Chrome then stops calling the node: the
     synth silent for ever), and a NaN / Infinity in the engine's output would go into the mix. So: a throw → this block is silent,
     the instance is marked failed (it never calls the wasm again, outputs silence) and the page gets one {failed:'pump-synth: ' + message}
     (psNode toasts it once). A non-finite sample is found by the loop that already runs over every sample of every block (one add
     per sample, no extra pass): the block is zeroed, the engine is freed and made afresh from the pad's settings (open(), on the
     next block), and {nan:count} goes to the page; the 8th reset marks it failed. Valid output is untouched. */
  process(ins, outs, P){
    if (this.failed){ if (this.dead) return false; for (const c of outs[0]) c.fill(0); return true; }
    try { return outs[0][0].length <= 128 ? this.p1(ins, outs, P) : tcChunks(this, ins, outs, P, 128, this.p1); }   // (any block length: p1 is for at most 128 frames)
    catch (e){ return this.fail(outs, e && e.message != null ? e.message : e); }
  }
  fail(outs, why){ this.failed = true; for (const c of outs[0]) c.fill(0); try { this.port.postMessage({failed:'pump-synth: ' + why}); } catch (e2){} return true; }
  badBlock(X, outs, L, R){   // the output had a NaN or an Infinity
    L.fill(0); if (R !== L) R.fill(0);
    try { X.psyn_free(this.h); } catch (e){}
    this.h = -1; this.modOn = false; this.quiet = 0; for (const ln of this.lane){ ln.note = -1; ln.lg = false; }   // (made afresh by open(): a held gate starts its note again)
    this.nBad = (this.nBad || 0) + 1; try { this.port.postMessage({nan:this.nBad}); } catch (e2){}
    if (this.nBad >= 8) this.fail(outs, 'the output was not finite (8 resets)');
    return true;
  }
  p1(ins, outs, P){
    if (this.__ov && globalThis.__tcOv) P = globalThis.__tcOv(this, P, outs[0][0].length);   // THUNDER CORE drives this node (core-processor.js)
    const X = psynX(), o = outs[0], L = o[0], R = o[1] || o[0], n = L.length;
    if (this.dead){ if (X && this.h >= 0) X.psyn_free(this.h); this.h = -1; return false; }
    if (!X){ L.fill(0); if (R !== L) R.fill(0); return true; }
    const t0 = Date.now();
    /* BUILT-IN SEQUENCER: sq goes 1 when the song starts (the page sets it at the first beat) and 0 when it stops. Starting makes the instance afresh
       (its FREE clock begins at 0, as the song does), then plays the time it is late by (currentTime against sqAt: a node made after PLAY, a block that
       began after it) into nowhere, so the pattern is where the song is. Stopping puts the sequencer Off (the wasm's notes ring out). */
    if (this.seqFree){ const sq = (P.sq ? P.sq[0] : 0) >= 0.5;
      if (sq !== this.run){ this.run = sq;
        if (sq){ const at = P.sqAt ? P.sqAt[0] : -1; let late = at >= 0 ? Math.max(0, Math.round((currentTime - at) * sampleRate)) : 0;
          // only the time into the pattern's loop matters (length x step rate at the song's tempo; twice that when swing meets an odd length), so a node made
          // minutes into the song catches up at most one loop, and that over several blocks (CATCH_MAX a block, muted until it is there), never in one block
          const pv = this.p, len = Math.max(1, Math.min(16, Math.round(pv.seq_length == null ? 16 : +pv.seq_length))), ri = Math.max(0, Math.min(4, Math.round(pv.seq_rate == null ? 2 : +pv.seq_rate)));
          const bpm0 = P.bpm ? P.bpm[0] : 120, loop = Math.round(len * SEQ_BEATS[ri] * (+pv.swing && len % 2 ? 2 : 1) * 60 / Math.max(1, bpm0) * sampleRate);
          if (loop > 0) late %= loop; this.catchN = Math.min(sampleRate * 8, late);
          if (this.h >= 0){ X.psyn_free(this.h); this.h = -1; this.modOn = false; this.bpm = undefined; this.sent = 8192; for (const ln of this.lane){ ln.note = -1; ln.lg = false; } } }
        else this.dirty = true; } }
    if (this.h < 0){ this.open(X); if (this.h < 0){ L.fill(0); if (R !== L) R.fill(0); return true; } }
    // FREEZE's built-in spectra (pump 26 Nov, psyn_warm): made a slice at a time, about 2 x 0.17 ms once per audio block on this thread
    // (whichever FREEZE node runs first in the block), until all seven are ready; a note before then finishes its own source at once
    if (this.type === 11 && X.psyn_warm && !globalThis.__psynWarmDone && globalThis.__psynWarmAt !== currentFrame){ globalThis.__psynWarmAt = currentFrame; try { if (X.psyn_warm(2) === 0) globalThis.__psynWarmDone = true; } catch (e){ globalThis.__psynWarmDone = true; } }
    // the same for ZIP (FREEZE's spectra), PRISM's analysed sources and BREAK's breaks (pump 5 Dec, psyn_warm_type): the ones a node plays, one slice
    // (a hit, a frame, 2 engine blocks) of one source per audio block (the first of the type to run in it); not latched: a node on another source asks for it
    if (WARM_TYPE[this.type] && X.psyn_warm_type){ const g = globalThis, at = g.__psynWarmTy || (g.__psynWarmTy = {});
      if (at[this.type] !== currentFrame){ at[this.type] = currentFrame; try { X.psyn_warm_type(this.type, 2); } catch (e){ at[this.type] = Infinity; } } }
    const bpm = P.bpm ? P.bpm[0] : 120; if (bpm !== this.bpm && X.psyn_tempo){ X.psyn_tempo(this.h, bpm); this.bpm = bpm; }
    /* the pad's own sounds (build 791), only when one is newly loaded (never per block): FREEZE's through psyn_file, ZIP / PRISM A and B / BREAK through psyn_file_slot,
       the first 20 s (30 s for BREAK). The wasm analyses it here, on the audio thread: tens to hundreds of ms for ZIP and PRISM, so a file loaded while the pad plays can glitch it once. */
    if (this.fileDirty && X.psyn_file){ const fd = this.fileDirty; this.fileDirty = 0;
      for (let sl = 0; sl < 2; sl++) if (fd & (1 << sl)){ const F = this.files[sl], n = F ? Math.min(F.d.length, Math.round(F.sr * (this.type === 20 ? 30 : 20))) : 0, p = n ? X.psyn_buf(n) : 0, go = (m, r) => this.type === 11 ? X.psyn_file(this.h, m, r) : X.psyn_file_slot && X.psyn_file_slot(this.h, sl, m, r);
        if (p){ new Float32Array(X.memory.buffer, p, n).set(F.d.subarray(0, n)); go(n, F.sr); } else go(0, 0); } }
    const mo = this.tm ? this.modRead(P) : false;   // engine targets: any of the twelve off its default?
    if (mo || this.modOn){
      // the effective values go over the pad's own in the staged array (this.p stays the source); one commit when they change, one more with the plain values when the modulation ends
      const ch = this.dirty || this.modOn !== mo || (this.modDiff() && ++this.mq >= COMMIT_EVERY);
      if (ch){ const v = this.vv(X); this.values(v);
        for (let i = 0; i < 7; i++) if (this.ix[i] >= 0 && this.ef[i] === this.ef[i]) v[this.ix[i]] = this.ef[i];
        X.psyn_commit(this.h); this.dirty = false; this.mq = 0; this.last.set(this.ef); }
      this.modOn = mo;
    } else if (this.dirty){ const v = this.vv(X); this.values(v); X.psyn_commit(this.h); this.dirty = false; }
    for (let cap = CATCH_MAX; this.catchN > 0 && cap > 0;){ const m = Math.min(128, this.catchN, cap); X.psyn_process(this.h, m); this.catchN -= m; cap -= m; }   // (the late start, above: at most CATCH_MAX frames a block)
    let any = false, bfrom = 0;   // bfrom: where the bend lane's note started in this block (bend before it is the old note's)
    for (let j = 0; j < LANES; j++){
      const ln = this.lane[j], T = P[LN_T[j]], G = P[LN_G[j]];
      // nothing changes in this block on this lane (both constant and as before): skip the per-sample scan
      if (T.length === 1 && G.length === 1 && T[0] === ln.lt && (G[0] >= 0.5) === ln.lg) continue;
      for (let i = 0; i < n; i++){
        const tg = psAt(T, i), ga = psAt(G, i) >= 0.5;
        if (tg === ln.lt && ga === ln.lg) continue;
        const r = psAt(P[LN_R[j]], i);
        if ((tg !== ln.lt && ga) || (ga && !ln.lg)){
          const leg = tg !== ln.lt && ln.lg && psAt(P[LN_L[j]], i) >= 0.5, note = Math.max(0, Math.min(127, this.nb + Math.round(this.semis(r)))), vel = Math.max(1, Math.min(127, Math.round(psAt(P[LN_V[j]], i))));
          const old = ln.note;
          if (old >= 0 && !leg) X.psyn_midi(this.h, i, 0x80, old, 0);
          this.bl = j; bfrom = i; this.bend(X, i, r, note);
          X.psyn_midi(this.h, i, 0x90, note, vel);
          if (old >= 0 && leg && old !== note) X.psyn_midi(this.h, i, 0x80, old, 0);
          ln.note = note; any = true;
        } else if (!ga && ln.lg){ if (ln.note >= 0){ X.psyn_midi(this.h, i, 0x80, ln.note, 0); if (this.type === 20) X.psyn_midi(this.h, i, 0xB0, 123, 0); } ln.note = -1; }   // (BREAK: a slice plays on through the break until another takes over; all notes off fades it)
        ln.lt = tg; ln.lg = ga;
      }
    }
    // pitch between notes: the last-played lane's rate as bend, every 32 samples (COIL retunes its springs on each
    // bend, so it gets one a block and only for a change worth hearing)
    const bl = this.lane[this.bl], rr = P[LN_R[this.bl]];
    if (bl.note >= 0){
      if (this.type === 2){ const v = this.bendOf(psAt(rr, bfrom), bl.note); if (Math.abs(v - this.sent) > 6){ X.psyn_midi(this.h, bfrom, 0xE0, v & 127, v >> 7); this.sent = v; } }
      else if (rr.length > 1) for (let i = bfrom; i < n; i += 32) this.bend(X, i, rr[i], bl.note);
      else this.bend(X, bfrom, rr[0], bl.note);
    }
    // asleep: no note held and the output silent for a second (a phone's battery): skip the engine until a note comes
    let held = false; for (let j = 0; j < LANES; j++) if (this.lane[j].note >= 0){ held = true; break; }   // (a loop: .some(closure) made a function every block)
    if (!held && !any && this.quiet > sampleRate && !(this.seqFree && this.run && this.p.seqon >= 0.5)){ /* (a running built-in sequencer plays on its own) */ L.fill(0); if (R !== L) R.fill(0); return true; }
    X.psyn_process(this.h, n);
    // (the two output views are kept, remade when the memory grew or the block length changed: two new typed arrays every block otherwise)
    let oL = this.oL, oR = this.oR; { const b = X.memory.buffer, q0 = X.psyn_out(0), q1 = X.psyn_out(1);
      if (!oL || oL.buffer !== b || oL.byteOffset !== q0 || oL.length !== n || oR.byteOffset !== q1){ oL = this.oL = new Float32Array(b, q0, n); oR = this.oR = new Float32Array(b, q1, n); } }
    let pk = 0, sm = 0;
    // the pad's Level and Drive, as the render applies them (finish() in pump-synth-engine.js), and the trim
    const tr = this.trim * Math.pow(10, (+this.p.level || 0) / 20), dv = +this.p.drive || 0, dr = dv > 0.001 ? 1 + dv * dv * 10 : 0, dn = dr ? 1 / Math.tanh(dr) : 1;
    for (let i = 0; i < n; i++){
      let a = oL[i] * tr, b = oR[i] * tr; if (dr){ a = Math.tanh(a * dr) * dn; b = Math.tanh(b * dr) * dn; }
      L[i] = a; if (R !== L) R[i] = b; const m = (a < 0 ? -a : a) + (b < 0 ? -b : b); if (m > pk) pk = m; sm += m; }
    if (!(sm - sm === 0)) return this.badBlock(X, outs, L, R);   // (a NaN or Infinity anywhere makes the sum one)
    if (this.catchN > 0){ L.fill(0); if (R !== L) R.fill(0); }   // (still catching up with the song: silent until the pattern is where the song is)
    this.quiet = held || pk > 2e-5 ? 0 : this.quiet + n;
    this.ms += Date.now() - t0; this.fr += n;
    if (this.__ov && globalThis.__tcPost) globalThis.__tcPost(this, outs[0]);
    if (this.fr >= sampleRate / 2){ this.port.postMessage({load:this.ms / (this.fr / sampleRate * 1000)}); this.ms = 0; this.fr = 0; }
    return true;
  }
}
registerProcessor('thunder-psyn', PsynProc);
