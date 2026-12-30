// SEMI UNDER THE CURSOR (owner, 29 Dec: "If semi+/- are pressed, whatever is under the cursor should transpose, without needing a selection").
// xposeScope / transposeSel / xposeHear are cut out of index.html and run in a vm; undo is one snapshot per saveSong. The real-page run is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers'), { EDIT } = require('./helpers/song-edit');
const src = H.read('index.html');
const cut = re => { const m = src.match(re); assert.ok(m, 'code moved: ' + re); return m[0]; };
const code = cut(/function xposeScope\(cur\)\{[\s\S]*?\n\}\n/) + cut(/function transposeSel\(d, cur, quiet\)\{[\s\S]*?\n\}\n/) + cut(/let xpNote = null[^\n]*\nfunction xposeHear\(sc\)\{[\s\S]*?\n\}\n/);
const OFF = 120, MT = 16;
const row = r => { const o = [-1, -1, -1, -1, -1, -1]; r.forEach((v, i) => o[i] = v); return o; };

function rig({ tv = 'phrase', x = 0, y = 0, rows = [[60, -1, -1, -1, 3, 40], [62], [OFF], [-1]], poly = false, sel = null, sect = 0, pset = false } = {}) {
  const song = []; for (let i = 0; i < 256; i++) song.push(new Array(MT + 1).fill(-1)); song[0][0] = 1;
  const log = { toast: [], heard: [], undo: [] };
  const c = { tv, S: { phrases: { 5: rows.map(row), 6: [row([50]), row([52])] }, song, chains: { 1: [[5, 0], [6, 0]] } }, cs: { phrase: { x, y }, song: { x: 0, y: 0 }, sect: { x: 0, y: sect } },
    selA: sel ? { v: tv } : null, sxPicks: [], xpHearOn: true, cPhrase: 5, cSect: 1, cTrack: 0, MT, IC: 4, VC: 5, NOTE_COLS: [0, 1, 2, 3], onPset: () => pset, masterView: () => false, busTrack: () => false, busSay: () => true,
    polyView: () => poly, isPolyT: () => poly, freshPhrase: () => [], patParts: () => [], selRect: () => sel, plen: p => c.S.phrases[p].length, hp: String, keyHint: s => s, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), defInst: () => 0,
    toast: t => log.toast.push(t), draw: () => {}, setTimeout: () => 0, clearTimeout: () => {}, preview: (ii, n) => { log.heard.push(n); return { n }; }, previewOff: () => {} };
  c.saveSong = () => log.undo.push(1);
  vm.createContext(c); vm.runInContext(EDIT + code + '\nthis.go = transposeSel; this.hear = xposeHear;', c);
  const notes = (p = 5) => c.S.phrases[p].map(r => r.slice(0, 4));
  return { c, log, notes, col0: p => notes(p).map(r => r[0]) };
}

