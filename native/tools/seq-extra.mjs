// U07: sequencer cases the four committed goldens do not reach (they play ELECTRO, which has no PERFORM data and seven kinds of
// command), run in the JS (seq-dump.mjs --case) and in C++ (test_seq --case) and compared row by row, exactly as the goldens are.
//   node native/tools/seq-extra.mjs OUTDIR PATH/TO/test_seq [only-this-id]
// Each case is ELECTRO changed in memory by a seeded program (so the JS and the C++ read the same file from OUTDIR): commands of
// every kind in the free command columns, PERFORM scenes / macros / locks / LFOs / parts, key follow and human instruments, a
// scale, a tuning, muted master blocks; played as a song (render, live with the wrap, from the middle, BUS PLAY's set of
// tracks, with JMP and END), as a sect and as a phrase (with loops), with a seed and with a voice per track.
// The cases are compared "full": with what corePlain drops (the eng event's c and o, tw, slide, bend, vib, arp).
// Nothing here is a committed golden: the JS is run fresh each time, so this needs Node (ctest `seq_extra`).
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(here, '../..');
const out = path.resolve(process.argv[2] || '/tmp/seq-extra'), exe = process.argv[3], onlyId = process.argv[4] || null;
fs.mkdirSync(out, { recursive: true });
const FXC0 = ['ARP','ARC','CHA','DEL','GRV','GGR','HOP','INS','KIL','OFF','NTH','RET','REP','RND','RNL','PSL','PBN','PVB','SED','TPO','TSP','VOL','PIT','FIN','PLY','STA','PAN','TIC','WOB','FXO','FLX','GAT','RTG',
  'CCA','CCB','CCC','CCD','PGM','BYP','CSL','DIR','MUT','GEN','PRB','FXS','FXV','SCA','SCG','CUT','RES','DEC','FDI','TRM','APN','TVL','TPN','STP','LPB','PDL','ONE','MPB','MAT','CND','NUD','RTV','SLC','XFD','MAC','LK1','LK2','LK3','LK4','PRT','END','JMP','FLY','ATK','REL','TCH','SKP','CHD','KN1','KN2','KN3','KN4','KN5','KN6','KN7','KN8','FLZ'];
// MOD build 4 (4 Dec): LS1-LS8 follow LD8. MOD build 2 (4 Dec): RLF and LD1-LD8 (after the step components, which this list never had). The older cases draw their commands from FXC0 only, so the older beta pin in tests/web-ref (which does not know the new ones) still agrees.
const LDN = Array.from({ length: 8 }, (_, i) => 'LD' + (i + 1)), LSN = Array.from({ length: 8 }, (_, i) => 'LS' + (i + 1)), FXC = [...FXC0, 'RST', 'RUP', 'RDN', 'MUL', 'SWP', 'GTO', 'SPK', 'PUL', 'HLD', 'RLF', ...LDN, ...LSN];
// LSn values: the stock waves 00-05, the ignored 06-0F, library ids 10 + id (ids 0 3 5 9 12 of lfoB3) and ids no library has (a missing shape = Sine)
const LSV = [0, 1, 2, 3, 4, 5, 6, 9, 15, 16, 19, 21, 25, 28, 17, 99, 255, 20, 30];
const rng = seed => () => { let x = seed += 0x6D2B79F5; x = Math.imul(x ^ x >>> 15, x | 1); x ^= x + Math.imul(x ^ x >>> 7, x | 61); return ((x ^ x >>> 14) >>> 0) / 4294967296; };
const base = () => JSON.parse(fs.readFileSync(path.join(ROOT, 'sounds/ELECTRO.thunder'), 'utf8'));

// commands into the free second and third command columns (and some rows without a note), from `pool`, values by kind
function sprinkle(j, seed, pool, dens = 0.6, only = null) {   // only: LSn values drawn from this list instead of LSV
  const R = rng(seed), val = c => { const r = Math.floor(R() * 256);
    return c.startsWith('LS') && only ? only[r % only.length] : c === 'TPO' ? 100 + r % 80 : c === 'TIC' ? r % 13 : c === 'LPB' ? r % 9 : c === 'PDL' ? r % 3 : c === 'HOP' ? r % 32 : c === 'DIR' ? r % 5 : c === 'PRT' ? r % 4 : c === 'INS' ? r % 70
      : c === 'CND' ? ((r & 3) << 4) | (r >> 4) % 10 : c === 'TCH' || c === 'CHA' || c === 'PRB' ? [0, 64, 128, 200, 255][r % 5] : c === 'SED' ? r % 6 : c === 'SKP' || c === 'CHD' ? r % 2 : c === 'JMP' ? r % 12 : c === 'RLF' ? r % 10 : c.startsWith('LS') ? LSV[r % LSV.length] : r; };
  let n = 0;
  j.song.phrases.forEach(ph => { if (!Array.isArray(ph)) return; ph.forEach(r => { if (!Array.isArray(r)) return;
    for (const k of [8, 10]) { if (r[k] >= 0 || R() > (r[0] >= 0 ? dens : dens / 6)) continue; const c = pool[Math.floor(R() * pool.length)]; r[k] = FXC.indexOf(c); r[k + 1] = val(c); n++; } }); });
  return n;
}
const ALL = FXC0.filter(c => c !== 'END' && c !== 'JMP');
const STEER = ['TPO', 'TIC', 'LPB', 'PDL', 'HOP', 'DIR', 'GRV', 'GGR'];
const NOTEY = ALL.filter(c => !STEER.includes(c));

