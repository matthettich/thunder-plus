// THE SONG LOADER KEEPS WHAT IT DOES NOT KNOW (build 860; docs/plans/SONG-VIEW-DESIGN.md section 8). normSong used to drop every field it did not know, so opening a
// song made by a newer build and saving it (or one undo) lost that field for good. Run on the real loader, undo step, save and project writer.
// Also here: an instrument's TRANSPOSE and VOL, which a `//` comment had swallowed from 20 Oct (build ~200) to 859.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), walk = require('acorn-walk');
const H = require('./helpers'), X = require('./helpers/extract');

const STOP = ['S', 'localStorage'];
function page(extra = {}) {
  const logs = [], ls = {};
  const ctx = X.runClosure('index.html', ['normSong', 'freshSong', 'songOut', 'SONG_OPT', 'SONG_CARRY_MAX', 'FXC'], Object.assign({ console, setTimeout() {}, clearTimeout() {}, Float32Array,
    localStorage: { getItem: k => k in ls ? ls[k] : null, setItem: (k, v) => { ls[k] = String(v); } }, tpLog: (...a) => logs.push(a.join(' ')), document: { addEventListener() {} } }, extra), { stop: [...STOP, 'tpLog'] });
  ctx.logs = logs; return ctx;
}
const P = page(), copy = o => JSON.parse(JSON.stringify(o)), load = j => copy(P.normSong(copy(j)));
const LANES = [{ id: 1, t: 3, pts: [[0, 0], [16, 255]], deep: { a: null, b: [1, 2, { c: 'x' }] } }];

