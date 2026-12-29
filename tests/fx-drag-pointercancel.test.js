// A CANCELLED FX SLOT DRAG (audit U6): the FX screen's slot drag never handled pointercancel, so its window listeners and
// drop highlight stayed and the next release anywhere moved the effect. The block is cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const m = H.read('index.html').match(/\ngrid\.addEventListener\('pointerdown', e => \{\n  if \(tv !== 'fx'[\s\S]*?\n\}, true\);\n/);

function rig(phone = false) {
  assert.ok(m, 'could not find the FX screen drag: the code moved, this test needs updating');
  const win = new Map(), moves = [];
  const cls = () => { const s = new Set(); return { add: x => s.add(x), remove: x => s.delete(x), has: x => s.has(x) }; };
  const row = y => { const ln = { classList: cls() }, cell = { dataset: { y: String(y) }, closest: q => q === '.ln' ? ln : cell }; return { ln, cell }; };
  const a = row(1), b = row(2);
  let down;
  const c = { fxInline: () => phone, tv: 'fx', FXSLOTS: 8, MT: 8, cFxT: 0, cFxS: 0, cs: { fx: { y: 1 } }, S: { tfx: [['dly', 'rev']], mfx: [] }, draw() {}, setTimeout() {},
    fxMove: (...x) => moves.push(x), grid: { addEventListener: (t, f) => { down = f; } }, document: { elementFromPoint: () => b.cell },
    addEventListener: (t, f) => { if (!win.has(t)) win.set(t, new Set()); win.get(t).add(f); }, removeEventListener: (t, f) => { if (win.has(t)) win.get(t).delete(f); } };
  vm.createContext(c); vm.runInContext(m[0], c);
  const fire = (t, o = {}) => [...(win.get(t) || [])].forEach(f => f({ pointerId: 1, clientX: 0, clientY: 40, ...o }));
  down({ button: 0, pointerType: 'pen', pointerId: 1, clientX: 0, clientY: 0, target: { closest: () => a.cell } });
  fire('pointermove');
  assert.ok(a.ln.classList.has('fxdrag') && b.ln.classList.has('fxdrop'), 'the drag is under way');
  return { a, b, c, down, fire, moves, left: () => [...win.values()].reduce((n, s) => n + s.size, 0) };
}
test('a released drag moves the effect (as before) and leaves no listener', () => {
  const r = rig(); r.fire('pointerup');
  assert.equal(r.moves.length, 1); assert.deepEqual(r.moves[0], [0, 0, 1]);
});
test('a cancelled drag moves nothing, clears its marks, and a later release does nothing', () => {
  const r = rig(); r.fire('pointercancel');
  assert.equal(r.left(), 0, 'no listener stays');
  assert.ok(!r.a.ln.classList.has('fxdrag') && !r.b.ln.classList.has('fxdrop'));
  r.fire('pointermove'); r.fire('pointerup');
  assert.deepEqual(r.moves, []); assert.ok(!r.b.ln.classList.has('fxdrop'));
});
test('another pointer cancelled (a palm on the glass) leaves the pen’s drag alone', () => {
  const r = rig(); r.fire('pointercancel', { pointerId: 7 }); r.fire('pointerup'); assert.equal(r.moves.length, 1);
});
test('a phone (the press moved no cursor): a drag takes the cursor with the effect, a plain release moves the cursor to the slot', () => {
  const r = rig(true); r.c.cs.fx.y = 3; r.c.cFxS = 2; r.fire('pointerup');
  assert.deepEqual([r.moves.length, r.c.cFxS], [1, 0], 'cFxS is the dragged slot when fxMove runs');
  const q = rig(true); q.fire('pointercancel'); q.c.cs.fx.y = 3;
  q.down({ button: 0, pointerType: 'mouse', pointerId: 1, clientX: 0, clientY: 0, target: { closest: () => q.a.cell } }); q.fire('pointerup');
  assert.equal(q.c.cs.fx.y, 1); assert.equal(q.moves.length, 0);
});
