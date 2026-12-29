// Audit N6: a save / open picker's answer was lost when Android had killed (or re-created) the app behind the picker: nothing was written and nothing said. The pending request now rides in the saved instance state.
// Source-level (there is no Android here).
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const H = require('./helpers');
const fs = require('fs'), path = require('path');
const dir = 'native/android/app/src/main/java/app/thunderplus/nativetest/';
// a copy of the web app alone (the wasm parity run tests one) has no native/ folder: nothing to read there
const here = fs.existsSync(path.join(__dirname, '..', dir, 'SongFiles.kt')), opt = { skip: !here && 'no native/ folder in this tree' };
const rd = f => here ? H.read(dir + f) : '';
const main = rd('MainActivity.kt'), songs = rd('SongFiles.kt'), web = rd('WebFiles.kt');
const fn = (src, head) => { const i = src.indexOf(head); assert.ok(i >= 0, 'missing: ' + head); return src.slice(i, src.indexOf('\n    }\n', i)); };

test('the Activity saves the pending pickers and restores them before any result is delivered', opt, () => {
  assert.match(main, /override fun onSaveInstanceState\(outState: Bundle\) \{[^\n]*WebFiles\.saveState\(outState\); SongFiles\.saveState\(outState\)/);
  const create = fn(main, 'override fun onCreate(');
  for (const s of ['WebFiles.restoreState(savedInstanceState)', 'SongFiles.restoreState(savedInstanceState)']) assert.ok(create.includes(s), 'missing: ' + s);
});
test('a download save: the cache file of the save dialog is remembered and written when the answer comes', opt, () => {
  assert.match(fn(web, 'fun saveState('), /putString\(K_SAVE_FILE, s\.file\.absolutePath\)/);
  const r = fn(web, 'fun restoreState(');
  assert.match(r, /saving = t/);
  assert.match(r, /transfers\[t\.id\] = t/, 'so the start-up cache clean leaves the file');
  assert.match(fn(web, 'private fun savePicked('), /else if \(uri != null\)[\s\S]*SaveMessages\.failed\(/, 'an answer with nothing to write is said');
});
test('a chooser whose page is gone says so', opt, () => {
  assert.match(fn(web, 'fun onResult('), /req == lostChooser/);
});
test('song save-as: the text is on disk before the dialog, and a restored answer writes it and says the outcome', opt, () => {
  const s = fn(songs, 'private fun saveAs(');
  assert.ok(s.indexOf('keepPendingText(ctx, bytes)') >= 0 && s.indexOf('keepPendingText(ctx, bytes)') < s.indexOf('startActivityForResult'));
  const r = fn(songs, 'private fun finishRestored(');
  assert.match(r, /writeNew\(ctx, uri, text, p\.bom, keepRecovery = true\)/);
  assert.match(r, /SaveMessages\.saved\(/);
  assert.match(r, /SaveMessages\.failed\(/);
  assert.match(r, /"file\.opened"/, 'an opened file reaches the new page');
  assert.match(fn(songs, 'fun restoreState('), /restored = true/);
});
test('an Activity that is only being re-created keeps its pickers', opt, () => {
  assert.match(fn(songs, 'fun onActivityDestroyed('), /if \(!a\.isFinishing\) return/);
  assert.match(fn(web, 'fun onActivityDestroyed('), /a == null \|\| a\.isFinishing/);
});
