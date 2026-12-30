// HEAR NOTES WHILE TRANSPOSING (owner, 23 Dec: "make it so transposing a note plays the note as you transpose. Can that be a setting?").
// xposeScope / transposeSel / xposeHear / keyTransArrow are cut out of index.html and run in a vm, counting preview() calls.
// The real-page run is opt-in (TP_BROWSER_TESTS=1).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm'), fs = require('fs');
const H = require('./helpers'), { EDIT } = require('./helpers/song-edit');
const src = H.read('index.html');
const cut = re => { const m = src.match(re); assert.ok(m, 'code moved: ' + re); return m[0]; };
const code = cut(/function xposeScope\(cur\)\{[\s\S]*?\n\}\n/) + cut(/function transposeSel\(d, cur, quiet\)\{[\s\S]*?\n\}\n/) +
  cut(/let xpNote = null[^\n]*\nfunction xposeHear\(sc\)\{[\s\S]*?\n\}\n/) + cut(/function keyTransArrow\(dir\)\{[\s\S]*?\n\}\n/);

function rig({ on = true, sel = null, x = 0, y = 0, rows = [[60], [62], [-1]], poly = false, lock = false, tv = 'phrase' } = {}) {
  const P = rows.map(r => { const o = [-1, -1, -1, -1, -1, -1]; r.forEach((v, i) => o[i] = v); return o; });
  const song = []; for (let i = 0; i < 256; i++) song.push(new Array(17).fill(-1)); song[0][0] = 1;
  const log = { heard: [], off: 0 };
  const c = { tv, S: { phrases: { 5: P }, song, chains: { 1: [[5, 0]] } }, cs: { phrase: { x, y }, song: { x: 0, y: 0 } }, selA: sel ? { v: 'phrase' } : null, sxPicks: [], xposeArm: lock, xpHearOn: on,
    cPhrase: 5, cTrack: 0, MT: 16, IC: 4, VC: 5, NOTE_COLS: [0, 1, 2, 3], onPset: () => false, masterView: () => false, busTrack: () => false, busSay: () => true, polyView: () => poly, isPolyT: () => poly,
    freshPhrase: () => [], patParts: () => [], selRect: () => sel, plen: () => P.length, hp: String, keyHint: s => s, clamp: (v, a, b) => Math.max(a, Math.min(b, v)), defInst: () => 0,
    toast: () => {}, draw: () => {}, saveSong: () => {}, keyVis: () => {}, setTimeout: () => 0, clearTimeout: () => {},
    preview: (ii, n) => { log.heard.push(n); return { n }; }, previewOff: () => { log.off++; } };
  vm.createContext(c); vm.runInContext(EDIT + code + '\nthis.go = transposeSel; this.arrow = keyTransArrow;', c);
  return { c, log, P };
}

test('no selection: the cursor’s note, at its new pitch, once (cur, the keys); without cur (Edit ▾) else the first note moved', () => {
  const a = rig({ y: 1 }); a.c.go(1, true); assert.deepEqual(a.log.heard, [63]);
  const b = rig({ y: 2 }); b.c.go(-1); assert.deepEqual(b.log.heard, [59], 'an empty cell under the cursor');
  const e = rig({ y: 2 }); e.c.go(-1, true); assert.deepEqual(e.log.heard, [], 'cur: an empty cell moves nothing');
  const p = rig({ poly: true, x: 1, rows: [[60, 64]] }); p.c.go(12, true); assert.deepEqual(p.log.heard, [76], 'poly: the cursor’s note column');
});
test('a selection (one cell too): its first note', () => {
  const a = rig({ sel: { x0: 0, x1: 0, y0: 1, y1: 1 } }); a.c.go(1); assert.deepEqual(a.log.heard, [63]);
  const b = rig({ sel: { x0: 0, x1: 0, y0: 0, y1: 2 }, y: 1 }); b.c.go(1, true); assert.deepEqual(b.log.heard, [61]);
});
test('off: silent; nothing to transpose: silent; block transposes on the Song: silent', () => {
  const a = rig({ on: false }); a.c.go(1); assert.equal(a.P[0][0], 61); assert.deepEqual(a.log.heard, []);
  const b = rig({ rows: [[-1]] }); b.c.go(1); assert.deepEqual(b.log.heard, []);
  const s = rig({ tv: 'song' }); s.c.go(1, true); assert.equal(s.P[0][0], 61); assert.deepEqual(s.log.heard, []);
});
test('quick presses let the one before go first', () => {
  const a = rig(); a.c.go(1); a.c.go(1); a.c.go(1); assert.deepEqual(a.log.heard, [61, 62, 63]); assert.equal(a.log.off, 2);
});
test('the KEYS transpose lock plays once, with the setting on or off', () => {
  for (const on of [true, false]) { const a = rig({ on, lock: true, sel: { x0: 0, x1: 0, y0: 0, y1: 1 } }); assert.equal(a.c.arrow('up'), true); assert.deepEqual(a.log.heard, [61], 'on=' + on); }
});
test('wiring: the setting is on by default, kept per device, and in Settings → Editing', () => {
  assert.match(src, /const XHK = 'thunderplus-xposehear-v1';\nlet xpHearOn = [^\n]*getItem\(XHK\) !== '0'[^\n]*return true/);
  assert.match(src, /\['Input', \['PLAY NOTE ON ENTRY', 'HEAR TRANSPOSE', /);
  assert.match(src, /'HEAR TRANSPOSE':'Hear notes while transposing'/);
});
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', '/opt/node-tools/node_modules/playwright/index.mjs'].find(f => fs.existsSync(f));
test('in a real page: preview() calls on / off, selection, single note, lock, nothing to transpose', { skip: !process.env.TP_BROWSER_TESTS || !PW }, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app, takeErrors } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1600, height: 1000 }); const pg = B.page;
  try {
    await app(pg, `(go('phrase'), S.phrases[cPhrase] = S.phrases[cPhrase] || freshPhrase(), window.__heard = [], preview = (ii, n) => { window.__heard.push(n); return null; }, 1)`);
    const run = async js => JSON.parse(await app(pg, `(window.__heard = [], S.phrases[cPhrase].forEach(r => r[0] = -1), S.phrases[cPhrase][0][0] = 60, S.phrases[cPhrase][1][0] = 62, selA = null, cs.phrase.x = 0, cs.phrase.y = 1, ${js}, JSON.stringify(window.__heard))`));
    assert.deepEqual(await run(`transposeSel(1)`), [63], 'single note (the cursor’s)');
    assert.deepEqual(await run(`(selA = {x:0, y:0, v:'phrase'}, transposeSel(1, true))`), [61], 'selection');
    assert.deepEqual(await run(`(setXpHear(false), transposeSel(1), setXpHear(true))`), [], 'off');
    assert.deepEqual(await run(`(selA = {x:0, y:0, v:'phrase'}, xposeArm = true, keyTransArrow('up'), xposeArm = false)`), [61], 'lock: once');
    assert.deepEqual(await run(`(S.phrases[cPhrase][0][0] = -1, S.phrases[cPhrase][1][0] = -1, transposeSel(1))`), [], 'nothing to transpose');
    assert.deepEqual(takeErrors(B.errors), []);
  } finally { await B.close(); }
});
