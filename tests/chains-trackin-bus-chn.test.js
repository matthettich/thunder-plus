// …chains (7 Dec, build 784): a track whose Track In is already in the patch (the editor's starter pair, saved without CHN on) is switched on
// when an edit makes it feed a bus. Owner's repro: starter patch, delete the effects, Track In 1 + Track In 2 into a mixer, Chain Out to track 8:
// track 2 (a new Track In) joined the bus, track 1 did not (CHN off) until its Track In was deleted and added again.
// chainsAutoOn / chainsAutoTracks / chainOutTargetsOf are cut out of index.html and run in a vm.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const src = H.read('index.html');
function cut(re, what){ const m = src.match(re); assert.ok(m, 'could not find ' + what + '; the code moved, so this test needs updating'); return m[0]; }
const NT = 16, INT = (v, d) => { const n = parseInt(v, 10); return Number.isFinite(n) ? n : d; };
const T = (id, type, track) => ({ id, type, params: track == null ? {} : { track } });
const Cb = (a, b) => ({ from: [a, 'out'], to: [b, 'in'] });
function rig(){
  const S = { chainOn: new Array(NT).fill(false), chainPatch: { format: 'chains.patch', modules: [T('m1', 'trackIn', 1), T('m4', 'chainOut', 1)], cables: [Cb('m1', 'm4')] } };
  const timers = [], toasts = [], pushes = [];
  const c = vm.createContext({ console, Math, Map, Set, Array, Object, Number, String, JSON, S, NT, int: INT, view: 'chains', toast: m => toasts.push(m), saveS(){}, chainsPush: () => pushes.push(1), draw(){}, setTimeout: f => timers.push(f), chainAutoBefore: null });
  vm.runInContext(cut(/function srEdges\(mods, cables\)\{[\s\S]*?\n\}\n/, 'srEdges') + cut(/function chainsTracks\(\)\{[\s\S]*?\n\}\n/, 'chainsTracks') + cut(/function chainOutTargetsOf\(t\)\{[\s\S]*?\n\}\n/, 'chainOutTargetsOf')
    + cut(/function chainsAutoTracks\(\)\{[\s\S]*?\n\}\n/, 'chainsAutoTracks') + cut(/function chainsAutoPairs\(ids\)\{[\s\S]*?\n\}\n/, 'chainsAutoPairs') + 'let chainAutoBefore = null;\n' + cut(/function chainsAutoOn\(before\)\{[\s\S]*?\n\}\n/, 'chainsAutoOn')
    + '\nthis.chainsAutoOn = chainsAutoOn; this.chainsAutoTracks = chainsAutoTracks; this.chainsAutoPairs = chainsAutoPairs; this.chainsTracks = chainsTracks;', c);
  return { S, c, toasts, flush(){ while (timers.length) timers.shift()(); } };
}
test('starter patch, bus made with a Chain Out param change: track 1 (already in the patch, CHN off) is switched on, as track 2 and 8 are', () => {
  const r = rig(), P = r.S.chainPatch;
  // the owner's edits as the editor reports them: the effects go, Track In 2 and a mixer arrive (mod ops), mixer -> Chain Out
  P.modules.push(T('m5', 'trackIn', 2), T('mx', 'smixer')); P.cables = [Cb('m1', 'mx'), Cb('m5', 'mx'), Cb('mx', 'm4')];
  r.S.chainOn[1] = true;   // Track In 2 is new: the existing rule has turned it on
  assert.equal(r.S.chainOn[0], false, 'control: the starter pair never turned track 1 on');
  const before = r.c.chainsAutoTracks();   // param('track'): before the change
  P.modules.find(m => m.id === 'm4').params.track = 8;
  r.c.chainsAutoOn(before); r.flush();
  assert.deepEqual([0, 1, 7].map(t => r.S.chainOn[t]), [true, true, true], 'tracks 1, 2 and the bus 8 run through chains');
  assert.ok(r.toasts.some(t => /Track 1 now runs through chains/.test(t)));
});
test('an edit that feeds nothing new leaves CHN alone, and a CHN switched off later sticks', () => {
  const r = rig(), P = r.S.chainPatch; r.S.chainOn[0] = false;
  const before = r.c.chainsAutoTracks();
  P.modules.find(m => m.id === 'm4').params.level = .5;   // nothing about routing
  r.c.chainsAutoOn(before); r.flush();
  assert.equal(r.S.chainOn[0], false, 'an insert on its own track is not a bus: no change');
  // already a bus source, CHN off on purpose, an edit elsewhere: stays off
  P.modules.find(m => m.id === 'm4').params.track = 8; r.S.chainOn[0] = false;
  const b2 = r.c.chainsAutoTracks(); P.modules.push(T('x', 'smixer')); r.c.chainsAutoOn(b2); r.flush();
  assert.equal(r.S.chainOn[0], false);
});
test('the Chain Out added through mod() (before = Chain Out tracks only) also carries pairs', () => {
  const r = rig(), P = r.S.chainPatch;
  const before = r.c.chainsAutoPairs(r.c.chainsTracks());
  P.modules.push(T('o8', 'chainOut', 8)); P.cables.push(Cb('m1', 'o8'));
  r.c.chainsAutoOn(before); r.flush();
  assert.deepEqual([0, 7].map(t => r.S.chainOn[t]), [true, true]);
});