// synthetic TFX (coreTfx()'s shape): every effect type in the song with its numeric fields as parameters 0-255, and one pump type
function tfxOf(j) {
  const T = {}; const see = f => { if (!f || T[f.type] || f.type === 'pumpx') return; T[f.type] = { pump: false, mod: false, cv: null, ps: Object.keys(f).filter(k => typeof f[k] === 'number').map(k => ({ k, min: 0, max: k === 'div' ? 8 : 255 })) }; };
  (j.song.tfx || []).forEach(A => (A || []).forEach(see)); (j.song.mfx || []).forEach(see);
  T.pumpx = { pump: true, mod: false, cv: null, ps: [{ k: 'thr', min: 0, max: 255, lfo: true, pi: 0 }, { k: 'gain', min: 0, max: 255 }, { k: 'bands', min: 0, max: 255, lfo: true, pi: 1, pb: [1, 2, 3] }],
    pd: [{ s: 'thr', min: -60, max: 0, def: -20, scale: 'lin', skew: 0, flags: 0 }, { s: 'b1', min: 20, max: 20000, def: 200, scale: 'log', skew: 0, flags: 0 }, { s: 'b2', min: 0, max: 10, def: 4, scale: 'pow', skew: 2, flags: 0 }, { s: 'b3', min: 0, max: 12, def: 3, scale: 'lin', skew: 0, flags: 2 }] };
  return T;
}
function perform(j) {
  const S = j.song;
  S.tfx[1][2] = { type: 'pumpx', on: true, pump: { thr: -33, b1: 1500, b3: 7 } };
  S.tfx[5][0] = { type: 'flex', on: true, pat: 3, mix: 200, xf: 20 }; S.tfx[5][1] = { type: 'sgate', on: false, mix: 255 }; S.tfx[8][3] = { type: 'retrig', on: true, mode: 0, div: 2, decay: 38, pitch: 24, gate: 255, mix: 255 };
  const sc = Array.from({ length: 16 }, () => ({ n: '', v: {} }));
  sc[2].v = { 'vol:0': 100, 'pan:1': 30, 'cut:2': 90, 'fx:3:0:1': 200, 'tch:4': 128, 'vol:32': 200, 'env:0': 50, 'fx:32:0:2': 99, 'fx:1:2:0': 40, 'fx:1:2:2:1': 77, 'bogus:1': 3, 'vol:x': 1, 'dec:8': 60 };
  sc[5].v = { 'pan:1': 220, 'vol:0': 240, 'res:2': 40, 'dec:8': 100, 'atk:6': 30, 'fx:5:0:1': 10, 'fx:1:2:2:0': 12, 'fx:9:9:9': 4, 'tch:8': 200, 'cut:0': 180 };
  const mac = Array.from({ length: 8 }, (_, i) => ({ n: 'M' + (i + 1), v: (i * 37) % 256, tg: [] }));
  mac[0].tg = [{ id: 'vol:2', lo: 40, hi: 250 }, { id: 'fx:8:3:4', lo: 0, hi: 255 }]; mac[1].tg = [{ id: 'cut:4', lo: 255, hi: 20 }, { id: 'pan:1', lo: 0, hi: 255 }]; mac[3].tg = [{ id: 'rel:0', lo: 10, hi: 90 }, { id: 'tch:9', lo: 255, hi: 60 }]; mac[7].tg = [{ id: 'vol:32', lo: 100, hi: 255 }];
  const lk = { 0: ['vol:0', 'tch:0', 'cut:0', 'fx:5:0:1'], 2: ['pan:2', null, 'tch:2', 'dec:2'], 4: ['tch:4', 'res:4', 'vol:32', 'sus:4'], 8: ['cut:8', 'pan:8', 'fx:8:3:2', 'tch:8'], 9: ['vol:9', 'vol:9', 'atk:9', 'pan:3'] };
  const lfo = { 0: [{ id: 'vol:0', sh: 0, rt: 3, dp: 80 }, { id: 'cut:0', sh: 1, rt: 4, dp: 120 }, { id: 'vol:0', sh: 5, rt: 6, dp: 30 }, { id: 'env:0', sh: 2, rt: 2, dp: 100 }],
    1: [{ id: 'pan:1', sh: 3, rt: 5, dp: 200 }, { id: 'fx:1:2:0', sh: 4, rt: 1, dp: 60 }, { id: 'fx:1:2:2:2', sh: 1, rt: 7, dp: 90 }],
    2: [{ id: 'res:2', sh: 5, rt: 8, dp: 255 }, { id: 'tch:2', sh: 2, rt: 0, dp: 180 }, null, { id: 'nope', sh: 0, rt: 3, dp: 9 }, { id: 'rel:3', sh: 1, rt: 99, dp: 44 }],
    6: [{ id: 'fx:5:0:2', sh: 0, rt: 4, dp: 77 }, { id: 'dec:6', sh: 4, rt: 3, dp: 140 }, { id: 'atk:6', sh: 3, rt: 2, dp: 50 }, { id: 'sus:7', sh: 2, rt: 5, dp: 20 }],
    12: [{ id: 'vol:12', sh: 1, rt: 4, dp: 100 }, { id: 'cut:12', sh: 0, rt: 3, dp: 90 }], 14: [{ id: 'pan:14', sh: 2, rt: 6, dp: 64 }], 20: [{ id: 'vol:20', sh: 0, rt: 3, dp: 10 }],
    32: [{ id: 'vol:32', sh: 0, rt: 2, dp: 40 }, { id: 'fx:32:1:1', sh: 1, rt: 5, dp: 120 }] };
  S.perf = { sc, xa: 2, xb: 5, xf: 77, mac, lk, lfo };
  const insts = JSON.parse(JSON.stringify(S.insts)); insts.forEach((I, i) => { I.vol = 255 - (i * 5) % 120; I.tsp = (i % 5) - 2; I.pan = (i * 29) % 256; I.ofs = (i * 3) % 40; I.rev = i % 4 === 1 ? 1 : 0; });
  const fxp = {}; S.tfx.forEach((A, t) => (A || []).forEach((f, s) => { if (f && f.type !== 'pumpx') { const o = { type: f.type }; for (const k of Object.keys(f)) if (typeof f[k] === 'number') o[k] = (f[k] * 7 + t + s) % 256; fxp[t + ':' + s] = o; } }));
  fxp['32:0'] = { type: 'retrig', mode: 1, div: 3, decay: 99, mix: 128 }; fxp['3:0'] = { type: 'not-this' }; fxp['40:1'] = { type: 'flex', pat: 2 };
  S.parts = [{ insts, mix: S.mix.map((m, t) => [(m.vol + 31 * t) % 256, (m.pan + 17 * t) % 256]), fx: fxp }, null, { insts: insts.slice(0, 4), mix: [[10, 20], [null, ''], ['77', 300]], fx: {} }];
}
// Build 734 (MOD build 1): eight LFOs on a track, RATE SYNC | LINES (rm 1 + ln). Values are what the page's normSong keeps (integers, ln 1-256), since the
// page's makeSeq reads them as they are while native clamps / rounds them like normSong. Eight on track 0 (two share a target), more on 1 and the master.
function lfo8(j, lpb) {
  const S = j.song; S.lpb = lpb; perform(j); const P = S.perf;
  P.lfo = {
    0: [{ id: 'vol:0', sh: 0, rt: 3, dp: 80 }, { id: 'pan:0', sh: 1, rt: 4, dp: 120, rm: 1, ln: 16 }, { id: 'vol:0', sh: 2, rt: 5, dp: 60, rm: 1, ln: 3 }, { id: 'cut:0', sh: 4, rt: 2, dp: 100, rm: 1, ln: 8 },
      { id: 'res:0', sh: 5, rt: 1, dp: 255, rm: 1, ln: 256 }, { id: 'pan:0', sh: 0, rt: 6, dp: 90, rm: 1, ln: 1 }, { id: 'dec:0', sh: 3, rt: 7, dp: 140 }, { id: 'env:0', sh: 1, rt: 3, dp: 100, rm: 1, ln: 24, }],
    1: [{ id: 'pan:1', sh: 3, rt: 5, dp: 200, rm: 1, ln: 12 }, { id: 'fx:1:2:0', sh: 4, rt: 1, dp: 60 }, { id: 'pan:1', sh: 0, rt: 0, dp: 30, ln: 5 }],
    32: [{ id: 'vol:32', sh: 0, rt: 2, dp: 40, rm: 1, ln: 32 }, { id: 'fx:32:1:1', sh: 1, rt: 5, dp: 120 }] };
}
// Build 735 (MOD build 2): MODE (md 1 one-shot), TRIG (tm 1 Note, tf 1 only when FINISHED, tm 2 Command), PHASE (ph 1 FREE) on eight LFOs of track 0, more elsewhere,
// the notes of ELECTRO's own phrases as the Note trigger, and RLF / LD1-LD8 sprinkled into the free command columns.
function lfoB2(j, lpb, seed, dens = 0.5, pool = ['RLF', ...LDN]) {
  const S = j.song; S.lpb = lpb; perform(j);
  S.perf.lfo = {
    0: [{ id: 'vol:0', sh: 0, rt: 3, dp: 80, md: 1 }, { id: 'pan:0', sh: 2, rt: 4, dp: 120, tm: 1 }, { id: 'pan:0', sh: 1, rt: 2, dp: 90, tm: 1, tf: 1, rm: 1, ln: 8 }, { id: 'cut:0', sh: 4, rt: 2, dp: 100, tm: 2 },
      { id: 'res:0', sh: 5, rt: 1, dp: 255, md: 1, tm: 1 }, { id: 'dec:0', sh: 3, rt: 7, dp: 140, tm: 1, ph: 1 }, { id: 'env:0', sh: 2, rt: 3, dp: 100, md: 1, tm: 2, ph: 1 }, { id: 'vol:0', sh: 0, rt: 5, dp: 60, tm: 1, tf: 1, md: 1 }],
    1: [{ id: 'pan:1', sh: 3, rt: 5, dp: 200, tm: 2 }, { id: 'fx:1:2:0', sh: 4, rt: 1, dp: 60, md: 1 }, { id: 'pan:1', sh: 0, rt: 0, dp: 30, ph: 1 }],
    2: [{ id: 'tch:2', sh: 2, rt: 3, dp: 180, tm: 1, md: 1 }, { id: 'pan:2', sh: 1, rt: 4, dp: 100, tm: 2, rm: 1, ln: 12 }],
    12: [{ id: 'vol:12', sh: 1, rt: 4, dp: 100, tm: 1 }, { id: 'cut:12', sh: 0, rt: 3, dp: 90, tm: 2, md: 1 }],
    32: [{ id: 'vol:32', sh: 0, rt: 2, dp: 40, md: 1 }, { id: 'fx:32:1:1', sh: 1, rt: 5, dp: 120, tm: 2 }] };
  if (pool) sprinkle(j, seed, pool, dens);
}
// Build 743 (MOD build 3): drawn shapes. S.lfs = the song's shape library (what normLfs keeps: ids unique, 16..64 values 0..255, sp 1 stepped), `ls` on an LFO names one (sh stays: ignored while the shape
// exists; an ls naming no shape plays Sine). Lengths 16 / 37 / 64, smooth and stepped, loop and one-shot (md 1, holds the last point), a missing shape, junk entries in lfs that both sides skip.
function lfoB3(j, lpb, seed, junk = false) {
  const S = j.song, R = rng(seed + 1000); S.lpb = lpb; perform(j);
  const draw = (n, f) => Array.from({ length: n }, (_, i) => Math.max(0, Math.min(255, Math.round(f(i, n)))));
  S.lfs = [{ id: 0, n: 'Wob', st: draw(16, (i, n) => 127.5 + 127.5 * Math.sin(i / n * 7)) }, { id: 3, n: 'Steps', st: draw(37, () => R() * 255), sp: 1 }, { id: 5, n: 'Long', st: draw(64, () => R() * 255) },
    { id: 9, n: 'Edge', st: [0, 255, 0, 255, 128, 128, 255, 0, 17, 200, 3, 250, 0, 0, 255, 255] }, { id: 12, n: 'Ramp', st: draw(48, (i, n) => i * 255 / (n - 1)), sp: 1 }];
  if (junk) S.lfs.splice(1, 0, null, 7, { id: 'x', st: [1, 2] }, { id: -1, st: [3] }, { id: 21 }, { id: 3, n: 'Dup', st: draw(16, () => 0) });   // normLfs drops these; lfShape skips them
  S.perf.lfo = {
    0: [{ id: 'vol:0', sh: 0, rt: 3, dp: 80, ls: 0 }, { id: 'pan:0', sh: 2, rt: 4, dp: 120, ls: 3 }, { id: 'pan:0', sh: 1, rt: 2, dp: 90, ls: 5, rm: 1, ln: 8 }, { id: 'cut:0', sh: 4, rt: 2, dp: 100, ls: 99 },
      { id: 'res:0', sh: 5, rt: 1, dp: 255, ls: 9, md: 1 }, { id: 'dec:0', sh: 3, rt: 7, dp: 140, ls: 12, md: 1, tm: 1 }, { id: 'env:0', sh: 2, rt: 3, dp: 100, ls: 3, md: 1 }, { id: 'vol:0', sh: 3, rt: 5, dp: 60, ls: 5, tm: 1, tf: 1 }],
    1: [{ id: 'pan:1', sh: 3, rt: 5, dp: 200, ls: 12, tm: 2 }, { id: 'fx:1:2:0', sh: 4, rt: 1, dp: 60, ls: 0, md: 1 }, { id: 'pan:1', sh: 0, rt: 0, dp: 30, ls: 3, ph: 1 }],
    2: [{ id: 'tch:2', sh: 2, rt: 3, dp: 180, ls: 5, tm: 1, md: 1 }, { id: 'pan:2', sh: 1, rt: 4, dp: 100, ls: 1, rm: 1, ln: 12 }, { id: 'vol:2', sh: 2, rt: 4, dp: 90 }],
    12: [{ id: 'vol:12', sh: 1, rt: 4, dp: 100, ls: 9 }, { id: 'cut:12', sh: 0, rt: 3, dp: 90, ls: 0, md: 1 }],
    32: [{ id: 'vol:32', sh: 0, rt: 2, dp: 40, ls: 12 }, { id: 'fx:32:1:1', sh: 1, rt: 5, dp: 120, ls: 5, tm: 2 }] };
}
function instruments(j) {
  const S = j.song; S.insts.forEach((I, i) => { if (i % 3 === 0) I.kf = 1; if (i % 4 === 1) I.hut = 5 + i % 40; if (i % 5 === 2) I.huv = 10 + (i * 7) % 80; if (i % 6 === 3) I.tsp = (i % 7) - 3; });
  S.scale = 5; S.sroot = 3; S.tune = [0, -12.5, 7, 0, 33, -50, 0, 4.25, 0, 0, 18, -3];
  S.smuteM = [1, 3, 9]; S.nmono = 5;
}
function withEndAndJmp(j, jmpRow, to, endRow) {   // a JMP in the master column's phrase at song row jmpRow, an END further on
  const S = j.song, put = (y, cmd, v) => { for (let t = 0; t < 33; t++) { const cid = S.song[y][t], ch = cid >= 0 ? S.chains[cid] : null, pid = ch && ch[0] ? ch[0][0] : -1, ph = pid >= 0 ? S.phrases[pid] : null;
      if (!ph) continue; const np = S.phrases.findIndex((p, i) => i > 300 && !p), c2 = S.chains.findIndex((p, i) => i > 300 && !p);   // its own copies, so other rows keep theirs
      S.phrases[np] = JSON.parse(JSON.stringify(ph)); S.plen[np] = S.plen[pid]; S.plpb[np] = S.plpb[pid]; S.phrases[np][20][6] = FXC.indexOf(cmd); S.phrases[np][20][7] = v;
      S.chains[c2] = JSON.parse(JSON.stringify(ch)); S.chains[c2][0][0] = np; S.song[y][t] = c2; return; } };
  put(jmpRow, 'JMP', to); put(endRow, 'END', 0);
}

