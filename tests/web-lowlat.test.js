// LOW LATENCY on the web engine (build 777): Settings -> Sound -> Timing -> Low latency (live) also on the page's own engine, OFF by default (aset.lowLatWeb, apart from the native aset.lowLat).
// On: pump MASTER on the master chain gets pump.wasm's low-latency mode (pump_hold 3, 4) and the safety limiter looks ahead 1 ms instead of 3, both latched at PLAY (llwLatch), never mid-song; exports keep the full look-ahead.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const H = require('./helpers');
const src = H.read('index.html');

test('the shipped pump.wasm has MASTER\'s low-latency command: pump_hold(h, 3, 4, on, resonanceKept)', () => {
  const z = () => 0, mod = new WebAssembly.Module(fs.readFileSync(path.resolve(__dirname, '..', 'pump', 'pump.wasm')));
  const x = new WebAssembly.Instance(mod, {wasi_snapshot_preview1: {fd_close: z, fd_seek: z, fd_write: z, proc_exit: z}}).exports; if (x._initialize) x._initialize();
  assert.equal(typeof x.pump_hold, 'function');
  const M = {}; require('vm').runInNewContext(fs.readFileSync(path.resolve(__dirname, '..', 'pump', 'pump-meta.js'), 'utf8'), M);
  const pt = M.PUMP_META.types.indexOf('master'); assert.ok(pt >= 0);
  const lat = (on, res) => { const h = x.pump_new(pt, 48000); if (on != null) x.pump_hold(h, 3, 4, on, res, 0); const l = x.pump_latency(h); x.pump_free(h); return l; };
  const full = lat(); assert.ok(full > 4000, 'full latency ' + full);
  assert.equal(lat(0, 0), full, 'on = 0 is the full chain');
  assert.ok(lat(1, 0) < 400, 'low latency, RESONANCE out: ' + lat(1, 0));
  assert.ok(lat(1, 1) > lat(1, 0) && lat(1, 1) < full + 1, 'RESONANCE kept in the path is longer');
  assert.ok(M.PUMP_META.fx.master.params.some(p => p.s === 'resonance_on'), 'the page reads resonance_on');
});
test('the row shows on the web engine, Off by default; the native default stays On and is a separate key', () => {
  assert.ok(src.includes('const lowLatWebOn = () => aset.lowLatWeb === true;'), 'web: OFF unless switched on');
  assert.ok(src.includes('const lowLatOn = () => aset.lowLat !== false;'), 'native: ON unless switched off, unchanged');
  assert.ok(src.includes("r.hidden = !(ncLowLatOk() || !NCON())"));
  assert.ok(src.includes("() => (ncLowLatOk() ? lowLatOn() : lowLatWebOn()) ? 1 : 0"));
  assert.ok(src.includes("else { aset.lowLatWeb = !!v; asetSave(); }"), 'the web switch writes its own key');
  assert.ok(src.includes("if (ncLowLatOk()){ aset.lowLat = !!v;"), 'the native switch writes the native key');
});
test('latched at PLAY from stopped only; the Settings switch never touches the engine', () => {
  assert.ok(src.includes("const wasOn = tp.on;   // REC: no count-in when PLAY jumps somewhere else mid-song\n  if (!wasOn) try { llwLatch(); }"), 'tStart latches from stopped');
  assert.equal((src.match(/llwLatch\(\)/g) || []).length, 2, 'the definition and the one call');
  const sw = src.slice(src.indexOf('const updLowLat = makeSeg'), src.indexOf('function lowLatRow'));
  assert.ok(!/llwLatch|safeLook|LLW/.test(sw), 'the row only stores the choice');
});
test('only pump MASTER on the live master chain: mode 1 or 2 by RESONANCE at PLAY; the chain says ll, the worklet applies pump_hold', () => {
  assert.ok(src.includes("TFX[f.type].pump !== 'master') return 0;"));
  assert.ok(src.includes('m = f.pump && +f.pump.resonance_on >= 0.5 ? 2 : 1;'));
  assert.ok(src.includes('function tfxChain(A, sr, bpm, live){'));
  assert.ok(src.includes('...(live && llwMode(f) ? {ll:llwMode(f)} : {}),'));
  assert.ok(src.includes("tfxChain(S.mfx, ctx.sampleRate, S.bpm, true)"), 'the live master chain');
  assert.ok(src.includes("tfxChain(S.mfx, sr, S.bpm))"), 'the render\'s master chain has no ll');
  assert.ok(src.includes('P.pump_hold(s.pu, 3, 4, s.ll ? 1 : 0, s.ll === 2 ? 1 : 0, 0)'));
  assert.ok(src.includes('if (s.ll && s.pu >= 0) this.pumpLL(P, s);'), 'right after pump_new');
  assert.ok(src.includes('if ((c.ll | 0) !== (s.ll | 0)){ s.ll = c.ll | 0; if (s.pu >= 0) this.pumpLL(P, s); }'), 'a changed mode is taken when the chain arrives (at PLAY)');
});
test('the reported latency follows: pumpLatencyOf asks the wasm with the same command (live only), moFxLat counts it, renders do not', () => {
  assert.ok(src.includes("if (ll) pumpMain.pump_hold(h, 3, 4, 1, ll === 2 ? 1 : 0, 0); lat = pumpMain.pump_latency(h);"));
  assert.ok(src.includes("pumpChainLatency(S.mfx, sr, true) + safeLatency(sr)) / sr"), 'live: moFxLat');
  assert.ok(src.includes("(masterFx ? pumpChainLatency(S.mfx, sr) : 0)"), 'a render: the full chain');
  assert.ok(src.includes('pumpLatencyOf(f, ctx ? ctx.sampleRate : 48000, t >= NT)'), 'the FX screen: the master chain is live');
});
test('safety limiter: 1 ms live when latched, 3 ms in every render / export', () => {
  assert.ok(src.includes('const SAFE_LIM = {lim:{on:true, drive:0, ceil:-1, rel:120, look:3, tp:true}};'), 'full look-ahead stays 3');
  assert.ok(src.includes('const SAFE_LOW_LOOK = 1;'));
  assert.ok(src.includes("const safeLatency = (sr, full) => Math.max(1, Math.round(sr * (full ? SAFE_LIM.lim.look : safeLook) / 1000));"));
  assert.ok(src.includes('wk = safeWk(oc, true);') && src.includes('lat += safeLatency(sr, true);') && src.includes('safeLatency(sr, true) : 0), sr)'), 'the render keeps 3 ms');
  assert.ok(src.includes("const look = on ? SAFE_LOW_LOOK : SAFE_LIM.lim.look;"));
  // the worklet already takes `look` in a set message (and sizes its delay by it)
  const mw = H.read('master-worklet.js'); assert.ok(mw.includes('if (this.p.look !== old) this.alloc();') && mw.includes('if (d.set) this.apply(d.set);'));
});
test('build 777 or later: BUILD, cache, CHANGES', () => {
  assert.ok(+(src.match(/const BUILD = (\d+);/) || [])[1] >= 777); assert.ok(+(H.read('sw.js').match(/thunderplus-v(\d+)/) || [])[1] >= 777);
  assert.ok(src.includes("[777, '6 Dec', ['Web: Settings"));
});
