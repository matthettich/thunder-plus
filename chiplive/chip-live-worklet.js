/* chiplive/chip-live-worklet.js: the chip engines played LIVE (build 852; owner, 16 Dec: "I definitely want the option to run a live version").
 *
 * ONE chip per node, as on the hardware: the node runs ONE wasm instance of the chip's module (nuked-opl3 / nuked-opn2 / nuked-opm / ymfm: the same
 * modules the layers use, compiled by the page and handed over as processorOptions.module), polyphonic over the chip's own channels (OPL3: 18 2-op or
 * 6 4-op; OPN2 6; OPM 8; ymfm per chip), the chip's LFO shared by all of them. ONE patch for every voice: the page turns the layer's fields into the
 * registers of ONE channel (the same functions the render uses: nkRegs, nkoRegs, nkmRegs, ymoRegs, ymlRegs, ymnRegs, ymmRegs) and this file copies that
 * channel's registers to the others (remap). Each note writes the pitch registers and the key-on; the chip runs at its native rate, then the module's
 * DAC stage and its shared sinc resampler bring it to the context's rate (nk_render), exactly as the layer render does.
 *
 * Notes arrive the way the pump synths' do (pump-synth-worklet.js): AudioParam lanes, so a render in an OfflineAudioContext plays them at the same
 * samples as live and Thunder Core can drive them. Lane j has r (rate against C-4), g (gate), t (a counter that steps on every note), l (legato) and
 * v (velocity: not used, the chip's registers have none). A lane is not a chip channel: the node gives each note a free channel, else the channel that
 * has been releasing the longest, else (all held) the OLDEST note's channel (voice stealing), and a lane's note-off releases the channel it still owns.
 *
 * AUDIO-THREAD PATHS (HANDOVER 17 Dec, build 852): ChipLive.advance / mix, ChipLive.noteOn / noteOff / pitch / apply (register writes), ChipLiveProc.process / p1.
 * No allocation in process(): every buffer is made in the constructor.
 */
