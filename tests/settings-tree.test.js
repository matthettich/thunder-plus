// SETTINGS TREE (3 Dec, owner; docs/SETTINGS-AUDIT.md A4/A5): the Song / Editing / Screen / App menus built from projRows().
// Every row has one home, the menu names point at real rows, Keep screen on is in the menus once. Source checks only.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
const block = (() => { const a = src.indexOf('const SET_SHEETS = true;'), b = src.indexOf('const rowKey = r =>'); assert.ok(a > 0 && b > a, 'tree block found'); return src.slice(a, b); })();
const T = (() => { const ctx = {}; vm.createContext(ctx); vm.runInContext(block + '\nthis.T = {SHEETS, SHEET_QUICK, QUICK_VIEW, MENU_SKIP, MENU_LOOSE, MENU_APP, MENU_HOME, MENU_NAMES, MENU_VALUES};', ctx); return ctx.T; })();
const rowKey = l => l.replace(/\s+\d+$/, '');
const rows = (() => { const a = src.indexOf('function projRows(){'), b = src.indexOf('\n}\n', a); return [...src.slice(a, b).matchAll(/\{l:'([^']+)'/g)].map(m => rowKey(m[1].trim())); })();
const sheetKeys = Object.values(T.SHEETS).flatMap(K => K.groups.flatMap(([, ks]) => Array.isArray(ks) ? ks : []));

test('projRows has the rows we expect to place', () => { assert.ok(rows.length > 90, 'row count ' + rows.length); for (const k of ['TEMPO', 'FOLLOW', 'KEEP SCREEN ON', '› ALL PHRASES TO', 'FLX 11–FF']) assert.ok(rows.includes(k), k); });
test('every projRows key has exactly one home: one sheet, or skipped, or loose on purpose, or App > Battery', () => {
  const homes = k => [sheetKeys.filter(x => x === k).length, T.MENU_SKIP.includes(k) ? 1 : 0, T.MENU_LOOSE.includes(k) ? 1 : 0, T.MENU_APP.includes(k) ? 1 : 0].reduce((a, b) => a + b, 0);
  for (const k of new Set(rows)) assert.equal(homes(k), 1, k + ' has ' + homes(k) + ' homes');
});
test('every key a sheet, skip, loose or App list names is a projRows row (the Skin button apart)', () => {
  for (const k of [...sheetKeys, ...T.MENU_SKIP, ...T.MENU_LOOSE, ...T.MENU_APP, ...T.SHEET_QUICK]) if (k !== 'skin') assert.ok(rows.includes(k), k + ' is a row');
  assert.ok(sheetKeys.includes('skin'), 'the Skin button is in the Screen sheet');
});
test('the sheets are Song, Editing and Screen, and the quick rows are in sheets', () => {
  assert.deepEqual(Object.values(T.SHEETS).map(K => K.title), ['Song', 'Editing', 'Screen']);
  assert.deepEqual([...T.SHEET_QUICK], ['TEXT SIZE', 'SIMPLE PHRASE', 'FOLLOW', 'PHRASE ON STOP', 'ARRANGE ON STOP', 'MONO TRACKS', 'POLY TRACKS']);
  for (const k of T.SHEET_QUICK) assert.ok(sheetKeys.includes(k), k);
  for (const k of ['COMMANDS', 'COMMAND BAR', 'MIXER SIZE']) assert.ok(!T.SHEET_QUICK.includes(k), k + ' left the quick list');
});
test('MENU_NAMES and MENU_VALUES keys all exist in projRows; the owner\'s kept names are not renamed', () => {
  for (const k of [...Object.keys(T.MENU_NAMES), ...Object.keys(T.MENU_VALUES)]) assert.ok(rows.includes(rowKey(k)), k);
  for (const k of ['METER ANIMATION QUALITY', 'ARRANGE SIDE', 'SONG PEEK']) { assert.ok(!(k in T.MENU_NAMES), k + ' keeps its name'); assert.ok(!(k in T.MENU_VALUES), k + ' keeps its values'); }
  assert.match(src, /ck:'Show Arrange left of phrase'/); assert.match(src, /ck:'Show the phrase under the cursor next to Song'/);
  assert.match(src, /\{l:'METER ANIMATION QUALITY'[^\n]*fmt:v => \['HIGH', 'LOW', 'OFF'\]\[v\]/);
});
test('the SECT trio: Sect screen (ticked = shown, no inversion), Section names, Section names in Arrange', () => {
  assert.equal(T.MENU_NAMES['SECT'], 'Sect screen'); assert.equal(T.MENU_NAMES['SECTIONS'], 'Section names'); assert.equal(T.MENU_NAMES['SECTIONS BESIDE PHRASE'], 'Section names in Arrange');
  assert.match(src, /\{l:'SECT', ck:'Show Sect screen', get:\(\) => sectsOn \? 1 : 0, set:v => setSects\(!!v\)/);
  assert.doesNotMatch(src, /Hide sect page/); assert.doesNotMatch(src.slice(src.indexOf('function projRows(){'), src.indexOf('function projRows(){') + 90000), /inv:true/);
});
test('the tracker keeps its CAPS labels: only the menus\' rows (tsetRow, sheet search) read the menu names', () => {
  assert.match(src, /const tsetLabel = l => \{[^\n]*MENU_NAMES/);
  const pr = src.slice(src.indexOf('function projRows(){'), src.indexOf('\n}\n', src.indexOf('function projRows(){')));
  assert.doesNotMatch(pr, /tsetLabel|MENU_NAMES/, 'projRows itself holds the tracker labels only');
  assert.ok(src.indexOf('tsetLabel(', src.indexOf('const tsetVal = ')) > src.indexOf('function tsetRow'), 'tsetLabel is called from the menus\' row builders');
});
test('Keep screen on and Background play are in the menus once: App has them, the projRows copies are skipped', () => {
  assert.equal((src.match(/id="ckWake"/g) || []).length, 1); assert.equal((src.match(/id="ckBgPlay"/g) || []).length, 1);
  for (const k of ['KEEP SCREEN ON', 'BACKGROUND PLAY', '› UPDATE APP']) assert.ok(T.MENU_SKIP.includes(k), k + ' is skipped in the menus');
  assert.ok(T.MENU_APP.includes('LOW POWER DISPLAY') && T.MENU_APP.includes('METER ANIMATION QUALITY'));
  assert.match(src, /<h3>Battery<\/h3>\s*<div id="appBatt"><\/div>/);
});
test('desktop: View = Screen, Settings = Song, Editing, App (+ Patch); phone: Sound, MIDI, Patch, Song, Editing, Screen, App', () => {
  const g = src.slice(src.indexOf('const gsetSecs = () =>'), src.indexOf('// Every section is shown at once'));
  assert.match(g, /gsetMode === 'view' \? \[\['gsecQuick', 'Quick'\], \['gsecScreen', 'Screen'\]\]/);
  assert.match(g, /gsetMode === 'aud' \? \[GLOBAL_SECS\[0\], \['pMidi', 'MIDI'\]\]/);
  assert.match(g, /gsetMode === 'set' \? \[\['gsecQuick', 'Quick'\], \.\.\.patch, \['gsecSong', 'Song'\], \['gsecEdit', 'Editing'\], \['pApp', 'App'\]\]/);
  assert.match(g, /\[\['gsecQuick', 'Quick'\], GLOBAL_SECS\[0\], \['pMidi', 'MIDI'\], \.\.\.patch, \['gsecSong', 'Song'\], \['gsecEdit', 'Editing'\], \['gsecScreen', 'Screen'\], \['pApp', 'App'\]\]/);
});
test('a row in no sheet stays in its menu (menuLoose) and the menu names find rows by the old and the new name', () => {
  assert.match(src, /function menuLoose\(kind\)/); assert.match(src, /if \(\(MENU_HOME\[g\] \|\| 'song'\) === kind\) out\.push\(r\)/);
  assert.match(src, /tsetLabel\(r\.l\) \+ ' ' \+ tsetLabel0\(r\.l\)/);
});
test('BOTTOM (Bottom of the screen) replaces INPUT, KEYS KEYPAD and BOTTOM PANEL in the menus; the PROJECT screen keeps all four rows', () => {
  for (const k of ['INPUT', 'KEYS KEYPAD', 'BOTTOM PANEL']) { assert.ok(rows.includes(k), k + ' stays a projRows row'); assert.ok(T.MENU_SKIP.includes(k), k + ' is not drawn in the menus'); assert.ok(!sheetKeys.includes(k)); }
  assert.ok(sheetKeys.includes('BOTTOM') && rows.includes('BOTTOM'));
});
