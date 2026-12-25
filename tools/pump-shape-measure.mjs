// What the …pump synths' envelope rows do to the sound, measured: their DSP is in pump-synth.wasm, so the page cannot read the curves. Each synth is
// rendered at its Init values with one row moved at a time, and divided by a flat render (no attack, full sustain), which takes the wave's own swings out.
// Prints: how straight the attack is, the decay's and release's fall (k in e^(-k·t/T)), sustain, then the drawn line against the Init render, and for
// the filter rows the cutoff that sounds like each moment. The numbers behind SHAPE_PUMP in index.html.   node tools/pump-shape-measure.mjs [synth ...]
import fs from 'fs';
import vm from 'vm';
import path from 'path';
import { fileURLToPath } from 'url';

const ROOT = path.join(path.dirname(fileURLToPath(import.meta.url)), '..'), SR = 48000;
const c = { console, Math, Float32Array, Uint8Array, WebAssembly, Object, Array, Set, Map, JSON, String, Number, isFinite };
c.globalThis = c; c.self = c; vm.createContext(c);
for (const f of ['pump-synth-meta.js', 'pump-synth-engine.js']) vm.runInContext(fs.readFileSync(path.join(ROOT, 'pump/synth', f), 'utf8'), c);
c.PsynCore.attachModule(new WebAssembly.Module(fs.readFileSync(path.join(ROOT, 'pump/synth/pump-synth.wasm'))));
const P = c.PsynCore, X = P.xeng();
const render = (k, over, hold) => P.render(k, Object.assign(X[k].d(), { tune: 0, level: 0, drive: 0 }, over), SR, hold, { len: hold }, 120);
// (a stereo render carries its right side as .r: both count)
const rms = (d, t, w) => { let s = 0, n = 0; for (let i = Math.max(0, Math.round((t - w / 2) * SR)); i < Math.round((t + w / 2) * SR); i++, n++) s += ((d[i] || 0) ** 2 + ((d.r || d)[i] || 0) ** 2) / 2; return Math.sqrt(s / Math.max(1, n)); };
const mean = a => a.reduce((x, y) => x + y, 0) / a.length;
const times = (to, step) => Array.from({ length: Math.max(0, Math.floor((to - 0.03) / step) + 1) }, (_, i) => 0.03 + i * step);
// err: |sound - line| in each 50 ms window, as a share of full
const report = (label, err) => console.log(`  ${label}: worst ${Math.max(...err).toFixed(2)}, mean ${mean(err).toFixed(3)}, windows off by more than 15 %: ${err.filter(v => v > 0.15).length}/${err.length}`);
const windowed = (line, t) => Math.sqrt(mean(Array.from({ length: 40 }, (_, i) => line(Math.max(0, t - 0.025 + 0.05 * (i + 0.5) / 40)) ** 2)));

function adsr(k, [A, D, S, R]) {
  const flat = { [A]: 0.5, [D]: 100, [S]: 100, [R]: 100 };
  for (const T of [200, 1000]) {
    const hold = Math.max(1.5, T * 1.6 / 1000), ref = render(k, flat, hold), ratio = (d, t) => rms(d, t, T / 25000) / rms(ref, t, T / 25000);
    const up = render(k, { ...flat, [A]: T }, hold), down = render(k, { ...flat, [D]: T, [S]: 0 }, hold);
    const rel = render(k, { ...flat, [R]: T }, hold), relRef = render(k, { ...flat, [R]: T }, hold + 3);
    console.log(`  ${T} ms: attack at 1/4 1/2 3/4: ${[0.25, 0.5, 0.75].map(f => ratio(up, f * T / 1000).toFixed(2)).join(' ')}`
      + ` · decay k ${[0.1, 0.2, 0.3].map(f => (-Math.log(ratio(down, f * T / 1000)) / f).toFixed(1)).join(' ')}`
      + ` · release k ${[0.1, 0.2, 0.3].map(f => (-Math.log(rms(rel, hold + f * T / 1000, T / 25000) / rms(relRef, hold + f * T / 1000, T / 25000)) / f).toFixed(1)).join(' ')}`);
  }
  const full = render(k, flat, 2);
  console.log('  sustain 25 50 75 as heard: ' + [25, 50, 75].map(s => (rms(render(k, { ...flat, [S]: s, [D]: 50 }, 2), 1.5, 0.3) / rms(full, 1.5, 0.3)).toFixed(2)).join(' '));
  // the drawn line against the Init render: full = the flat render's average
  const hold = P.len(k), v = X[k].d(), d = render(k, {}, hold), ref = render(k, { [A]: 0.5, [S]: 100 }, hold), top = mean(times(hold, 0.05).slice(1).map(t => rms(ref, t, 0.05)));
  const held = t => { const a = v[A] / 1000, s = v[S] / 100; return t < a ? t / a : s + (1 - s) * Math.exp(-9.21 * (t - a) / (v[D] / 1000)); };
  const line = t => (t < hold ? held(t) : held(hold) * Math.exp(-9.21 * (t - hold) / (v[R] / 1000)));
  report(`Init (A ${v[A]} D ${v[D]} S ${v[S]} R ${v[R]})`, times(d.length / SR, 0.05).map(t => Math.abs(rms(d, t, 0.05) / top - windowed(line, t))));
}

