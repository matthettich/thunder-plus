// TRACK MOVE FOLLOWS IN ARRANGE (7 Dec, owner): moving the track selection on the Mixer / FX / MOD / Inst / Sect / Phrase screen
// moves Arrange's cursor column (cs.song.x) to it; the row stays. arrHostSync is cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers'), { EDIT } = require('./helpers/song-edit');   // EDIT: songSet, songEdit and arrInvalidate, from index.html
const src = H.read('index.html');
const i = src.indexOf('let arrHostSeen'), j = src.indexOf('function draw(){', i);
assert.ok(i >= 0 && j > i, 'arrHostSync moved');
function rig(tv) {
  const c = { MT: 22, NT: 22, tv, apHold: false, apReady: true, apF: null, arrSig: 'x', apHost: null, apLastKey: 'k', apFollow: () => { c.followed = (c.followed || 0) + 1; return true; }, cTrack: 3, cFxT: 3, cs: { song: { x: 3, y: 7 }, mixer: { x: 3, y: 0 } },
    ntr: () => 22, focusT: () => c.tv === 'mixer' ? (c.cs.mixer.y === 7 ? 22 : c.cs.mixer.x) : c.tv === 'fx' || c.tv === 'mod' ? (c.cFxT >= 22 ? 22 : c.cFxT) : c.cTrack };
  vm.createContext(c); vm.runInContext(EDIT + src.slice(i, j) + '\nthis.sync = arrHostSync;', c); return c;
}
test('Mixer: moving to another track moves the Arrange cursor column, not its row', () => {
  const c = rig('mixer'); c.sync();
  c.cs.mixer.x = 9; c.sync();
  assert.equal(c.cs.song.x, 9); assert.equal(c.cs.song.y, 7); assert.equal(c.arrSig, '');
  c.cs.mixer.y = 7; c.sync(); assert.equal(c.cs.song.x, 22, 'the master row is the master column');
});
test('FX, MOD, Inst, Sect and Phrase follow too', () => {
  for (const tv of ['fx', 'mod']) { const c = rig(tv); c.sync(); c.cFxT = 5; c.sync(); assert.equal(c.cs.song.x, 5, tv); c.cFxT = 22; c.sync(); assert.equal(c.cs.song.x, 22, tv + ' master'); }
  for (const tv of ['inst', 'sect', 'phrase']) { const c = rig(tv); c.sync(); c.cTrack = 11; c.sync(); assert.equal(c.cs.song.x, 11, tv); }
});
test('FLIGHT (19 Dec): on FX / MOD / Mixer the phrase follows the new track too (apFollow as that screen), not on Phrase', () => {
  for (const tv of ['fx', 'mod', 'mixer']) { const c = rig(tv); c.sync(); c.cFxT = 5; c.cs.mixer.x = 5; c.sync(); assert.equal(c.followed, 1, tv); assert.equal(c.apHost, null, 'apHost put back'); }
  const p = rig('phrase'); p.sync(); p.cTrack = 11; p.sync(); assert.equal(p.followed || 0, 0, 'Phrase: the phrase is the thing that moved');
});
test('the first draw on a screen only notes the track; Arrange having the keys or the Song screen is left alone', () => {
  const c = rig('mixer'); c.cs.mixer.x = 8; c.sync(); assert.equal(c.cs.song.x, 3, 'opening the screen does not move Arrange');
  c.tv = 'fx'; c.cFxT = 1; c.sync(); assert.equal(c.cs.song.x, 3, 'a screen change is not a move');
  c.apF = 'arr'; c.cFxT = 6; c.sync(); assert.equal(c.cs.song.x, 3, 'Arrange holds the keys');
  c.apF = null; c.tv = 'song'; c.cs.song.x = 4; c.sync(); assert.equal(c.cs.song.x, 4);
});
test('source pin: draw() calls arrHostSync; CHANGES has build 783', () => {
  assert.match(src, /arrHostSync\(\);   \/\/ TRACK MOVE FOLLOWS IN ARRANGE/);
  assert.match(src, /\[783, '7 Dec'/);
});
