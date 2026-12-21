// FM patch importers (fm-import/fm-import.js): every format on hand-made fixtures, the field mapping, round values, and the register writes the engine makes from the result.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const fs = require('fs'), path = require('path');
const FMI = require('../fm-import/fm-import.js');
const F = require('./fm-fixtures.js');
const G = require('../tools/engine-golden');
const E = G.engine();
const plain = x => JSON.parse(JSON.stringify(x));
// expected OPN op row (chain order) from a hardware-order fixture row
const opnRow = (r, am = 0) => [r[0], r[1] - 3, r[2], r[3], r[4], r[5], r[6], r[8], r[7], am, r[9] & 8 ? 1 + (r[9] & 7) : 0];
const chain = a => [a[0], a[2], a[1], a[3]];

test('TFI: 42 bytes, hardware operator order, detune 3 = none', () => {
  const r = FMI.parseTfi(F.tfi(), 'a/Cool Patch.tfi');
  assert.equal(r.presets.length, 1); const p = r.presets[0];
  assert.equal(p.name, 'Cool Patch'); assert.equal(p.fam, 'opn');
  assert.deepEqual([p.patch.a, p.patch.fb], [5, 6]);
  assert.deepEqual(plain(p.patch.ops), chain(F.HW.map(r => opnRow(r))));
  assert.equal(FMI.parseTfi(new Uint8Array(41), 'x.tfi').presets.length, 0);
});

test('DMP (Genesis v11): header, FMS / AMS, per-operator AM, the same operator order', () => {
  const p = FMI.parseDmp(F.dmp(), 'g.dmp').presets[0];
  assert.deepEqual([p.patch.a, p.patch.fb, p.patch.fms, p.patch.ams], [4, 6, 3, 2]);
  assert.deepEqual(plain(p.patch.ops), chain(F.HW.map(r => opnRow(r, 1))));
  assert.ok(p.patch.lfo > 0);
});

test('VOPM: voices, operator order M1 C1 M2 C2, DT1 register convention, noise', () => {
  const r = FMI.parseVopm(F.vopm(), 'bank.opm'); assert.equal(r.presets.length, 2);
  const p = r.presets[0]; assert.equal(p.name, 'Test Voice'); assert.equal(p.group, 'bank');
  assert.deepEqual([p.patch.lfr, p.patch.amd, p.patch.pmd, p.patch.lfw, p.patch.nfq, p.patch.fb, p.patch.a, p.patch.ams, p.patch.pms, p.patch.noi], [100, 20, 30, 2, 5, 6, 4, 1, 2, 1]);
  // M1: AR D1R D2R RR D1L TL KS MUL DT1 DT2 AMS  ->  [mul, dt1, dt2, tl, ks, ar, d1r, d2r, d1l, rr, am]
  assert.deepEqual(plain(p.patch.ops[0]), [3, -1, 1, 20, 1, 31, 10, 4, 5, 7, 1]);
  assert.deepEqual(plain(p.patch.ops[1]), [2, 2, 2, 30, 0, 28, 8, 3, 4, 6, 0]);
  assert.equal(p.patch.ops[3][1], 1);
});

test('VOPM: unfinished voices are skipped with a message', () => {
  const r = FMI.parseVopm('@:0 Broken\nLFO: 0 0 0 0 0\n', 'x.opm'); assert.equal(r.presets.length, 0); assert.match(r.skipped[0], /missing/);
});

test('MEGAfm NRPN dump: every operator field, inverted faders, SSG-EG, vibrato', () => {
  const r = FMI.parseMegafm(F.megafm(), 'My Bank.syx'); assert.equal(r.presets.length, 1);
  const p = r.presets[0].patch;
  assert.deepEqual([p.a, p.fb], [4, 6]);
  // OP1: detune fader 3 -> 0, mult 5, TL = 127 - 200/2, AR = 31 - 240/8, D1R = 31 - 100/8, D1L = 15 - 64/16, D2R = 31 - 32/8, RR = 15 - 160/16, SSG forward -> mode 6, rate scaling 2
  assert.deepEqual(plain(p.ops[0]), [5, 0, 127 - 100, 2, 31 - 30, 31 - 12, 31 - 4, 15 - 4, 15 - 10, 0, 7]);
  // OP2: detune fader 6 -> +2, mult 1, level 255 -> TL 0, ping pong -> mode 0, rate scaling 1
  assert.deepEqual(plain(p.ops[1]), [1, 2, 0, 1, 0, 31, 31, 15, 0, 0, 1]);
  assert.ok(p.fms >= 1 && p.lfo >= 1);
  assert.deepEqual(plain(FMI.MEGAFM_LOST).length > 5, true);
});