function ring(k, relKey) {
  for (const [label, over, hold] of [['Init', {}, P.len(k)], ['short note', {}, 0.4], ['decay 6 s', { decay: 6 }, P.len(k)], [relKey + ' 0.1 s', { [relKey]: 0.1 }, 0.5]]) {
    const v = Object.assign(X[k].d(), over), d = render(k, over, hold), dec = v.decay, rel = Math.min(dec, v[relKey]);
    const line = t => Math.pow(10, -3 * Math.min(t, hold) / dec) * (t < hold ? 1 : Math.pow(10, -3 * (t - hold) / rel));
    const top = rms(d, 0.03, 0.05) / windowed(line, 0.03);
    report(label, times(d.length / SR, 0.05).map(t => Math.abs(rms(d, t, 0.05) / top - windowed(line, t))));
  }
}

// the filter rows: at each moment, the fixed cutoff (env at 0) whose render is nearest, sample for sample
function filter(k, amt, amount, rows, extra) {
  const base = { cutoff: 200, [amt]: 0, attack: 1, decay: 100, sustain: 100, release: 100, ...extra }, over = { ...base, [amt]: amount, ...rows };
  const grid = Array.from({ length: 70 }, (_, i) => 50 * 2 ** (i / 8)), moving = render(k, over, 1.5), still = grid.map(cutoff => render(k, { ...base, cutoff }, 1.5));
  const oct = [0.02, 0.1, 0.2, 0.3, 0.5, 0.7, 1].map(t => { let best = 0, bd = Infinity;
    grid.forEach((f, g) => { let s = 0; for (let i = Math.round(t * SR) - 480; i < Math.round(t * SR) + 480; i++) s += (moving[i] - still[g][i]) ** 2; if (s < bd) { bd = s; best = f; } });
    return Math.log2(best / 200).toFixed(2); });
  console.log(`  filter ${amt} ${amount}, octaves over the cutoff at t/T = .02 .1 .2 .3 .5 .7 1: ${oct.join(' ')}`);
}

function two(k, clean) {
  adsr(k, AF);
  filter(k, 'filter_env', 60, { f_a: 0.5, f_d: 1000, f_s: 0 }, { ...clean, a_a: 1, a_d: 100, a_s: 100, a_r: 100, f_a: 0.5, f_d: 100, f_s: 100, f_r: 100, key_track: 0, vel_filter: 0 });
}

const PLAIN = ['attack', 'decay', 'sustain', 'release'], AF = ['a_a', 'a_d', 'a_s', 'a_r'];
const RUN = {
  // MONO and POLY: measured with no detune (at Init their oscillators beat); the Init report says what that leaves
  pmono: () => two('pmono', { osc2_pitch: 0, osc3_pitch: 0, drift: 0 }), ppoly: () => two('ppoly', { b_fine: 0, slop: 0 }),
  pcoil: () => ring('pcoil', 'release'), pmodal: () => ring('pmodal', 'damp'),
  porbit: () => { adsr('porbit', PLAIN); filter('porbit', 'env_cut', 60, { mod_attack: 0.5, mod_decay: 1000, mod_sustain: 0 }); },
  pgloss: () => { adsr('pgloss', PLAIN); filter('pgloss', 'filter_env', 60, { filter_decay: 1000 }, { pitch_env: 0 }); },
  ptract: () => adsr('ptract', PLAIN), pfreeze: () => adsr('pfreeze', PLAIN),
  pwob: () => { adsr('pwob', PLAIN); filter('pwob', 'filter_env', 4, { filter_decay: 1000 }); },
  pprism: () => adsr('pprism', PLAIN),
  pvector: () => { adsr('pvector', PLAIN); filter('pvector', 'env_cut', 60, { f_attack: 0.5, f_decay: 1000, f_sustain: 0 }); },
  pzip: () => adsr('pzip', PLAIN),
  // ACID: at its Init model the amp rows change nothing
  pacid: () => { for (const [a, b] of [[{ attack: 1 }, { attack: 800 }], [{ sustain: 0 }, { sustain: 100 }], [{ release: 1 }, { release: 2000 }]]) {
    const x = render('pacid', a, 0.5), y = render('pacid', b, 0.5); let most = 0; for (let i = 0; i < Math.max(x.length, y.length); i++) most = Math.max(most, Math.abs((x[i] || 0) - (y[i] || 0)));
    console.log(`  ${JSON.stringify(a)} against ${JSON.stringify(b)}: largest sample difference ${most.toFixed(4)}`); } },
};
const WHY = { pfold: 'no attack / decay rows: a low-pass gate and a function (rise, fall) shape the level', pphase: 'six operators and phase distortion, each with its own envelope; the level follows whichever are carriers',
  pstrike: 'drum machine: a decay per drum', pboing: 'drum machine: a decay per drum', px0x: 'drum machine: a decay per drum', plife: 'groovebox: a decay per tone', pkit: 'drum machine: a decay per pad', pbreak: 'slicer: a decay per step' };
for (const k of process.argv.length > 2 ? process.argv.slice(2) : P.rendered) {
  console.log(k);
  if (RUN[k]) RUN[k](); else console.log('  not measured: ' + WHY[k]);
}
