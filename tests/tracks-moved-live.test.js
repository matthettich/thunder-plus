// TRACKS MOVED WHILE PLAYING (build 884, owner: "the fx didn't apply for at least a pattern"). The MONO / POLY counts change mid-song: the page's sequencer (the
// worklet core runs the same makeSeq) moves each track's run state with it, by S.tid, so the track plays on from where it was at its new number.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('node:vm'), H = require('./helpers');
const src = H.read('index.html'), core = H.read('core/seq-core.js');
test('the sequencer moves a playing track to its new number at the next step', () => {
  for (const [what, text] of [['index.html', src], ['core/seq-core.js', core]]){
    const m = text.match(/\n  let tid = S\.tid \? S\.tid\.slice\(\) : null;\n  const moveTracks = [\s\S]*?\n(?=  api\.step = \(\) => \{\n    moveTracks\(\);)/); assert.ok(m, what + ': moveTracks runs at the top of step()');
    const S = {}, tr = Array.from({ length: 33 }, (_, i) => ({ was: i })), c = { S, tr, NT: 32 }; vm.createContext(c);
    vm.runInContext(m[0].replace(/^  (let|const) /gm, 'var ') + '\nthis.move = moveTracks;', c);
    c.move(); assert.equal(tr[9].was, 9);
    S.tid = Array.from({ length: 32 }, (_, t) => t === 8 ? 15 : t >= 9 && t <= 15 ? t - 1 : t); c.move();
    assert.equal(tr[9].was, 8, what); assert.equal(tr[8].was, 15); assert.equal(tr[32].was, 32);
    c.move(); assert.equal(tr[9].was, 8, 'once');
    delete S.tid; c.move(); assert.deepEqual(tr.map(T => T.was), Array.from({ length: 33 }, (_, i) => i), 'undone: back');
  }
});

// THE WEB CORE, two count changes in a row: the core patches S.tid (and the grid) IN PLACE, so makeSeq has to hold its own copy; and the player's engine
// state is by number (engSt), so a moved track sends its `eng` again. Track 8 sets CUT once, on its first step; the value goes with it to 9, then 10.
test('web core: two successive moves patched in place each take the running track, and it sends its engine state at the new number', () => {
  const ctx = H.workletScope(); vm.runInContext(core, ctx, { filename: 'seq-core.js' }); vm.runInContext('TFX = {};', ctx);
  const FX0 = vm.runInContext('FX0', ctx), RW = vm.runInContext('RW', ctx), CUT = vm.runInContext("FXC.indexOf('CUT')", ctx); assert.ok(CUT >= 0);
  const phrase = Array.from({ length: 16 }, () => new Array(RW).fill(-1)); phrase[0][FX0] = CUT; phrase[0][FX0 + 1] = 100;
  const S = { bpm: 120, ticks: 6, ntr: 16, swing: 50, swingB: 2, lpb: 4, dlen: 16, plen: [16], tune: new Array(12).fill(0), insts: [{}], parts: [], master: 255, mout: 255,
    song: Array.from({ length: 256 }, () => new Array(33).fill(-1)), chains: [[[0, 0]]], phrases: [phrase],
    mix: Array.from({ length: 32 }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: 32 }, () => []), mfx: [], smute: new Array(256).fill(0),
    perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo: {} } };
  S.song[0][8] = 0;
  const proc = new ctx.__registered['thunder-core'](); proc.msg({ op: 'load', S: JSON.parse(JSON.stringify(S)) });
  const sq = vm.runInContext("makeSeq(S, 'song', { row: 0, live: true })", ctx);
  const engs = () => JSON.parse(JSON.stringify(sq.step())).evs.filter(e => e.type === 'eng').map(e => [e.track, e.c.cut]);
  assert.deepEqual(engs(), [[8, 100]]); assert.deepEqual(engs(), [], 'unchanged: nothing sent');
  // the page's tid after `k` MONO tracks were added (the last id comes in at 8), sent as coreDiff sends an array: the entries, into the same array
  const tid = k => { const a = Array.from({ length: 32 }, (_, t) => t); for (let i = 0; i < k; i++) a.splice(8, 0, a.pop()); return a; };
  for (const k of [1, 2]){
    const ids = tid(k), ops = ids.map((v, t) => ['tid', t, v]);
    for (let y = 0; y < 1; y++){ const r = new Array(33).fill(-1); r[8 + k] = 0; ops.push(['song', y, r]); }
    proc.msg({ op: 'patch', ops });
    assert.deepEqual(engs(), [[8 + k, 100]], 'move ' + k + ': the CUT in force went with the track and is sent at ' + (8 + k));
  }
  assert.equal(sq.step().pos[10].dur, 0.125, 'a position carries its step\'s own length');
});
