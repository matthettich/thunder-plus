// build 748: the Media Session artwork is only given on http(s) pages (a native shell's app:// page makes MediaImage throw a warning).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
test('msArtOk: true on http / https, false on app: / file:', () => {
  const m = /function msArtOk\(\)\{[^\n]*\}/.exec(src); assert.ok(m, 'msArtOk exists');
  const run = protocol => vm.runInNewContext(m[0] + '; msArtOk()', { location: { protocol } });
  assert.equal(run('http:'), true); assert.equal(run('https:'), true); assert.equal(run('app:'), false); assert.equal(run('file:'), false);
});
test('msMeta only builds the icons through msArtOk()', () => {
  assert.match(src, /artwork:msArtOk\(\) \? \[msIcon\('icons\/plus-icon-192\.png\?v=3', '192x192'\), msIcon\('icons\/plus-icon-512\.png\?v=3', '512x512'\)\] : \[\]/);
});
test('msMeta on an app:// page sets metadata with no artwork', () => {
  const m = /function msArtOk\(\)\{[^\n]*\}/.exec(src), n = /function msMeta\(force\)\{[\s\S]*?\n\}/.exec(src); assert.ok(m && n);
  const ms = {}; const ctx = { navigator: { mediaSession: ms }, MediaMetadata: function (o) { Object.assign(this, o); }, bgOn: true, tp: { on: true }, msTitleNow: null, msTitle: () => 'x', msIcon: () => ({}), msLog() {}, location: { protocol: 'app:' } };
  vm.runInNewContext(m[0] + '\n' + n[0] + '\nmsMeta(true)', ctx);
  assert.equal(ms.metadata.artwork.length, 0);
});
