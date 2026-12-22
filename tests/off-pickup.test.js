// PAD EDIT PICKS UP AN OFF (5 Dec 2026, build 758; owner: "pressing EDIT once on the OFF doesn't pick up the OFF, it replaces it with a note").
// editTap / pickUp / insertAt / after are cut out of index.html and run in a vm over a small phrase. EDIT or Enter on a note OFF picks the OFF up (copies it, the source stays,
// the current note and instrument are untouched); EDIT on an empty note cell then drops an OFF; a pitch picked up or typed afterwards makes the pitch current again.
// Shift+Enter still stamps the current note over an OFF. Empty cells and normal notes are as before. Opt-in (TP_BROWSER_TESTS=1): the same in a real page.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, 'could not find ' + what + ': the code moved, this test needs updating'); return m[0]; };
const offCode = cut(/let lastChord = null;[\s\S]*?\nfunction pickUp\(x, y, say\)\{[\s\S]*?\n\}\n/, 'the pick-up code');
const insertAtSrc = cut(/function insertAt\(x, y, k, chordOk\)\{[\s\S]*?\n\}\n/, 'insertAt');
const clipQuiet = cut(/function clipCellQuiet\(x, y\)\{[\s\S]*?\n\}\n/, 'clipCellQuiet');
const afterSrc = cut(/function after\(k, v, x, y, val\)\{[\s\S]*?\n\}\n/, 'after');
const tapSrc = cut(/function editTap\(enter, stamp\)\{[\s\S]*?\n\}\nfunction editDouble/, 'editTap').replace(/function editDouble$/, '');
const OFF = 200, NCOL = 4, VC = 4, IC = 5, FX0 = 6;
function rig({ poly = false } = {}) {
  const log = { toast: [], saves: 0, aud: 0, dbl: 0 };
  const blank = () => Array.from({ length: 32 }, () => new Array(12).fill(-1));
  const c = { OFF, NCOL, VC, IC, FX0, RW: 12, ROOT: 48, tv: 'phrase', cPhrase: 0, cSect: 0, cTrack: poly ? 9 : 1, MT: 32, cInst: 0, instPicked: false, sectsOn: false, sectPicked: -1,
    last: { note: 48, vol: 255, inst: 0, fxc: 0, fxv: 0 }, clip: null, cs: { phrase: { x: 0, y: 0 } },
    S: { phrases: [blank()], insts: Array.from({ length: 4 }, (_, i) => ({ pad: i })) }, kit: { voices: [] }, PK: ['note', 'note', 'note', 'note', 'vol', 'inst', 'fxc', 'fxv', 'fxc', 'fxv', 'fxc', 'fxv'],
    FXC: ['ARP', 'VOL', 'PAN', 'INS'], GRIDV: new Set(['phrase', 'song']), performance: { now: () => c.now }, now: 1000,
    polyView: () => poly, busTrack: () => false, busSay: () => {}, masterView: () => false, MASTER_FXC: [], onPset: () => false, FX_NEEDS: {}, setTimeout: () => 0, clearTimeout: () => {}, niUp: () => {},
    kindAt: (tv, x) => c.PK[x], getCell: (tv, x, y) => c.S.phrases[c.cPhrase][y][x],
    noteS: n => n === OFF ? 'OFF' : ['C-', 'C#', 'D-', 'D#', 'E-', 'F-', 'F#', 'G-', 'G#', 'A-', 'A#', 'B-'][n % 12] + Math.floor(n / 12),
    hx: n => n.toString(16).toUpperCase().padStart(2, '0'), pasteKey: () => 'Ctrl+V', defInst: () => 2, pnoeOn: false, aud: () => { log.aud++; }, masterShareWarn: () => {},
    toast: t => log.toast.push(t), saveSong: () => { log.saves++; }, draw: () => {}, fxpOpen: () => {}, newBlock: () => {}, masterDrop: () => {}, askSheet: () => {},
    setCell: (v, x, y, val) => { c.S.phrases[c.cPhrase][y][x] = val; }, editDouble: () => { log.dbl++; } };
  vm.createContext(c);
  vm.runInContext("let lastTap = {t:0, key:'', empty:false};\n" + clipQuiet + '\n' + afterSrc + '\n' + offCode + '\n' + insertAtSrc + '\n' + tapSrc + '\nthis.editTap = editTap; this.getOff = () => lastOff; this.getChord = () => lastChord;', c);
  const row = y => c.S.phrases[0][y];
  const tap = (x, y, enter = false, stamp = false, gap = 1000) => { c.cs.phrase.x = x; c.cs.phrase.y = y; c.now += gap; c.editTap(enter, stamp); };
  return { c, log, row, tap };
}
const J = v => JSON.parse(JSON.stringify(v));

