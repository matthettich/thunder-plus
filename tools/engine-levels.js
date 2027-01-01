'use strict';
// How loud each synth engine is, for calibration: `node tools/engine-levels.js` (ALL=1 for every preset). Measurement only.
// One note at the pad's own pitch (what the tracker's C-4 plays), held 1 s, full volume, pan centre, pad Level 0 dB.
// "Heard" = after the pan law both engines of the app use: a two-channel source passes at unity, a mono one is 3 dB down
// per side. Live Bass and Voice reach the panner on two channels; live Acid and Machine are panned as mono, like their renders.
// peak: dBFS of the louder side. rms: mean of both sides over the first second. mom: loudest 400 ms, K-weighted (LUFS).
const fs = require('fs'), path = require('path'), vm = require('vm');
const G = require('./engine-golden');
const H = require('../tests/helpers');
const SR = 48000, E = G.engine();

function kw(x) {   // BS.1770 K-weighting at 48 kHz
  const bq = (s, b0, b1, b2, a1, a2) => { const o = new Float64Array(s.length); let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (let i = 0; i < s.length; i++) { const v = s[i], y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = v; y2 = y1; y1 = y; o[i] = y; } return o; };
  return bq(bq(x, 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585), 1, -2, 1, -1.99004745483398, 0.99007225036621);
}
const db = x => x > 0 ? 20 * Math.log10(x) : -Infinity;
function measure(L, R) {
  const n = SR, a = new Float32Array(n), b = new Float32Array(n); a.set(L.subarray(0, n)); b.set(R.subarray(0, n));
  let pk = 0; for (const c of [L, R]) for (const v of c) { const m = Math.abs(v); if (m > pk) pk = m; }
  let ss = 0; for (let i = 0; i < n; i++) ss += a[i] * a[i] + b[i] * b[i];
  const ka = kw(a), kb = kw(b), W = 0.4 * SR; let mom = 0;
  for (let s = 0; s + W <= n; s += SR / 10) { let e = 0; for (let i = s; i < s + W; i++) e += ka[i] * ka[i] + kb[i] * kb[i]; mom = Math.max(mom, e / W); }
  return { peak: db(pk), rms: db(Math.sqrt(ss / (2 * n))), mom: -0.691 + 10 * Math.log10(mom || 1e-30) };
}
const heard = d => d.r ? measure(d, d.r) : (() => { const m = Float32Array.from(d, v => v * Math.SQRT1_2); return measure(m, m); })();
// the live engines: the core's own two channels, as the worklet writes them
const coreOf = k => E.liveCores[k];
function live(k, v) {
  const p = Object.assign({}, k === 'bass' ? E.normBass(v.bass) : k === 'vox' ? E.normVox(v.vox) : E.normX(k, v[k]), { tune: v.tune || 0, drive: v.drive || 0, level: v.level || 0 });
  const c = new (coreOf(k))(SR); c.set(p);
  const N = SR * 2, L = new Float32Array(N), R = new Float32Array(N);
  if (k === 'bass') c.bpm = 120;
  if (k === 'vox') c.on(false, 0, false); else c.on(false);
  c.render(L, R, 0, SR, 1); c.off(); c.render(L, R, SR, N, 1);
  return k === 'acid' || k === 'mach' ? heard(L) : measure(L, R);
}
const LIVE = { bass: 1, vox: 1, acid: 1, mach: 1 };

function psyn() {
  const c = vm.createContext({ console, Math, Float32Array, Float64Array, Int16Array, Int32Array, Uint8Array, Uint32Array, Array, Object, Number, JSON, Map, Set, WebAssembly, performance });
  c.globalThis = c;
  for (const f of ['pump/synth/pump-synth-meta.js', 'pump/synth/pump-synth-engine.js']) vm.runInContext(H.read(f), c, { filename: f });
  vm.runInContext('globalThis.__P = PsynCore;', c);
  c.__P.attachModule(new WebAssembly.Module(fs.readFileSync(path.join(H.ROOT, 'pump/synth/pump-synth.wasm'))));
  return c.__P;
}

function rows() {
  const out = [], all = !!process.env.ALL;
  const fresh = k => { const v = E.PD(k, [{ type: 'sine' }], {}); v.engine = k; v.tune = 0; v.level = 0; v.drive = 0; return v; };
  const add = (engine, preset, v, hold) => { G.engine().setSeed(1);
    try { const r = { engine, preset, drive: v.drive || 0, ...heard(E.renderVoice(v, SR, null, hold)) };
      if (LIVE[engine]) r.live = live(engine, v); out.push(r); }
    catch (e) { out.push({ engine, preset, error: e.message }); } };
  const list = (k, n, init, pick) => { if (process.env.ONLY && !process.env.ONLY.split(',').includes(k)) return; add(k, 'Init', init(), 1); for (let i = 0; i < n.length && (all || i < 5); i++) { if (n[i][0] === 'Init') continue; const v = init(); E.setCur(v); pick(i); add(k, n[i][0], v, 1); } };
  list('bass', E.BASS_PRE, () => Object.assign(fresh('bass'), { bass: E.normBass(null) }), i => E.bassPreset(i, true));
  list('vox', E.VOX_PRE, () => Object.assign(fresh('vox'), { vox: E.normVox(null) }), i => E.voxPreset(i, true));
  list('blip', E.BLIP_PRE, () => Object.assign(fresh('blip'), { blip: E.normBlip(null) }), i => E.blipPreset(i, true));
  for (const k of Object.keys(E.XENG)) {
    if (k === 'sf' || k === 'wavesl') continue;
    list(k, (E.XUI[k] && E.XUI[k].pre) || [], () => Object.assign(fresh(k), { [k]: E.normX(k, null) }), i => E.xPreset(i, true));
  }
  if (process.env.ONLY) return out;
  for (const t of ['sine', 'tri', 'saw', 'square']) { const v = E.PD(t, [{ type: t }], {}); v.level = 0; add('layers', t + ' layer', v, 1); }
  try { const P = psyn(), X = P.xeng();
    for (const k of Object.keys(X)) { if (X[k].live) continue; const d = X[k].d(); const r = X[k].r(Object.assign({}, d, { tune: 0, drive: 0, level: 0 }), SR, 1, { len: 2 }, 120);
      out.push({ engine: k, preset: 'Init', drive: 0, ...heard(r) }); } }
  catch (e) { out.push({ engine: 'pump', preset: '-', error: e.message }); }
  return out;
}
module.exports = { rows, measure };

if (require.main === module) {
  const R = rows(), f = x => (isFinite(x) ? x.toFixed(1) : '-').padStart(7);
  console.log('engine      preset                  drive |  rendered: peak    rms    mom |  live: peak    rms    mom');
  for (const r of R) console.log(r.engine.padEnd(11), String(r.preset).slice(0, 22).padEnd(22), f(r.drive).slice(2), '|', r.error ? r.error : f(r.peak) + f(r.rms) + f(r.mom) + (r.live ? ' |' + f(r.live.peak) + f(r.live.rms) + f(r.live.mom) : ''));
  const med = a => { a = a.filter(isFinite).sort((x, y) => x - y); return a.length ? (a[(a.length - 1) >> 1] + a[a.length >> 1]) / 2 : NaN; };
  console.log('\nper engine, median of the rows above, as played in a song (live where there is a live engine): peak, rms, mom');
  for (const k of [...new Set(R.map(r => r.engine))]) { const m = R.filter(r => r.engine === k && !r.error).map(r => r.live || r);
    console.log(k.padEnd(11), f(med(m.map(x => x.peak))), f(med(m.map(x => x.rms))), f(med(m.map(x => x.mom)))); }
}
