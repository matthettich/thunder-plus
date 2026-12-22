// The shared extractor the tests take code with (tests/helpers/extract.js): by name, from real parses, never silently the wrong thing.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const X = require('./helpers/extract');
const JS = { name: 'sample.js', text: [
  '(() => {',
  '  const K = 3;',
  '  function twice(x){ return x * 2; }',
  '  function use(x){ return twice(x) + K; }',
  '  class Box { open(x){ return x; } }',
  '  /* ===PART START=== */ let p = 1; /* ===PART END=== */',
  '})();'].join('\n') };

test('extract: declarations by name, in file order, also inside the file-wide wrapper; {text, name} input works', () => {
  assert.equal(X.extract(JS, 'twice'), 'function twice(x){ return x * 2; }');
  assert.equal(X.extract(JS, ['use', 'K']), 'const K = 3;\nfunction use(x){ return twice(x) + K; }');
});
test('run and closure: the code runs; closure brings what it needs and leaves out what stop names', () => {
  assert.equal(X.run(JS, ['K', 'twice', 'use']).use(5), 13);
  assert.equal(X.runClosure(JS, 'use').use(1), 5);
  assert.equal(vm.runInNewContext(X.closure(JS, 'use', { stop: ['twice'] }) + '\nuse(1)', { twice: () => 100 }), 103);
});
test('method and region', () => {
  assert.equal(X.method(JS, 'Box', 'open'), 'open(x){ return x; }');
  assert.match(X.region(JS, 'PART'), /let p = 1;/);
  assert.throws(() => X.method(JS, 'Box', 'shut'), /Box has no shut/); assert.throws(() => X.region(JS, 'NONE'), /no NONE region/);
});
test('a missing name throws, and so does one declared inside an ordinary function only', () => {
  assert.throws(() => X.extract(JS, 'nothing'), /sample\.js: nothing called nothing/);
  assert.throws(() => X.extract({ name: 'inner.js', text: 'function f(){ const hidden = 1; }' }, 'hidden'), /nothing called hidden/);
});
test('an ambiguous name throws', () => {
  assert.throws(() => X.extract({ name: 'twice.js', text: 'function f(){}\n(() => { function f(){} })();' }, 'f'), /f is declared 2 times/);
});
test('a page: the inline scripts are read, script tags with a src are not', () => {
  const page = { name: 'p.html', text: '<!doctype html><script src="a.js"></script><p>function no(){}</p><script>function yes(){ return 1; }</script>' };
  assert.equal(X.run(page, 'yes').yes(), 1); assert.throws(() => X.extract(page, 'no'), /nothing called no/);
});
