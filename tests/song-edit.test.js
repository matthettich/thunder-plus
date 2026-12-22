// THE SONG'S EDITS, BEFORE AND AFTER THE SONG-EDIT API (code-quality plan, D1; build 865). Every function that writes the song's cells is run on the same song and what changed is
// compared with tests/fixtures/song-edit.json: cells, blocks, phrases, block mutes, the cursor and the selection, the message, and one undo step that brings all of it back.
// The fixture was recorded from build 864, before songSet / songEdit existed. Each case runs with UNIQUE PER TRACK on and off.
// A deliberate change of behaviour: SONG_EDIT_RECORD=1 node --test tests/song-edit.test.js writes it again; read the diff.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), fs = require('fs'), path = require('path');
const { page } = require('./helpers/song-edit');
const FILE = path.join(__dirname, 'fixtures', 'song-edit.json'), REC = process.env.SONG_EDIT_RECORD === '1';

// The song (helpers/song-edit.js), as row:track → block. ' = muted. Track 3 is a bus, M the master, tracks in use 0-15.
//   0:0 → 0   1:0 → 0'   5:0 → 16'      0:1 → 1'   3:1 → 0      2:2 → 2 (three phrase rows)   6:2 → 9 (phrase 0 again)   0:3 → 6 (commands)   4:4 → 16   1:9 → 1      0:M → 5'  2:M → 5  7:M → 6'
const sel = (x0, y0, x1, y1) => `selA = {v:'song', x:${x0}, y:${y0}}; cs.song.x = ${x1}; cs.song.y = ${y1};`, at = (x, y) => `cs.song.x = ${x}; cs.song.y = ${y};`;
const drag = (r, du, dy, copy) => `sxApply({r:{x0:${r[0]}, y0:${r[1]}, x1:${r[2]}, y1:${r[3]}}, du:${du}, dy:${dy}, copy:${!!copy}})`;
const msel = (r, dx, dy, copy) => [sel(`${r[0]} + ${dx}`, r[1] + dy, `${r[2]} + ${dx}`, r[3] + dy), `mselApply({r:{x0:${r[0]}, y0:${r[1]}, x1:${r[2]}, y1:${r[3]}}, dx:${dx}, dy:${dy}}, ${!!copy})`];
const C = {
  // one cell
  'setCell: a block onto a track that has it': ['', "setCell('song', 0, 8, 0)"],
  'setCell: a block onto a new track': ['', "setCell('song', 4, 8, 0)"],
  'setCell: a block with three phrase rows onto a new track': ['', "setCell('song', 5, 8, 2)"],
  'setCell: a block nothing else uses': ['S.song[4][4] = S.song[5][0] = -1;', "setCell('song', 6, 8, 16)"],
  'setCell: over a muted block': ['', "setCell('song', 0, 1, 16)"],
  'setCell: the same block again': ['', "setCell('song', 1, 3, 0)"],
  'setCell: empty a muted cell': ['', "setCell('song', 0, 1, -1)"],
  'setCell: empty a muted master cell': ['', "setCell('song', MT, 0, -1)"],
  'setCell: a block with notes onto the bus': ['', "setCell('song', 3, 4, 1)"],
  'setCell: a block with commands onto the bus': ['', "setCell('song', 3, 4, 6)"],
  'setCell: a track\'s block onto the master': ['', "setCell('song', MT, 4, 1)"],
  'setCell: the master\'s block down the master': ['', "setCell('song', MT, 4, 5)"],
  'setCell: the master\'s block onto a track': ['', "setCell('song', 4, 8, 5)"],
  'setCell: no free block for the copy': ['for (let i = 0; i < NPH; i++) if (isEmptySect(S.chains[i])){ S.chains[i] = freshSect(); S.chains[i][0][0] = 0; }', "setCell('song', 4, 8, 0)"],
  'setCell: a phrase cell': ["tv = 'phrase'; cPhrase = 1; cTrack = 1;", "setCell('phrase', 0, 2, 60)"],
  'setCell: a note into a bus phrase': ["tv = 'phrase'; cPhrase = 6; cTrack = 3;", "setCell('phrase', 0, 2, 60)"],
  'setCell: a sect cell': ["tv = 'sect'; cSect = 1;", "setCell('sect', 0, 1, 2)"],
  'setSongPhrase: by phrase number': ['', 'setSongPhrase(4, 8, 16)'],
  'setSongPhrase: a phrase on no block': ['', 'setSongPhrase(4, 8, 32)'],
  'bump: the next number': [at(0, 0), 'bump(1, false)'],
  'bump: an empty cell': [at(4, 0), 'bump(1, false)'],
  // new blocks
  'newBlock: empty cell': ['', 'newBlock({x:4, y:8}, -1)'],
  'newBlock: over a filled muted cell': ['', 'newBlock({x:0, y:5}, -1)'],
  'newBlock: on the bus': ['', 'newBlock({x:3, y:4}, -1)'],
  'newBlock: on the master': ['', 'newBlock({x:MT, y:4}, -1)'],
  'newBlock: a unique copy in place, muted': ['', 'newBlock({x:0, y:1}, 0)'],
  'newBlock: a copy with notes onto the bus': ['', 'newBlock({x:3, y:4}, 1)'],
  'newBlock: no free numbers': ['for (let i = 0; i < NPH; i++){ if (isEmptySect(S.chains[i])){ S.chains[i] = freshSect(); S.chains[i][0][0] = 0; } }', 'newBlock({x:4, y:8}, -1)'],
  'editDouble: a filled cell': [at(0, 0), 'editDouble(false)'],
  'editDouble: sects shown': [at(0, 0) + 'sectsOn = true;', 'editDouble(false)'],
  'editDouble: sects shown, the first press wrote it': [at(4, 8) + 'S.song[8][4] = 0; sectsOn = true;', 'editDouble(true)'],
  'slotBlock: an empty slot under the open phrase': ["tv = 'phrase'; cPhrase = 1; cTrack = 1;" + at(1, 5), 'slotBlock()'],
  'placePending: its cell is free': ["pendPlace = {x:4, y:8, p:32};", 'placePending()'],
  'placePending: its cell was taken': ["pendPlace = {x:0, y:0, p:32};", 'placePending()'],
  'saveSong places a waiting phrase': ["pendPlace = {x:4, y:8, p:32};", 'saveSong()'],
  'masterDrop: an empty row': ['', 'masterDrop(9)'],
  'masterDrop: a row with blocks': ['', 'masterDrop(3)'],
  'masterDrop: master filled': ['', 'masterDrop(0)'],
  'masterDrop: too few numbers': ['for (let i = 0; i < NPH - 4; i++) if (isEmptySect(S.chains[i])){ S.chains[i] = freshSect(); S.chains[i][0][0] = 0; }', 'masterDrop(9)'],
  'makeUnique: one': [at(1, 3), 'makeUnique()'],
  'makeUnique: a selection with mutes and the bus': [sel(0, 0, 3, 2), 'makeUnique()'],
  'makeUnique: picks': ['sxPicks = [{y:1, t:0}, {y:3, t:1}, {y:0, t:MT}];', 'makeUnique()'],
  // copy, cut, paste
  'copy and paste a block': [at(0, 1), `copyHere(false); ${at(4, 8)} paste()`],
  'cut and paste a block': [at(0, 1), `copyHere(true); ${at(4, 8)} paste()`],
  'copy a selection to other tracks': [sel(0, 0, 2, 3), `copySel(false); ${at(4, 8)} paste()`],
  'copy a selection down the same tracks': [sel(0, 0, 2, 3), `copySel(false); ${at(0, 8)} paste()`],
  'copy a selection over blocks': [sel(0, 0, 1, 1), `copySel(false); ${at(1, 2)} paste()`],
  'paste over a selection': [at(0, 0), `copyHere(false); ${sel(5, 6, 6, 9)} paste()`],
  'cut a selection': [sel(0, 0, 2, 3), 'copySel(true)'],
  'paste onto the bus': [sel(0, 0, 1, 1), `copySel(false); ${at(3, 8)} paste()`],
  'copy with the master column': [sel(0, 0, 'MT', 2), `copySel(false); ${at(0, 8)} paste()`],
  'paste a track\'s block on the master': [at(0, 0), `copyHere(false); ${at('MT', 8)} paste()`],
  'paste past the last row': [sel(0, 0, 0, 5), `copySel(false); ${at(0, 253)} paste()`],
  'mix-paste': [sel(0, 0, 2, 3), `copySel(false); ${at(1, 2)} pasteMix()`],
  'mix-paste onto the bus': [sel(0, 0, 1, 1), `copySel(false); ${at(3, 0)} pasteMix()`],
  'clone and paste': [sel(0, 0, 1, 1), `cloneHere(); ${at(4, 8)} paste()`],
  'clone and paste onto the bus': [sel(0, 0, 1, 1), `cloneHere(); ${at(2, 8)} paste()`],
  'picks: copy and paste': ['sxPicks = [{y:1, t:0}, {y:3, t:1}];', `copyHere(false); ${at(4, 8)} paste()`],
  'picks: cut and paste': ['sxPicks = [{y:1, t:0}, {y:3, t:1}];', `copyHere(true); ${at(4, 8)} paste()`],
  'picks: paste onto the bus': ['sxPicks = [{y:1, t:0}, {y:3, t:1}];', `copyHere(false); ${at(2, 8)} paste()`],
  'insert paste: a selection': [sel(0, 0, 1, 1), `copySel(false); ${at(1, 3)} insertPaste()`],
  'insert paste: a clone': [sel(0, 0, 1, 1), `cloneHere(); ${at(1, 3)} insertPaste()`],
  'insert paste: picks': ['sxPicks = [{y:1, t:0}, {y:3, t:1}];', `copyHere(false); ${at(1, 3)} insertPaste()`],
  'insert paste: past the screen': [sel(0, 0, 1, 1), `copySel(false); ${at(1, 18)} insertPaste()`],
  'insert paste: no room': [sel(0, 0, 1, 1) + 'S.song[255][4] = 1;', `copySel(false); ${at(1, 3)} insertPaste()`],
  // rows
  'clone down: room below': [at(0, 1), 'cloneDown()'],
  'clone down: a block in the way': [at(0, 0), 'cloneDown()'],
  'clone down: a selection': [sel(0, 0, 2, 2), 'cloneDown()'],
  'clone down: refused on the bus': ["S.song[4][3] = 1;" + at(3, 4), 'cloneDown()'],
  'clone down: the master, muted': [at('MT', 0), 'cloneDown()'],
  'clone down: no free numbers': ['for (let i = 0; i < NPH; i++) if (isEmptySect(S.chains[i])){ S.chains[i] = freshSect(); S.chains[i][0][0] = 0; }' + at(0, 0), 'cloneDown()'],
  'duplicate the row': [at(0, 0), 'dupPattern()'],
  'duplicate rows, a loop below': [sel(0, 0, 2, 2) + "loopArm = {v:'song', y0:4, y1:6};", 'dupPattern()'],
  'duplicate picks': ['sxPicks = [{y:1, t:0}, {y:3, t:1}];', 'dupPattern()'],
  'insert a row': [at(0, 1), 'songRowInsert()'],
  'insert a row: no room': ['S.song[255][4] = 1;', 'songRowInsert()'],
  'insert a row below': [at(0, 1), 'insRowBelow()'],
  'remove a row': [at(0, 1), 'songRowRemove()'],
  'remove selected rows': [sel(0, 0, 1, 2), 'songRowRemove()'],
  'remove the menu\'s rows': [at(0, 3), 'songRowRemove({y0:3, y1:5})'],
  'one track: clear the row': [at(0, 1), "rowOp('clear')"],
  'one track: insert': [at(0, 1), "rowOp('insert')"],
  'one track: remove': [at(0, 0), "rowOp('remove')"],
  'the master: insert': [at('MT', 1), "rowOp('insert')"],
  'the bus: remove': ['S.song[4][3] = 1; setBlockMute(4, 3, true);' + at(3, 0), "rowOp('remove')"],
  'rowOp in a phrase': ["tv = 'phrase'; cPhrase = 1; cs.phrase.y = 4;", "rowOp('insert')"],
  'rowOp in a sect': ["tv = 'sect'; cSect = 2; cs.sect.y = 0;", "rowOp('remove')"],
  // delete
  'delete a block used elsewhere': [at(0, 1), 'del()'],
  'delete the only one': [at(1, 0), 'del()'],
  'delete a selection': [sel(0, 0, 2, 3), 'del()'],
  'delete a phrase another block plays': ['S.song[0][0] = S.song[1][0] = S.song[3][1] = -1;' + at(2, 6), 'del()'],
  'delete picks, phrases kept': ['sxPicks = [{y:0, t:1}, {y:5, t:0}];', 'del()'],
  'remove from song': ['', 'songDelete([[5, 0]], true)'],
  'delete nothing': [at(4, 9), 'del()'],
  'clear a selection': [sel(0, 0, 2, 3), 'clearSel()'],
  'delete a note': ["tv = 'phrase'; cPhrase = 1; cs.phrase.x = 0; cs.phrase.y = 4;", 'del()'],
  // the Arrange drag
  'Arrange drag: down its own track': ['', drag([0, 1, 0, 1], 0, 7)],
  'Arrange drag: to another track': ['', drag([0, 1, 0, 1], 4, 0)],
  'Arrange drag: to a track, the block stays elsewhere': ['', drag([1, 3, 1, 3], 4, 2)],
  'Arrange Alt-drag: to another track': ['', drag([0, 1, 0, 1], 4, 0, true)],
  'Arrange Alt-drag: down its own track': ['', drag([0, 0, 0, 1], 0, 8, true)],
  'Arrange Alt-drag: over blocks': ['', drag([0, 0, 1, 1], 0, 1, true)],
  'Arrange drag: over itself': ['', drag([0, 0, 1, 1], 0, 1)],
  'Arrange drag: onto the bus': ['', drag([1, 0, 2, 3], 1, 8)],
  'Arrange Alt-drag: part of it onto the bus': ['', drag([1, 0, 2, 3], 1, 8, true)],
  'Arrange drag: the master, muted': ['', drag(['MT', 0, 'MT', 0], 0, 4)],
  'Arrange Alt-drag: a track onto the master': ['', drag([15, 0, 15, 0], 1, 0, true)],
  'Arrange Alt-drag: the master onto a track': ['', drag(['MT', 0, 'MT', 0], -1, 4, true)],
  'Arrange drag: nothing there': ['', drag([4, 8, 5, 9], 0, 1)],
  'Arrange drag: no move': ['', drag([0, 0, 0, 0], 0, 0)],
  // the Song grid's drag
  'Song drag: down its own track': msel([0, 1, 0, 1], 0, 7),
  'Song drag: down its own track, shared with another': msel([1, 3, 1, 3], 0, 5),
  'Song drag: to another track': msel([1, 3, 1, 3], 4, 2),
  'Song drag: over itself': msel([0, 0, 1, 1], 0, 1),
  'Song Alt-drag: to another track': msel([0, 0, 1, 1], 4, 8, true),
  'Song drag: onto the bus': msel([1, 0, 2, 3], 1, 8),
  'Song Alt-drag: part of it onto the bus': msel([1, 0, 2, 3], 1, 8, true),
  'Song drag: the master, muted': msel(['MT', 0, 'MT', 0], 0, 4),
  // tracks
  'duplicate a track, with notes': [at(1, 0), 'dupTrack(true)'],
  'duplicate a track, sound only': [at(1, 0), 'dupTrack(false)'],
  'reset a track': ['', 'resetTrack(0)'],
  'reset a track: a copied block goes': [at(0, 5), 'copyHere(false); resetTrack(0)'],
  // generators and the rest
  'drum pattern: new and shared blocks': [at(0, 0) + 'drumPattern(); for (const [i, [k]] of DRUM_PARTS.entries()) drumSet.parts[k] = {t:[0, 1, 4, 5][i], i};', 'roll()'],
  'drum pattern: rewrite everywhere': [at(0, 0) + 'drumPattern(); drumSet.uniq = 0; for (const [i, [k]] of DRUM_PARTS.entries()) drumSet.parts[k] = {t:[0, 1, 4, 5][i], i};', 'roll()'],
  'drum pattern: no room for the copy': [at(0, 0) + 'drumPattern(); for (const [i, [k]] of DRUM_PARTS.entries()) drumSet.parts[k] = {t:[0, 1, 4, 5][i], i}; for (let i = 0; i < NPH; i++) if (isEmptySect(S.chains[i])){ S.chains[i] = freshSect(); S.chains[i][0][0] = 0; }', 'roll()'],
  'mute a block': ['', 'toggleBlockMute(0, 0)'],
  'mute a master block': ['', 'toggleBlockMute(2, MT)'],
  'mute picked blocks': ['', 'sxMuteCells([[0, 0], [0, 1], [2, 2], [9, 9]])'],
  'clear unused phrases': [at(0, 0), 'copyHere(false); purgePhrases()'],
};
const fix = REC ? {} : JSON.parse(fs.readFileSync(FILE, 'utf8'));
for (const uniq of [true, false]) for (const [name, [setup, run]] of Object.entries(C)) test(`${uniq ? 'unique' : 'shared'} · ${name}`, async () => {
  const p = page({ uniq, setup }), out = await p.go(run), k = `${uniq ? 'unique' : 'shared'} · ${name}`;
  if (REC) { fix[k] = out; return; }
  assert.ok(fix[k], 'recorded'); assert.deepEqual(out, fix[k]);
  if (out.undo) assert.ok(out.undoBack && out.redo, 'one Undo brings the song back, Redo does it again');
});
if (REC) test('write the fixture', () => { fs.writeFileSync(FILE, '{\n' + Object.entries(fix).map(([k, v]) => JSON.stringify(k) + ': ' + JSON.stringify(v)).join(',\n') + '\n}\n'); });
else test('nothing recorded is left out', () => assert.equal(Object.keys(fix).length, 2 * Object.keys(C).length));