(function (G) {
'use strict';
const LANES = 18, NK_PH = 256, NK_TAPS = 96, MAXV = 18;
const SLOT9 = [0, 1, 2, 8, 9, 10, 16, 17, 18];   // OPL operator slot offset of a channel (channel % 9)
const FOUR = [0, 1, 2, 9, 10, 11];               // OPL3 channels that start a 4-op pair
const NKM_NOTE = [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14];
const OPM_GLOBAL = { 0x0F: 1, 0x18: 1, 0x19: 1, 0x1B: 1 };
const OPL_GLOBAL = { 0x105: 1, 0x104: 1, 0xBD: 1, 0x01: 1 };
const clamp = (v, lo, hi) => v < lo ? lo : v > hi ? hi : v;

function oplFnum(f, rate, bits, sh) {   // OPL / OPLL: f = fn * rate / 2^(sh - block); the smallest block that fits (index.html: ymFnum)
  f = clamp(f, 1, 12000);
  const top = (1 << bits) - 1, b = clamp(Math.ceil(Math.log2(f * (1 << sh) / rate / top)), 0, 7);
  return (b << 12) | clamp(Math.round(f * (1 << (sh - b)) / rate), 1, top);
}
function opnFnum(f, rate) {   // OPN family: f = fn * rate / 2^(21 - block), F-number 1..2047 (index.html: ymnPitch)
  f = clamp(f, 1, 12000);
  const x = f * 2097152 / rate, b = clamp(Math.ceil(Math.log2(x / 2047)), 0, 7);
  return (b << 12) | clamp(Math.round(x / (1 << b)), 1, 2047);
}
function opmKc(f) {   // OPM: KC = octave << 4 | note code, KF = 1/64 semitone (index.html: nkmPitch); returned as kc << 8 | kf
  const t = clamp(Math.round((12 * Math.log2(Math.max(1, f) / 440) + 56) * 64), 0, 95 * 64 + 63), idx = t >> 6;
  return ((((idx / 12) | 0) << 4 | NKM_NOTE[idx % 12]) << 8) | (t & 63);
}

class ChipLive {
  /* mod: the chip's compiled WebAssembly.Module; sr: the output rate; kernel: Float32Array((256 + 1) * 96) designed for (sr, the chip's rate) by the page (nkKernel) */
  constructor(mod, sr, kernel) {
    this.sr = sr; this.x = new WebAssembly.Instance(mod, {}).exports; this.kernel = kernel;
    this.cfg = null; this.sig = ''; this.ver = 0; this.gain = 1; this.t = 0; this.seq = 0;
    this.chan = new Int32Array(MAXV); this.state = new Int8Array(MAXV); this.t0 = new Float64Array(MAXV); this.tr = new Float64Array(MAXV);
    this.vlane = new Int32Array(MAXV).fill(-1); this.vf = new Float64Array(MAXV); this.vpk = new Int32Array(MAXV).fill(-1); this.vver = new Int32Array(MAXV).fill(-1);
    this.pendAt = new Float64Array(MAXV).fill(-1);
    this.laneV = new Int32Array(LANES).fill(-1);
    this.nv = 0; this.gReg = new Int32Array(64).fill(-1); this.gVal = new Int32Array(64).fill(-1); this.view = null; this.mem = null; this.old = null;
    this.dcx = 0; this.dcy = 0; this.first = true; this.dcR = 1 - 2 * Math.PI * 40 / sr; this.steals = 0;
  }
  // ---- register writes (the page's register list for ONE channel, copied to channel c) ----
  w(reg, v) { this.x.nk_write(reg, v); }
  remap(reg, c) {   // the template register `reg` for chip channel c; -1: a global register (written once, by globals())
    const g = this.cfg, fam = g.fam;
    if (fam === 'opl') {
      if (OPL_GLOBAL[reg]) return -1;
      const cc = c % 9, port = c >= 9 ? 0x100 : 0, lo = reg & 0xFF;
      return lo >= 0xC0 && lo <= 0xC8 ? reg + cc + port : reg + SLOT9[cc] + port;
    }
    if (fam === 'opll') return reg < 8 ? -1 : reg + c;
    if (fam === 'opn') { if (reg === 0x22) return -1; return reg - g.tch + (c % 3) + (c >= 3 ? 0x100 : 0); }
    if (OPM_GLOBAL[reg]) return -1;   // opm
    return reg - g.tch + c;
  }
  globals() {   // the registers every channel shares (LFO, tremolo / vibrato depth, OPL3 mode, 4-op pairs, the OPLL's custom instrument): written when they change
    const g = this.cfg; let k = 0;
    for (const [reg, v] of g.regs) {
      if (this.remap(reg, 0) !== -1) continue;
      const nv = g.fam === 'opl' && reg === 0x104 ? (g.four ? 0x3F : 0) : v;
      if (k < 64 && (this.gReg[k] !== reg || this.gVal[k] !== nv)) { this.w(reg, nv); this.gReg[k] = reg; this.gVal[k] = nv; }
      k++;
    }
  }
  patchVoice(v, diff) {   // the whole template on voice v's channel, or (diff) only the registers that changed since the template was last applied
    const c = this.chan[v], g = this.cfg;
    for (const [reg, val] of g.regs) {
      const r = this.remap(reg, c); if (r < 0) continue;
      if (diff && this.old && this.old.get(reg) === val) continue;
      this.w(r, g.opz && reg === 0x20 + g.tch && this.state[v] === 1 && this.pendAt[v] < 0 ? val | 0x40 : val);   // (review, 21 Dec) OPZ: 0x20 + channel also carries the key bit: a Feedback / Algorithm edit keyed a held note off
    }
    this.vver[v] = this.ver;
  }
  /* The Nuked OPN2 / OPM clock the chip during a write (2 chip frames a write) and keep those frames. They are REAL audio of the voices already sounding:
     (review, 21 Dec) dropping them after every note, pitch step and edit made slides, vibrato and arpeggios play 20 to 38 cents sharp, click and decay
     fast. Only the frames of a chip reset (silence) are dropped now; a new note's writes cost under a millisecond of delay, and nothing is lost. */
  flush(hard) { if (hard && this.cfg.flush && this.x.nk_flush) this.x.nk_flush(); }
  /* cfg (from the page, index.html clCfg): {sig, mod, fam, initArg, dac, rate, regs: [[reg, value]...] (one channel's patch), tch (the channel those registers are for),
     gain, four, vmap (the chip channels the voices use), opz, alg, flush, ymfm, f0 (Hz at C-4)} */
  configure(cfg) {
    const prev = this.cfg, hard = !prev || prev.sig !== cfg.sig;
    this.old = prev && !hard ? new Map(prev.regs) : null;
    this.cfg = cfg; this.gain = cfg.gain - cfg.gain === 0 ? cfg.gain : 0; this.nv = cfg.vmap.length;
    this.rt = Math.max(2, Math.ceil(1.5 * this.sr / cfg.rate));   // (review) a key-off and its key-on must be a whole chip frame apart: 2 output frames were half a chip frame at 192 kHz (lost retriggers)
    const x = this.x;
    if (hard) {
      x.nk_init(cfg.initArg); x.nk_dac(cfg.dac);
      new Float32Array(x.memory.buffer, x.nk_kernel(), (NK_PH + 1) * NK_TAPS).set(this.kernel);
      x.nk_step(cfg.rate / this.sr);
      this.gReg.fill(-1); this.gVal.fill(-1); this.mem = null; this.first = true; this.steals = 0;
      for (let v = 0; v < MAXV; v++) { this.chan[v] = v < this.nv ? cfg.vmap[v] : 0; this.state[v] = 0; this.vlane[v] = -1; this.vpk[v] = -1; this.vver[v] = -1; this.pendAt[v] = -1; }
      this.laneV.fill(-1);
      this.ver++; this.globals();
      for (let v = 0; v < this.nv; v++) this.patchVoice(v, false);
      this.flush(true);
    } else {
      x.nk_dac(cfg.dac); this.ver++; this.globals();
      for (let v = 0; v < this.nv; v++) if (this.state[v] !== 0) this.patchVoice(v, true);   // the sounding voices hear the edit now, the others when they are used
      this.flush();
    }
  }
  hush() { const c = this.cfg; if (!c) return; this.cfg = null; this.configure(c); this.dcx = 0; this.dcy = 0; }   // the chip reset to silence with the same patch (STOP on a patch that never dies away)
  // ---- voices ----
  alloc() {
    let best = -1, bt = Infinity;
    for (let v = 0; v < this.nv; v++) if (this.state[v] === 0) return v;
    for (let v = 0; v < this.nv; v++) if (this.state[v] === 2 && this.tr[v] < bt) { bt = this.tr[v]; best = v; }
    if (best >= 0) return best;
    for (let v = 0; v < this.nv; v++) if (this.t0[v] < bt) { bt = this.t0[v]; best = v; }   // all held: the oldest note
    this.steals++;
    return best;
  }
  wPitch(v, f, kb) {   // pitch registers (and, on OPL / OPLL, the key bit that shares them)
    const g = this.cfg, c = this.chan[v];
    switch (g.fam) {
      case 'opl': { const p = oplFnum(f, g.rate, 10, 20), b = p >> 12, fn = p & 4095, cc = c % 9, port = c >= 9 ? 0x100 : 0, hi = (kb << 5) | (b << 2) | (fn >> 8);
        this.w(0xA0 + cc + port, fn & 255); this.w(0xB0 + cc + port, hi); if (g.four && g.ymfm) this.w(0xB3 + cc + port, hi); this.vpk[v] = p; break; }
      case 'opll': { const p = oplFnum(f, g.rate, 9, 19), b = p >> 12, fn = p & 4095;
        this.w(0x10 + c, fn & 255); this.w(0x20 + c, (kb << 4) | (b << 1) | (fn >> 8)); this.vpk[v] = p; break; }
      case 'opn': { const p = opnFnum(f, g.rate), b = p >> 12, fn = p & 4095, cc = c % 3, port = c >= 3 ? 0x100 : 0;
        this.w(0xA4 + cc + port, (b << 3) | (fn >> 8)); this.w(0xA0 + cc + port, fn & 255); this.vpk[v] = p; break; }
      default: { const p = opmKc(f); this.w(0x28 + c, p >> 8); this.w(0x30 + c, ((p & 255) << 2) | (g.opz ? 1 : 0)); this.vpk[v] = p; }
    }
  }
  wKey(v, on) {   // the key-on / key-off write of the families that have a register of their own for it
    const g = this.cfg, c = this.chan[v];
    if (g.fam === 'opn') this.w(0x28, (on ? 0xF0 : 0) | (c % 3) | (c >= 3 ? 4 : 0));
    else if (g.fam === 'opm') {
      if (g.opz) { this.w(0x08, c); this.w(0x20 + c, on ? g.alg | 0x40 : g.alg); }   // (review, 21 Dec) the chip takes 0x20 + channel as a key change only for the channel last named in 0x08: without it only the LAST note keyed could be released (chords rang on, also after STOP)
      else this.w(0x08, (on ? 0x78 : 0) | c);
    }
  }
  keyOff(v) { if (this.cfg.fam === 'opl' || this.cfg.fam === 'opll') this.wPitch(v, this.vf[v], 0); else this.wKey(v, 0); }
  keyOn(v) { this.wPitch(v, this.vf[v], 1); if (this.cfg.fam !== 'opl' && this.cfg.fam !== 'opll') this.wKey(v, 1); }
  noteOn(lane, f) {
    if (!this.cfg) return;
    let v = this.laneV[lane];
    if (v < 0 || this.vlane[v] !== lane) {
      v = this.alloc();
      const ol = this.vlane[v]; if (ol >= 0 && this.laneV[ol] === v) this.laneV[ol] = -1;   // stolen from a held lane
    }
    const sounding = this.state[v] !== 0;
    if (this.vver[v] !== this.ver) this.patchVoice(v, false);
    if (sounding) this.keyOff(v);
    this.vlane[v] = lane; this.laneV[lane] = v; this.state[v] = 1; this.t0[v] = ++this.seq; this.vf[v] = f;
    if (sounding) this.pendAt[v] = this.t + this.rt;   // a key-off and a key-on with no chip time between them are one write: the key-on follows 2 frames later
    else { this.pendAt[v] = -1; this.keyOn(v); }
    this.flush();
  }
  noteOff(lane) {
    const v = this.laneV[lane]; if (v < 0) return;
    this.laneV[lane] = -1; if (this.vlane[v] !== lane) return;
    this.vlane[v] = -1;
    if (this.pendAt[v] >= 0) { this.pendAt[v] = -1; this.state[v] = 2; this.tr[v] = this.t; return; }   // its key-on never happened: the earlier note is already releasing
    this.keyOff(v); this.state[v] = 2; this.tr[v] = this.t; this.flush();
  }
  pitch(lane, f) {   // the lane's note moved (a slide, a bend, vibrato): the registers change only when the chip's own steps do
    const v = this.laneV[lane]; if (v < 0 || this.state[v] !== 1 || this.pendAt[v] >= 0) return;
    const g = this.cfg; let p;
    switch (g.fam) { case 'opl': p = oplFnum(f, g.rate, 10, 20); break; case 'opll': p = oplFnum(f, g.rate, 9, 19); break; case 'opn': p = opnFnum(f, g.rate); break; default: p = opmKc(f); }
    this.vf[v] = f; if (p === this.vpk[v]) return;
    this.wPitch(v, f, 1); this.flush();
  }
  held() { let n = 0; for (let v = 0; v < this.nv; v++) if (this.state[v] === 1) n++; return n; }
  // ---- sound ----
  /* frames [a, b) of `out` (mono): the chip, its DAC and the resampler (nk_render), the two channels' mean, AC coupling; pending key-ons fire at their frame */
  advance(out, a, b) {
    while (a < b) {
      let e = b;
      for (let v = 0; v < this.nv; v++) { const p = this.pendAt[v]; if (p < 0) continue;
        if (p <= this.t) { this.pendAt[v] = -1; if (this.state[v] === 1) { this.keyOn(v); this.flush(); } } else if (this.t + (e - a) > p) e = a + Math.ceil(p - this.t); }
      if (e <= a) e = Math.min(b, a + 1);
      this.mix(out, a, e); this.t += e - a; a = e;
    }
  }
  mix(out, a, b) {
    const x = this.x; let o = a;
    while (o < b) {
      const m = Math.min(b - o, 1024);
      x.nk_render(m);
      if (x.memory.buffer !== this.mem) { this.mem = x.memory.buffer; this.view = null; }
      const q = x.nk_out(); if (!this.view || this.view.byteOffset !== q) this.view = new Float32Array(this.mem, q, 2048 * 2);
      const V = this.view, g = this.gain, R = this.dcR; let dx = this.dcx, dy = this.dcy;
      if (this.first) { dx = (V[0] + V[1]) * g; this.first = false; }
      for (let i = 0; i < m; i++) { const s = (V[2 * i] + V[2 * i + 1]) * g, y = s - dx + R * dy; dx = s; dy = y; out[o + i] = y; }
      this.dcx = dx; this.dcy = dy; o += m;
    }
  }
}

// the page's per-block helpers, as the pump synth's
const psAt = (A, i) => A.length > 1 ? A[i] : A[0];
const LN_R = [], LN_G = [], LN_T = [], LN_L = [];
for (let j = 0; j < LANES; j++) { LN_R.push('r' + j); LN_G.push('g' + j); LN_T.push('t' + j); LN_L.push('l' + j); }

if (typeof AudioWorkletProcessor !== 'undefined') {
  class ChipLiveProc extends AudioWorkletProcessor {
    static get parameterDescriptors() {
      const d = [];
      for (let j = 0; j < LANES; j++) d.push(
        { name: 'r' + j, defaultValue: 1, minValue: 0, maxValue: 256, automationRate: 'a-rate' },
        { name: 'g' + j, defaultValue: 0, minValue: 0, maxValue: 1, automationRate: 'a-rate' },
        { name: 't' + j, defaultValue: 0, automationRate: 'a-rate' },
        { name: 'l' + j, defaultValue: 0, minValue: 0, maxValue: 1, automationRate: 'a-rate' },
        { name: 'v' + j, defaultValue: 100, minValue: 1, maxValue: 127, automationRate: 'a-rate' });
      d.push({ name: 'bpm', defaultValue: 120, minValue: 10, maxValue: 999, automationRate: 'k-rate' });
      for (const n of ['cCut', 'cRes', 'cDec', 'cAtk', 'cRel']) d.push({ name: n, defaultValue: -1, minValue: -1, maxValue: 255, automationRate: 'k-rate' });   // (accepted, not used: a chip has its own envelopes)
      for (const n of ['oCut', 'oRes', 'oEnv', 'oAtk', 'oDec', 'oSus', 'oRel']) d.push({ name: n, defaultValue: 0, minValue: -255, maxValue: 255, automationRate: 'k-rate' });
      return d;
    }
    constructor(o) {
      super();
      const op = o.processorOptions || {};
      if (op.cid) { this.__cid = op.cid; (globalThis.__tcNodes || (globalThis.__tcNodes = new Map())).set(op.cid, this); }
      this.dead = false; this.failed = false; this.chip = null; this.next = op.cfg || null; this.nl = op.nl || LANES;
      this.lt = new Float64Array(LANES); this.lg = new Uint8Array(LANES);
      this.evS = new Int32Array(1024); this.evK = new Int32Array(1024); this.ne = 0;
      this.mono = new Float32Array(4096); this.quiet = 1e9; this.ms = 0; this.fr = 0; this.nBad = 0;
      this.rel = 0; this.wq = false; this.fq = -1;   // HUSH: frames since the last held note, STOP asked for quiet, the fade's gain (-1: none)
      try { if (op.module && op.kernel) this.chip = new ChipLive(op.module, sampleRate, op.kernel); } catch (e) { this.fail(e); }
      this.port.onmessage = e => { const d = e.data || {};
        if (d.cfg) { this.next = d.cfg; if (this.failed && this.chip) { this.failed = false; this.nBad = 0; this.chip.cfg = null; } }   // (review) a good patch after a bad one starts the node afresh
        if (d.quiet) this.wq = true;   // STOP: see HUSH in p1
        if (d.dispose) { if (this.__cid && globalThis.__tcNodes && globalThis.__tcNodes.get(this.__cid) === this) globalThis.__tcNodes.delete(this.__cid); this.dead = true; } };
    }
    fail(e) { this.failed = true; try { this.port.postMessage({ failed: 'chip live: ' + (e && e.message != null ? e.message : e) }); } catch (e2) {} }
    process(ins, outs, P) {
      const o = outs[0], L = o[0], R = o[1] || o[0];
      if (this.dead) return false;
      if (this.failed || !this.chip) { L.fill(0); if (R !== L) R.fill(0); return true; }
      try { return this.p1(o, L, R, P); } catch (e) { this.fail(e); L.fill(0); if (R !== L) R.fill(0); return true; }
    }
    p1(o, L, R, P) {
      if (this.__ov && globalThis.__tcOv) P = globalThis.__tcOv(this, P, L.length);   // THUNDER CORE drives this node
      const n = L.length, chip = this.chip, t0 = Date.now();
      if (n > 4096) { L.fill(0); if (R !== L) R.fill(0); return true; }
      let ne = 0; const evS = this.evS, evK = this.evK;
      if (this.next) { const c = this.next, hard = !chip.cfg || chip.cfg.sig !== c.sig; this.next = null; chip.configure(c); this.f0 = c.f0;
        if (hard) for (let j = 0; j < this.nl; j++) if (this.lg[j] && psAt(P[LN_G[j]], 0) >= 0.5) {   /* (only a lane whose gate is still up at this block's first frame: one released right now would be struck with no note-off to follow) */ evS[ne] = 0; evK[ne++] = j * 2 + 1; } }   // (review, 21 Dec) an edit that resets the chip (2-op to 4-op, the Chip row) left held notes silent: they strike again
      if (!chip.cfg) { L.fill(0); if (R !== L) R.fill(0); return true; }
      const f0 = chip.cfg.f0, mono = this.mono, nl = this.nl;
      // the lanes' note-ons and note-offs in this block (a lane that did not change costs a compare)
      for (let j = 0; j < nl; j++) {
        const T = P[LN_T[j]], G = P[LN_G[j]];
        if (T.length === 1 && G.length === 1 && T[0] === this.lt[j] && (G[0] >= 0.5 ? 1 : 0) === this.lg[j]) continue;
        const Lg = P[LN_L[j]];
        for (let i = 0; i < n; i++) {
          const tg = psAt(T, i), ga = psAt(G, i) >= 0.5 ? 1 : 0;
          if (tg === this.lt[j] && ga === this.lg[j]) continue;
          if (ga && (tg !== this.lt[j] || !this.lg[j])) {
            const leg = tg !== this.lt[j] && this.lg[j] && psAt(Lg, i) >= 0.5 && chip.laneV[j] >= 0;   // (a lane whose channel was stolen has nothing to slide: the note strikes)   // a slide into the next note: the pitch follows (the rate), no new key-on
            if (!leg && ne < 1023) { evS[ne] = i; evK[ne++] = j * 2 + 1; }
          } else if (!ga && this.lg[j] && ne < 1023) { evS[ne] = i; evK[ne++] = j * 2; }
          this.lt[j] = tg; this.lg[j] = ga;
        }
      }
      // sorted by frame (insertion sort: a few events)
      for (let a = 1; a < ne; a++) { const s = evS[a], k = evK[a]; let b = a - 1; while (b >= 0 && (evS[b] > s || (evS[b] === s && (evK[b] & 1) > (k & 1)))) {   /* at one frame the note-offs go first: a note-on used to steal the oldest held note although a channel was freed on that very frame */ evS[b + 1] = evS[b]; evK[b + 1] = evK[b]; b--; } evS[b + 1] = s; evK[b + 1] = k; }
      let held = 0; for (let j = 0; j < nl; j++) held |= this.lg[j];
      /* HUSH (review, 21 Dec): the live path has no Amp envelope, so a patch with Release 0 rang on for good after its note-off and after STOP (which only
         drops the gates), and the node never slept. With no note held and the chip still sounding, STOP ({quiet} from the page) or 20 s fades the output
         out over 30 ms and resets the chip to silence (same patch). A new note during the fade resets it at once and plays. */
      { let on = 0; for (let a = 0; a < ne; a++) on |= evK[a] & 1;
        if (on) { if (this.fq >= 0) chip.hush(); this.wq = false; this.fq = -1; }   // (a note-off does not cancel the STOP's ask: it usually arrives with it)
        if (held || ne) this.rel = 0;
        else { this.rel += n; if (this.fq < 0 && this.quiet === 0 && (this.wq || this.rel > sampleRate * 20)) this.fq = 1; else if (this.fq < 0 && this.quiet > 0) this.wq = false; } }
      if (!ne && !held && this.quiet > sampleRate) { mono.fill(0, 0, n); chip.t += n; }   // asleep: nothing held and silent for a second: the chip is not run until a note comes
      else {
      let cur = 0;
      for (let a = 0; a < ne; a++) {
        const s = evS[a]; if (s > cur) { chip.advance(mono, cur, s); cur = s; }
        const j = evK[a] >> 1;
        if (evK[a] & 1) chip.noteOn(j, f0 * psAt(P[LN_R[j]], s)); else chip.noteOff(j);
      }
      if (cur < n) chip.advance(mono, cur, n);
      }
      // the held notes' pitch at the end of the block (slides, bends, vibrato, arpeggios)
      for (let j = 0; j < nl; j++) if (this.lg[j]) { const Rr = P[LN_R[j]]; chip.pitch(j, f0 * (Rr.length > 1 ? Rr[n - 1] : Rr[0])); }
      // out: the pad's level (the layer's and the pad's), a soft limit
      const tr = chip.cfg.out - chip.cfg.out === 0 ? chip.cfg.out : 0, fd = this.fq >= 0 ? 1 / (0.03 * sampleRate) : 0; let pk = 0, sm = 0, fg = this.fq;
      for (let i = 0; i < n; i++) { let y = mono[i] * tr; const a = y < 0 ? -y : y; if (a > 0.75) { const e = Math.exp(-2 * (a - 0.75) / 0.25), z = 0.75 + 0.25 * (1 - e) / (1 + e); y = y < 0 ? -z : z; } if (fd) { y *= fg; fg = fg > fd ? fg - fd : 0; } L[i] = y; if (R !== L) R[i] = y; const m = y < 0 ? -y : y; if (m > pk) pk = m; sm += y; }
      this.quiet = held || ne || pk > Math.max(2e-5, 3 * chip.gain * tr / 32768) ? 0 : this.quiet + n;   // (review) one LSB of the chip's own idle toggling kept the Nuked OPL3 awake all session
      if (fd) { this.fq = fg; if (fg <= 0) { chip.hush(); this.fq = -1; this.wq = false; this.rel = 0; this.quiet = 1e9; } }
      if (!(sm - sm === 0)) { L.fill(0); if (R !== L) R.fill(0); chip.dcx = 0; chip.dcy = 0; chip.first = true; this.nBad++;   /* (review, 21 Dec) the AC coupling kept the NaN: one bad block left the node silent until its 8th "reset" failed it */ try { this.port.postMessage({ nan: this.nBad }); } catch (e2) {} if (this.nBad >= 8) this.fail('the output was not finite (8 resets)'); return true; }
      if (this.__ov && globalThis.__tcPost) globalThis.__tcPost(this, o);
      this.ms += Date.now() - t0; this.fr += n;
      if (this.fr >= sampleRate / 2) { this.port.postMessage({ load: this.ms / (this.fr / sampleRate * 1000) }); this.ms = 0; this.fr = 0; }
      return true;
    }
  }
  registerProcessor('thunder-chiplive', ChipLiveProc);
}
G.ChipLive = ChipLive; G.CHIPLIVE = { LANES, oplFnum, opnFnum, opmKc };
if (typeof module !== 'undefined' && module.exports) module.exports = { ChipLive, LANES, oplFnum, opnFnum, opmKc };
})(typeof globalThis !== 'undefined' ? globalThis : this);
