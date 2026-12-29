// UNDO ACROSS A PROJECT CHANGE (audit F1): undo after New project brings the old song back (kept: the owner's choice), but the
// file remembered for the NEW project stayed, so Save wrote the old song into it. The real undo code, setSong and the
// remembered-file functions are cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); assert.ok(i > 0 && j > i, 'could not find ' + a + ': the code moved, this test needs updating'); return src.slice(i, j); };
const line = a => { const i = src.indexOf(a); assert.ok(i > 0, 'could not find ' + a); return src.slice(i, src.indexOf('\n', i + 1) + 1); };
const code = [line('\nconst undo = {past:[]'), line('\nconst UNDO_MAX = '), line('\nfunction undoTrim(){'), line('\nfunction undoPush('), line('\nfunction undoReset(){'),
  cut('function snap(){', 'const vUndo = '), cut('function undoStep(', 'setTimeout(kitUndoReset, 0);'), line('\nfunction setSong(s, msg){'),
  cut('function projLinkStore(', 'function songStore('), cut('function projUriSet(r){', 'try { const o = JSON.parse(localStorage.getItem(PUK)'),
  line('\nfunction projLooseSet('), cut('function projSet(path, handle){', '\n}\n') + '\n}\n',
  line('\nconst DRIVE_PROJ = '), line('\nconst driveLink = '), line('\nconst driveProjGet = '), line('\nconst driveProjSet = ')].join('\n');

function rig() {
  const store = new Map(), toasts = [], q = [];
  const c = { console, Math, Date, JSON, Object, queueMicrotask: f => q.push(f), setTimeout() {}, clearTimeout() {}, performance: { now: () => 0 },
    localStorage: { getItem: k => store.has(k) ? store.get(k) : null, setItem: (k, v) => store.set(k, String(v)), removeItem: k => store.delete(k) },
    PJK: 'pj', PUK: 'pu', PLK: 'pl', PPK: 'pp', DESK: true, canFS: false, projLink: 'a', projFile: null, projPath: null, projLoose: null, projUri: null,
    S: { name: 'Old', song: [] }, CH: {}, tp: {}, rt: null, cs: { fx: {} }, last: {}, arrV: { top: 0 }, arrGrid: {}, workT: 0, recTake: false, undoHeld: false, undoWant: false, undoQuiet: false,
    NCON: () => false, chApi: () => null, normSong: x => x, toast: m => toasts.push(m), arrRows: () => 16, clamp: (v, a, b) => v, kit: null };
  c.saveSong = () => vm.runInContext('snap()', c);
  c.songStore = () => true; c.mstSync = c.ncPadApi = () => {};
  // everything else setSong and undoStep call only draws or resets: a no-op
  for (const n of code.match(/\b[A-Za-z_$][\w$]*(?=\()/g)) if (!(n in c) && !new RegExp('function ' + n.replace('$', '\\$') + '\\(|const ' + n.replace('$', '\\$') + ' =').test(code) && !(n in globalThis) && !/^(if|for|while|switch|catch|function|return)$/.test(n)) c[n] = () => {};
  vm.createContext(c);
  vm.runInContext(code.replace(/^(const|let) /gm, 'var ') + '\nundo.cur = JSON.stringify(S);', c);
  const flush = () => { while (q.length) q.shift()(); };
  const run = s => { const r = vm.runInContext(s, c); flush(); return r; };
  const edit = name => run(`S.name = '${name}'; saveSong()`);
  const newProject = name => run(`setSong({name:'${name}', song:[]}); projLooseSet(null)`);
  return { c, run, edit, newProject, toasts, path: () => c.projPath, drive: () => run('driveProjGet()') };
}
test('New, Save, undo: the old song is back and the new project’s file and Drive file are not remembered', () => {
  const r = rig();
  r.edit('Old 2'); r.newProject('New'); r.run("projSet('/songs/new.thunder', null); driveProjSet('drv', 'f')");
  assert.equal(r.path(), '/songs/new.thunder'); assert.ok(r.drive());
  r.run('undoStep(-1)');
  assert.equal(r.c.S.name, 'Old 2', 'undo still reaches the old song');
  assert.equal(r.path(), null, 'Save must ask where'); assert.equal(r.drive(), null);
  assert.match(r.toasts.at(-1), /Save asks where/);
});
test('redo back into the new project after saving the old song elsewhere leaves that file too', () => {
  const r = rig();
  r.newProject('New'); r.run('undoStep(-1)'); r.run("projSet('/songs/old.thunder', null)"); r.run('undoStep(1)');
  assert.equal(r.c.S.name, 'New'); assert.equal(r.path(), null);
});
test('undo and redo within one project keep its file, before and after a project change', () => {
  const r = rig();
  r.run("projSet('/songs/old.thunder', null)"); r.edit('Old 2'); r.run('undoStep(-1)'); r.run('undoStep(1)');
  assert.equal(r.path(), '/songs/old.thunder'); assert.equal(r.toasts.at(-1), 'Redo');
  r.newProject('New'); r.run("projSet('/songs/new.thunder', null)"); r.edit('New 2'); r.run('undoStep(-1)');
  assert.equal(r.c.S.name, 'New'); assert.equal(r.path(), '/songs/new.thunder'); assert.equal(r.toasts.at(-1), 'Undo');
});
test('a new project over an identical blank one: undoing past it still leaves the file', () => {
  const r = rig();
  r.edit('Blank'); r.newProject('Blank'); r.run("projSet('/songs/b.thunder', null)"); r.run('undoStep(-1)');
  assert.equal(r.c.S.name, 'Old'); assert.equal(r.path(), null);
});
