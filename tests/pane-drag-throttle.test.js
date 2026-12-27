// Dragging the Arrange width or the dock split (owner, 27 Dec: "resizing panes … looked slow"): the heavy re-fit waits its turn between moves, and the last size is always fitted.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');

test('Arrange width drag: the gap is counted from the end of the last fit and grows with its cost', () => {
  assert.match(src, /if \(!arrDrag\.t \|\| now - arrDrag\.t > arrDrag\.gap\)\{ arrInvalidate\(\); fit\(\); draw\(\); arrDrag\.t = performance\.now\(\); arrDrag\.gap = Math\.max\(120, 2 \* \(arrDrag\.t - now\)\); \}/);
  assert.match(src, /try \{ localStorage\.setItem\(arrWKey\(\), String\(arrW\)\); \} catch\(_\)\{\}\n  arrLayout\(true\);/, 'release re-fits');
});

test('dock split drag: relayout waits between moves; release does what is owed', () => {
  assert.match(src, /if \(d\)\{ if \(d\.t && now - d\.t < d\.gap\)\{ d\.owed = true; return; \}/);
  assert.match(src, /const owed = fgdDrag && fgdDrag\.owed; fgdDrag = null; if \(owed\) fgdRelayout\(\);/);
});
