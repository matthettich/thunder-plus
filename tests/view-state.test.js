// THE SONG CURSOR AND WHAT EACH VIEW SHOWS (code-quality plan, D2): written against build 866, before the two were taken apart, and unchanged since. The real functions run on a small song
// with a stand-in screen (tests/helpers/view-page.js): Arrange has 16 rows in view, the song has blocks on rows 0-7 and one a row on 8-119. Each table is a session: an action, then where
// everything is. '@20' is a frame with the playhead on song row 20, '+4000' lets that many ms pass with nobody touching anything.
//   "phrase 1,29 top 22 paged t1 p1 keys arr shows 28 t0 dim": the screen, the song cursor (track,row), Arrange's first row ("paged": the playhead turned the page), the open track and phrase,
//   who has the keys, the song row the Pattern view draws, and its playhead marks ("dim": the phrase sounds, but on another song row)
'use strict';
const test = require('node:test'), assert = require('node:assert/strict');
const { viewPage } = require('./helpers/view-page');

const SESSIONS = [
  ['Arrange as the Song screen: arrows and page keys', {tv:'song'}, [   // a page turns early going down (look-ahead), on the edge going up; a jump lands mid view
    ['', 'song 0,0 top 0 t0 p0'],
    ['move(0, 7)', 'song 0,7 top 0 t0 p0'],
    ['move(0, 1)', 'song 0,8 top 6 t0 p0'],
    ['move(0, 5)', 'song 0,13 top 6 t0 p0'],
    ['move(0, 1)', 'song 0,14 top 12 t0 p0'],
    ['move(1, 0)', 'song 1,14 top 12 t0 p0'],
    ['move(0, 16)', 'song 1,30 top 23 t0 p0'],
    ['move(0, 16)', 'song 1,46 top 39 t0 p0'],
    ['move(0, -7)', 'song 1,39 top 39 t0 p0'],
    ['move(0, -1)', 'song 1,38 top 23 t0 p0'],
    ['move(0, 100)', 'song 1,138 top 131 t0 p0'],
    ['songEndKey(true)', 'song 1,119 top 104 t0 p0'],
    ['songToTop()', 'song 1,0 top 0 t0 p0'],
    ['songJump(1)', 'song 1,3 top 0 t0 p0'],
  ]],
  ['the plain Song grid: scrolls a row at a time', {tv:'song', setup:"songGrid = true; tv = 'song'; draw(); flush();"}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['move(0, 15)', 'song 0,15 top 0 t0 p0'],
    ['move(0, 1)', 'song 0,16 top 1 t0 p0'],
    ['move(0, 1)', 'song 0,17 top 2 t0 p0'],
    ['move(0, -1)', 'song 0,16 top 2 t0 p0'],
    ['move(0, -16)', 'song 0,0 top 0 t0 p0'],
    ['songEndKey(true)', 'song 0,119 top 104 t0 p0'],
    ['songEndKey(false)', 'song 0,0 top 0 t0 p0'],
  ]],
  ['Arrange with the keys beside Phrase: the phrase follows the cursor, an empty cell opens a fresh one', {}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    [`apFocus('arr', true); draw()`, 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['apRun(() => move(0, 1), [])', 'phrase 0,1 top 0 t0 p0 keys arr'],
    ['apRun(() => move(1, 0), [])', 'phrase 1,1 top 0 t1 p4 keys arr'],
    ['apRun(() => move(0, 16), [])', 'phrase 1,17 top 10 t1 p4 keys arr'],
    ['apRun(() => move(0, 16), [])', 'phrase 1,33 top 26 t1 p4 keys arr'],
    ['apFocus(null); draw()', 'phrase 1,33 top 26 t1 p4'],
  ]],
  ['Arrange with the keys beside the Pattern view: it shows the open phrase’s row, the cursor stays Arrange’s', {pattern:true}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    [`apFocus('arr', true); draw()`, 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['apRun(() => move(0, 1), [])', 'phrase 0,1 top 0 t0 p0 keys arr shows 1'],
    ['apRun(() => move(1, 0), [])', 'phrase 1,1 top 0 t0 p0 keys arr shows 1'],
    ['apRun(() => move(0, 12), [])', 'phrase 1,13 top 11 t1 p1 keys arr shows 13'],
    ['apRun(() => move(0, 16), [])', 'phrase 1,29 top 22 t1 p1 keys arr shows 28'],
    ['draw()', 'phrase 1,29 top 22 t1 p1 keys arr shows 28'],
    ['apFocus(null); draw()', 'phrase 1,28 top 22 t1 p1 shows 28'],
    ['phShownGo(); draw()', 'phrase 1,28 top 22 t1 p1 shows 28'],
  ]],
  ['PIN beside the Pattern view: the pattern stays up, the cursor roams, and comes back when the keys do', {pattern:true}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    [`apPin = true; apFocus('arr', true); draw()`, 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['apRun(() => move(0, 9), [])', 'phrase 0,9 top 7 t0 p0 keys arr shows 9'],
    ['apRun(() => move(1, 30), [])', 'phrase 1,39 top 32 t0 p0 keys arr shows 39'],
    ['apRun(() => move(0, 1), [])', 'phrase 1,40 top 38 t0 p0 keys arr shows 39'],
    ['apFocus(null); draw()', 'phrase 0,39 top 38 t0 p0 shows 39'],
  ]],
  ['the Pattern view finds the row of an open phrase that is not under the cursor', {pattern:true}, [   // without the keys the cursor goes there; with Arrange holding them only the view does (and the open track)
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    ['cs.song.y = 70; cs.song.x = 5; cPhrase = 2; cTrack = 2; draw()', 'phrase 2,2 top 0 t2 p2 shows 2'],
    ['cs.song.y = 70; cs.song.x = 5; cs.song.top = 60; arrGrid.scrollTop = 1200; apF = "arr"; cPhrase = 2; cTrack = 0; draw()', 'phrase 5,70 top 60 t2 p2 keys arr shows 2'],
    ['cPhrase = 0x21; pendPlace = {x:4, y:50, p:0x21}; draw()', 'phrase 5,70 top 60 t4 p33 keys arr shows 50'],
    ['apF = null; draw()', 'phrase 4,50 top 60 t4 p33 shows 50'],
  ]],
  ['ALT moves in the Pattern view: song rows and tracks', {pattern:true}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    [`optDir('down', false)`, 'phrase 0,1 top 0 t0 p0 shows 1'],
    [`optDir('down', true)`, 'phrase 0,2 top 0 t0 p4 shows 2'],
    [`optDir('right', true)`, 'phrase 1,2 top 0 t1 p7 shows 2'],
    [`optDir('right', true)`, 'phrase 2,2 top 0 t2 p2 shows 2'],
    [`optDir('up', true)`, 'phrase 2,1 top 0 t2 p4 shows 1'],
    ['pvRow(20)', 'phrase 2,21 top 6 t2 p7 shows 21'],
    ['pvTab(1)', 'phrase 3,21 top 6 t3 p4 shows 21'],
    ['songEndKey(true)', 'phrase 3,119 top 104 t3 p7 shows 119'],
    ['songToTop()', 'phrase 3,0 top 0 t3 p6 shows 0'],
  ]],
  ['ALT moves on the plain phrase, from block to block', {}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    [`optDir('down', true)`, 'phrase 0,1 top 0 t0 p0'],
    [`optDir('right', true)`, 'phrase 1,1 top 0 t1 p4'],
    [`optDir('right', true)`, 'phrase 2,1 top 0 t2 p7'],
    [`shiftAltArrow('down')`, 'phrase 2,2 top 0 t2 p2'],
    [`shiftAltArrow('down'); shiftAltArrow('down'); shiftAltArrow('down'); shiftAltArrow('down')`, 'phrase 2,14 top 0 t2 p16'],
    [`shiftAltArrow('down')`, 'phrase 2,17 top 2 t2 p16'],
    ['songToTop()', 'phrase 2,0 top 0 t2 p4'],
  ]],
  ['ALT moves on the Mixer walk the song beside it', {tv:'mixer'}, [
    ['', 'mixer 0,0 top 0 t0 p0'],
    [`otherPatStep('down')`, 'mixer 0,1 top 0 t0 p0'],
    [`otherPatStep('down')`, 'mixer 0,5 top 0 t0 p16'],
    [`padArrStep('down')`, 'mixer 0,6 top 0 t0 p4'],
    [`otherPatStep('up')`, 'mixer 0,5 top 0 t0 p16'],
  ]],
  ['playing, hands off, FOLLOW OFF, Arrange beside Phrase', {follow:0}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    ['@8', 'phrase 0,0 top 6 paged t0 p0'],
    ['@12', 'phrase 0,0 top 6 paged t0 p0'],
    ['@16', 'phrase 0,0 top 14 paged t0 p0'],
    ['@20', 'phrase 0,0 top 14 paged t0 p0'],
    ['@30', 'phrase 0,0 top 28 paged t0 p0'],
    ['@8', 'phrase 0,0 top 0 paged t0 p0'],
  ]],
  ['playing, hands off, FOLLOW OFF, Arrange beside the Pattern view', {pattern:true, follow:0}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    ['@8', 'phrase 0,0 top 6 paged t0 p0 shows 0'],
    ['@12', 'phrase 0,0 top 6 paged t0 p0 shows 0 t0 dim'],
    ['@16', 'phrase 0,0 top 14 paged t0 p0 shows 0 t1 dim'],
    ['@20', 'phrase 0,0 top 14 paged t0 p0 shows 0'],
    ['@30', 'phrase 0,0 top 28 paged t0 p0 shows 0 t0 dim'],
    ['@8', 'phrase 0,0 top 0 paged t0 p0 shows 0'],
  ]],
  ['playing, hands off, FOLLOW OFF, Arrange as the Song screen', {tv:'song', follow:0}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['@8', 'song 0,0 top 6 paged t0 p0'],
    ['@12', 'song 0,0 top 6 paged t0 p0'],
    ['@16', 'song 0,0 top 14 paged t0 p0'],
    ['@20', 'song 0,0 top 14 paged t0 p0'],
    ['@30', 'song 0,0 top 28 paged t0 p0'],
    ['@8', 'song 0,0 top 8 paged t0 p0'],
  ]],
  ['playing, hands off, FOLLOW PATTERN, Arrange beside Phrase', {follow:1}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    ['@8', 'phrase 0,0 top 6 paged t0 p0'],
    ['@12', 'phrase 0,0 top 6 paged t0 p0'],
    ['@16', 'phrase 0,0 top 14 paged t0 p0'],
    ['@20', 'phrase 0,0 top 14 paged t0 p0'],
    ['@30', 'phrase 0,0 top 28 paged t0 p0'],
    ['@8', 'phrase 0,0 top 0 paged t0 p0'],
  ]],
  ['playing, hands off, FOLLOW PATTERN, Arrange beside the Pattern view', {pattern:true, follow:1}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    ['@8', 'phrase 0,9 top 6 paged t0 p0 shows 9'],
    ['@12', 'phrase 0,12 top 6 paged t0 p0 shows 12 t0 lit'],
    ['@16', 'phrase 0,15 top 14 paged t0 p0 shows 15'],
    ['@20', 'phrase 0,21 top 14 paged t0 p0 shows 21'],
    ['@30', 'phrase 0,30 top 28 paged t0 p0 shows 30 t0 lit'],
    ['@8', 'phrase 0,9 top 8 paged t0 p0 shows 9'],
  ]],
  ['playing, hands off, FOLLOW PATTERN, Arrange as the Song screen', {tv:'song', follow:1}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['@8', 'song 0,8 top 6 paged t0 p0'],
    ['@12', 'song 0,12 top 6 paged t0 p0'],
    ['@16', 'song 0,16 top 14 paged t0 p0'],
    ['@20', 'song 0,20 top 14 paged t0 p0'],
    ['@30', 'song 0,30 top 28 paged t0 p0'],
    ['@8', 'song 0,8 top 8 paged t0 p0'],
  ]],
  ['playing, hands off, FOLLOW ON, Arrange beside Phrase', {follow:2}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    ['@8', 'phrase 0,0 top 6 paged t0 p0'],
    ['@12', 'phrase 0,0 top 6 paged t0 p0'],
    ['@16', 'phrase 0,0 top 14 paged t0 p0'],
    ['@20', 'phrase 0,0 top 14 paged t0 p0'],
    ['@30', 'phrase 0,0 top 28 paged t0 p0'],
    ['@8', 'phrase 0,0 top 0 paged t0 p0'],
  ]],
  ['playing, hands off, FOLLOW ON, Arrange beside the Pattern view', {pattern:true, follow:2}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    ['@8', 'phrase 0,9 top 6 paged t0 p0 shows 9'],
    ['@12', 'phrase 0,12 top 6 paged t0 p0 shows 12 t0 lit'],
    ['@16', 'phrase 0,15 top 14 paged t0 p0 shows 15'],
    ['@20', 'phrase 0,21 top 14 paged t0 p0 shows 21'],
    ['@30', 'phrase 0,30 top 28 paged t0 p0 shows 30 t0 lit'],
    ['@8', 'phrase 0,9 top 8 paged t0 p0 shows 9'],
  ]],
  ['playing, hands off, FOLLOW ON, Arrange as the Song screen', {tv:'song', follow:2}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['@8', 'song 0,0 top 6 paged t0 p0'],
    ['@12', 'song 0,0 top 6 paged t0 p0'],
    ['@16', 'song 0,0 top 14 paged t0 p0'],
    ['@20', 'song 0,0 top 14 paged t0 p0'],
    ['@30', 'song 0,0 top 28 paged t0 p0'],
    ['@8', 'song 0,0 top 8 paged t0 p0'],
  ]],
  ['working in Arrange while it plays, FOLLOW OFF: holds for a minute', {follow:0}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    [`apFocus('arr', true); draw(); arrActT = workT = T`, 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['+3900'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['+200'],
    ['@24', 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['+55000'],
    ['@26', 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['+1000'],
    ['@27', 'phrase 0,0 top 25 paged t0 p0 keys arr'],
    ['@60', 'phrase 0,0 top 58 paged t0 p0 keys arr'],
    ['apFocus(null); draw()', 'phrase 0,0 top 58 paged t0 p0'],
    ['@62', 'phrase 0,0 top 58 paged t0 p0'],
  ]],
  ['working in Arrange while it plays, FOLLOW OFF, beside the Pattern view: holds for a minute', {pattern:true, follow:0}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    [`apFocus('arr', true); draw(); arrActT = workT = T`, 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['+3900'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['+200'],
    ['@24', 'phrase 0,0 top 0 t0 p0 keys arr shows 0 t0 dim'],
    ['+55000'],
    ['@26', 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['+1000'],
    ['@27', 'phrase 0,0 top 25 paged t0 p0 keys arr shows 0 t0 dim'],
    ['@60', 'phrase 0,0 top 58 paged t0 p0 keys arr shows 0 t0 dim'],
    ['apFocus(null); draw()', 'phrase 0,0 top 58 paged t0 p0 shows 0 t0 dim'],
    ['@62', 'phrase 0,0 top 58 paged t0 p0 shows 0'],
  ]],
  ['working in Arrange while it plays, FOLLOW ON: pages again after 4 s', {follow:2}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    [`apFocus('arr', true); draw(); arrActT = workT = T`, 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['+3900'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['+200'],
    ['@24', 'phrase 0,0 top 22 paged t0 p0 keys arr'],
    ['+55000'],
    ['@26', 'phrase 0,0 top 22 paged t0 p0 keys arr'],
    ['+1000'],
    ['@27', 'phrase 0,0 top 22 paged t0 p0 keys arr'],
    ['@60', 'phrase 0,0 top 58 paged t0 p0 keys arr'],
    ['apFocus(null); draw()', 'phrase 0,0 top 58 paged t0 p0'],
    ['@62', 'phrase 0,0 top 58 paged t0 p0'],
  ]],
  ['working in Arrange while it plays, FOLLOW ON, beside the Pattern view: pages again after 4 s', {pattern:true, follow:2}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    [`apFocus('arr', true); draw(); arrActT = workT = T`, 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['+3900'],
    ['@20', 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['+200'],
    ['@24', 'phrase 0,0 top 22 paged t0 p0 keys arr shows 0 t0 dim'],
    ['+55000'],
    ['@26', 'phrase 0,0 top 22 paged t0 p0 keys arr shows 0'],
    ['+1000'],
    ['@27', 'phrase 0,0 top 22 paged t0 p0 keys arr shows 0 t0 dim'],
    ['@60', 'phrase 0,0 top 58 paged t0 p0 keys arr shows 0 t0 dim'],
    ['apFocus(null); draw()', 'phrase 0,0 top 58 paged t0 p0 shows 0 t0 dim'],
    ['@62', 'phrase 0,63 top 58 paged t0 p0 shows 63'],
  ]],
  ['FOLLOW OFF: a playhead that jumped back above the view waits 4 s, not the minute', {follow:0}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    [`apFocus('arr', true); draw()`, 'phrase 0,0 top 0 t0 p0 keys arr'],
    ['@40', 'phrase 0,0 top 38 paged t0 p0 keys arr'],
    ['arrActT = T', 'phrase 0,0 top 38 paged t0 p0 keys arr'],
    ['+3900'],
    ['@0', 'phrase 0,0 top 38 paged t0 p0 keys arr'],
    ['+200'],
    ['@0', 'phrase 0,0 top 0 paged t0 p0 keys arr'],
  ]],
  ['a cursor move while the playhead has the page brings the cursor back in view', {tv:'song', follow:2}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['@40', 'song 0,0 top 38 paged t0 p0'],
    ['move(0, 1)', 'song 0,1 top 0 t0 p0'],
    ['@60', 'song 0,1 top 58 paged t0 p0'],
  ]],
  ['Alt+A and back: the cursor, the scroll and the phrase as they were', {}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    ['cTrack = 1; cPhrase = 1; cs.phrase.y = 5; draw()', 'phrase 1,0 top 0 t1 p1'],
    ['arrKeyToggle()', 'phrase 1,0 top 0 t1 p1 keys arr'],
    ['apRun(() => move(0, 30), [])', 'phrase 1,30 top 23 t1 p4 keys arr'],
    ['@60', 'phrase 1,30 top 58 paged t1 p4 keys arr'],
    ['arrKeyToggle()', 'phrase 1,0 top 0 paged t1 p1'],
  ]],
  ['Alt+A and back, beside the Pattern view', {pattern:true}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    ['arrKeyToggle()', 'phrase 0,0 top 0 t0 p0 keys arr shows 0'],
    ['apRun(() => move(0, 30), [])', 'phrase 0,30 top 23 t0 p0 keys arr shows 30'],
    ['apRun(() => move(1, 0), [])', 'phrase 1,30 top 23 t0 p0 keys arr shows 30'],
    ['arrKeyToggle()', 'phrase 0,0 top 0 t0 p0 shows 0'],
  ]],
  ['Alt+A with no room beside: the Song screen and back', {beside:false}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    ['arrKeyToggle()', 'song 0,0 top 0 t0 p0'],
    ['move(0, 30)', 'song 0,30 top 23 t0 p0'],
    ['arrKeyToggle()', 'phrase 0,0 top 0 t0 p0'],
  ]],
  ['undo keeps Arrange’s view, and goes to the change only when none of it is in sight', {tv:'song'}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['move(0, 60)', 'song 0,60 top 53 t0 p0'],
    ['setSongPhrase(5, 60, 1); saveSong(); flush(); draw()', 'song 0,60 top 53 t0 p0'],
    ['cs.song.y = 0; cs.song.top = 50; arrGrid.scrollTop = 1000; arrKeepOff = 1; draw(); arrKeepOff = 0', 'song 0,0 top 50 t0 p0'],
    ['undoStep(-1)', 'song 0,0 top 50 t0 p0'],
    ['cs.song.top = 0; arrGrid.scrollTop = 0; draw()', 'song 0,0 top 0 t0 p0'],
    ['undoStep(1)', 'song 0,0 top 58 t0 p0'],
  ]],
  ['STOP with ON STOP = PLAYHEAD', {tv:'song', follow:0}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['@40', 'song 0,0 top 38 paged t0 p0'],
    [`curToPlay(tp.pos, 'song'); tp.on = false; tp.pos = null; draw()`, 'song 0,40 top 38 t0 p0'],
  ]],
  ['STOP: Arrange’s cursor alone, beside Phrase', {}, [
    ['', 'phrase 0,0 top 0 t0 p0'],
    ['@40', 'phrase 0,0 top 38 paged t0 p0'],
    ['arrCurToPlay(tp.pos); draw()', 'phrase 0,40 top 38 t0 p0'],
  ]],
  ['STOP: the Pattern view’s row', {pattern:true}, [
    ['', 'phrase 0,0 top 0 t0 p0 shows 0'],
    ['@40', 'phrase 0,0 top 38 paged t0 p0 shows 0 t1 dim'],
    ['pvArrToPlay(tp.pos); draw()', 'phrase 0,40 top 38 t0 p4 shows 40 t1 lit'],
  ]],
  ['a new song puts every cursor and scroll back to the top', {tv:'song'}, [
    ['', 'song 0,0 top 0 t0 p0'],
    ['move(0, 60)', 'song 0,60 top 53 t0 p0'],
    ['resetCursors(); draw()', 'song 0,0 top 0 t0 p0'],
  ]],
];
for (const [name, o, steps] of SESSIONS) test(name, () => {
  const p = viewPage(o), got = [], want = [];
  for (const [act, line] of steps) {
    if (act[0] === '+') { p.wait(+act.slice(1)); continue; }
    if (act[0] === '@') p.play(+act.slice(1)); else if (act) p.do(act);
    got.push(`${act}  →  ${p.line()}`); want.push(`${act}  →  ${line}`);
  }
  assert.deepEqual(got, want);
});

