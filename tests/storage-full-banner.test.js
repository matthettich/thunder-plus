// Audit D8: "storage is full" was one flag for every key, so a good kit write took the banner away while the song autosave was still failing.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const code = src.match(/var storeBad\b[^\n]*\nfunction storeWrite\(key, json\)\{[\s\S]*?\n\}\n/)[0];

function world() {
  const full = new Set(), bars = [];
  const c = vm.createContext({ Set, console: { warn() {} }, KEY: 'kit', kitHeld: false, localStorage: { setItem: k => { if (full.has(k)) throw new Error('quota'); } },
    document: { getElementById: id => bars.find(b => b.id === id) || null, createElement: () => { const b = { addEventListener() {}, remove() { bars.splice(bars.indexOf(b), 1); } }; return b; }, body: { append: b => bars.push(b) } } });
  vm.runInContext(code, c);
  return { c, full, shown: () => bars.length };
}

test('the banner stays while the key that failed is still failing, whatever else is written', () => {
  const w = world(); w.full.add('song');
  assert.equal(w.c.storeWrite('song', 'x'), false); assert.equal(w.shown(), 1);
  assert.equal(w.c.storeWrite('kit', 'y'), true); assert.equal(w.shown(), 1, 'a kit write does not clear the song failure');
  w.full.delete('song'); assert.equal(w.c.storeWrite('song', 'x'), true); assert.equal(w.shown(), 0);
});
test('with two keys failing, the banner goes only when both have written', () => {
  const w = world(); w.full.add('song').add('kit'); w.c.storeWrite('song', 'x'); w.c.storeWrite('kit', 'y'); assert.equal(w.shown(), 1, 'one banner');
  w.full.delete('kit'); w.c.storeWrite('kit', 'y'); assert.equal(w.shown(), 1);
  w.full.delete('song'); w.c.storeWrite('song', 'x'); assert.equal(w.shown(), 0);
});