for (const d of [1, -1, 12, -12]) test(`no selection, ${d}: only the cursor’s note moves, one undo step, heard, the cursor stays and no selection is left`, () => {
  const r = rig({ y: 1 }); r.c.go(d, true);
  assert.deepEqual(r.col0(), [60, 62 + d, OFF, -1]); assert.equal(r.log.undo.length, 1); assert.deepEqual(r.log.heard, [62 + d]);
  assert.deepEqual(r.c.cs.phrase, { x: 0, y: 1 }); assert.equal(r.c.selA, null);
});
test('the instrument and volume on the row are not touched', () => {
  const r = rig(); r.c.go(1, true); assert.deepEqual(r.c.S.phrases[5][0], [61, -1, -1, -1, 3, 40]);
});
test('an empty cell and a note-off: nothing changes, no undo step, silent', () => {
  for (const y of [2, 3]) { const r = rig({ y }); r.c.go(1, true); assert.deepEqual(r.col0(), [60, 62, OFF, -1]); assert.equal(r.log.undo.length, 0); assert.deepEqual(r.log.heard, []);
    assert.match(r.log.toast[0], /^Nothing to transpose: no notes in the cell under the cursor/);
    r.c.hear(); assert.deepEqual(r.log.heard, [], 'the KEYS lock’s own play is silent too'); }
});
test('a chord column: the note in that cell only; a non-note column: nothing', () => {
  const p = rig({ poly: true, x: 1, rows: [[60, 64, 67]] }); p.c.go(-1, true); assert.deepEqual(p.notes(), [[60, 63, 67, -1]]);
  for (const x of [4, 5]) { const r = rig({ poly: true, x }); r.c.go(1, true); assert.deepEqual(r.c.S.phrases[5][0], row([60, -1, -1, -1, 3, 40])); assert.equal(r.log.undo.length, 0); assert.match(r.log.toast[0], /cursor on a note/); }
  const m = rig({ x: 1 }); m.c.go(1, true); assert.equal(m.log.undo.length, 0, 'mono: column 1 is not a note');
});
test('the phrase settings row: nothing', () => {
  const r = rig({ pset: true }); r.c.go(1, true); assert.equal(r.log.undo.length, 0); assert.deepEqual(r.col0(), [60, 62, OFF, -1]);
});
test('with a selection: the selected rows, wherever the cursor is, as before', () => {
  const r = rig({ sel: { x0: 0, x1: 0, y0: 0, y1: 1 }, y: 1 }); r.c.go(1, true); assert.deepEqual(r.col0(), [61, 63, OFF, -1]); assert.equal(r.log.undo.length, 1); assert.ok(r.c.selA);
  assert.equal(r.log.toast[0], 'Transposed 2 notes in the selection up a semitone');
});
test('Edit ▾ (no cur) still moves the whole phrase', () => {
  const r = rig({ y: 1 }); r.c.go(1); assert.deepEqual(r.col0(), [61, 63, OFF, -1]);
});
test('Song: the block under the cursor, every phrase in it', () => {
  const r = rig({ tv: 'song' }); r.c.go(1, true); assert.deepEqual([r.col0(5)[0], r.col0(6)[0]], [61, 51]); assert.equal(r.log.undo.length, 1);
});
test('Sect: with no selection, the phrase of the cursor’s row, as a one-row selection does', () => {
  const r = rig({ tv: 'sect', sect: 1 }); r.c.go(1, true); assert.deepEqual(r.col0(6), [51, 53]); assert.deepEqual(r.col0(5), [60, 62, OFF, -1]); assert.equal(r.log.undo.length, 1);
});
test('wiring: the pad’s SEMI, TRANSP. and every transpose key pass cur, so they agree', () => {
  assert.match(src, /if \(b === 'xposeUp'\)\{ transposeSel\(1, true\);/); assert.match(src, /if \(b === 'xposeDn'\)\{ transposeSel\(-1, true\);/);
  assert.match(src, /apRun\(transposeSel, \[-1, true\]\)/); assert.match(src, /apRun\(transposeSel, \[1, true\]\)/);
  assert.match(src, /transposeSel\(e\.code === 'Period' \? 12 : -12, true\)/); assert.match(src, /e\.key === 'F11' \? -12 : 12, true\)/); assert.match(src, /transposeSel\(e\.code === 'Period' \? 1 : -1, true\)/);
  assert.match(src, /transposeSel\(-1, true\); return true; \}\n    if \(k === '\.'/);
  assert.doesNotMatch(src, /Select rows first \(or \$\{keyHint\('alt\+,'\)\}/);
});

const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: the pad’s SEMI with no selection, then undo; an empty cell is untouched', { skip: !process.env.TP_BROWSER_TESTS || !PW }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1600, height: 1000 }); const pg = B.page;
  try {
    await app(pg, `(go('phrase'), S.phrases[cPhrase] = S.phrases[cPhrase] || freshPhrase(), S.phrases[cPhrase].forEach(r => r[0] = -1), S.phrases[cPhrase][0][0] = 60, S.phrases[cPhrase][1][0] = 62, saveSong(), selA = null, cs.phrase.x = 0, cs.phrase.y = 1, 1)`);
    await new Promise(r => setTimeout(r, 900));
    const st = async js => JSON.parse(await app(pg, `(${js}, JSON.stringify([S.phrases[cPhrase][0][0], S.phrases[cPhrase][1][0], S.phrases[cPhrase][2][0], cs.phrase.y, !!selA]))`));
    assert.deepEqual(await st(`press('xposeUp')`), [60, 63, -1, 1, false]);
    await new Promise(r => setTimeout(r, 900));
    assert.deepEqual(await st(`undoStep(-1)`), [60, 62, -1, 1, false]);
    assert.deepEqual(await st(`press('xposeDn')`), [60, 61, -1, 1, false]);
    assert.deepEqual(await st(`(cs.phrase.y = 2, press('xposeUp'))`), [60, 61, -1, 2, false]);
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