test('the stored cursor keeps its shape (scroll and page flag in it), and a load takes the cursor only', () => {
  const p = viewPage({ tv: 'song' }); p.do('move(0, 40)');
  const song = s => JSON.stringify(JSON.parse(s).cs.song), key = p.ev('CUK'); assert.equal(key, 'thunderplus-cursor-v1');
  p.do('saveCur()'); assert.equal(song(p.ev('store[CUK]')), '{"x":0,"y":40,"top":33,"pg":false}');
  p.play(60); p.do('saveCur()');
  assert.equal(p.ev('store[CUK]'), '{"tv":"song","midV":"song","cSect":0,"cPhrase":0,"cInst":0,"cTrack":0,"cFxT":0,"cs":{"song":{"x":0,"y":40,"top":58,"pg":true},"sect":{"x":0,"y":0},"phrase":{"x":0,"y":0,"top":0},"inst":{"x":0,"y":0},"mixer":{"x":0,"y":0},"fx":{"x":0,"y":0},"mod":{"x":0,"y":0},"project":{"x":0,"y":0}}}');
  const q = viewPage({ tv: 'song' }); q.ev(`store[CUK] = ${JSON.stringify(p.ev('store[CUK]'))}`); q.do('loadCur()'); assert.equal(q.line(), 'song 0,40 top 0 t0 p0', 'x and y; the scroll is worked out by the next draw');
  q.do('draw()'); assert.equal(q.line(), 'song 0,40 top 33 t0 p0');
});
test('nothing drawn before a page was ever turned: the stored cursor has no page flag', () => {
  const p = viewPage({ beside: false }); p.do('saveCur()'); assert.equal(JSON.stringify(JSON.parse(p.ev('store[CUK]')).cs.song), '{"x":0,"y":0,"top":0}');
});
test('a draw beside another screen: the track chosen there takes Arrange’s cursor column along, not its row or scroll; not while Arrange has the keys', () => {
  const p = viewPage({ tv: 'mixer' }); p.do('cs.song.y = 30; cs.song.top = 20; draw(); cs.mixer.x = 4; draw()'); assert.equal(p.line(), 'mixer 4,30 top 20 t4 p4', 'and a fresh phrase waits on the empty cell');
  const q = viewPage({ tv: 'mixer' }); q.do("cs.song.y = 30; cs.song.top = 20; draw(); apFocus('arr', false); draw(); cs.mixer.x = 4; draw()"); assert.match(q.line(), /^mixer 0,\d+ /);
});
test('the row a playing phrase lights is the cursor’s when it holds it, else the first block that does; the shown row does not matter', () => {
  const p = viewPage({ pattern: true }), at = s => { p.do(s); return p.ev("tp.on = true; tp.mode = 'phrase'; tp.pos = [{phrase:0, row:-1, step:0}]; playhead()[0]"); };
  assert.equal(at('cs.song.y = 12; draw()'), 12); assert.equal(at("apFocus('arr', false); cs.song.y = 13; draw()"), 0);
});
