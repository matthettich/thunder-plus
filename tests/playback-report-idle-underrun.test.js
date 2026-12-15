// Owner, 14 Dec (native engine on, Windows): the playback report's `underrun ×N` grew while idle. It is the PAGE context's playbackStats (unused when the native engine plays).
// With the native engine on the clock line leaves the page context's stats out; the web engine still shows them.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const m = src.match(/function pbStatsTxt\(st\)\{[^\n]*\n/);
assert.ok(m, 'pbStatsTxt not found');
assert.match(src, /pbLog\(`clock [^\n]*\$\{pbStatsTxt\(st\)\}|pbStatsTxt\(st\) \+ \(b \?/, 'the clock line uses pbStatsTxt');
const rig = on => { const c = { NCON: () => on }; vm.createContext(c); vm.runInContext(m[0], c); return c; };
const st = { totalDuration: 12.5, underrunDuration: 0.4, underrunEvents: 7 };
test('native engine on: idle page-context underruns are not in the report line', () => {
  assert.equal(vm.runInContext('pbStatsTxt(' + JSON.stringify(st) + ')', rig(true)), '');
});
test('web engine: the stats are shown as before', () => {
  assert.equal(vm.runInContext('pbStatsTxt(' + JSON.stringify(st) + ')', rig(false)), ' · stats total 12.50 underrun 0.40 ×7');
  assert.equal(vm.runInContext('pbStatsTxt(null)', rig(false)), '');
});
