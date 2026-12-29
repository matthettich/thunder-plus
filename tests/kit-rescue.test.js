// Audit D7: a saved kit that could not be read gave the factory kit, and the first pad edit wrote it over the saved one. The unreadable text
// is now copied aside (and its samples kept), and the user is told. The real functions are cut out of index.html.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
function cut(re, what) { const m = src.match(re); assert.ok(m, 'index.html: could not find ' + what); return m[0]; }
const CODE = () => [
  cut(/const KEY = 'thunderplus-kit-v1'[\s\S]*?\n\/\* -+ parameter definitions/, 'the storage keys').replace(/\n\/\* -+ parameter definitions$/, '\n'),
  cut(/var storeBad\b[^\n]*\nfunction storeWrite\(key, json\)\{[\s\S]*?\n\}\n/, 'storeWrite'),
  cut(/function loadSaved\(\)\{[^\n]*\n/, 'loadSaved'), (src.match(/function kitRescue\(raw\)\{[\s\S]*?\nfunction kitRescueShow\(\)\{[\s\S]*?\n\}\n/) || ['function kitRescueShow(){}'])[0],
].join('\n');
const K = 'thunderplus-kit-v1', R = 'thunderplus-kit-rescue-v1';

function world(ls, { noRoom = false, pick = { dl: true } } = {}) {
  const bars = [], saved = [];
  const c = vm.createContext({ console: { warn() {} }, JSON, Set, Blob, setTimeout() {},
    localStorage: { getItem: k => k in ls ? ls[k] : null, setItem: (k, v) => { if (noRoom && k === R) throw new Error('quota'); ls[k] = String(v); } },
    kitFromJSON: j => { if (!j.voices) throw new Error('Not a Thunder kit'); return j; }, pickOut: async () => pick, writeOut: async (to, name, blob) => saved.push([name, await blob.text()]), toastErr() {},
    document: { getElementById: () => null, createElement: () => { const b = { on: {}, addEventListener(e, f) { this.on[e] = f; }, remove() { bars.splice(bars.indexOf(b), 1); } }; return b; }, body: { append: b => bars.push(b) } } });
  vm.runInContext(CODE(), c);
  return { c, ls, bars, saved };
}

for (const [label, raw] of [['text that does not parse', '{"voices":[{"ref":"a"'], ['a kit the reader rejects', '{"name":"x"}']]) {
  test('an unreadable saved kit (' + label + ') is copied aside before anything can write over it, and said', async () => {
    const w = world({ [K]: raw, [R]: 'older rescue' });
    assert.equal(w.c.loadSaved(), null); assert.equal(w.ls[R], raw, 'the raw text, over any older copy');
    w.c.kitRescueShow(); assert.equal(w.bars.length, 1); assert.match(w.bars[0].textContent, /could not be opened/);
    assert.equal(w.c.storeWrite(K, 'factory'), true); assert.equal(w.ls[K], 'factory', 'with the copy made, the kit saves as usual');
    await w.bars[0].on.click(); assert.deepEqual(w.saved, [['thunder-unreadable-kit.json', raw]]); assert.equal(w.bars.length, 0);
  });
}
test('a readable kit, or none, leaves no copy and no message', () => {
  for (const ls of [{ [K]: '{"voices":[]}' }, {}]) { const w = world(ls); w.c.loadSaved(); w.c.kitRescueShow(); assert.equal(w.ls[R], undefined); assert.equal(w.bars.length, 0); }
});
test('no room for the copy: the saved kit is not written over until its text has been saved to a file', async () => {
  const cancel = world({ [K]: 'junk' }, { noRoom: true, pick: null }); cancel.c.loadSaved(); cancel.c.kitRescueShow();
  cancel.c.storeWrite(K, 'factory'); assert.equal(cancel.ls[K], 'junk'); cancel.c.storeWrite('song', 's'); assert.equal(cancel.ls.song, 's', 'only the kit is held');
  await cancel.bars[0].on.click(); cancel.c.storeWrite(K, 'factory'); assert.equal(cancel.ls[K], 'junk', 'a cancelled save keeps the hold'); assert.equal(cancel.bars.length, 1);
  const ok = world({ [K]: 'junk' }, { noRoom: true }); ok.c.loadSaved(); ok.c.kitRescueShow(); await ok.bars[0].on.click(); ok.c.storeWrite(K, 'factory'); assert.equal(ok.ls[K], 'factory');
});
test('the tidy keeps the samples the copy names', () => {
  assert.match(src, /for \(const k of \[KEY, TK, DSK, KIT_RESCUE\]\)/);
  assert.match(src, /for \(const k of \[DSK, KIT_RESCUE\]\)/);
});