test('EDIT once on an OFF picks it up: the OFF stays, no note is written, the current note and instrument are untouched', () => {
  const R = rig(); R.row(2)[0] = OFF; R.row(2)[IC] = 1; R.c.last.inst = 0;
  R.tap(0, 2);
  assert.equal(R.row(2)[0], OFF, 'the OFF is still there (it was replaced by a note before)'); assert.equal(R.c.last.note, 48); assert.equal(R.c.last.inst, 0);
  assert.match(R.log.toast.at(-1), /^Picked up: OFF/); assert.equal(R.c.clip.d[0][0], OFF, 'copied, like a note'); assert.equal(R.log.aud, 0, 'an OFF is not auditioned');
  assert.ok(R.c.getOff());
});
test('EDIT on another empty cell drops the OFF there; again on a third drops another; the source is still an OFF', () => {
  const R = rig(); R.row(2)[0] = OFF; R.tap(0, 2); R.tap(0, 6); R.tap(0, 9);
  assert.equal(R.row(6)[0], OFF); assert.equal(R.row(9)[0], OFF); assert.equal(R.row(2)[0], OFF); assert.equal(R.log.dbl, 0);
  assert.equal(R.row(6)[IC], -1, 'an OFF gets no instrument, as the double tap OFF does');
});
test('a note picked up after the OFF makes the pitch current again: EDIT on an empty cell drops the note', () => {
  const R = rig(); R.row(2)[0] = OFF; R.row(4)[0] = 60; R.row(4)[IC] = 1;
  R.tap(0, 2); R.tap(0, 4); assert.equal(R.c.last.note, 60); assert.equal(R.c.getOff(), null); R.tap(0, 8);
  assert.equal(R.row(8)[0], 60); assert.equal(R.row(4)[0], 60, 'the note source is kept, as the OFF source is');
});
test('a note typed after picking up an OFF is the current note (EDIT on an empty cell writes it); the same note value still counts as typed', () => {
  const R = rig(); R.row(2)[0] = OFF; R.tap(0, 2); R.c.after('note', 'phrase', 0, 5, 48); R.row(5)[0] = 48;
  R.tap(0, 7); assert.equal(R.row(7)[0], 48);
});
test('a note changed behind its back (recording sets last.note) is not the OFF any more', () => {
  const R = rig(); R.row(2)[0] = OFF; R.tap(0, 2); R.c.last.note = 55; R.tap(0, 7); assert.equal(R.row(7)[0], 55);
});
test('EDIT twice quickly on an OFF writes the current note over it (build 772); on an empty cell it is still EDIT x 2 = the OFF', () => {
  const R = rig(); R.row(2)[0] = OFF; R.c.last.note = 55; R.tap(0, 2); R.tap(0, 2, false, false, 100);
  assert.equal(R.row(2)[0], 55, 'the current note replaces the OFF'); assert.equal(R.c.getOff(), null, 'the pitch is current again'); assert.equal(R.log.dbl, 0);
  assert.match(R.log.toast.at(-1), /^Note G-4 written over the OFF/); assert.equal(R.row(2)[IC], 2, 'an empty instrument cell gets the default instrument, as Shift+Enter does');
  const D = rig(); D.tap(0, 3); assert.equal(D.row(3)[0], 48, 'EDIT on an empty cell writes the current note, as before'); D.tap(0, 3, false, false, 100); assert.equal(D.log.dbl, 1, 'the second tap is editDouble (writes the OFF)');
});
test('EDIT x 2 on an empty cell after an OFF was picked up drops an OFF and keeps it (the second tap does not turn that OFF into a note)', () => {
  const R = rig(); R.row(2)[0] = OFF; R.tap(0, 2); R.tap(0, 6); R.tap(0, 6, false, false, 100);
  assert.equal(R.row(6)[0], OFF); assert.equal(R.log.dbl, 1); assert.equal(R.row(2)[0], OFF);
});
test('a slow second EDIT on an OFF (past the double-tap window) just picks it up again; Enter has its own window; the chosen instrument is kept', () => {
  const R = rig(); R.row(2)[0] = OFF; R.tap(0, 2); R.tap(0, 2, false, false, 600); assert.equal(R.row(2)[0], OFF); assert.ok(R.c.getOff());
  const E = rig(); E.row(2)[0] = OFF; E.c.instPicked = true; E.c.last.inst = 1; E.row(2)[IC] = 3; E.tap(0, 2, true); E.tap(0, 2, true, false, 300);
  assert.equal(E.row(2)[0], 48, 'Enter twice: the same'); assert.equal(E.row(2)[IC], 2, 'an instrument was picked: it is written, as Shift+Enter does');
});
test('poly: EDIT twice on one OFF of a row writes the note in that column only', () => {
  const R = rig({ poly: true }); const r = R.row(2); r[0] = 50; r[1] = OFF; r[2] = 55; r[IC] = 1; R.c.last.note = 60;
  R.tap(1, 2); R.tap(1, 2, false, false, 100); assert.deepEqual([...R.row(2).slice(0, 3)], [50, 60, 55]); assert.equal(R.getChord ? R.c.getChord() : null, null);
});
test('a quick second EDIT on a normal note is as before (picked up twice, nothing written)', () => {
  const R = rig(); R.row(2)[0] = 60; R.row(2)[IC] = 1; R.tap(0, 2); R.tap(0, 2, false, false, 100); assert.equal(R.row(2)[0], 60); assert.equal(R.log.dbl, 0);
});
test('Enter does the same as EDIT (they share editTap); Shift+Enter still stamps the current note over an OFF', () => {
  const R = rig(); R.row(2)[0] = OFF; R.tap(0, 2, true); assert.equal(R.row(2)[0], OFF); assert.ok(R.c.getOff());
  const S = rig(); S.row(2)[0] = OFF; S.tap(0, 2, true, true); assert.equal(S.row(2)[0], 48);
});
test('poly: an OFF in a row of notes is picked up alone (not as a chord) and dropped as an OFF in the clicked column', () => {
  const R = rig({ poly: true }); const r = R.row(2); r[0] = 50; r[1] = OFF; r[2] = 55; r[IC] = 1;
  R.tap(1, 2); assert.equal(R.c.getChord(), null); assert.equal(R.row(2)[1], OFF); assert.match(R.log.toast.at(-1), /^Picked up: OFF/);
  R.tap(3, 6); assert.deepEqual([...R.row(6).slice(0, 4)], [-1, -1, -1, OFF]);
  const N = rig({ poly: true }); N.row(2)[0] = 50; N.row(2)[1] = 52; N.row(2)[IC] = 1; N.tap(0, 2); assert.equal(N.c.getChord().notes.length, 2, 'a chord of notes is still picked up whole');
});
test('a normal note and an empty cell are as before', () => {
  const R = rig(); R.row(2)[0] = 60; R.row(2)[IC] = 1; R.tap(0, 2); assert.match(R.log.toast.at(-1), /^Picked up: instrument 01.* · note C-5/); assert.equal(R.c.last.note, 60);
  R.tap(0, 5); assert.equal(R.row(5)[0], 60);
});
test('effect cells: a command and a value of 00 are picked up and dropped, never written over', () => {
  const R = rig(); R.row(2)[FX0] = 1; R.row(2)[FX0 + 1] = 0; R.tap(FX0, 2); assert.equal(R.c.last.fxc, 1); assert.equal(R.row(2)[FX0], 1);
  R.tap(FX0 + 1, 2); assert.equal(R.row(2)[FX0 + 1], 0); assert.equal(R.c.last.fxv, 0, 'a 00 value is picked up as a value (was not skipped as empty)');
});
test('the OFF is pinned in the source and no audio code is touched', () => {
  assert.match(src, /if \(k === 'note' && !stamp\)\{ if \(v !== OFF\) lastTap = \{t:0, key:'', empty:false\}; pickUp\(c\.x, c\.y, true\); if \(v !== OFF\) aud\(r\); return; \}/);
  assert.doesNotMatch(offCode + insertAtSrc, /seq|worklet|rt\.|ctx\./i);
});

let PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('EDIT on an OFF in a real page: picked up, then dropped on an empty row', { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 120000 }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 420, height: 900 });
  try {
    const r = JSON.parse(await app(B.page, `(async () => { const nap = ms => new Promise(r => setTimeout(r, ms)); cs.song.x = 1; cs.song.y = 0; go('phrase'); draw(); const p = S.phrases[cPhrase]; for (const q of p) q.fill(-1);
      p[2][0] = OFF; await nap(50); cs.phrase.x = 0; cs.phrase.y = 2; editTap(false); const kept = p[2][0];
      await nap(500); cs.phrase.y = 9; editTap(false); await nap(50); return JSON.stringify({ kept, dropped: p[9][0] }); })()`));
    assert.equal(r.kept, 200); assert.equal(r.dropped, 200);
  } finally { await B.close(); }
});
