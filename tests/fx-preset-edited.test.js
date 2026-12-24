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
test('source: the built-in effects keep the name and the mark through a load; the pump window follows its own edits and saves', () => {
  const f = HTML.slice(HTML.indexOf('function normTfx(o){'), HTML.indexOf('\n}\n', HTML.indexOf('function normTfx(o){')));
  assert.match(f, /f\.pname = o\.pname\.slice\(0, 80\); if \(o\.pmod\) f\.pmod = 1;/);
  const K = H.read('pump/ui/kit.js'); assert.match(K, /if \(this\.preset\) this\.edited = true;/); assert.match(K, /this\.preset = name; this\.edited = false;/);
});
