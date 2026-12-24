// Owner, build 883: "hard to see which cell is under cursor on arrange". The ring outside, a page-coloured line inside, in skin variables only.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const src = require('./helpers').read('index.html');
test('the Arrange cursor has a ring and a contrasting inner line, from skin variables', () => {
  const rule = src.match(/^\.tarr \.tagrid b\.c:not\(#zz\)\{(.*)\}$/m);
  assert.ok(rule);
  assert.match(rule[1], /outline:3px solid var\(--ar-cur\)/);
  assert.match(rule[1], /box-shadow:inset 0 0 0 2px var\(--ar-bg\), inset 0 0 0 3px var\(--ar-cur\)!important/);
  assert.doesNotMatch(rule[1], /#[0-9a-fA-F]{3,6}\b/);
});
