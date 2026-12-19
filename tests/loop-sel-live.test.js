// LOOP SEL turned on, or its selection changed, WHILE the song plays (owner, 14 Dec, Windows desktop, native engine, build 808: "only works if I stop with the playhead inside the selection and play again").
// syncLoop (run from draw) returned at once when the play had started without a selection loop (tp.loopV ''), so the LOOP SEL button and a new selection never reached the sequencer
// (the web engine too; LP.SEL had its own path since build 760). Build 816: syncLoop arms the Arrange selection on a running song play and sends it (setLoop -> the native client's `loop` message).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const fn = n => { const m = src.match(new RegExp('function ' + n + '\\([^)]*\\)\\{[\\s\\S]*?\\n\\}\\n')); assert.ok(m, n); return m[0]; };
function rig(o = {}) {
  const c = Object.assign({ tp: { on: true, mode: 'song', loopV: '', seq: { calls: [], setLoop(l) { this.calls.push(l); } } }, loopSel: true, lsLock: false, loopPat: false, loopQ: false, loopArm: null, tv: 'song', selA: { v: 'song' }, S: { song: Array.from({ length: 20 }, () => [1]) },
    selRect: () => ({ y0: 4, y1: 7 }), onPset: () => false, patLoopRow: () => 0, toast() {}, tpLog() {}, hx: n => n.toString(16), lpSelClear() { c.loopSel = false; c.loopArm = null; } }, o);
  vm.createContext(c); vm.runInContext(fn('lpSelHeld') + fn('syncLoop') + '\nthis.f = syncLoop;', c); return c;
}
test('LOOP SEL pressed while the song plays (play began with no loop): the selected rows go to the sequencer at once', () => {
  const c = rig(); c.f(); assert.deepEqual(JSON.parse(JSON.stringify(c.tp.seq.calls)), [{ v: 'song', y0: 4, y1: 7 }]); assert.equal(c.tp.loopV, 'song');
});
test('the selection changed while it plays: the loop follows (not locked); locked: it holds', () => {
  const c = rig(); c.f(); c.selRect = () => ({ y0: 6, y1: 9 }); c.f(); assert.deepEqual(JSON.parse(JSON.stringify(c.tp.seq.calls[c.tp.seq.calls.length - 1])), { v: 'song', y0: 6, y1: 9 });
  const d = rig({ lsLock: true, loopArm: { v: 'song', y0: 2, y1: 3 } }); d.f(); assert.deepEqual(JSON.parse(JSON.stringify(d.tp.seq.calls[0])), { v: 'song', y0: 2, y1: 3 });
});
test('nothing is sent: LOOP SEL off, another screen, a phrase play, or rows with no block', () => {
  for (const o of [{ loopSel: false }, { tv: 'phrase' }]) { const c = rig(o); c.f(); assert.equal(c.tp.seq.calls.length, 0, JSON.stringify(o)); }
  const p = rig(); p.tp.mode = 'phrase'; p.f(); assert.equal(p.tp.seq.calls.length, 0);
  const e = rig({ S: { song: Array.from({ length: 20 }, () => []) } }); e.f(); assert.equal(e.tp.seq.calls.length, 0);
});