// FXS / FXV above a start row: a third of the blocks muted (mute), or taken away (gap: the track is silent there and wakes at its next block; track 1 always plays, so the song goes on)
const FXVP = ['FXS', 'FXV', 'FXV', 'FXV', 'SWP'];
function fxvHoles(j, seed, mute, gap) {
  const S = j.song, R = rng(seed);
  for (let y = 0; y < 16; y++) for (let t = 1; t < 32; t++) { if (mute && R() < 0.33) S.smute[y] = (S.smute[y] || 0) | 1 << t; if (gap && R() < 0.33) S.song[y][t] = -1; }
}

// EVERY SONG ROW PLAYS / LPB IN A TRACK COLUMN / ONE SWING RULE (web S1, S6, S2 + S11, 28 Dec). Sparse rows: some hold one block, every 17th none, the rest about half of theirs, so tracks wait, run ahead, hand
// over to each other and the song wraps on gaps; phrases of odd lengths, chains of up to four of them, SWING on, SWING NOTE b.
function sparse(j, seed, b, pool, dens = 0.35, sw = 66) {
  const S = j.song, R = rng(seed), LENS = [1, 2, 3, 4, 5, 8, 12, 15, 16, 7]; S.swing = sw; S.swingB = b; S.dlen = 6;
  S.phrases.forEach((p, i) => { S.plen[i] = p && p.some(r => r.some(v => v >= 0)) ? LENS[Math.floor(R() * LENS.length)] : S.dlen; });   // (an empty phrase: dlen, as normSong makes it)
  S.chains.forEach(c => { if (!c || !c[0] || c[0][0] < 0) return; for (let q = 1; q < 4 && R() < 0.4; q++) c[q] = [S.phrases[c[0][0] + q] ? c[0][0] + q : c[0][0], q]; });
  for (let y = 0; y < 256; y++) { const r = R(), one = Math.floor(R() * 10); for (let t = 0; t < 33; t++) { const k = R(); if (y > 40 || y % 17 === 16 || (r < 0.4 ? t !== one : k < 0.45)) S.song[y][t] = -1; } }
  for (const y of [0, 9]) S.song[y][2] = S.chains.findIndex(c => c && c[0] && c[0][0] >= 0);   // (the rows the cases start on)
  if (pool) sprinkle(j, seed + 1000, pool, dens);
}
// 8ths and LPB (beta #1095): each phrase gets its own LPB (0: the song's) with chance pp, and every LPB command a value from 0-16 (cmd: 1); the song's LPB too
function lpbMix(j, seed, cmd, pp) {
  const S = j.song, R = rng(seed), L = [0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16], LPBc = FXC.indexOf('LPB'); S.lpb = [2, 3, 4, 5, 8, 12, 16][Math.floor(R() * 7)];
  S.plpb = S.plpb.map(() => R() < pp ? L[1 + Math.floor(R() * (L.length - 1))] : 0);
  if (cmd) S.phrases.forEach(ph => { if (Array.isArray(ph)) ph.forEach(r => { if (Array.isArray(r)) for (const k of [6, 8, 10]) if (r[k] === LPBc) r[k + 1] = L[Math.floor(R() * L.length)]; }); });
}
const FLOW = ['LPB', 'PUL', 'HLD', 'DIR', 'GTO', 'HOP', 'TPO', 'PDL', 'TIC', 'SED', 'TCH', 'CHA', 'NTH'];

