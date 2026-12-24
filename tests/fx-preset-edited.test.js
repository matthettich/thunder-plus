// A parameter change keeps the effect preset's name and marks it (name *); applying or saving a preset clears the mark; the mark is saved with the song.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), H = require('./helpers');
const HTML = H.read('index.html');

test('source: an edit marks the preset name, it never removes it', () => {
  assert.ok(!/delete [fg]\.pname/.test(HTML), 'no path drops the preset name');
  assert.match(HTML, /set:v => \{ f\[q\.k\] = v; if \(f\.pname\) f\.pmod = 1;/);
  assert.equal((HTML.match(/f\.pname\.toUpperCase\(\) \+ \(f\.pmod \? ' \*' : ''\)/g) || []).length, 2, 'built-in and pump PRESET rows');
  assert.match(HTML, /if \(o\.pmod\) f\.pmod = 1;/, 'load keeps the mark');
  assert.ok((HTML.match(/delete f\.pmod/g) || []).length >= 4, 'apply, save and a window preset clear it');
});
