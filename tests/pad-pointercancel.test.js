// A CANCELLED TOUCH ON THE PAD (audit U5): pointercancel (the system takes the gesture) on EDIT, ALT or SHIFT performed the
// tap, as a real lift does. The pad's key wiring and release() are cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const cut = (re, what) => { const m = src.match(re); assert.ok(m, 'could not find ' + what + ': the code moved, this test needs updating'); return m[0]; };
const code = cut(/\nfunction release\(b, fromKey\)\{[\s\S]*?\n\}\n/, 'release') + cut(/\ndocument\.querySelectorAll\('#trk \.k\[data-b\]'\)\.forEach\(k => \{[\s\S]*?\n\}\);\n/, 'the pad key wiring');

function rig(b) {
  const on = {}, log = [];
  const k = { dataset: { b }, classList: { add() {}, remove() {} }, setPointerCapture() {}, addEventListener: (t, f) => { on[t] = f; } };
  const c = { document: { querySelectorAll: () => [k] }, held: { shift: false, opt: false, edit: false }, used: { shift: false, opt: false, edit: false },
    latch: { shift: false, opt: false }, latchOn: true, selA: { v: 'phrase' }, lastTap: { t: 5000, key: 'x', empty: false }, rep: 0, clearTimeout() {},
    editTap: () => log.push('tap'), copySel: () => log.push('copy'), keyVis() {}, ptrJust: () => true,
    press: n => { if (n in c.held) { c.held[n] = true; c.used[n] = false; } } };
  vm.createContext(c); vm.runInContext(code, c);
  const ev = (t, id = 1) => on[t]({ pointerId: id, preventDefault() {} });
  return { c, ev, log };
}
test('a lifted EDIT taps and a lifted ALT copies the selection (as before)', () => {
  let r = rig('edit'); r.ev('pointerdown'); r.ev('pointerup'); assert.deepEqual(r.log, ['tap']);
  r = rig('opt'); r.ev('pointerdown'); r.ev('pointerup'); assert.deepEqual(r.log, ['copy']);
});
test('a cancelled EDIT or ALT does nothing, lets the key go, and the next tap is a first one', () => {
  let r = rig('edit'); r.ev('pointerdown'); r.ev('pointercancel');
  assert.deepEqual(r.log, []); assert.equal(r.c.held.edit, false); assert.equal(r.c.lastTap.t, 0, 'no double tap with the tap before');
  r.ev('pointerdown'); r.ev('pointerup'); assert.deepEqual(r.log, ['tap'], 'the key works again');
  r = rig('opt'); r.ev('pointerdown'); r.ev('pointercancel');
  assert.deepEqual(r.log, []); assert.equal(r.c.held.opt, false); assert.equal(r.c.latch.opt, false);
});
test('a cancelled ALT or SHIFT does not latch', () => {
  for (const b of ['opt', 'shift']) { const r = rig(b); r.c.selA = null; r.ev('pointerdown'); r.ev('pointercancel'); assert.equal(r.c.latch[b], false, b); assert.equal(r.c.held[b], false, b); }
});
test('a cancel for a pointer that is not on the key changes nothing', () => {
  const r = rig('edit'); r.ev('pointerdown', 1); r.ev('pointercancel', 2); r.ev('pointerup', 1); assert.deepEqual(r.log, ['tap']);
});