// MOD build 4: the master column's own phrase (its own copies, other columns keep theirs) with LS1-LS3 and LD1 on rows spread over the phrase: the master's LFOs (S.perf.lfo[32]) follow
function masterLs(j, seed) {
  const S = j.song, R = rng(seed), vals = [0, 3, 16, 19, 25, 6, 99, 21, 255];
  for (let y = 0; y < S.song.length; y++) { const src = S.song[y][0], ch0 = src >= 0 ? S.chains[src] : null, pid = ch0 && ch0[0] ? ch0[0][0] : -1; if (pid < 0) continue;
    const np = S.phrases.findIndex((p, i) => i > 300 && !p), c2 = S.chains.findIndex((p, i) => i > 300 && !p);
    const ph = S.phrases[np] = JSON.parse(JSON.stringify(S.phrases[pid])); S.plen[np] = S.plen[pid]; S.plpb[np] = S.plpb[pid];
    ph.forEach((r, i) => { if (!Array.isArray(r)) return; r[0] = -1; r[1] = -1; r[2] = -1; r[3] = -1; r[4] = -1; r[5] = -1; r[6] = -1; r[7] = -1; r[8] = -1; r[9] = -1; r[10] = -1; r[11] = -1;
      if (i % 3 === 1) { const c = ['LS1', 'LS2', 'LS3', 'LD1', 'RLF'][Math.floor(R() * 5)]; r[6] = FXC.indexOf(c); r[7] = c[0] === 'L' && c[1] === 'S' ? vals[Math.floor(R() * vals.length)] : Math.floor(R() * 256); } });
    S.chains[c2] = JSON.parse(JSON.stringify(ch0)); S.chains[c2][0][0] = np; S.song[y][32] = c2; }
}

