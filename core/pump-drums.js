/* core/pump-drums.js: "Pump drums" and "Pump drum bass" as Thunder Plus engines.
 *
 * Ported from the owner's pump repo (fm1/app/drums.h, Copyright (c) 2026 wake), same owner as this app.
 *
 * A port of the maths, not a lookalike: the voice runs at 44100 Hz in 32-sample chunks, in single precision (every step
 * through Math.fround), with the firmware's own sine, power-of-two and soft-clip approximations, its noise generator and
 * its sample-and-hold grit. tests/pump-drums.test.js holds renders that match the C code bit for bit.
 *
 * One voice type, 16 kits of four drums, and a tuned bass. A pad renders one hit. The knobs are the firmware's, with its
 * names and ranges (0 is the kit's own value). "Variation" is which hit since power-on the pad plays: the glitchy kits
 * differ a little from hit to hit, and 0 (the default) is the kit as written, with no random offset.
 *
 * This file is self-contained: index.html loads it if it is there (the page and the render Worker); without it the app
 * has no Pump drums and a song that used them opens with those pads on their layers.
 */
(function(G){
'use strict';
const F = Math.fround, SR = 44100, CH = 32;

/* ---- the firmware's arithmetic, step for step in single precision ---- */
const E1 = F(0.00015345809515565634), E2 = F(0.0013399932067841291), E3 = F(0.009618489071726799), E4 = F(0.05550328642129898), E5 = F(0.24022646248340607), E6 = F(0.6931471824645996);
const fbuf = new Float32Array(1), ibuf = new Int32Array(fbuf.buffer);
function exp2f(x){
  if (x < -126) return 0;
  if (x > 127) x = 127;
  const i = Math.floor(F(x + 0.5));
  if (i < -126) return 0;
  const r = F(x - i);
  let p = F(F(r * E1) + E2); p = F(F(p * r) + E3); p = F(F(p * r) + E4); p = F(F(p * r) + E5); p = F(F(p * r) + E6); p = F(F(p * r) + 1);
  fbuf[0] = p; ibuf[0] = (ibuf[0] + (i << 23)) | 0;
  return fbuf[0];
}
const S1 = F(1.3451760538796265e-10), S2 = F(-2.4677065724176828e-8), S3 = F(0.0000027529465569386957), S4 = F(-0.0001984015543712303), S5 = F(0.00833331048488617), S6 = F(-0.166666641831398);
function sinPoly(x){                                   // |x| <= pi
  const q = F(x * x);
  let p = F(F(q * S1) + S2); p = F(F(p * q) + S3); p = F(F(p * q) + S4); p = F(F(p * q) + S5); p = F(F(p * q) + S6); p = F(F(p * q) + 1);
  return F(p * x);
}
const TWO_PI = F(6.2831854820251465), PI = F(3.1415927410125732);
const sinTurns = t => sinPoly(F(F(t - Math.floor(F(t + 0.5))) * TWO_PI));
function sinf(x){
  const k = Math.floor(F(F(x * F(0.15915493667125702)) + 0.5));
  let r = F(x + F(k * -6.28125)); r = F(r + F(k * F(-0.0019353071693331003))); r = F(r + F(k * F(-1.0253131677018246e-11)));
  return sinPoly(r);
}
const T0 = 4.900000095367432;
function tanhq(x){
  if (x > T0) return 1;
  if (x < -T0) return -1;
  const q = F(x * x);
  const n = F(x * F(135135 + F(q * F(17325 + F(q * F(378 + q))))));
  const d = F(135135 + F(q * F(62370 + F(q * F(3150 + F(q * 28))))));
  return F(n / d);
}
const clampf = (x, a, b) => x < a ? a : x > b ? b : x;
const clampi = (x, a, b) => x < a ? a : x > b ? b : x;
const FADE = F(-9.965784072875977), MIN_T = F(0.002);
const fade = s => exp2f(F(FADE / F(Math.max(s, MIN_T) * SR)));       // a sample's share of s to -60 dB
function rngStep(s){ s ^= s << 13; s ^= s >>> 17; s ^= s << 5; return s >>> 0; }

/* ---------- the kits (the firmware's table: f, sweep, fall, ratio, fm, body, bodyt, air, airt, metal, cut, res, high,
   burst, gap, drive, hold, wild, open, level, pan) ---------- */
const FIELDS = ['f', 'sweep', 'fall', 'ratio', 'fm', 'body', 'bodyt', 'air', 'airt', 'metal', 'cut', 'res', 'high', 'burst', 'gap', 'drive', 'hold', 'wild', 'open', 'level', 'pan'];
const KIT_NAMES = ['DEEP', 'SHARP', 'SPLINTER', 'STATIC', 'NINE', 'TINY', 'LIQUID', 'RUST', 'EIGHT', 'SIX', 'CRATE', 'HEX', 'MODEM', 'FAULT', 'DUST', 'TEMPLE'];
const DRUM_NAMES = ['Kick', 'Snare', 'Hat', 'Perc'];
const TABLE = [
  /* DEEP */
  [[47,3.2,0.045,1,0,1,0.95,0.1,0.012,0,2600,0.1,0,1,0,1.3,1,0,1.3,0.95,0],
   [178,1.5,0.02,1.86,0.12,0.55,0.2,0.75,0.24,0,3300,0.15,0.6,1,0,1,1,0,1.2,0.62,0],
   [400,1,0.01,1,0,0,0.01,1,0.075,1,7800,0.25,1,1,0,1,1,0,6,0.42,0.18],
   [118,1.45,0.06,1,0,0.9,0.42,0.06,0.03,0,1800,0.1,0,1,0,1.1,1,0,1.4,0.6,-0.25]],
  /* SHARP */
  [[52,5.5,0.022,1,0,1,0.38,0.4,0.008,0,4200,0.1,0.2,1,0,2.6,1,0,1.2,0.92,0],
   [1150,2.6,0.0012,1,0,1,0.016,1.5,0.007,0,3600,0.35,0.4,1,0,2.4,1,0,1.8,0.86,0],
   [6800,1,0.01,1,0,0.35,0.003,1.8,0.0045,0,8200,0.2,1,1,0,1.8,1,0,3,0.62,0.2],
   [2700,1.8,0.0008,1,0,0.9,0.008,0.8,0.003,0,5200,0.3,0.5,2,0.011,1.8,1,0,1.6,0.6,-0.3]],
  /* SPLINTER */
  [[50,9,0.016,1.41,0.9,1,0.42,0.25,0.015,1,3000,0.4,0.3,1,0,2.2,1,0.05,1.3,0.9,0],
   [330,2.4,0.012,2.73,1.9,0.55,0.11,1,0.1,0.35,2500,0.65,0.3,3,0.017,1.8,3,0.3,1.6,0.62,0.1],
   [2300,1,0.01,1.37,1.2,0.25,0.018,0.9,0.028,0.8,9800,0.5,1,1,0,1.2,2,0.35,7,0.44,-0.3],
   [640,5,0.03,0.51,2.4,0.8,0.16,0.15,0.02,0,5200,0.4,0.2,2,0.041,1.6,2,0.5,1.6,0.42,0.35]],
  /* STATIC */
  [[44,6,0.03,0.5,0.6,1,0.55,0.55,0.03,0,900,0.5,0,1,0,4.5,9,0.08,1.2,0.74,0],
   [120,3,0.02,7.1,3,0.35,0.07,1.3,0.13,0,1900,0.35,0.5,6,0.0085,2.4,7,0.45,1.8,0.58,-0.1],
   [5200,1,0.01,1,0,0.3,0.006,1,0.016,0,6400,0.6,0.8,1,0,1.5,4,0.55,12,0.5,0.3],
   [290,1,0.01,3.02,1.4,0.8,0.05,0.1,0.02,0.5,2200,0.4,0.2,5,0.03,1.8,12,0.7,1.8,0.42,-0.35]],
  /* NINE */
  [[55,4.5,0.028,1,0,1,0.55,0.35,0.006,0,5000,0.1,0.3,1,0,1.9,1,0,1.2,0.92,0],
   [185,1.8,0.015,1.78,0.15,0.6,0.16,1,0.2,0,4200,0.1,0.7,1,0,1.4,1,0,1.2,0.62,0],
   [400,1,0.01,1,0,0,0.01,1.1,0.06,0.55,9200,0.15,1,1,0,1.2,1.5,0,7,0.42,0.15],
   [200,1,0.01,1,0,0,0.01,1.4,0.19,0,1250,0.55,0,4,0.0105,1.3,1,0,1.3,0.66,-0.1]],
  /* TINY */
  [[62,1.8,0.02,1,0,1,0.3,0.08,0.005,0,2200,0.1,0,1,0,1.5,1,0,1.2,0.88,0],
   [230,1.2,0.01,1,0,0.35,0.09,0.85,0.13,0,5200,0.1,0.8,1,0,1.2,1,0,1.2,0.64,0],
   [400,1,0.01,1,0,0,0.01,1,0.04,1,10500,0.2,1,1,0,1,1,0,8,0.46,0.1],
   [540,1,0.01,1.5,0.5,0.5,0.25,0.5,0.22,1,900,0.5,0,1,0,1.6,1,0,1.3,0.46,-0.2]],
  /* LIQUID */
  [[41,7,0.055,0.5,0.35,1,0.7,0.05,0.02,0,1200,0.3,0,1,0,1.4,1,0.04,1.3,0.9,0],
   [900,0.35,0.04,1,0,1,0.09,0.35,0.05,0,2800,0.7,0,1,0,1.2,1,0.15,1.4,0.58,0.1],
   [3600,0.5,0.008,1.51,0.6,0.7,0.025,0.25,0.02,0,9000,0.3,1,1,0,1,1,0.3,5,0.44,-0.25],
   [420,0.25,0.05,1,0,1,0.14,0,0.01,0,3000,0.1,0,3,0.045,1.1,1,0.5,1.5,0.52,0.3]],
  /* RUST */
  [[49,3,0.02,1.41,1.6,1,0.32,0.6,0.05,1,1400,0.5,0.1,1,0,3.5,2,0.05,1.3,0.78,0],
   [260,1.5,0.02,3.7,4,0.5,0.14,0.9,0.16,1,1700,0.6,0.2,2,0.013,2.6,3,0.2,1.5,0.56,-0.1],
   [1700,1,0.01,2.41,2.8,0.5,0.03,0.6,0.03,1,6800,0.5,0.9,1,0,1.6,1,0.3,9,0.42,0.25],
   [310,1,0.01,1.414,3.2,0.9,0.6,0.1,0.05,1,2400,0.7,0.3,1,0,1.4,1,0.25,1.4,0.44,-0.3]],
  /* EIGHT */
  [[46,2.2,0.018,1,0,1,1.7,0.12,0.005,0,3000,0.1,0.2,1,0,2,1,0,1.4,0.92,0],
   [182,1.25,0.01,1.83,0.1,0.65,0.13,0.95,0.15,0,5600,0.1,0.8,1,0,1.1,1,0,1.3,0.64,0],
   [400,1,0.01,1,0,0,0.01,1,0.05,1,9600,0.3,1,1,0,1,1,0,10,0.44,0.15],
   [540,1,0.01,1.482,0.9,0.9,0.28,0.12,0.03,1,2600,0.5,0,1,0,2.2,1,0,1.3,0.32,-0.2]],
  /* SIX */
  [[58,2.6,0.014,1,0,1,0.24,0.2,0.004,0,3600,0.1,0.4,1,0,1.7,1,0,1.3,0.92,0],
   [205,1.3,0.008,1,0,0.45,0.07,1.1,0.11,0,6400,0.2,0.9,1,0,1.3,1,0,1.3,0.64,0],
   [400,1,0.01,1,0,0,0.01,1,0.055,0.85,11500,0.45,1,1,0,1.4,1,0,9,0.42,-0.12],
   [168,1.35,0.03,1,0,0.95,0.22,0.1,0.012,0,2800,0.1,0.2,1,0,1.3,1,0,1.4,0.6,0.25]],
  /* CRATE */
  [[54,2.4,0.022,1,0,1,0.3,0.5,0.035,0,700,0.2,0,1,0,2.8,2.6,0.03,1.2,0.88,0],
   [196,1.5,0.012,1.62,0.4,0.6,0.1,1.2,0.17,0,2300,0.2,0.4,2,0.007,2.2,2.4,0.05,1.3,0.62,0.05],
   [400,1,0.01,1,0,0,0.01,1,0.045,0.35,6200,0.2,0.8,1,0,1.8,2.8,0.08,5,0.44,0.2],
   [480,1.3,0.004,1.71,0.8,0.9,0.045,0.6,0.02,0,2100,0.5,0.1,1,0,2.4,2.5,0.05,1.3,0.6,-0.25]],
  /* HEX */
  [[52,7,0.06,1,0,1,0.48,0.3,0.015,0,2400,0.2,0,1,0,1.8,1,0,1.3,0.74,0],
   [150,3.2,0.05,1,0,0.8,0.24,0.9,0.26,0,1900,0.4,0.2,1,0,1.5,1,0,1.3,0.6,0],
   [3200,1.8,0.006,1,0,0.35,0.02,0.9,0.035,0.2,8800,0.4,0.9,1,0,1.2,1,0,6,0.46,0.2],
   [220,9,0.075,1,0,1,0.38,0.05,0.01,0,3000,0.2,0,1,0,1.4,1,0.02,1.4,0.36,-0.3]],
  /* MODEM */
  [[48,5,0.018,8,0.7,1,0.36,0.25,0.01,1,2400,0.7,0,1,0,2.4,4,0.03,1.3,0.84,0],
   [1070,1.19,0.03,2.06,2.6,0.8,0.09,0.5,0.06,0.6,3400,0.75,0.1,4,0.021,1.6,5,0.25,1.6,0.54,0.1],
   [4200,1,0.01,0.5,1.5,0.6,0.012,0.5,0.01,0,7600,0.7,0.7,2,0.013,1.4,3,0.4,6,0.46,-0.25],
   [1270,1,0.01,1.73,0.6,1,0.045,0,0.01,0,3000,0.1,0,4,0.033,1.6,6,0.6,1.8,0.42,0.35]],
  /* FAULT */
  [[45,8,0.012,2.51,1.1,1,0.2,0.45,0.012,0.3,1800,0.6,0,3,0.031,3,3,0.18,1.6,0.78,0],
   [240,4,0.008,5.3,3.4,0.6,0.05,1.2,0.045,0.2,3000,0.6,0.5,8,0.0125,2.2,2,0.6,1.8,0.58,-0.15],
   [7000,0.4,0.004,0.37,2.2,0.5,0.01,1,0.014,0.5,7000,0.7,0.9,2,0.019,1.6,2,0.8,10,0.46,0.35],
   [880,0.3,0.02,3.33,3,0.9,0.09,0.3,0.03,0.7,2600,0.6,0.2,6,0.017,2,14,0.9,2,0.42,-0.35]],
  /* DUST */
  [[64,1.8,0.012,1,0,1,0.24,0.2,0.008,0,1100,0.1,0,1,0,1.8,1,0.02,1.5,0.94,0],
   [320,1,0.01,1,0,0.25,0.03,1.6,0.12,0,1700,0.3,0,1,0,2.6,1,0.12,1.6,0.86,0.1],
   [9000,1,0.01,1,0,0.2,0.002,1.3,0.006,0,9000,0.5,0.8,1,0,1,1,0.35,8,0.6,-0.3],
   [3000,1,0.01,1,0,0,0.01,1.8,0.005,0,3800,0.6,0.3,7,0.017,2.6,1,0.95,1.8,0.72,0.3]],
  /* TEMPLE */
  [[65.4,1.5,0.012,2,0.5,1,0.55,0.15,0.006,0,1600,0.3,0,1,0,1.3,1,0.02,1.4,0.9,0],
   [523,1.15,0.004,2.76,0.5,1,0.085,0.4,0.008,0,2600,0.5,0,1,0,1.4,1,0.03,1.4,0.62,0.1],
   [2093,1,0.01,2.756,0.8,0.8,0.085,0.3,0.01,1,9000,0.4,1,1,0,1,1,0.02,5,0.32,-0.25],
   [196,1,0.01,1.404,1.3,1,1.1,0.12,0.3,1,1500,0.6,0.2,1,0,1.2,1,0.03,1.5,0.42,0.3]],
];
const KITS = TABLE.map(k => k.map(row => { const o = {}; FIELDS.forEach((n, i) => { o[n] = n === 'burst' ? row[i] : F(row[i]); }); return o; }));

/* the drum's knobs, in the firmware's order (DK_*), all -100..100: [key, label] */
const KNOBS = [['kTune', 'Tune'], ['kDecay', 'Decay'], ['kTone', 'Tone'], ['kLevel', 'Level'], ['kSweep', 'Sweep'], ['kFall', 'Fall'], ['kFm', 'FM'], ['kRatio', 'Ratio'],
  ['kMix', 'Mix'], ['kCut', 'Cut'], ['kRes', 'Res'], ['kType', 'Type'], ['kDrive', 'Drive'], ['kCrush', 'Crush'], ['kBurst', 'Burst'], ['kPan', 'Pan']];
const HIT_VEL = [F(0.45), F(0.78), 1];                  // soft, normal, accent (the accent also rings longer)
const LEVEL = F(F(F(0.00016) * 75) * 75);               // the firmware's drum volume at its default, 75
const int = (v, lo, hi, d) => clampi(Math.round(Number.isFinite(v) ? v : d), lo, hi);

/* One hit of one drum, at 44100 Hz. P: kit, drum, hit, seed (the Variation), the knobs, tune (semitones: the pad's Tune).
   Returns {l, r}: r is null when the drum sits in the middle. maxN samples at most; stops when the voice does. */
function drumRaw(P, maxN){
  const d = KITS[int(P.kit, 0, 15, 0)][int(P.drum, 0, 3, 0)], hit = int(P.hit, 0, 2, 1), accent = hit === 2, vel = HIT_VEL[hit];
  const kn = {}; for (const [key] of KNOBS) kn[key] = F(F(0.01) * int(P[key], -100, 100, 0));
  const nth = int(P.seed, 0, 127, 0);
  let burst = clampi(d.burst + Math.trunc(F(F(7 * kn.kBurst) + (kn.kBurst < 0 ? -0.5 : 0.5))), 1, 8);
  // the random draws: this drum's nth hit since power-on (0: none, the kit as written)
  const draws = d.wild > F(0.2) && burst > 1 ? 4 : 3;
  let rs = 0xD2, ns = 0xD3;
  for (let i = 0; i < (nth - 1) * draws; i++) rs = rngStep(rs);
  for (let i = 0; i < (nth - 1) * 2048; i++) ns = (Math.imul(ns, 1664525) + 1013904223) >>> 0;
  const uni = () => { if (!nth) return 0.5; rs = rngStep(rs); const bi = F(F((rs >>> 8) / 8388608) - 1); return F(0.5 + F(0.5 * bi)); };
  const bi = () => { if (!nth) return 0; rs = rngStep(rs); return F(F((rs >>> 8) / 8388608) - 1); };

  const len = F(exp2f(F(2 * kn.kDecay)) * (accent ? d.open : 1));
  let bendSt = F(kn.kTune + F(d.wild * bi()));
  if (P.tune) bendSt = F(bendSt + F(P.tune / 12));
  const bend = exp2f(bendSt), odd = F(1 + F(F(F(0.6) * d.wild) * bi()));
  if (d.wild > F(0.2) && burst > 1) burst = 1 + Math.trunc(F(uni() * (2 * burst - 1)));
  const f = Math.min(F(d.f * bend), 9000);
  let k = kn.kSweep, up = F(d.sweep - 1);
  up = k <= 0 ? F(up * F(1 + k)) : up < 0 ? F(up - F(F(up + F(0.92)) * k)) : F(F(up * exp2f(F(2 * k))) + F(F(4 * k) * k));
  const inc = F(f / SR); up = Math.min(up, F(F(F(0.45) / inc) - 1));
  const upd = fade(F(F(d.fall * 6) * exp2f(F(3 * kn.kFall))));
  k = kn.kFm;
  const ratio = F(d.ratio * exp2f(F(1.5 * kn.kRatio)));
  const fmBase = k <= 0 ? F(d.fm * F(1 + k)) : F(F(d.fm * exp2f(F(2 * k))) + F(F(2 * k) * k));
  const fmAmt = F(F(fmBase * exp2f(F(2 * kn.kTone))) * F(0.159));
  const bd = fade(F(d.bodyt * len)), ad = fade(F(F(d.airt * len) * odd));
  const cut = clampf(F(d.cut * exp2f(F(F(F(1.5 * kn.kTone) + F(3 * kn.kCut)) + F(F(F(0.8) * d.wild) * bi())))), 60, 12000);
  const sg = F(2 * sinf(F(F(PI * cut) / 88200)));
  const sk = F(F(1.6) - F(F(1.35) * clampf(F(d.res + F(F(0.9) * kn.kRes)), 0, 1)));
  k = kn.kMix; let body = d.body, air = d.air;
  if (k < 0){ body = F(body * F(1 + k)); air = F(air + F(-k * Math.max(0, F(F(0.8) - air)))); }
  else { air = F(air * F(1 - k)); body = F(body + F(k * Math.max(0, F(F(0.9) - body)))); }
  const high = clampf(F(d.high + kn.kType), 0, 1), metal = d.metal;
  if (body < F(0.001)) body = 0;
  if (air < F(0.001)) air = 0;
  const hold = F(Math.max(1, F(d.hold * exp2f(F(4 * kn.kCrush)))) * odd), drv = F(d.drive * exp2f(F(3 * kn.kDrive)));
  const amp = F(F(d.level * vel) * (kn.kLevel <= F(-0.99) ? 0 : exp2f(F(2 * kn.kLevel))));
  k = clampf(F(d.pan + kn.kPan), -1, 1);
  const vl = F(1 - Math.max(0, k)), vr = F(1 + Math.min(0, k));
  const gap = Math.trunc(F(F((d.gap > 0 ? d.gap : F(0.018)) * odd) * SR));
  let left = burst - 1, wait = gap;

  const gl = F(F(amp * vl) * LEVEL), gr = F(F(amp * vr) * LEVEL), norm = F(1 / tanhq(drv));
  const stereo = vl !== vr;
  maxN = Math.ceil(maxN / CH) * CH;
  const L = new Float32Array(maxN), R = stereo ? new Float32Array(maxN) : null;
  const x = new Float32Array(CH), q = new Uint32Array(6), dq = new Uint32Array(6);
  let ph = 0, ph2 = 0, b = 1, a = 1, s1 = 0, s2 = 0, hn = 1e6, held = 0, n = 0;
  const HF = [205.3, 304.4, 369.6, 522.7, 540, 800], HK = F(F(F(4.1) / SR) * 65536);
  const me = F(F(0.3) * metal), no = F(F(1 - metal) * F(4.656612875e-10));
  if (me > 0) for (let i = 0; i < 6; i++) dq[i] = (Math.trunc(F(F(F(HF[i]) * HK) * bend)) >>> 0) << 16;
  const E4th = F(1e-4);

  while (n < maxN){
    let at = CH;
    if (left > 0){
      if (wait <= CH){ at = wait > 0 ? wait - 1 : 0; left--; wait = gap - (CH - at); }
      else wait -= CH;
    }
    if (body > 0 && (b > E4th || at < CH)){
      let e = F(b * body); const again = F(F(0.7) * body);
      if (fmAmt > F(0.001)){
        const fm = F(fmAmt / body);
        for (let i = 0; i < CH; i++){
          const dp = F(inc * F(1 + up));
          if (i === at && e < again) e = again;
          up = F(up * upd); e = F(e * bd);
          ph = F(ph + dp); if (ph >= 1) ph = F(ph - 1);
          ph2 = F(ph2 + F(dp * ratio)); ph2 = F(ph2 - Math.floor(ph2));
          let qq = F(ph + F(F(sinTurns(ph2) * fm) * e)); qq = F(qq - Math.floor(qq));
          x[i] = F(sinTurns(qq) * e);
        }
      } else for (let i = 0; i < CH; i++){
        if (i === at && e < again) e = again;
        e = F(e * bd);
        ph = F(ph + F(inc * F(1 + up))); up = F(up * upd); if (ph >= 1) ph = F(ph - 1);
        x[i] = F(sinTurns(ph) * e);
      }
      b = F(e / body);
    } else { x.fill(0); b = 0; }
    if (a > E4th || at < CH){
      let e = F(a * air);
      const bp = F(1 - high);
      for (let i = 0; i < CH; i++){
        let w;
        if (me > 0){
          let ones = 0;
          for (let j = 0; j < 6; j++){ q[j] += dq[j]; ones += q[j] >>> 31; }
          ns = (Math.imul(ns, 1664525) + 1013904223) >>> 0;
          w = F(F(me * (6 - 2 * ones)) + F(no * F(ns | 0)));
        } else {
          ns = (Math.imul(ns, 1664525) + 1013904223) >>> 0;
          w = F(no * F(ns | 0));
        }
        if (i === at) e = air;
        e = F(e * ad);
        const h = F(F(w - s2) - F(sk * s1));
        s1 = F(s1 + F(sg * h)); s2 = F(s2 + F(sg * s1));
        x[i] = F(x[i] + F(F(F(h * high) + F(s1 * bp)) * e));
      }
      a = air > 0 ? F(e / air) : 0;
    }
    for (let i = 0; i < CH; i++){
      if (hold <= 1) held = F(tanhq(F(x[i] * drv)) * norm);
      else {
        hn = F(hn + 1);
        if (hn >= hold){ hn = hn > 1e5 ? 0 : F(hn - hold); held = F(tanhq(F(x[i] * drv)) * norm); }
      }
      L[n + i] = F(held * gl);
      if (R) R[n + i] = F(held * gr);
    }
    n += CH;
    if (a < E4th && F(b * body) < E4th && left <= 0) break;
  }
  return {l:L.subarray(0, n), r:R ? R.subarray(0, n) : null};
}

/* One bass note. P: pitch (MIDI note 17..67), decay, kDrv (drive), kLev (level), hold, punch, fall, hit, tune (semitones). */
function bassRaw(P, maxN, bpm){
  const hit = int(P.hit, 0, 2, 1), accent = hit === 2, vel = HIT_VEL[hit];
  const note = F(int(P.pitch, 17, 67, 36) + (P.tune || 0));
  const inc = F(F(440 * exp2f(F(F(note - 69) * F(1 / 12)))) / SR);
  let up = F(F(0.045) * int(P.punch, 0, 100, 45));
  const upd = fade(F(F(0.03) * exp2f(F(F(0.04) * int(P.fall, 0, 100, 30)))));
  const bdecay = fade(F(F(F(0.9) * exp2f(F(F(0.02) * int(P.decay, -100, 100, 0)))) * (accent ? F(1.2) : 1)));
  const drv = F(F(0.2) * exp2f(F(F(0.05) * int(P.drv, 0, 100, 45))));
  let holdN = Math.trunc(F(F(F(F(0.25) * int(P.hold, 0, 64, 2)) * 60) / F(F(bpm || 120) * 4) * F(SR / CH)));   // quarters of a 16th
  const lv = int(P.lev, -100, 100, 0);
  const gt = F(F(F(0.62) * vel) * (lv <= -99 ? 0 : exp2f(F(F(0.02) * lv))));
  const norm = F(1 / tanhq(drv));
  maxN = Math.ceil(maxN / CH) * CH;
  const L = new Float32Array(maxN), E4th = F(1e-4);
  let ph = 0, b = 0, g = 0, n = 0, rise = true;
  while (n < maxN){
    let bd = 1, db = 0, gg = F(g * LEVEL);
    const dg = F(F(F(gt - g) * LEVEL) * F(1 / CH));
    if (rise){ db = F(F(1 - b) * F(1 / CH)); rise = false; }
    else if (holdN > 0) holdN--;
    else bd = bdecay;
    for (let i = 0; i < CH; i++){
      b = F(F(b * bd) + db); gg = F(gg + dg);
      ph = F(ph + F(inc * F(1 + up))); up = F(up * upd); if (ph >= 1) ph = F(ph - 1);
      L[n + i] = F(F(tanhq(F(F(sinTurns(ph) * b) * drv)) * norm) * gg);
    }
    if (up < F(1e-5)) up = 0;
    g = gt; n += CH;
    if (b < E4th && holdN <= 0) break;
  }
  return {l:L.subarray(0, n), r:null};
}

/* ---------- the pad ---------- */
const ENGINES = {
  pmdrum:{name:'Pump drums', tag:'16 kits of synthesised drums: kick, snare, hat, perc', len:4},
  pmbass:{name:'Pump drum bass', tag:'the drum kits’ bass: a tuned sine, lightly driven', len:4},
};
/* the pad's Level (dB) and Drive as the other engines apply them, held within full scale, the silent end trimmed, a 3 ms fade */
function finish(raw, P){
  const lv = Math.pow(10, (P.level || 0) / 20), dr = (P.drive || 0) > 0.001 ? 1 + P.drive * P.drive * 10 : 0, dn = dr ? 1 / Math.tanh(dr) : 1;
  const run = a => { const o = new Float32Array(a.length); for (let i = 0; i < a.length; i++){ let y = a[i] * lv; if (dr) y = Math.tanh(y * dr) * dn; o[i] = y > 1 ? 1 : y < -1 ? -1 : y; } return o; };
  const L = run(raw.l), R = raw.r ? run(raw.r) : null;
  let end = L.length; while (end > 1 && Math.abs(L[end - 1]) < 1e-4 && (!R || Math.abs(R[end - 1]) < 1e-4)) end--;
  const fl = Math.min(end, Math.round(SR * 0.003));
  const cut = a => { const o = a.slice(0, end); for (let i = 0; i < fl; i++) o[o.length - 1 - i] *= i / fl; return o; };
  return {l:cut(L), r:R ? cut(R) : null};
}
/* a render at the firmware's own rate: {l, r} */
function raw(kind, P, hold, V, bpm){
  const E = ENGINES[kind], maxN = Math.round(Math.min(12, Math.max(0.05, hold || (V && V.len) || E.len)) * SR);
  return finish(kind === 'pmbass' ? bassRaw(P, maxN, bpm) : drumRaw(P, maxN), P);
}

/* ---------- the engine card ---------- */
const NOTE = m => ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][m % 12] + (Math.floor(m / 12) - 1);
const signed = x => { const y = Math.round(x); return (y > 0 ? '+' : '') + y; };
const whole = x => String(Math.round(x));
const pick = names => x => names[clampi(Math.round(x), 0, names.length - 1)];
// c 'int': a choice, left alone by MUT; c 'lin': a knob MUT and Dice may move (the render rounds it, as the firmware's are whole)
const sel = (l, names, d, noRnd) => ({l, min:0, max:names.length - 1, c:'int', d, f:pick(names), noRnd:!!noRnd});
const knob = (l, min, max, d, f, noRnd) => ({l, min, max, c:'lin', d, f, noRnd:!!noRnd});
const HIT = sel('Hit', ['Soft', 'Normal', 'Accent'], 1, true);
const UI = {
  pmdrum:(() => {
    const rows = {kit:sel('Kit', KIT_NAMES, 0), drum:sel('Drum', DRUM_NAMES, 0, true), hit:HIT, seed:knob('Variation', 0, 127, 0, x => Math.round(x) ? 'Hit ' + Math.round(x) : 'As set')};
    for (const [key, l] of KNOBS) rows[key] = knob(l, -100, 100, 0, signed, key === 'kLevel' || key === 'kPan');
    return {rows, secs:[['Drum', ['kit', 'drum', 'hit', 'seed']], ['Sound', ['kTune', 'kDecay', 'kTone', 'kLevel']], ['Pitch and FM', ['kSweep', 'kFall', 'kFm', 'kRatio']],
      ['Noise and filter', ['kMix', 'kCut', 'kRes', 'kType']], ['Output', ['kDrive', 'kCrush', 'kBurst', 'kPan']]],
      note:'Knobs at 0 are the kit’s own values. Accent is a harder hit that rings longer (an open hat). Variation picks which hit this is: the wilder kits differ from hit to hit, and MUT moves it.'};
  })(),
  pmbass:{rows:{pitch:knob('Pitch', 17, 67, 36, x => NOTE(Math.round(x))), decay:knob('Decay', -100, 100, 0, signed), drv:knob('Drive', 0, 100, 45, whole), lev:knob('Level', -100, 100, 0, signed, true),
      hold:knob('Hold', 0, 64, 2, whole), punch:knob('Punch', 0, 100, 45, whole), fall:knob('Fall', 0, 100, 30, whole), hit:HIT},
    secs:[['Bass', ['pitch', 'decay', 'drv', 'lev']], ['Shape', ['hold', 'punch', 'fall', 'hit']]],
    note:'Hold is how long the note stays full before it decays, in quarters of a sixteenth at the song’s tempo. Punch is how far the pitch falls at the start, Fall how slowly.'},
};
const DEFS = {};
for (const k in UI){ const o = DEFS[k] = {}; for (const key in UI[k].rows) o[key] = UI[k].rows[key].d; }

/* ---------- presets ---------- */
/* The pad's Level (dB) on the presets, by drum (kick, snare, hat, perc) and for the bass: each type beside the app's other
   drum presets (measured: loudest 100 ms and peak). The kits' own balance within a type stays. */
const PRESET_LEVELS = [1, 4, 6, 4], BASS_LEVEL = 1;
const presetLevel = (kind, o) => kind === 'pmbass' ? BASS_LEVEL : PRESET_LEVELS[int(o.drum, 0, 3, 0)];
const singles = () => [0, 1, 2, 3].map(n => KIT_NAMES.map((kn, k) => [kn + ' ' + DRUM_NAMES[n].toLowerCase(), 'pmdrum', {kit:k, drum:n}]));
const BASSES = [['Drum bass', {}], ['Drum bass sub', {pitch:29, drv:10, punch:20, decay:35}], ['Drum bass punch', {pitch:36, punch:85, fall:40, drv:55, hold:1}],
  ['Drum bass long', {pitch:33, decay:70, hold:8}], ['Drum bass driven', {pitch:36, drv:95, lev:-10}], ['Drum bass pluck', {pitch:41, decay:-55, hold:0, punch:30}]];
const full = (kind, o) => Object.assign({}, DEFS[kind], o);

const PumpDrumCore = {
  engines:ENGINES, kitNames:KIT_NAMES, drumNames:DRUM_NAMES, kits:KITS, sampleRate:SR, presetLevel,
  isKind:k => k === 'pmdrum' || k === 'pmbass',
  raw, drumRaw, bassRaw,
  /* at the app's rate, by the app's own resampler; stereo when the drum is panned (.r beside the left, as the app's stereo renders) */
  render(kind, P, sr, hold, V, bpm, resample){
    const o = raw(kind, P, hold, V, bpm), rs = a => sr === SR ? a : resample(a, SR, sr), res = rs(o.l);
    if (o.r) res.r = rs(o.r);
    return res;
  },
  // XENG entries (live:false: rendered one-shots; r renders)
  xeng(resample){ const o = {}; for (const k in ENGINES) o[k] = {live:false, d:() => Object.assign({}, DEFS[k]), r:(P, sr, hold, V, bpm) => PumpDrumCore.render(k, P, sr, hold, V, bpm, resample)}; return o; },
  // XUI entries: rows, sections and the card's preset list (the 64 single sounds by drum type; the basses)
  xui(){
    const o = {};
    for (const k in ENGINES){
      const pre = [['Init', {}], ...(k === 'pmbass' ? BASSES.map(([n, q]) => [n, q]) : singles().flat().map(([n, , q]) => [n, q]))];
      o[k] = {title:ENGINES[k].name, tag:ENGINES[k].tag, rows:UI[k].rows, secs:UI[k].secs, pre, note:UI[k].note};
    }
    return o;
  },
  len:k => (ENGINES[k] && ENGINES[k].len) || 4,
  // the pad Presets groups: [title, [[name, kind, values]]]: the single sounds by drum type, the basses, then the 16 kits
  sets(){
    const g = singles().map((list, n) => ['Pump drums · ' + ['kicks', 'snares', 'hats', 'percussion'][n], list.map(([name, kind, q]) => [name, kind, full(kind, q)])]);
    g.push(['Pump drums · bass', BASSES.map(([n, q]) => [n, 'pmbass', full('pmbass', q)])]);
    KIT_NAMES.forEach((kn, k) => g.push(['Pump kit · ' + kn, DRUM_NAMES.map((dn, n) => [kn + ' · ' + dn, 'pmdrum', full('pmdrum', {kit:k, drum:n})])]));
    return g;
  },
  // does a pad follow the song tempo? (the bass's Hold is in steps)
  synced:v => !!v && v.engine === 'pmbass' && !!v.pmbass && Math.round(v.pmbass.hold) > 0,
};
G.PumpDrumCore = PumpDrumCore;
})(typeof self !== 'undefined' ? self : globalThis);
