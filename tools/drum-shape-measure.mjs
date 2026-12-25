// The Shape's lines for the engines with an envelope per drum or operator (build 907), against renders with only that part sounding.
// Takes the definitions from index.html, draws each part at the Init values (and each voice choice of a drum), renders it, and prints the
// largest and mean difference in short windows as a share of full. Over 0.2 at the Init values: that choice gets no line.
// Both the render and the line are scaled to their own peaks: this compares SHAPE over time only, never how loud (a pump Phase operator's height is its
// Level setting; at Level 72 it renders far quieter than drawn).
//   node tools/drum-shape-measure.mjs [engine ...]      (pstrike pboing px0x pkit plife pphase lxdrum lxsnare lxcym lxhat)
import fs from 'fs';
import vm from 'vm';
import path from 'path';
import { fileURLToPath } from 'url';

const ROOT = path.join(path.dirname(fileURLToPath(import.meta.url)), '..'), SR = 48000;
const read = f => fs.readFileSync(path.join(ROOT, f));
const c = { console, Math, Float32Array, Uint8Array, Int16Array, Int32Array, Uint16Array, DataView, WebAssembly, Object, Array, Set, Map, JSON, String, Number, isFinite };
c.globalThis = c; c.self = c; vm.createContext(c);
for (const f of ['pump/synth/pump-synth-meta.js', 'pump/synth/pump-synth-engine.js', 'lxr/lxr-engine.js']) vm.runInContext(String(read(f)), c);
c.PsynCore.attachModule(new WebAssembly.Module(read('pump/synth/pump-synth.wasm')));
c.LxrCore.attachModule(new WebAssembly.Module(read('lxr/lxr.wasm')));
const X = { ...c.PsynCore.xeng(), ...c.LxrCore.xeng() };
const html = String(read('index.html'));
const classes = html.slice(html.indexOf('class BassCore {'), html.indexOf('const XENG = {'));
const src = html.slice(html.indexOf('/* SHAPE MATHS BEGIN'), html.indexOf('/* SHAPE MATHS END */'));
const { shapePts, SHAPES, shapeDef } = new Function('const stereoTrim = L => L; const songBpm = () => 120;' + classes + src + '; return {shapePts, SHAPES, shapeDef};')();

const len = k => (k.startsWith('lx') ? c.LxrCore.len(k) : c.PsynCore.len(k));
const render = (k, p) => X[k].r(p, SR, len(k), { len: len(k), gate: 400 }, 120);
const rms = (d, t, w) => { let s = 0, n = 0; for (let i = Math.max(0, Math.round((t - w / 2) * SR)); i < Math.round((t + w / 2) * SR); i++, n++) s += ((d[i] || 0) ** 2 + ((d.r || d)[i] || 0) ** 2) / 2; return Math.sqrt(s / Math.max(1, n)); };

// the drawn line as loudness at t seconds (1 = the top of the box's scale), read back from the picture
function line(k, p, part) {
  const W = 4000, hold = len(k) * 1000, env = !!shapeDef(k, p, part).amp;
  const G = shapePts(p, W, 1000, { eng: k, part, pad: 0, range: env ? [hold, 8000] : hold * 3 });
  const x = ms => (!env ? G.x0 + Math.sqrt(ms / G.T) * (G.x1 - G.x0) : ms <= G.T[0] ? G.x0 + Math.sqrt(ms / G.T[0]) * (G.off - G.x0) : G.off + Math.sqrt((ms - G.T[0]) / G.T[1]) * (G.x1 - G.off));
  return t => { const at = x(t * 1000), L = G.tone; let i = 1; while (i < L.length - 1 && L[i][0] < at) i++; const [ax, ay] = L[i - 1], [bx, by] = L[i];
    return (G.base - (bx > ax ? ay + (by - ay) * Math.max(0, Math.min(1, (at - ax) / (bx - ax))) : by)) / G.amp; };
}
function compare(k, p, part, ms) {
  const d = render(k, p), L = line(k, p, part), dur = d.length / SR, w = Math.max(0.003, Math.min(0.05, ms / 8000, dur / 8)), rows = [];
  for (let t = w / 2; t < dur + w; t += w) rows.push([rms(d, t, w), Math.sqrt(Array.from({ length: 40 }, (_, i) => L(Math.max(0, t - w / 2 + w * (i + 0.5) / 40)) ** 2).reduce((a, b) => a + b) / 40)]);
  const top = Math.max(...rows.map(r => r[0])), lt = Math.max(...rows.map(r => r[1])), err = rows.map(([m, l]) => Math.abs(m / top - l / lt));
  return { worst: Math.max(...err), mean: err.reduce((a, b) => a + b) / err.length };
}
const fmt = e => `${e.worst.toFixed(2)} / ${e.mean.toFixed(3)}`;