// JMP / END AND CONDITIONS (web S7, 28 Dec): JMP (to rows 0-11) or now and then END on phrase rows, with PRB / NTH / CHA / CND and their neighbours (SPK, PUL, HLD, RST, SED, TCH, REP, RND) beside it
function jmpCond(j, seed, dens, endP = 0.1) {
  const S = j.song, R = rng(seed), C = ['PRB', 'NTH', 'CHA', 'CND', 'CND', 'NTH', 'PRB', 'SPK', 'PUL', 'HLD', 'RST', 'SED', 'TCH', 'REP', 'RND'];
  const val = c => { const r = Math.floor(R() * 256); return c === 'JMP' ? r % 12 : c === 'END' ? 0 : c === 'PRB' || c === 'CHA' || c === 'TCH' ? [0, 64, 128, 200, 255][r % 5] : c === 'NTH' ? ((r % 4 + 1) << 4) | ((r >> 2) % 4 + 1)
    : c === 'CND' ? ((r & 3) << 4) | (r >> 4) % 10 : c === 'SPK' ? r % 3 : c === 'PUL' || c === 'HLD' ? ((r & 1) << 4) | (2 + r % 3) : c === 'RST' ? r % 2 : c === 'SED' ? r % 6 : r; };
  S.phrases.forEach(ph => { if (!Array.isArray(ph)) return; ph.forEach(r => { if (!Array.isArray(r) || R() > dens) return;
    const ks = [6, 8, 10].sort(() => R() - 0.5), jc = R() < endP ? 'END' : 'JMP'; r[ks[0]] = FXC.indexOf(jc); r[ks[0] + 1] = val(jc);
    for (const k of ks.slice(1)) if (R() < 0.75){ const c = C[Math.floor(R() * C.length)]; r[k] = FXC.indexOf(c); r[k + 1] = val(c); } }); });
}
const mk = (id, edit, extra = {}) => ({ id, edit, ...extra });
const CASES = [
  mk('x-all', j => { sprinkle(j, 11, NOTEY); }),
  mk('x-all-steer', j => { instruments(j); sprinkle(j, 12, ALL, 0.5); }, { max: 2500 }),
  mk('x-perf', j => { perform(j); instruments(j); sprinkle(j, 13, ['XFD', 'MAC', 'LK1', 'LK2', 'LK3', 'LK4', 'PRT', 'CUT', 'RES', 'DEC', 'ATK', 'REL', 'TCH', 'CHA', 'FXV', 'FXS', 'CND', 'NTH', 'VOL', 'INS', 'SED', 'CHD', 'SKP', 'PRB', 'ONE'], 0.7); }),
  mk('x-perf-plain', j => { perform(j); }),
  mk('x-perf-live', j => { perform(j); sprinkle(j, 14, NOTEY, 0.3); }, { opt: { once: false, live: true }, max: 2600 }),
  mk('x-wrap', j => { sprinkle(j, 15, ['DIR', 'HOP', 'GRV', 'GGR', 'TIC', 'NTH', 'CND', 'REP', 'RND', 'RNL', 'ARP', 'ARC', 'RET', 'RTV', 'NUD', 'DEL'], 0.5); }, { opt: { once: false }, max: 3000 }),
  mk('x-mid', j => { instruments(j); sprinkle(j, 16, ['SED', 'TCH', 'SKP', 'CHD', 'CHA', 'PRB', 'RND', 'ONE', 'DIR', 'ARC', 'ARP'], 0.8); }, { opt: { row: 14 } }),
  mk('x-seed', j => { sprinkle(j, 17, ['TCH', 'CHA', 'PRB', 'CHD', 'SKP', 'CND'], 0.8); }, { opt: { seed: 123456789, row: 3 } }),
  // n1/render-seed: o.seed also seeds the old stream (the JS makeSeq's rbase; C++ SeqOpts.seedRand): RND / RNL / ONE / NTH / DIR / ARC draw from it; with SED mixed in (SED 00 hands back to the render's stream)
  mk('x-seed-rand', j => { sprinkle(j, 31, ['RND', 'RNL', 'ONE', 'NTH', 'DIR', 'ARC', 'CHA', 'PRB'], 0.8); }, { opt: { seed: 2718281828 } }),
  mk('x-seed-rand-sed', j => { sprinkle(j, 32, ['RND', 'RNL', 'ONE', 'SED', 'ARC', 'NTH', 'CHA'], 0.8); }, { opt: { seed: 7, row: 2 } }),
  mk('x-jmp', j => { withEndAndJmp(j, 6, 2, 30); sprinkle(j, 18, ['NTH', 'CND', 'CHA', 'TCH', 'CUT', 'SED'], 0.5); }, { opt: { once: false }, max: 1500 }),
  mk('x-jmp-once', j => { withEndAndJmp(j, 6, 12, 20); }),
  mk('x-jmp-back-once', j => { withEndAndJmp(j, 6, 2, 30); }),
  mk('x-at', j => { sprinkle(j, 25, ['LPB', 'TCH', 'NTH'], 0.1); }, { opt: j => { const S = j.song, q = (t, row, step) => { const c = S.chains[S.song[row][t]]; return { row, cr: 0, phrase: c ? c[0][0] : -1, step }; };
      const at = new Array(33).fill(null); at[0] = q(0, 4, 5); at[1] = q(1, 4, 9); at[2] = q(2, 5, 3); at[4] = q(4, 3, 30); at[8] = q(8, 6, 0); at[6] = { row: 300, cr: 0, phrase: 1, step: 0 }; at[32] = q(32, 5, 2); return { row: 4, once: false, at, atRef: 0 }; }, max: 900 }),
  mk('x-only', j => { perform(j); }, { opt: { only: [0, 2, 4, 8], once: false }, max: 1500 }),
  mk('x-loop', j => { sprinkle(j, 19, ALL, 0.4); }, { opt: { loop: { y0: 2, y1: 11 } }, max: 1500 }),
  // build 734: RATE LINES (lfoBpc)
  mk('x-lfo8-lpb4', j => { lfo8(j, 4); }, { max: 1500 }),
  mk('x-lfo8-lpb8', j => { lfo8(j, 8); }, { max: 1500 }),
  mk('x-lfo8-lpbcmd', j => { lfo8(j, 8); sprinkle(j, 31, ['LPB', 'TPO'], 0.4); }, { opt: { once: false }, max: 2500 }),
  mk('x-lfo8-live', j => { lfo8(j, 4); }, { opt: { once: false, live: true }, max: 2600 }),
  // build 735 (MOD build 2): the page's core with lfoVal / lfNote / lfCmd 
  mk('x-lfob2-lpb4', j => { lfoB2(j, 4, 41); }, { max: 1500 }),
  mk('x-lfob2-lpb8', j => { lfoB2(j, 8, 42, 0.8); }, { max: 1500 }),
  mk('x-lfob2-notes', j => { lfoB2(j, 4, 0, 0, null); }, { max: 1500 }),
  mk('x-lfob2-mid', j => { lfoB2(j, 4, 43); }, { opt: { row: 14 }, max: 1500 }),
  mk('x-lfob2-lpbcmd', j => { lfoB2(j, 8, 44); sprinkle(j, 45, ['LPB', 'TPO', 'PDL'], 0.4); }, { opt: { once: false }, max: 2500 }),
  mk('x-lfob2-hut', j => { instruments(j); lfoB2(j, 4, 47, 0.3); sprinkle(j, 48, ['NUD', 'DEL', 'GRV', 'GGR', 'RET'], 0.7); }, { max: 1500 }),
  mk('x-lfob2-hut-live', j => { instruments(j); lfoB2(j, 8, 49, 0.3); sprinkle(j, 50, ['NUD', 'DEL', 'GRV'], 0.8); }, { opt: { once: false, live: true }, max: 2000 }),
  // build 736 (PHASE FREE): opt.freeBt is the live host's persistent clock (beats at bt 0); a FREE loop runs on it, nothing else does
  mk('x-lfob2-free', j => { lfoB2(j, 4, 51); }, { opt: { freeBt: 5.375 }, max: 1500 }),
  mk('x-lfob2-free-mid', j => { lfoB2(j, 8, 52); }, { opt: { freeBt: 123.0625, row: 14 }, max: 1500 }),
  mk('x-lfob2-free-live', j => { lfoB2(j, 4, 53, 0.7); }, { opt: { once: false, live: true, freeBt: 0.4375 }, max: 2600 }),
  mk('x-lfob2-live', j => { lfoB2(j, 4, 46, 0.7); }, { opt: { once: false, live: true }, max: 2600 }),
  // build 743 (MOD build 3): drawn shapes (S.lfs, `ls` on an LFO); the page's core with lfoDraw / lfShape 
  mk('x-lfob3-lpb4', j => { lfoB3(j, 4, 61); }, { max: 1500 }),
  mk('x-lfob3-lpb8', j => { lfoB3(j, 8, 62); sprinkle(j, 63, ['RLF', ...LDN], 0.6); }, { max: 1500 }),
  mk('x-lfob3-junk', j => { lfoB3(j, 4, 64, true); }, { max: 1500 }),
  mk('x-lfob3-mid', j => { lfoB3(j, 4, 65); sprinkle(j, 66, ['RLF', ...LDN], 0.5); }, { opt: { row: 14 }, max: 1500 }),
  mk('x-lfob3-hut', j => { instruments(j); lfoB3(j, 4, 67); sprinkle(j, 68, ['NUD', 'DEL', 'GRV', 'RLF'], 0.6); }, { max: 1500 }),
  mk('x-lfob3-free-live', j => { lfoB3(j, 4, 69); }, { opt: { once: false, live: true, freeBt: 0.4375 }, max: 2600 }),
  // build 744 (MOD build 4): LS1-LS8, a shape picked from a row (k 2 events, os in lfoVal); the page's core 
  mk('x-lfob4-stock', j => { lfoB3(j, 4, 71); sprinkle(j, 72, ['LS1', 'LS2', 'LS3', 'LS4'], 0.5, [0, 1, 2, 3, 4, 5]); }, { max: 1500 }),
  mk('x-lfob4-lib', j => { lfoB3(j, 4, 73); sprinkle(j, 74, LSN, 0.5, [16, 19, 21, 25, 28]); }, { max: 1500 }),
  mk('x-lfob4-missing', j => { lfoB3(j, 8, 75); sprinkle(j, 76, LSN, 0.5, [17, 18, 99, 255, 20]); }, { max: 1500 }),
  mk('x-lfob4-ignored', j => { lfoB3(j, 4, 77); sprinkle(j, 78, LSN, 0.6, [6, 7, 9, 12, 15]); }, { max: 1500 }),
  mk('x-lfob4-master', j => { lfoB3(j, 4, 79); const S = j.song; S.perf.lfo[32] = [{ id: 'vol:32', sh: 2, rt: 3, dp: 100 }, { id: 'fx:32:1:1', sh: 1, rt: 4, dp: 120, ls: 5 }, { id: 'vol:32', sh: 0, rt: 2, dp: 60, tm: 1 }]; masterLs(j, 80); }, { max: 1500 }),
  // a pick, then the song restarts (once: false, live: the page and native both wrap / replay): the shapes go back to each LFO's own after STOP / a new run (mid row start = a new run)
  mk('x-lfob4-restart', j => { lfoB3(j, 4, 81); sprinkle(j, 82, LSN, 0.4); }, { opt: { once: false }, max: 2600 }),
  mk('x-lfob4-restart-mid', j => { lfoB3(j, 4, 83); sprinkle(j, 84, LSN, 0.5); }, { opt: { row: 14 }, max: 1500 }),
  mk('x-lfob4-together', j => { lfoB3(j, 8, 85); sprinkle(j, 86, ['RLF', ...LDN, ...LSN], 0.7); }, { max: 1500 }),
  mk('x-lfob4-together-live', j => { instruments(j); lfoB2(j, 4, 87, 0.5); sprinkle(j, 88, [...LSN, 'RLF', 'NUD', 'DEL', 'GRV', ...LDN], 0.8); }, { opt: { once: false, live: true, freeBt: 0.4375 }, max: 2600 }),
  // FXS / FXV carry over to a start below the top (22 Dec): opt.chaseFx runs the chase first on both sides (the page's chaseEvs loop with fxOut / seq_chase_fx) and starts the sequencer with
  // what it found. The commands are the ones the change reads, with the chance commands that decide whether an FXV runs.
  mk('x-fxv-mid', j => { sprinkle(j, 91, ['FXS', 'FXV', 'FXV', 'SWP', 'NTH', 'CHA'], 0.8); }, { opt: { row: 9, chaseFx: true }, max: 1500 }),
  mk('x-fxv-mid-seed', j => { sprinkle(j, 92, ['FXS', 'FXV', 'FXV', 'FXV', 'SWP', 'PRB', 'CND'], 0.9); }, { opt: { row: 14, seed: 4242, chaseFx: true }, max: 1500 }),
  mk('x-fxv-mid-live', j => { sprinkle(j, 93, ['FXS', 'FXV', 'FXV', 'SWP', 'TVL', 'TPN'], 0.7); }, { opt: { row: 5, once: false, live: true, chaseFx: true }, max: 2000 }),
  // (review of #980) the value last sent and the sweep start are two things: muted blocks (their FXV is not sent, their sweep starts count), gaps (a woken track has none), a JMP over the start row
  mk('x-fxv-muted', j => { sprinkle(j, 94, FXVP, 0.9); fxvHoles(j, 95, true, false); }, { opt: { row: 9, chaseFx: true }, max: 1500 }),
  mk('x-fxv-gaps', j => { sprinkle(j, 96, FXVP, 0.9); fxvHoles(j, 97, false, true); }, { opt: { row: 9, chaseFx: true }, max: 1500 }),
  mk('x-fxv-gaps-live', j => { sprinkle(j, 98, FXVP, 0.9); fxvHoles(j, 99, true, true); }, { opt: { row: 6, once: false, live: true, chaseFx: true }, max: 2000 }),
  mk('x-fxv-jmp', j => { sprinkle(j, 100, FXVP, 0.9); fxvHoles(j, 101, true, false); withEndAndJmp(j, 4, 7, 14); }, { opt: { row: 7, chaseFx: true }, max: 1500 }),
  mk('x-fxv-top', j => { sprinkle(j, 91, ['FXS', 'FXV', 'FXV', 'SWP', 'NTH', 'CHA'], 0.8); }, { max: 1500 }),
  // web S1, S6, S2 + S11 (28 Dec): see sparse()
  mk('x-relay', j => { sparse(j, 201, 2, null); }, {}),
  mk('x-relay-live', j => { sparse(j, 202, 2, null, 0, 50); }, { opt: { once: false, live: true }, max: 2500 }),
  mk('x-relay-flow', j => { sparse(j, 203, 3, FLOW); }, { max: 2500 }),
  mk('x-relay-flow-live', j => { sparse(j, 204, 5, FLOW); }, { opt: { once: false, live: true }, max: 2500 }),
  mk('x-relay-mid', j => { sparse(j, 205, 1, FLOW); }, { opt: { row: 9, once: false, live: true }, max: 1500 }),
  mk('x-relay-only', j => { sparse(j, 206, 2, null); }, { opt: { only: [1, 2, 3, 32], once: false, live: true }, max: 1500 }),
  mk('x-relay-loop', j => { sparse(j, 207, 4, FLOW); }, { opt: { row: 2, loop: { y0: 2, y1: 9 }, once: false }, max: 1500 }),
  mk('x-relay-loop-live', j => { sparse(j, 208, 6, FLOW); }, { opt: { row: 3, loop: { y0: 3, y1: 6 }, once: false, live: true }, max: 1500 }),
  mk('x-relay-loop-once', j => { sparse(j, 209, 7, null); }, { opt: { row: 1, loop: { y0: 1, y1: 9 }, once: true }, max: 1500 }),
  mk('x-relay-lpb', j => { sparse(j, 210, 2, ['LPB', 'LPB', 'RLF', 'TPO'], 0.5, 50); }, { opt: { once: false, live: true }, max: 1500 }),
  ...[1, 2, 3, 4, 5, 6, 7].flatMap(b => [
    mk('x-swing-song-' + b, j => { sparse(j, 220 + b, b, ['PUL', 'HLD', 'DIR', 'GTO', 'HOP'], 0.15); }, { opt: { once: false }, max: 700 }),
    mk('x-swing-sect-' + b, j => { sparse(j, 230 + b, b, ['PUL', 'HLD', 'DIR', 'GTO', 'HOP'], 0.2); j.song.chains[0] = [[1, 0], [2, 0], [5, 0], [9, 0]]; }, { mode: 'sect', opt: { sect: 0, track: 0, once: false, ...(b % 2 ? { loop: { y0: 1, y1: 2 } } : {}) }, max: 300 }),
    mk('x-swing-phrase-' + b, j => { sparse(j, 240 + b, b, ['PUL', 'HLD', 'DIR', 'GTO', 'HOP'], 0.2); j.song.phrases[9] = j.song.phrases.reduce((a, p) => p && p.filter(r => r[0] >= 0).length > a.filter(r => r[0] >= 0).length ? p : a, []); j.song.plen[9] = 9 + b; }, { mode: 'phrase', opt: { phrase: 9, track: 0, once: false, ...(b % 2 ? { loop: { y0: b % 3, y1: 4 + b } } : {}) }, max: 300 })]),
  // SWING NOTE 8ths (29 Dec): two steps long, two short. Plain and with the flow commands, a start below the top, a LOOP from a short pair, live, SWING 75
  mk('x-swing8-song', j => { sparse(j, 251, 1, null); }, { opt: { once: false }, max: 1500 }),
  mk('x-swing8-flow-live', j => { sparse(j, 252, 1, FLOW, 0.35, 75); }, { opt: { once: false, live: true }, max: 2500 }),
  mk('x-swing8-mid', j => { sparse(j, 253, 1, ['NUD', 'DEL', 'RET', 'GRV', 'KIL', 'OFF'], 0.4); }, { opt: { row: 9, once: false }, max: 1500 }),
  mk('x-swing8-loop', j => { sparse(j, 254, 1, ['PUL', 'HLD', 'DIR'], 0.15); }, { opt: { row: 1, loop: { y0: 1, y1: 6 }, once: false, live: true }, max: 1500 }),
  mk('x-swing8-phrase-loop', j => { sparse(j, 255, 1, null); j.song.phrases[9] = j.song.phrases.reduce((a, p) => p && p.filter(r => r[0] >= 0).length > a.filter(r => r[0] >= 0).length ? p : a, []); j.song.plen[9] = 15; }, { mode: 'phrase', opt: { phrase: 9, track: 0, once: false, loop: { y0: 2, y1: 11 } }, max: 300 }),
  // SWING NOTE 8ths FOLLOW THE LPB (beta #1095, 29 Dec): half a beat long, half short at the song's LPB 2, 3, 4, 5, 8, 12, 16, each phrase its own LPB, LPB commands inside a beat (values 0-16)
  ...[2, 3, 4, 5, 8, 12, 16].map(l => mk('x-swing8-lpb' + l, j => { sparse(j, 260 + l, 1, ['PUL', 'HLD', 'DIR', 'GTO'], 0.12); j.song.lpb = l; j.song.plpb = j.song.plpb.map(() => 0); }, { opt: { once: false }, max: 1500 })),
  mk('x-swing8-plpb', j => { sparse(j, 281, 1, null); lpbMix(j, 282, 0, 1); }, { opt: { once: false }, max: 2000 }),
  mk('x-swing8-lpbcmd', j => { sparse(j, 283, 1, ['LPB', 'LPB', 'LPB', 'PUL', 'HLD', 'TPO'], 0.4); lpbMix(j, 284, 1, 0.5); }, { opt: { once: false }, max: 2500 }),
  mk('x-swing8-lpbcmd-live', j => { sparse(j, 285, 1, ['LPB', 'LPB', ...FLOW], 0.4, 75); lpbMix(j, 286, 1, 0.5); }, { opt: { once: false, live: true }, max: 2500 }),
  mk('x-swing8-lpbcmd-sect', j => { sparse(j, 287, 1, ['LPB', 'LPB', 'HLD', 'DIR'], 0.4); lpbMix(j, 288, 1, 0.7); j.song.chains[0] = [[1, 0], [2, 0], [5, 0], [9, 0]]; }, { mode: 'sect', opt: { sect: 0, track: 0, once: false, loop: { y0: 1, y1: 2 } }, max: 400 }),
  mk('x-swing8-lpbcmd-phrase', j => { sparse(j, 289, 1, ['LPB', 'LPB', 'PUL'], 0.5); lpbMix(j, 290, 1, 0.7); j.song.phrases[9] = j.song.phrases.reduce((a, p) => p && p.filter(r => r[0] >= 0).length > a.filter(r => r[0] >= 0).length ? p : a, []); j.song.plen[9] = 13; }, { mode: 'phrase', opt: { phrase: 9, track: 0, once: false, loop: { y0: 3, y1: 10 } }, max: 400 }),
  // THE BEAT CLOCK ACROSS A TPO (web S5, 28 Dec): the beat events, the LFOs and the FREE clock count each stretch at the tempo its step was timed with
  mk('x-tpo-beat', j => { lfoB2(j, 4, 301, 0.3); sprinkle(j, 302, ['TPO', 'TPO', 'TPO', 'LPB', 'PDL'], 0.4); }, { opt: { once: false }, max: 2000 }),
  mk('x-tpo-free-live', j => { lfoB3(j, 8, 303); sprinkle(j, 304, ['TPO', 'TPO', 'RLF', 'LD1'], 0.5); }, { opt: { once: false, live: true, freeBt: 3.25 }, max: 2000 }),
  // HOP / GTO ON AN HLD ROW (web S8, 28 Dec): kept from the row's one read, done when the hold ends
  mk('x-hld-hop', j => { sparse(j, 311, 2, ['HLD', 'HLD', 'HOP', 'GTO', 'PUL', 'PRB', 'DIR'], 0.5, 50); }, { opt: { once: false }, max: 1500 }),
  mk('x-hld-hop-live', j => { sprinkle(j, 312, ['HLD', 'HLD', 'HOP', 'GTO', 'PUL', 'NTH', 'CHA'], 0.6); }, { opt: { once: false, live: true }, max: 2000 }),
  mk('x-hld-hop-phrase', j => { sprinkle(j, 313, ['HLD', 'HOP', 'GTO', 'PUL', 'DIR'], 0.8); }, { mode: 'phrase', opt: { phrase: 9, track: 9, once: false }, max: 600 }),
  // TIC UNDER A GROOVE (web F4, 29 Dec): read for every row due now before any track is sized and before GGR
  mk('x-tic-groove', j => { sprinkle(j, 321, ['TIC', 'TIC', 'GGR', 'GGR', 'GRV', 'TPO'], 0.4); }, { opt: { once: false }, max: 2000 }),
  mk('x-tic-groove-live', j => { sparse(j, 322, 3, ['TIC', 'GGR', 'GRV', 'HLD', 'PUL', 'LPB'], 0.5, 60); }, { opt: { once: false, live: true }, max: 1500 }),
  mk('x-tic-groove-sect', j => { sprinkle(j, 323, ['TIC', 'GGR', 'GRV', 'DIR'], 0.7); }, { mode: 'sect', opt: { sect: 4, track: 8, once: false }, max: 600 }),
  // JMP / END AND CONDITIONS (web S7, 28 Dec): the jump decided by the row's PRB / NTH / CHA / CND with the note's rolls; its pass counts across jumps; RST; PUL / HLD repeats
  mk('x-jmp-cond', j => { jmpCond(j, 331, 0.06); }, { opt: { once: false }, max: 2000 }),
  mk('x-jmp-cond-seed', j => { jmpCond(j, 332, 0.08); sprinkle(j, 333, ['CHA', 'TCH', 'NTH', 'CND'], 0.3); }, { opt: { once: false, seed: 99, row: 3 }, max: 2000 }),
  mk('x-jmp-cond-live', j => { instruments(j); jmpCond(j, 334, 0.05, 0.05); }, { opt: { once: false, live: true }, max: 2000 }),
  mk('x-jmp-cond-mid', j => { jmpCond(j, 335, 0.04, 0.05); sprinkle(j, 338, ['FXS', 'FXV', 'TPO', 'INS'], 0.3); }, { opt: { row: 6, once: false, chaseFx: true }, max: 2000 }),
  mk('x-jmp-cond-sparse', j => { sparse(j, 336, 2, null); jmpCond(j, 337, 0.1); }, { opt: { once: false, live: true }, max: 1500 }),
  // CHASE OF THE RUNNING STATE (web S4, 28 Dec): a start below the top takes the TPO, TIC, LPB, GGR / GRV and each track's last instrument the rows above set (chaseFx hands st0 on in both)
  mk('x-chase-state', j => { sprinkle(j, 341, ['TPO', 'TIC', 'LPB', 'GGR', 'GRV', 'INS', 'TPO'], 0.3); }, { opt: { row: 9, chaseFx: true }, max: 1500 }),
  mk('x-chase-state-live', j => { instruments(j); sprinkle(j, 342, ['TPO', 'TIC', 'GGR', 'GRV', 'INS', 'NTH', 'CHA'], 0.3); }, { opt: { row: 14, once: false, live: true, chaseFx: true }, max: 2000 }),
  mk('x-chase-state-jmp', j => { sprinkle(j, 343, ['TPO', 'LPB', 'GRV', 'INS'], 0.3); withEndAndJmp(j, 4, 7, 14); }, { opt: { row: 7, chaseFx: true }, max: 1500 }),
  mk('x-chase-state-at', j => { sprinkle(j, 344, ['TPO', 'GRV', 'GGR', 'INS', 'TIC'], 0.2); }, { opt: j => { const S = j.song, q = (t, row, step) => { const c = S.chains[S.song[row][t]]; return { row, cr: 0, phrase: c ? c[0][0] : -1, step }; };
      const at = new Array(33).fill(null); at[0] = q(0, 4, 5); at[1] = q(1, 4, 9); at[2] = q(2, 5, 3); at[8] = q(8, 6, 0); at[32] = q(32, 5, 2); return { row: 4, once: false, at, atRef: 0, chaseFx: true }; }, max: 1500 }),
  mk('x-vtrk', j => { sprinkle(j, 20, NOTEY, 0.2); }, { vars: { vtrk: true } }),
  mk('x-sect', j => { perform(j); sprinkle(j, 21, ALL, 0.5); }, { mode: 'sect', opt: { sect: 4, track: 8, once: false }, max: 700 }),
  mk('x-sect-loop', j => { sprinkle(j, 22, NOTEY, 0.5); }, { mode: 'sect', opt: { sect: 0, track: 0, loop: { y0: 0, y1: 2 } }, max: 500 }),
  mk('x-phrase', j => { perform(j); sprinkle(j, 23, ALL, 0.7); }, { mode: 'phrase', opt: { phrase: 9, track: 9, once: false }, max: 700 }),
  mk('x-phrase-loop', j => { sprinkle(j, 24, ['DIR', 'HOP', 'NTH', 'CND', 'RND', 'ARP', 'TIC', 'GRV'], 0.9); }, { mode: 'phrase', opt: { phrase: 3, track: 2, loop: { y0: 4, y1: 13 } }, max: 600 }),
];