test('MEGAfm NRPN dump -> the YM2612 registers the firmware writes', () => {
  const L = FMI.layerOf(FMI.parseMegafm(F.megafm(), 'm.syx').presets[0], 'nkopn2');
  const regs = new Map(plain(E.nkoRegs(L, 0)).map(([r, v]) => [r, v]));
  // chip OP1 is at +0 and OP2 at +8: firmware: TL = 127 - (v >> 1), AR = 31 - (v >> 3), D1R, D2R likewise, D1L / RR = 15 - (v >> 4), MUL = v >> 4
  assert.equal(regs.get(0x30), 5); assert.equal(regs.get(0x40), 127 - 100); assert.equal(regs.get(0x50), (2 << 6) | (31 - 30));
  assert.equal(regs.get(0x60), 31 - 12); assert.equal(regs.get(0x70), 31 - 4); assert.equal(regs.get(0x80), ((15 - 4) << 4) | (15 - 10)); assert.equal(regs.get(0x90), 0x0E);
  assert.equal(regs.get(0x38), (2 << 4) | 1); assert.equal(regs.get(0x48), 0); assert.equal(regs.get(0x98), 0x08);
  assert.equal(regs.get(0xB0), (6 << 3) | 4);
});

test('MEGAfm old 0x64 bank dump: 79-byte presets, OP2 / OP3 rate scaling cross over', () => {
  const r = FMI.parseMegafm(F.megafmLegacy(), 'old.syx'); assert.equal(r.presets.length, 1);
  const p = r.presets[0].patch; assert.deepEqual([p.a, p.fb], [4, 6]);
  // OP1 (block 0): dt pot 3 -> 0, mul 5, tl 127-100, rs 2 (own), ar 31-30, d1r 31-12, d2r 31-8, d1l 15-10, rr 15-9
  assert.deepEqual(plain(p.ops[0]), [5, 0, 27, 2, 1, 19, 23, 5, 6, 0, 0]);
  // OP2 = block 2 (dt pot 6 -> +2, mul 4); its rate scaling is block 1's (1); SSG on in block 2 with bit0 clear -> mode 6
  assert.equal(p.ops[1][0], 4); assert.equal(p.ops[1][1], 2); assert.equal(p.ops[1][3], 1); assert.equal(p.ops[1][10], 7);
  // OP3 = block 1: mul 2, dt pot 1 -> -2; rate scaling is block 2's (3)
  assert.equal(p.ops[2][0], 2); assert.equal(p.ops[2][1], -2); assert.equal(p.ops[2][3], 3);
});

test('MEGAfm: a firmware file or a non-preset message is refused politely', () => {
  const r = FMI.parseMegafm(Uint8Array.from([0xF0, 0x7E, 0, 9, 1, 0xF7]), 'fw.syx'); assert.equal(r.presets.length, 0); assert.ok(r.skipped.length);
});

test('WOPN v2: the bank becomes a group, blank slots are skipped, key offset -> tune, LFO flag', () => {
  const r = FMI.parseWopn(F.wopn(), 'GM.wopn'); assert.equal(r.presets.length, 2);
  const [m, d] = r.presets; assert.equal(m.name, 'Instrument 0'); assert.equal(m.group, 'GM: Melo'); assert.equal(d.group, 'GM: Perc');
  assert.equal(m.tune, 5); assert.equal(m.drum, false); assert.equal(d.drum, true); assert.equal(d.tune, 0);
  assert.deepEqual([m.patch.a, m.patch.fb, m.patch.ams, m.patch.fms, m.patch.lfo], [4, 6, 2, 3, 4]);   // flags 0x0B: LFO on, frequency 3 -> LFO 4
  assert.deepEqual(plain(m.patch.ops), chain(F.HW.map((r, k) => opnRow(r, k === 1 ? 1 : 0))));
});