test('a field from a newer build survives a load, a save and a second load', () => {
  const j = Object.assign(copy(P.freshSong()), { lanes: LANES, futureFlag: false, futureNum: 0, futureText: 'hello' });
  const a = load(j); assert.deepEqual(a.lanes, LANES); assert.equal(a.futureFlag, false); assert.equal(a.futureNum, 0); assert.equal(a.futureText, 'hello');
  const saved = copy(P.songOut(P.normSong(copy(j)))); assert.deepEqual(saved.lanes, LANES);
  assert.deepEqual(load(saved), a);
});
test('a song without unknown fields saves the same bytes as before the change', () => {
  const s = P.normSong(copy(P.freshSong())), known = new Set([...Object.keys(P.freshSong()), ...P.SONG_OPT]);
  assert.deepEqual(Object.keys(s).filter(k => !known.has(k)), []);
});
test('old and optional fields never take the carry path: they are converted or dropped as before', () => {
  const j = Object.assign(copy(P.freshSong()), { voices: [1], songX: [[1]], smuteX: [], smuteM: ['junk'], nmono: 'junk', hmono: 'junk', flxOld: 0 });
  const s = load(j); for (const k of ['voices', 'songX', 'smuteX', 'smuteM', 'nmono', 'hmono', 'flxOld']) assert.ok(!(k in s), k + ' was carried as it is');
});
test('a known field with a bad value is still cleaned, not carried', () => {
  const s = load(Object.assign(copy(P.freshSong()), { bpm: 'fast', mix: 'no', secs: 7 })); assert.equal(s.bpm, 120); assert.ok(Array.isArray(s.mix)); assert.deepEqual(s.secs, []);
});
test('more than the limit is refused, with a line in the log; the rest still comes along', () => {
  const Q = page(), s = Q.normSong({ big: 'x'.repeat(Q.SONG_CARRY_MAX), small: 1 }); assert.ok(!('big' in s)); assert.equal(s.small, 1); assert.match(Q.logs.join('\n'), /could not be kept \(too big\): big/);
});
test('a long field NAME counts towards the limit, and a value too deep to write out is left behind without stopping the load', () => {
  const Q = page(), s = Q.normSong({ ['k'.repeat(Q.SONG_CARRY_MAX)]: 0, ok: 1 }); assert.deepEqual(Object.keys(s).filter(k => k.length > 99), []); assert.equal(s.ok, 1);
  let deep = []; for (let i = 0, a = deep; i < 20000; i++){ const b = []; a.push(b); a = b; }
  const d = Q.normSong({ deep, ok: 2, bpm: 77 }); assert.ok(!('deep' in d)); assert.equal(d.ok, 2); assert.equal(d.bpm, 77);
});
test('a field named like an object internal cannot change the song object', () => {
  const s = P.normSong(JSON.parse('{"__proto__": {"polluted": 1}, "toString": "text"}')); assert.equal(s.polluted, undefined); assert.equal(({}).polluted, undefined); assert.equal(s.toString, 'text');
});
test('undo and redo keep it (the real undoStep)', () => {
  const S0 = P.normSong(Object.assign(copy(P.freshSong()), { lanes: LANES })), was = JSON.stringify(S0); S0.bpm = 99;
  const nop = () => {}, U = X.run('index.html', ['undoStep'], { performance, console, JSON, S: S0, undo: { past: [{ k: 'S', j: was }], future: [], cur: JSON.stringify(S0), busy: false, pend: false }, normSong: P.normSong,
    CH: {}, chApi: () => null, chainsDropFrame: nop, saveSong: nop, rt: null, cs: { song: { top: 0 } }, arrKeepOff: 0, arrGrid: {}, arrRows: () => 8, clamp: Math.min, draw: nop, toast: nop, toastErr: nop, tpLog: nop, PumpFX: { _notifyAll: nop },
    undoHeld: false, undoWant: false, undoQuiet: false, undoTrim: nop, recEndTake: nop, kitFlush: nop, snap: nop, vUndo: { t: [] }, recTake: null, clearTimeout: nop, undoFlush: nop, vUndoFlush: nop });
  U.undoStep(-1); assert.equal(S0.bpm, 120); assert.deepEqual(copy(S0.lanes), LANES);
  U.undoStep(1); assert.equal(S0.bpm, 99); assert.deepEqual(copy(S0.lanes), LANES);
});
test('undo into a song without the field removes it, also when it is named like something every object has', () => {
  const blank = JSON.stringify(P.normSong(copy(P.freshSong()))), S0 = P.normSong(Object.assign(copy(P.freshSong()), { toString: 'text', lanes: LANES })), nop = () => {};
  const U = X.run('index.html', ['undoStep'], { performance, console, JSON, Object, S: S0, undo: { past: [{ k: 'S', j: blank }], future: [], cur: JSON.stringify(S0), busy: false, pend: false }, normSong: P.normSong,
    CH: {}, chApi: () => null, chainsDropFrame: nop, saveSong: nop, rt: null, cs: { song: { top: 0 } }, arrKeepOff: 0, arrGrid: {}, arrRows: () => 8, clamp: Math.min, draw: nop, toast: nop, toastErr: nop, tpLog: nop, PumpFX: { _notifyAll: nop },
    undoHeld: false, undoWant: false, undoQuiet: false, undoTrim: nop, recEndTake: nop, kitFlush: nop, snap: nop, vUndo: { t: [] }, recTake: null, clearTimeout: nop });
  U.undoStep(-1); assert.ok(!Object.hasOwn(S0, 'toString')); assert.ok(!Object.hasOwn(S0, 'lanes')); assert.equal(JSON.stringify(S0), blank);
});
test('a project file carries it', () => {
  const S = P.normSong(Object.assign(copy(P.freshSong()), { lanes: LANES }));
  const o = X.run('index.html', ['projObj'], { S, BUILD: 1, songOut: P.songOut, SP: () => ({}), fullPresets: () => ({}), irsFull: () => [], kitToJSON: () => null }).projObj(false);
  assert.deepEqual(copy(o).song.lanes, LANES); assert.deepEqual(load(copy(o).song).lanes, LANES);
});
test('every field the app writes on the song is in freshSong() or SONG_OPT', () => {
  const f = X.parse('index.html'), known = new Set([...Object.keys(P.freshSong()), ...P.SONG_OPT]), bad = new Map();
  for (const { ast, src } of f.asts) {
    // functions that have an S of their own (a sample, a local song) are skipped, except normSong; the wrapper that holds the app's own S is far bigger than any of them
    const own = new Set();
    walk.fullAncestor(ast, (n, _, anc) => { if (n.type === 'Identifier' || n.type === 'VariablePattern') return;
      const fn = [...anc].reverse().find(a => a !== n && /Function/.test(a.type)); if (n.type === 'VariableDeclarator' && fn && n.id.type === 'Identifier' && n.id.name === 'S') own.add(fn);
      if (/Function/.test(n.type) && n.params.some(p => src.slice(p.start, p.end).match(/^S\b|[{,\s]S\b/))) own.add(n); });
    walk.fullAncestor(ast, (n, _, anc) => {
      if (n.type !== 'MemberExpression' || n.object.type !== 'Identifier' || n.object.name !== 'S' || n.computed) return;
      const p = anc[anc.length - 2]; if (!(p.type === 'AssignmentExpression' && p.left === n)) return;
      if (anc.some(a => own.has(a) && a.end - a.start < 200000 && !(a.id && a.id.name === 'normSong'))) return;
      if (!known.has(n.property.name)) bad.set(n.property.name, src.slice(p.start, p.start + 80));
    });
  }
  assert.deepEqual([...bad], [], 'new song fields: add them to freshSong(), or to SONG_OPT and clean them in normSong');
});
test('the field check sees the app (it finds the fields it should)', () => {
  const t = H.read('index.html'); for (const k of P.SONG_OPT) assert.match(t, new RegExp(`\\b(j|S|Sx)\\.${k}\\b`), k + ' is in SONG_OPT but nothing reads or writes it');
});

/* ---------- the swallowed line ---------- */
test('an instrument keeps its TRANSPOSE and VOL through a load (and so through undo)', () => {
  const j = copy(P.freshSong()); j.insts[2].tsp = -5; j.insts[2].vol = 100; j.insts[2].pad = 9; const s = load(j);
  assert.deepEqual([s.insts[2].tsp, s.insts[2].vol, s.insts[2].pad], [-5, 100, 9]); assert.deepEqual([s.insts[3].tsp, s.insts[3].vol], [0, 255]);
});
test('songs from before v4 move instruments 08 to 0F off the old replay pads, newer ones do not', () => {
  const j = copy(P.freshSong()); j.insts[8].pad = 0; j.insts[9].pad = 5; j.v = 3; let s = load(j); assert.equal(s.insts[8].pad, 8); assert.equal(s.insts[9].pad, 5);
  j.v = 6; s = load(j); assert.equal(s.insts[8].pad, 0);
});