let bad = 0;
for (const C of CASES) {
  if (onlyId && C.id !== onlyId) continue;
  const j = base(); C.edit(j); if (typeof C.opt === 'function') C.opt = C.opt(j);
  const songFile = path.join(out, C.id + '.thunder'); fs.writeFileSync(songFile, JSON.stringify(j));
  const cf = path.join(out, C.id + '.case.json');
  fs.writeFileSync(cf, JSON.stringify({ id: C.id, full: true, file: songFile, mode: C.mode || 'song', opt: C.opt || {}, max: C.max || 0, vars: { vtrk: false, NSLOT: 16, TFX: tfxOf(j), ...(C.vars || {}) } }));
  const js = execFileSync(process.execPath, [path.join(here, 'seq-dump.mjs'), '--case', cf, out], { encoding: 'utf8' }).trim();
  if (!exe) { console.log(js); continue; }
  const r = spawnSync(exe, ['--case', cf, out], { encoding: 'utf8' });
  if (r.status !== 0) { bad++; console.log('FAIL ' + C.id + '\n  JS: ' + js + '\n' + (r.stdout || '').slice(0, 6000) + (r.stderr || '').slice(0, 2000)); }
  else console.log(r.stdout.trim() + '   [' + js.replace(/^[^,]*, sha256 [0-9a-f]*, /, '') + ']');
}
console.log(bad ? `seq_extra: ${bad} case(s) differ` : 'seq_extra: every case equal');
process.exit(bad ? 1 : 0);
