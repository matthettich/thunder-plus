'use strict';
// Tiny hand-made fixtures for tests/fm-import.test.js (built in code: no third-party patch data is committed).
const enc = s => Uint8Array.from(Buffer.from(s, 'latin1'));
const cat = (...a) => { const o = []; for (const x of a) o.push(...x); return Uint8Array.from(o); };
const pad = (s, n) => { const o = new Array(n).fill(0); for (let i = 0; i < Math.min(n - 1, s.length); i++) o[i] = s.charCodeAt(i); return o; };
// hardware-order operators: [mul, dt(0..6, 3 = none), tl, rs, ar, dr, d2r, rr, sl, ssg]
const HW = [[1, 3, 20, 1, 31, 10, 4, 7, 5, 0], [2, 4, 30, 0, 28, 8, 3, 6, 4, 0], [3, 2, 40, 2, 25, 6, 2, 5, 3, 8], [4, 6, 0, 3, 20, 4, 1, 4, 2, 14]];
const tfi = () => Uint8Array.from([5, 6, ...HW.flat()]);
const dmp = () => { const o = [11, 2, 1, 3, 6, 4, 2]; for (const [mul, dt, tl, rs, ar, dr, d2r, rr, sl, ssg] of HW) o.push(mul, tl, ar, dr, sl, rr, 1, rs, dt, d2r, ssg); return Uint8Array.from(o); };
const vopm = () => enc(`//VOPM tone data\n@:0 Test Voice\nLFO: 100 20 30 2 5\nCH: 64 6 4 1 2 120 1\nM1: 31 10 4 7 5 20 1 3 5 1 1\nC1: 28 8 3 6 4 30 0 2 2 2 0\nM2: 25 6 2 5 3 40 2 1 7 0 0\nC2: 20 4 1 4 2 0 3 4 1 3 1\n@:1 Second\nLFO: 0 0 0 0 0\nCH: 64 0 7 0 0 120 0\nM1: 31 0 0 0 0 0 0 1 0 0 0\nC1: 31 0 0 0 0 0 0 1 0 0 0\nM2: 31 0 0 0 0 0 0 1 0 0 0\nC2: 31 0 0 0 0 0 0 1 0 0 0\n`);
// MEGAfm NRPN dump: values are the firmware's 0..255 fader values
const syxPreset = (vals, cmd = 0x5C) => { const m = [0xF0, 0, 0x21, 0x44, cmd, 0]; for (const [n, v] of vals) m.push(n >> 7, n & 127, v >> 7, v & 127); m.push(0xF7); return m; };
const MEGA_VALS = [[231, 4 << 5], [230, 6 << 5], [2000, 3 << 5], [2001, 5 << 4], [2002, 200], [2003, 240], [2004, 100], [2005, 64], [2006, 32], [2007, 160], [2008, 1], [2009, 2 << 6],
  [3000, 6 << 5], [3001, 1 << 4], [3002, 255], [3003, 255], [3004, 0], [3005, 0], [3006, 0], [3007, 255], [3008, 2], [3009, 1 << 6], [502, 128], [501, 100]];
const megafm = () => Uint8Array.from(syxPreset(MEGA_VALS));
const megafmLegacy = () => { const p = new Array(79).fill(0); const set = (i, v) => { p[i] = v; };
  // block 0 = OP1
  set(0, (3 << 4) | 5); set(1, 100); set(2, (2 << 6) | 30); set(3, 12); set(4, 8); set(5, (10 << 4) | 9); set(30, 4); set(31, 6);
  // block 1 = OP3 (rate scaling here belongs to OP2), block 2 = OP2 (its rate scaling belongs to OP3)
  set(6, (1 << 4) | 2); set(7, 60); set(8, (1 << 6) | 25); set(9, 3); set(10, 2); set(11, 0x11);
  set(12, (6 << 4) | 4); set(13, 90); set(14, (3 << 6) | (1 << 5) | 20); set(15, 6); set(16, 5); set(17, 0x77);
  set(18, 1); set(19, 127); set(20, 31); set(21, 0); set(22, 0); set(23, 0);
  const m = [0xF0, 0x64]; for (const v of p) m.push(v & 127, v > 127 ? 1 : 0); m.push(0xF7); return Uint8Array.from(m); };
const wopnIns = (name, o = {}) => { const b = new Array(69).fill(0); b.splice(0, 32, ...pad(name, 32)); b[32] = 0; b[33] = 5; b[35] = (6 << 3) | 4; b[36] = (2 << 4) | 3;
  HW.forEach(([mul, dt, tl, rs, ar, dr, d2r, rr, sl, ssg], k) => { const q = 37 + k * 7; const dtr = [7, 6, 5, 0, 1, 2, 3][dt]; b[q] = (dtr << 4) | mul; b[q + 1] = tl; b[q + 2] = (rs << 6) | ar; b[q + 3] = (k === 1 ? 0x80 : 0) | dr; b[q + 4] = d2r; b[q + 5] = (sl << 4) | rr; b[q + 6] = ssg; });
  b[65] = 0; b[66] = o.blank ? 0 : 200; b[67] = 0; b[68] = o.blank ? 0 : 10; return b; };
const wopn = () => { const out = [...pad('WOPN2-B2NK', 11), 2, 0, 0, 1, 0, 1, 0x0B, ...pad('Melo', 32), 0, 0, ...pad('Perc', 32), 0, 0];
  for (let bk = 0; bk < 2; bk++) for (let i = 0; i < 128; i++) out.push(...wopnIns(i === 3 ? 'Instrument ' + bk : 'x', { blank: i !== 3 })); return Uint8Array.from(out); };
const woplIns = (name, o = {}) => { const b = new Array(66).fill(0); b.splice(0, 32, ...pad(name, 32)); b[33] = o.key || 0; b[39] = o.four ? 1 : 0; b[40] = (5 << 1) | (o.c1 || 0); b[41] = o.c2 || 0;
  // file order: carrier 1, modulator 1, carrier 2, modulator 2: [reg20, reg40, reg60, reg80, wave]
  const ops = [[0x20 | 0x10 | 1, 0x40 | 0, 0xF1, 0x25, 0], [0xC0 | 2, 0x80 | 20, 0xA3, 0x52, 3], [0x31, 10, 0x55, 0x66, 1], [0x82, 33, 0x77, 0x88, 2]];
  ops.forEach((q, k) => b.splice(42 + k * 5, 5, ...q)); b[62] = 0; b[63] = o.blank ? 0 : 100; b[64] = 0; b[65] = o.blank ? 0 : 5; return b; };
const wopl = (four) => { const out = [...pad('WOPL3-BANK', 11), 3, 0, 0, 1, 0, 0, 0x01, 0, ...pad('Bank', 32), 0, 0];
  for (let i = 0; i < 128; i++) out.push(...woplIns('Ins ' + i, { blank: i !== 7, four, c1: 1, c2: 1, key: 0 })); return Uint8Array.from(out); };
const fui = (type, opBytes, cnt, o = {}) => { const fm = [cnt | 0xF0, (o.alg << 4) | o.fb, (o.ams << 3) | o.fms, (o.ops4 ? 32 : 0) | (o.preset || 0), 0, ...opBytes];
  const name = [...pad('Fui Name', 9)];
  return Uint8Array.from([...enc('FINS'), 0xE0, 0, type, 0, ...enc('NA'), name.length & 255, 0, ...name, ...enc('FM'), fm.length & 255, 0, ...fm, ...enc('EN')]); };
module.exports = { HW, tfi, dmp, vopm, megafm, megafmLegacy, wopn, wopl, fui, enc, cat, MEGA_VALS };
