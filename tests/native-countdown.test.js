// The header countdown (LEFT / TO) on a native run: ncLenEl / ncLenTxt follow the engine's `pos` row (or, with no `pos`, where PLAY started) instead of tp.t0 / ctx.currentTime.
// The pieces are cut out of index.html as it ships; the non-native branch of tickLen must be left as it was.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = re => { const m = src.match(re); assert.ok(m, 'not found: ' + re); return m[0]; };
const FN = cut(/function ncLenEl\([\s\S]*?\n\}\nfunction ncLenTxt\(\)\{[\s\S]*?\n\}\n/);
const MMSS = cut(/function mmss\(s\)\{[^\n]*\n/);
function rig(tab, tp, lenMode = 0) {
  const sb = { tp, lenMode, Math, Map, isFinite, performance: { now: () => sb.__now }, __now: 0, songBlockTop: r => 0, songLenTab: () => tab, lenTabOk: () => true, songLenTabAsync: () => {}, String };
  vm.createContext(sb); vm.runInContext(MMSS + FN, sb); return sb;
}
// rows 0..3 start at 0, 10, 20, 30 s; the block ends at 40 s
const tab = () => ({ top: 0, end: 40, at: new Map([[0, 0], [1, 10], [2, 20], [3, 30]]) });
const mk = (o = {}) => Object.assign({ nc: true, on: true, mode: 'song', row0: 0, ncA: null, ncP: 0, ncT: null }, o);

test('with pos: LEFT counts from the engine row plus the page clock', () => {
  const p = mk({ ncA: { row: 2, st: 0, at: 1000 } }), s = rig(tab(), p); s.__now = 5000;
  assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:16');   // 20 + 4 s in: 16 s left
});
test('with pos: stays inside its row (no event for a while), and a loop back to row 0 restarts the count', () => {
  const p = mk({ ncA: { row: 1, st: 0, at: 0 } }), s = rig(tab(), p); s.__now = 99000;
  assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:20');   // held at the start of row 2 (20 s)
  p.ncA = { row: 0, st: 0, at: 99000 }; assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:40');
});
test('play from a row other than 0, no pos yet: the fallback anchors at PLAY and ticks', () => {
  const p = mk({ row0: 2, ncP: 5000 }), s = rig(tab(), p); s.__now = 5000;
  assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:20'); s.__now = 8000; assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:17');
});
test('before PLAY reached the shell: holds the start; no pos: wraps at the end of the song', () => {
  const p = mk({ row0: 1 }), s = rig(tab(), p); s.__now = 123456;
  assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:30');
  p.ncP = 1000; s.__now = 1000 + 30000 + 5000; assert.equal(vm.runInContext('ncLenTxt()', s), 'LEFT 0:35');   // went round: 5 s into the next pass
});
test('TO mode, and a table that cannot tell (the text is kept)', () => {
  const p = mk({ ncA: { row: 3, st: 0, at: 0 } }), s = rig(tab(), p, 1); s.__now = 2500;
  assert.equal(vm.runInContext('ncLenTxt()', s), 'TO 0:32');
  const e = rig({ top: 0, end: 0, at: new Map() }, mk()); assert.equal(vm.runInContext('ncLenTxt()', e), null);
});
test('source guards: tickLen takes the native branch only for tp.nc with the native run (tp.nc) on; the old branch is the same text', () => {
  assert.match(src, /if \(tp\.on && tp\.nc\)\{[^\n]*\n[^\n]*ncLenTxt\(\)[^\n]*\n  \} else if \(tp\.on\)\{\n    if \(tp\.mode !== 'song'\) txt = '—';\n    else \{\n      if \(tp\.lenTot == null\)/);
  assert.match(src, /if \(tot_ok\(tp\) && ctx\.currentTime - tp\.t0 > tp\.lenTot \+ 0\.05\)\{ tp\.t0 \+= tp\.lenTot;/);
  assert.match(src, /const el = Math\.max\(0, ctx\.currentTime - tp\.t0\), tot = tp\.lenTot;/);
});
test('the client only hands pos / played to the page while a native PLAY is out, and sends nothing for them', () => {
  const c = H.read('thunder-core-client.js');
  assert.match(c, /on\('pos', function \(m\) \{ if \(playSent && host\.pos\)/);
  assert.match(c, /try \{ if \(host\.played\) host\.played\(\); \}/);
});
