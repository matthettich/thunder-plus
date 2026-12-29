// Audit N1: the Android shell's "save as" may be pointed at a song that is already there (the system dialog hands back the existing document), so a failed write must never delete it.
// Source-level (there is no Android here); the rule itself is also JVM-tested (SaveSafetyTest.kt).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const fs = require('fs'), path = require('path');
const dir = 'native/android/app/src/main/java/app/thunderplus/nativetest/';
// a copy of the web app alone (the wasm parity run tests one) has no native/ folder: nothing to read there
const here = fs.existsSync(path.join(__dirname, '..', dir, 'SongFiles.kt')), opt = { skip: !here && 'no native/ folder in this tree' };
const rd = f => here ? H.read(dir + f) : '';
const songs = rd('SongFiles.kt'), web = rd('WebFiles.kt'), model = rd('FileModel.kt');
const fn = (src, name) => { const i = src.indexOf('private fun ' + name + '('); assert.ok(i >= 0, 'missing: ' + name); return src.slice(i, src.indexOf('\n    }\n', i)); };

test('writeNew deletes only a document that was new, decided before the write', opt, () => {
  const body = fn(songs, 'writeNew');
  assert.match(body, /val fresh = made \|\| holdsNothing\(ctx, uri\)/);
  assert.ok(body.indexOf('val fresh') < body.indexOf('overwrite'), 'asked before anything is written');
  assert.match(body, /fun discard\(\) \{ if \(fresh\) deleteNew\(ctx, uri\) \}/);
  assert.equal((body.match(/deleteNew\(/g) || []).length, 1, 'every delete goes through the guard');
  assert.equal((songs.match(/[^n] deleteNew\(ctx/g) || []).length, 1, 'no other caller');
});
test('only the shell\'s own createDocument is taken as new without looking', opt, () => {
  assert.equal((songs.match(/made = true/g) || []).length, 1);
  assert.match(songs, /writeNew\(ctx, made, text, false, made = true\)/);
  assert.match(songs, /REQ_CREATE -> reply\(p\.id, writeNew\(ctx, uri, p\.text \?: "", p\.bom\)\)/);
  assert.match(model, /fun holdsNothing\(size: Long\?, firstByte: Int\?\): Boolean = \(size == null \|\| size <= 0L\) && firstByte == -1/);
});
test('an existing file gets the new bytes through a cache file', opt, () => {
  assert.match(fn(songs, 'writeNew'), /if \(fresh\) overwrite\(ctx, uri, bytes\) else overwriteStaged\(ctx, uri, bytes\)/);
  const body = fn(songs, 'overwriteStaged');
  const at = s => { const i = body.indexOf(s); assert.ok(i >= 0, 'missing: ' + s); return i; };
  assert.ok(at('ctx.cacheDir') < at('f.writeBytes(bytes)') && at('f.writeBytes(bytes)') < at('overwrite(ctx, uri, staged)'));
});
test('the download-path copy opens its source before it empties the destination, and never deletes it', opt, () => {
  const body = fn(web, 'copyOut');
  assert.ok(body.indexOf('src.inputStream()') < body.indexOf('openFileDescriptor(uri, "wt")'));
  assert.doesNotMatch(web, /deleteDocument/);
});