const DRUMS = ['pstrike', 'pboing', 'px0x', 'pkit', 'plife'], LX = ['lxdrum', 'lxsnare', 'lxcym', 'lxhat'];
const choiceRow = (k, pre) => ({ pstrike: pre + '_engine', pboing: pre + '_tank', px0x: pre + '_machine', pkit: pre + '_model' })[k];
export function measure(k, log = console.log, initOnly = false) {
  const out = [], defs = X[k].d(), S = SHAPES[k];
  const one = (label, p, part, ms, isDefault) => { if (initOnly && !isDefault) return; const e = compare(k, p, part, ms); out.push({ label, ...e, isDefault }); log(`  ${label}: ${fmt(e)}${isDefault ? '  (Init)' : ''}`); };
  if (DRUMS.includes(k)) S.parts(defs).names.forEach((name, i) => {
    const p0 = { ...defs, kd: i }, key = Object.keys(c.PsynCore.xui()[k].rows).filter(q => q.endsWith('_decay') && !/^fx_/.test(q))[i], pre = key.split('_')[0], row = choiceRow(k, pre);
    const spec = row ? c.PsynCore.xui()[k].rows[row] : null;
    for (let ch = 0; ch <= (spec ? spec.max : 0); ch++) {
      const p = row ? { ...p0, [row]: ch } : p0, def = shapeDef(k, p, i);
      if (def.none) { log(`  ${name} ${row ? spec.f(ch) : ''}: no line (${def.none})`); continue; }
      one(`${name}${row ? ' ' + spec.f(ch) : ''}`, p, i, def.conv[key].to(p[key], p) * 6.9, !row || ch === defs[row]);
    }
  });
  else if (k === 'pphase') for (let engine = 0; engine <= 5; engine++) for (let n = 1; n <= S.parts({ engine }).names.length; n++) {
    if (engine === 5 && n === 3) continue;   // (DCW is brightness: see HANDOVER, build 907)
    // an algorithm that has this operator heard, and every other one silent
    let alg = -1; for (let a = 17; a >= 0; a--) if (!shapeDef(k, { ...defs, engine, algorithm: a }, n - 1).word.match(/modulator|not heard/)) alg = a;
    if (alg < 0) { log(`  engine ${engine} part ${n}: never heard alone`); continue; }
    const p = { ...defs, engine, algorithm: alg }; for (let m = 1; m <= 6; m++) if (m !== n) p[`op${m}_level`] = 0;
    one(`engine ${engine} ${S.parts(p).names[n - 1]}`, p, n - 1, p[`op${n}_decay`], true);
  }
  else {
    const open = k === 'lxhat' ? [0, 1] : [null];
    for (const o of open) { const p = o === null ? defs : { ...defs, open: o }, key = shapeDef(k, p).handles.lk.x; one(o === null ? 'Init' : o ? 'open' : 'closed', p, 0, shapeDef(k, p).conv[key].to(p[key]), true); }
  }
  return out;
}
if (process.argv[1] === fileURLToPath(import.meta.url))
  for (const k of process.argv.length > 2 ? process.argv.slice(2) : [...DRUMS, 'pphase', ...LX]) { console.log(k); measure(k); }