test('WOPL v3: 2-op and 4-op, operator roles, connection bits, pseudo-4-op note', () => {
  let r = FMI.parseWopl(F.wopl(false), 'b.wopl'); assert.equal(r.presets.length, 1);
  let p = r.presets[0]; assert.equal(p.name, 'Ins 7'); assert.equal(p.group, 'b');
  assert.deepEqual([p.patch.a, p.patch.fb, p.patch.ops.length], [1, 5, 2]);
  // file op 1 = modulator (0xC2 = AM + VIB + mult 2, KSL 2 / TL 20, AR 10 DR 3, SL 5 RR 2, wave 3): TP op 1
  assert.deepEqual(plain(p.patch.ops[0]), [2, 3, 20, 2, 10, 3, 5, 2, 0, 0, 1, 1]);
  assert.deepEqual(plain(p.patch.ops[1]), [1, 0, 0, 1, 15, 1, 2, 5, 1, 1, 0, 0]);
  p = FMI.parseWopl(F.wopl(true), 'b.wopl').presets[0];
  assert.equal(p.patch.ops.length, 4); assert.equal(p.patch.a, 5);   // both connection bits: 2 + 1 + 2
  assert.equal(p.patch.ops[2][1], 2); assert.equal(p.patch.ops[3][1], 1);   // file op 3 (modulator 2) wave 2 -> TP op 3; file op 2 (carrier 2) wave 1 -> TP op 4
});

test('Furnace .fui: OPN, OPM, OPZ, OPL (2-op and 4-op) and unsupported types', () => {
  const row = (mult, dt, tl, ar, dr, d2r, sl, rr, ssg = 0, ws = 0, dt2 = 0, am = 0) => [(dt << 4) | mult, tl, ar, (am << 7) | dr, d2r, (sl << 4) | rr, ssg, (dt2 << 3) | ws];
  const ops = [row(1, 3, 20, 31, 10, 4, 5, 7), row(2, 4, 30, 28, 8, 3, 4, 6), row(3, 2, 40, 25, 6, 2, 3, 5), row(4, 6, 0, 20, 4, 1, 2, 4, 14, 5, 2)];
  let p = FMI.parseFui(F.fui(1, ops.flat(), 4, { alg: 4, fb: 5, ams: 1, fms: 2 }), 'x.fui').presets[0];
  assert.equal(p.name, 'Fui Name'); assert.equal(p.fam, 'opn'); assert.deepEqual([p.patch.a, p.patch.fb, p.patch.ams, p.patch.fms], [4, 5, 1, 2]);
  assert.deepEqual(plain(p.patch.ops[1]), [3, -1, 40, 0, 25, 6, 2, 3, 5, 0, 0]);   // furnace op 2 (hardware slot 3) = chain op 3? chain op 2 is hardware op 2
  p = FMI.parseFui(F.fui(33, ops.flat(), 4, { alg: 7, fb: 1, ams: 0, fms: 3 }), 'x.fui').presets[0]; assert.equal(p.fam, 'opm'); assert.equal(p.patch.pms, 3);
  p = FMI.parseFui(F.fui(19, ops.flat(), 4, { alg: 7, fb: 1, ams: 0, fms: 0 }), 'x.fui').presets[0]; assert.equal(p.opz, true); assert.deepEqual(plain(p.patch.w), [0, 0, 0, 5].map((_, i) => [0, 0, 0, 5][[0, 2, 1, 3][i]]));
  p = FMI.parseFui(F.fui(14, ops.slice(0, 2).flat(), 2, { alg: 1, fb: 3, ams: 0, fms: 0 }), 'x.fui').presets[0]; assert.equal(p.fam, 'opl'); assert.equal(p.patch.a, 1); assert.equal(p.patch.ops.length, 2);
  p = FMI.parseFui(F.fui(14, ops.flat(), 4, { alg: 3, fb: 3, ams: 0, fms: 0, ops4: true }), 'x.fui').presets[0]; assert.equal(p.patch.a, 5);
  const r = FMI.parseFui(F.fui(2, ops.flat(), 4, { alg: 0, fb: 0, ams: 0, fms: 0 }), 'gb.fui'); assert.equal(r.presets.length, 0); assert.match(r.skipped[0], /not an OPN/);
  assert.equal(FMI.parseFui(F.fui(13, [], 0, { alg: 0, fb: 0, ams: 0, fms: 0, preset: 3 }), 'o.fui').presets[0].patch.inst, 3);
});

