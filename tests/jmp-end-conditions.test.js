// S7 (audit, 28 Dec): PRB, CND, NTH and CHA on a row decide its JMP / END as they decide its note (same seeded rolls); a jump always fired. makeSeq from core/seq-core.js (generated).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
const NT = 32, MT = 32, FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), I = n => { const i = vm.runInContext(`FXC.indexOf('${n}')`, ctx); assert.ok(i >= 0, n); return i; };
// song rows 0 and 1 on track 0, 4-step phrases with a note on step 0 (48 in row 0, 60 in row 1); cmds: {step: [[name, value], ...]} on row 0; note: a note on the command row too
function song(cmds, note){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  [48, 60].forEach((n, i) => { const ph = Array.from({ length: 4 }, () => new Array(RW).fill(-1)); ph[0][0] = n; S.phrases[i] = ph; S.plen[i] = 4; S.chains[i] = [[i, 0]]; S.song[i][0] = i; });
  for (const [y, L] of Object.entries(cmds)){ const r = S.phrases[0][y]; if (note) r[0] = 50; L.forEach(([c, v], k) => { r[FX0 + 2 * k] = I(c); r[FX0 + 2 * k + 1] = v; }); }
  return S;
}
// one letter per step that starts a phrase row's note: a = row 0's first, b = row 1's, n = the command row's; ROWS = the song row of each pass
function play(S, o, steps = 64){
  ctx.__S = JSON.parse(JSON.stringify(S)); vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(ctx.__S, 'song', Object.assign({ row: 0, sim: true, live: true }, o)), rows = [], notes = [];
  let i = 0; for (; i < steps && sq.alive(); i++){ const r = sq.step(), p = r.pos[0]; if (p && p.step === 0) rows.push(p.row); for (const e of r.evs) if (e.type === 'note') notes.push(e.mn - 12); }
  return { rows: rows.join(''), steps: i, notes, alive: sq.alive() };
}
for (const [name, cmds] of [['PRB 00', [['PRB', 0]]], ['CHA 00', [['CHA', 0]]], ['NTH 22 (second pass only)', [['NTH', 0x22]]], ['CND FILL, not held', [['CND', 0]]]]){
  test('JMP 00 with ' + name + ' does not jump on the first pass', () => assert.match(play(song({ 2: [['JMP', 0], ...cmds] })).rows, /^01/));
  test('END with ' + name + ' does not end on the first pass', () => assert.ok(play(song({ 2: [['END', 0], ...cmds] }), {}, 8).rows.startsWith('01')));
}
test('PRB FF, CHA FF and SPK 01 (note only: the commands always run) still jump; a PRB after another command leaves the jump alone', () => {
  for (const L of [[['JMP', 0], ['PRB', 255]], [['JMP', 0], ['CHA', 255]], [['JMP', 0], ['CHA', 0], ['SPK', 1]], [['VOL', 64], ['PRB', 0], ['JMP', 0]], [['JMP', 0]]])
    assert.match(play(song({ 2: L })).rows, /^0000/, JSON.stringify(L));
});
test('NTH 33 on JMP 00: the passes are counted across the jumps, so it jumps back every third pass', () => {
  assert.match(play(song({ 2: [['JMP', 0], ['NTH', 0x33]] })).rows, /^010100101001/);
});
test('"back twice, then on": JMP 00 with NTH 33 and CND 08 (NOT)', () => {
  assert.match(play(song({ 2: [['JMP', 0], ['NTH', 0x33], ['CND', 8]] })).rows, /^00010001/);
});
test('CHA 80 on JMP: the seeded rolls decide, the same every time, and the jump goes with the row\'s note', () => {
  const S = song({ 2: [['JMP', 0], ['CHA', 128]] }, true), a = play(S, { seed: 7 }, 200);
  assert.deepEqual(play(S, { seed: 7 }, 200), a);
  // the command row's note (50) rolls with its jump: when the roll passes, the jump goes (the row doesn't play); when it fails, no jump and no note
  assert.ok(!a.notes.includes(50), 'never plays then stays');
  assert.match(a.rows, /01/); assert.match(a.rows, /00/);
});
