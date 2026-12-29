// HELD MIDI NOTES AND A TRACK RENUMBERING (audit C2). Changing MONO / POLY TRACKS while the song plays moves tracks to other numbers;
// the held MIDI notes stayed filed under the old ones, so their note-offs never found them and the gear hung.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const X = require('./helpers/extract');
const has = n => { try { X.extract('index.html', [n]); return true; } catch(e){ return false; } };

test('a moved track’s held notes are let go and its waiting ARP return dropped; tracks that stay keep theirs', () => {
  const sent = [], held = (n, t = 0) => ({p:0, ch:0, n, t, end:Infinity, nid:n});
  const c = vm.createContext({ NT:32, ctx:{currentTime:5}, tp:{}, core:{}, rt:null, console, tpLog(){}, corePost(){},
    mx:{held:[], pend:[]}, msend:(b, at) => sent.push([b[0] & 0xF0, b[1], at]), pendPlay(){ throw new Error('a dropped return was played'); },
    S:{ tid:Array.from({length:32}, (_, t) => t === 8 ? 15 : t > 8 && t <= 15 ? t - 1 : t) } });
  vm.runInContext(X.extract('index.html', ['tracksMovedLive', 'moOff', 'offOne', 'pendAt'].concat(has('moTracksMoved') ? ['moTracksMoved'] : [])), c);
  c.mx.held[2] = [held(40)]; c.mx.held[9] = [held(60), held(62, 5.2)];   // (62: booked ahead, not started yet)
  c.mx.pend[9] = [{t:4}];
  c.tracksMovedLive(undefined);
  assert.deepEqual(sent.map(([a, n, at]) => [a, n, +at.toFixed(3)]), [[0x80, 60, 5], [0x80, 62, 5.201]], 'offs for the moved track only; the booked note ends just after it starts');
  assert.equal(c.mx.held[2][0].end, Infinity); assert.equal(c.mx.pend[9].length, 0);
});
test('undoing the change while playing does the same', () => {
  const src = X.extract('index.html', ['undoStep']);
  assert.match(src, /tidWas = S\.tid;/); assert.match(src, /tp\.on\) try \{ moTracksMoved\(tidWas\)/);
});