test('OPM <-> OPN conversion names what is lost', () => {
  const p = FMI.parseVopm(F.vopm(), 'b.opm').presets[0], q = FMI.convert(p, 'opn');
  assert.equal(q.fam, 'opn'); assert.equal(q.patch.ops.length, 4); assert.match(q.notes.join(' '), /DT2/); assert.match(q.notes.join(' '), /noise/);
  assert.equal(q.patch.fms, p.patch.pms); assert.ok(q.patch.lfo >= 1);
  assert.equal(FMI.convert(q, 'opm').fam, 'opm');
});

test('the layer field letters match index.html (no drift)', () => {
  const h = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
  const arr = (name) => JSON.parse(new RegExp('const ' + name + ' = (\\[[^\\]]*\\])').exec(h)[1].replace(/'/g, '"'));
  assert.deepEqual(FMI.OPN_OPK, arr('OPN_OPK')); assert.deepEqual(FMI.OPM_OPK, arr('OPM_OPK')); assert.deepEqual(FMI.OPL_OPK, arr('OPL_OPK'));
});

test('layerOf: fields land on every target type, and the OPN2 registers equal the source bytes', () => {
  const p = FMI.parseTfi(F.tfi(), 't.tfi').presets[0];
  for (const id of ['nkopn2', 'ymopn:3', 'ymopn:1', 'ymopn:2', 'nkopm', 'ymopm:0']) { const L = FMI.layerOf(p, id); assert.ok(L.type); assert.equal(L.mode, 'ADSR'); }
  const L = FMI.layerOf(p, 'nkopn2');
  const regs = new Map(plain(E.nkoRegs(L, 0)).map(([r, v]) => [r, v]));
  // hardware slot offsets 0, 4, 8, 12 hold file operators 0..3
  F.HW.forEach(([mul, dt, tl, rs, ar, dr, d2r, rr, sl, ssg], k) => {
    const o = k * 4, dtr = [7, 6, 5, 0, 1, 2, 3][dt];
    assert.equal(regs.get(0x30 + o), (dtr << 4) | mul); assert.equal(regs.get(0x40 + o), tl); assert.equal(regs.get(0x50 + o), (rs << 6) | ar);
    assert.equal(regs.get(0x60 + o), dr); assert.equal(regs.get(0x70 + o), d2r); assert.equal(regs.get(0x80 + o), (sl << 4) | rr); assert.equal(regs.get(0x90 + o), ssg);
  });
  assert.equal(regs.get(0xB0), (6 << 3) | 5);
});

test('layerOf: WOPL -> OPL3 registers equal the source bytes', () => {
  const p = FMI.parseWopl(F.wopl(false), 'b.wopl').presets[0], L = E.oplEnsure ? E.oplEnsure(FMI.layerOf(p, 'nkopl')) : FMI.layerOf(p, 'nkopl');
  const regs = new Map(plain(E.nkRegs(L)).map(([r, v]) => [r, v]));
  // modulator = file op 1 (0xC2, 0x80 | 20, 0xA3, 0x52, wave 3) at slot 0x00; carrier = file op 0 (0x31, 0x40, 0xF1, 0x25, 0) at 0x03
  assert.equal(regs.get(0x20), 0xC2); assert.equal(regs.get(0x40), 0x80 | 20); assert.equal(regs.get(0x60), 0xA3); assert.equal(regs.get(0x80), 0x52); assert.equal(regs.get(0xE0), 3);
  assert.equal(regs.get(0x23), 0x31); assert.equal(regs.get(0x43), 0x40); assert.equal(regs.get(0x63), 0xF1); assert.equal(regs.get(0x83), 0x25);
  assert.equal(regs.get(0xC0) & 0x0F, (5 << 1) | 1);
});

test('drum banks become one-shot layers; targetsFor lists engines', () => {
  const d = FMI.parseWopn(F.wopn(), 'g.wopn').presets[1], L = FMI.layerOf(d, 'ymopn:3');
  assert.equal(L.mode, 'AHD'); assert.ok(FMI.targetsFor('opn').length >= 8); assert.equal(FMI.targetsFor('opl')[0].id, 'nkopl');
});

test('detection by magic and extension', () => {
  assert.equal(FMI.parse(F.wopn(), 'x.bin').format, 'WOPN'); assert.equal(FMI.parse(F.wopl(false), 'x.bin').format, 'WOPL');
  assert.equal(FMI.parse(F.megafm(), 'x.bin').format, 'MEGAfm SysEx'); assert.equal(FMI.parse(F.tfi(), 'x.tfi').format, 'TFI');
  assert.equal(FMI.parse(F.enc('hello'), 'x.txt').presets.length, 0);
});
