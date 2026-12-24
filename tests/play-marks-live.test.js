// PLAYHEAD MARKS ONLY WHAT PLAYS (build 884, owner: "playhead caused every 4 labels to stay lit pink"). The page's own sequencer on a song with a bus
// block every 4 rows and a master block every 8; its positions go through noteStep / posLive / playhead as frame() takes them.
'use strict';
const test = require('node:test'), assert = require('node:assert'), vm = require('node:vm'), H = require('./helpers');
const src = H.read('index.html');
const cut = re => { const m = src.match(re); assert.ok(m, 'not found: ' + re); return m[0]; };
const code = [cut(/const posLive = [^\n]*\n/), cut(/const posNow = [^\n]*\n/), cut(/function noteStep\(i, q, e\)\{[\s\S]*?\n\}\n/), cut(/function playhead\(\)\{[\s\S]*?\n\}\n/)].join('\n').replace(/^const /gm, 'var ');
function rig(pos){
  const c = { tp: { on: true, mode: 'song', pos: null, st: 0, line: 0.125 }, S: { bpm: 120 }, NT: 33, MT: 32, plpbOf: () => 4, cs: { song: { y: 0 } } };
  vm.createContext(c); vm.runInContext(code, c);
  c.feed = e => { if (!c.tp.pos){ c.tp.pos = new Array(33).fill(null); c.tp.posAt = new Array(33).fill(-1e9); } e.pos.forEach((q, i) => { if (q){ c.noteStep(i, q, e); c.tp.pos[i] = q; c.tp.posAt[i] = e.t; } }); c.tp.st = e.t; c.tp.line = e.line; };
  return c;
}
const Q = (row, step, phrase) => ({ row, cr: 0, step, phrase });
test('a sparse bus and master drop their rows one line after their block ends; the track playing keeps its row', () => {
  const c = rig();
  for (let n = 0; n < 16 * 24; n++){
    const row = Math.floor(n / 16), step = n % 16, pos = new Array(33).fill(null);
    pos[0] = Q(row, step, 0); if (row % 4 === 0) pos[7] = Q(row, step, 1); if (row % 8 === 0) pos[32] = Q(row, step, 2);
    c.feed({ t: n * 0.125, line: 0.125, bpm: 120, pos });
    const lit = c.playhead();
    for (const [t, every] of [[7, 4], [32, 8]]){
      const playing = row % every === 0;
      if (playing) assert.equal(lit[t], row, 'n ' + n + ' track ' + t);
      else if (step >= 1) assert.equal(lit[t], -1, 'n ' + n + ' track ' + t + ' still lit on row ' + lit[t]);
    }
    assert.equal(lit[0], row);
  }
});
test('tracks legitimately on different rows, with swing and a slow phrase LPB, all stay lit', () => {
  const c = rig(); c.plpbOf = (S, p) => p === 1 ? 1 : 4;   // track 1: one line a beat
  let t = 0;
  for (let n = 0; n < 200; n++){
    const pos = new Array(33).fill(null);
    pos[0] = Q(Math.floor(n / 16), n % 16, 0); if (n % 4 === 0) pos[1] = Q(Math.floor(n / 32), (n / 4) % 8, 1);
    c.feed({ t, line: 0.125, bpm: 120, pos }); t += n % 2 ? 0.0625 : 0.1875;   // swing 75 %
    const lit = c.playhead(); assert.equal(lit[0], Math.floor(n / 16), 'n ' + n); assert.equal(lit[1], Math.floor(n / 32), 'slow track, n ' + n);
  }
});
test('a wait of a whole song pass is not taken as the step gap: the track goes dark again one line after its block', () => {
  const c = rig(); const feed = (t, a) => { const pos = new Array(33).fill(null); pos[1] = Q(0, Math.round(t / 0.125) % 16, 0); if (a) pos[0] = a; c.feed({ t, line: 0.125, bpm: 120, pos }); };
  for (let n = 0; n < 64; n++) feed(n * 0.125, n === 0 || n === 32 ? Q(0, 0, 1) : null);   // track 0: a one-step block, again 4 s later
  assert.equal(c.playhead()[0], -1);
  c.tp.pos = null; c.tp.posGap = c.tp.posDur = undefined;
  for (let n = 0; n <= 50; n++) feed(n * 0.125, n === 0 || n === 32 ? Q(0, 0, 1) : null);
  assert.equal(c.posLive(0), false, 'lit ' + c.tp.posDur[0]);
});
test('a long groove step stays lit for its own length (q.dur)', () => {
  const c = rig(), feed = (t, a, b) => { const pos = new Array(33).fill(null); if (a) pos[0] = Object.assign(a, { dur: a.step % 2 ? 0.0625 : 0.3125 }); if (b) pos[1] = b; c.feed({ t, line: 0.125, bpm: 120, pos }); };
  feed(0, Q(0, 1, 0), Q(0, 0, 1)); feed(0.0625, Q(0, 2, 0), null);   // a short odd step, then the long even one
  feed(0.0625 + 0.25, null, Q(0, 1, 1));   // another track's event, 0.25 s into it
  assert.equal(c.playhead()[0], 0);
});
