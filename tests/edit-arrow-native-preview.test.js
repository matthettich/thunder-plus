// EDIT + arrows (and every cursor preview, aud()) must offer the note to the native core as a hand-played note: preview(..., hand = true).
// Without hand, ncHandNote had no track and returned null, so the page's own AudioContext sounded it (owner, 19 Dec: slow on the phone).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const src = fs.readFileSync(path.join(__dirname, '..', 'index.html'), 'utf8');
test('aud() previews as a hand-played note', () => {
  const m = src.match(/function aud\(r\)\{[\s\S]*?\n  if \(audKey/);
  assert.ok(m, 'aud found');
  assert.match(m[0], /preview\(ii, n, r\[VC\], poly, null, !!audKey, entryTrack\(\), true\)/);
});