// THE API ITSELF
const J = x => JSON.parse(JSON.stringify(x));
test('songSet: writes and says what it wrote; it neither saves nor draws', () => {
  const p = page(); assert.equal(p.ev('songSet(8, 0, 0)'), 0); assert.equal(p.ev('songSet(8, 4, 0)'), 3, 'the copy\'s number'); assert.equal(p.ev('songSet(4, 3, 1)'), false); assert.equal(p.ev('S.song[4][3]'), -1);
  assert.deepEqual(J(p.ev('[saves, draws]')), [0, 0]);
});
test('songSet: mute', () => {
  const p = page(); p.ev('songSet(1, 0, -1)'); assert.equal(p.ev('bmu(1, 0)'), false, 'an emptied cell loses it');
  p.ev("songSet(5, 0, -1, {mute:'keep'})"); assert.equal(p.ev('bmu(5, 0)'), true); p.ev('songSet(8, 0, 0, {mute:true})'); assert.equal(p.ev('bmu(8, 0)'), true);
  p.ev('songSet(8, 0, 0x10)'); assert.equal(p.ev('bmu(8, 0)'), true, 'left alone when a filled cell gets another block'); p.ev('songSet(8, 0, 0, {mute:false})'); assert.equal(p.ev('bmu(8, 0)'), false);
  p.ev('songSet(4, 3, 1, {mute:true})'); assert.equal(p.ev('bmu(4, 3)'), false, 'refused: nothing written');
});
test('songSet: a move down its own track is no copy (vac), raw checks nothing', () => {
  let p = page(); p.ev('songSet(3, 1, -1)'); assert.equal(p.ev('songSet(8, 1, 0, {vac:[[3, 1, 0]]})'), 0);
  p = page(); p.ev('songSet(3, 1, -1)'); assert.equal(p.ev('songSet(8, 1, 0)'), 3); assert.equal(p.ev('songSet(8, 4, 0, {raw:true})'), 0); assert.equal(p.ev('songSet(8, 3, 1, {raw:true})'), 1);
});
test('songEdit: one save, one draw, one undo step for a group; edits inside it join', () => {
  const p = page(); assert.equal(p.ev("songEdit(() => { songSet(8, 0, 0); setCell('song', 0, 9, 0); songEdit(() => songSet(10, 0, 0)); return 7; })"), 7);
  assert.deepEqual(J(p.ev('flush(); [saves, draws, undo.past.length, arrSig]')), [1, 1, 1, 'x']);
});
test('songEdit: false saves and draws nothing; draw:false leaves the draw to the caller, unless an edit inside asks; arr', () => {
  const p = page(); p.ev('songEdit(() => false)'); assert.deepEqual(J(p.ev('[saves, draws]')), [0, 0]);
  p.ev('songEdit(() => {}, {draw:false})'); assert.deepEqual(J(p.ev('[saves, draws]')), [1, 0]); p.ev('songEdit(() => { songEdit(() => {}); }, {draw:false})'); assert.deepEqual(J(p.ev('[saves, draws]')), [2, 1]);
  p.ev('songEdit(null, {arr:true})'); assert.deepEqual(J(p.ev('[saves, draws, arrSig]')), [3, 2, '']);
});
test('songEdit: a throw goes on, what was written is saved and undoable, and the next edit is a new one', () => {
  const p = page(); assert.throws(() => p.ev("songEdit(() => { songSet(8, 0, 0); throw new Error('x'); })"), /x/); assert.deepEqual(J(p.ev('flush(); [saves, undo.past.length, songEdN]')), [1, 1, 0]);
  p.ev('undoStep(-1)'); assert.equal(p.ev('S.song[8][0]'), -1);
});
// THE ARRANGE DRAG FOLLOWS UNIQUE PER TRACK (owner, 22 Dec), as copy and paste do
const moved = (p, run) => { p.ev(run); p.ev('flush()'); return J(p.ev('said')); };
const cellsOf = (p, list) => J(p.ev(`[${list.map(([y, t]) => `S.song[${y}][${t}]`)}]`));
test('Arrange drag: a block used nowhere else keeps its number on another track', () => {
  const p = page(); assert.deepEqual(moved(p, drag([2, 2, 2, 2], 4, 0)), ['Moved 1 block to track 07 · row 002']); assert.deepEqual(cellsOf(p, [[2, 2], [2, 6]]), [-1, 2]);
  const q = page({ setup: 'S.song[3][1] = -1;' }); moved(q, drag([0, 0, 0, 1], 4, 0)); assert.deepEqual(cellsOf(q, [[0, 4], [1, 4]]), [0, 0], 'all its repeats moved together');
});
test('Arrange drag and Alt-drag: repeats that land on a new track share one copy, and one message says so', () => {
  for (const copy of [false, true]){ const p = page(), said = moved(p, drag([0, 0, 0, 1], 4, 0, copy));
    assert.deepEqual(cellsOf(p, [[0, 4], [1, 4]]), [3, 3]); assert.deepEqual(cellsOf(p, [[0, 0], [1, 0]]), copy ? [0, 0] : [-1, -1]);
    assert.equal(p.ev('bmu(1, 4)'), true, 'the muted block stays muted');
    assert.deepEqual(said, [`uniq: ${copy ? 'Copied' : 'Moved'} 2 blocks to track 05 · row 000 · 1 got its own copy, 004 (Settings → Editing → Unique patterns per track)`]); }
});
test('Arrange drag: several tracks, overlapping, each track keeps what it already held', () => {
  const p = page(); moved(p, drag([0, 0, 1, 1], 1, 0));   // track 1 takes block 0 (it had it at row 3), track 2 takes block 1 (track 10 has it)
  assert.deepEqual(cellsOf(p, [[0, 1], [1, 1], [0, 2], [0, 0], [1, 0]]), [0, 0, 3, -1, -1]); assert.equal(p.ev('bmu(0, 2)'), true);
});
test('Arrange Alt-drag down its own track: no copy, even when the source cell is written over first', () => {
  const p = page({ setup: 'S.song[1][0] = 1;' }); moved(p, drag([0, 0, 0, 1], 0, 1, true)); assert.deepEqual(cellsOf(p, [[0, 0], [1, 0], [2, 0]]), [0, 0, 1]);
});
test('Arrange drag: no free block, the block moves as it is and nothing is lost', () => {
  const p = page({ setup: 'for (let i = 0; i < NPH; i++) if (isEmptySect(S.chains[i])){ S.chains[i] = freshSect(); S.chains[i][0][0] = 0; }' });
  assert.deepEqual(moved(p, drag([1, 3, 1, 3], 4, 2)), ['Moved 1 block to track 06 · row 005']); assert.deepEqual(cellsOf(p, [[3, 1], [5, 5]]), [-1, 0]);
});
test('Arrange drag: UNIQUE PER TRACK off shares, also a block the master column plays (an older song)', () => {
  const p = page({ uniq: false, setup: 'S.song[4][4] = 5;' }); moved(p, drag([4, 4, 4, 4], 1, 0)); assert.deepEqual(cellsOf(p, [[4, 4], [4, 5]]), [-1, 5]);
});

// The rules live once: nothing else writes a cell of the open song. A new line here needs a reason.
test('only songSet writes a song cell', () => {
  const L = require('./helpers').read('index.html').split('\n').filter(l => /\bS\.song\[[^\]]+\]\[[^\]]+\] *=[^=]/.test(l)).map(l => l.trim());
  const ok = [/^S\.song\[y\]\[t\] = v;$/, /cell\(/, /^for \(let i = 0; i < 3; i\+\+\)\{ S\.chains\[i\] = freshSect/, /^edits\(\)\{/];   // songSet, normSong (loading a file), demoSong, the self-test's edits
  assert.deepEqual(L.filter(l => !ok.some(r => r.test(l))), []); assert.equal(L.filter(l => ok[0].test(l)).length, 1);
});
