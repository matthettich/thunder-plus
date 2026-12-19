// MOD build 2 (4 Dec): LFO MODE (loop | one-shot), TRIG (none | note EVERY | note FINISHED | command), PHASE (SYNC | FREE) and the commands RLF / LD1-LD8.
// Like mod-run.test.js: makeSeq from the audio-thread core (generated from index.html; core.test.js pins the two are the same), run in a vm.
// 120 bpm, 4 lines a beat: a line is 0.125 s, a beat 0.5 s. A pan LFO (target pan:0) sends 'tpn' events, four a line.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const H = require('./helpers');
const NT = 32, MT = 32;
const ctx = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), ctx, { filename: 'seq-core.js' });
vm.runInContext("TFX = {eq:{ps:[{k:'treble',min:0,max:255},{k:'mid',min:0,max:100}]}};", ctx);
const FXC = vm.runInContext('FXC', ctx);
const cmd = (n, v) => [FXC.indexOf(n), v]; assert.ok(FXC.indexOf('RLF') > 0 && FXC.indexOf('LD8') > FXC.indexOf('LD1'));
// rows: 4 rows (a song row = 0.5 s), each {n: note | -1, c: [name, value] | null}
function mkSong(rows, lfo, songRows = 4){
  const ph = rows.map(r => { const o = [r.n == null ? -1 : r.n, 0, 0, 0, 0, 0, -1, 0, -1, 0, -1, 0]; if (r.c){ o[6] = r.c[0]; o[7] = r.c[1]; } if (r.c2){ o[8] = r.c2[0]; o[9] = r.c2[1]; } return o; });
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [4], tune: new Array(12).fill(0), insts: [{}], parts: [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [[[0, 0]]], phrases: [ph],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })), tfx: Array.from({ length: NT }, () => []), mfx: [{ type: 'eq', treble: 128, mid: 50 }],
    smute: new Array(256).fill(0), perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo } };
  for (let y = 0; y < songRows; y++) S.song[y][0] = 0;
  return S;
}
function play(S, o = {}, steps = 64){
  ctx.__S = S; vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(S, 'song', Object.assign({ row: 0, once: true, sim: true }, o)), evs = [];
  for (let i = 0; i < steps && sq.alive(); i++) evs.push(...sq.step().evs);
  return JSON.parse(JSON.stringify(evs));
}
const pan = (S, o, steps) => play(S, o, steps).filter(e => e.type === 'tpn' && e.track === 0);
const clamp = v => Math.max(0, Math.min(255, v));
const saw = (x, dp) => clamp(Math.round(128 + (x * 2 - 1) * dp / 2));   // Saw up at phase x (0..1)
const NOTES = [{ n: 48 }, { n: -1 }, { n: 50 }, { n: -1 }];   // notes at 0 and 0.25 s of each 0.5 s song row
const L = (extra = {}) => ({ id: 'pan:0', sh: 2, rt: 3, dp: 100, ...extra });   // Saw up, 1 beat (0.5 s) a cycle

test('defaults: no md / tm / ph is today\'s phase (beats since PLAY / beats a cycle), notes and commands do nothing to it', () => {
  const a = pan(mkSong(NOTES, { 0: [L()] }));
  a.forEach(e => { const x = e.t * 2; assert.equal(e.v, saw(x - Math.floor(x), 100)); });
  assert.deepEqual(pan(mkSong(NOTES, { 0: [L({ ph: 0, md: 0, tm: 0 })] })), a);
  // a trigger setting on a LOOP + FREE LFO changes nothing either (a free loop ignores its trigger)
  assert.deepEqual(pan(mkSong(NOTES, { 0: [L({ tm: 1, ph: 1 })] })), a, 'Note + FREE loop = free running');
  assert.deepEqual(pan(mkSong(NOTES, { 0: [L({ tm: 2, ph: 1 })] })), a, 'Command + FREE loop = free running');
  assert.deepEqual(pan(mkSong(NOTES, { 0: [L({ ph: 1 })] })), a, 'None + FREE: PLAY starts both at the wave start (one clock)');
});

test('one-shot (no trigger): runs once from PLAY, then holds its last value', () => {
  const ev = pan(mkSong(NOTES, { 0: [L({ md: 1 })] }));
  ev.forEach(e => { const x = e.t * 2; assert.equal(e.v, saw(Math.min(x, 1), 100), 't=' + e.t); });
  assert.ok(ev.some(e => e.t > 0.6 && e.v === saw(1, 100)), 'holds the end of the wave (178) after one beat');
  const sq = pan(mkSong(NOTES, { 0: [{ id: 'pan:0', sh: 4, rt: 3, dp: 100, md: 1 }] }));
  assert.ok(sq.filter(e => e.t < 0.24).every(e => e.v === 178) && sq.filter(e => e.t > 0.6).every(e => e.v === 78), 'a square one-shot ends low and stays there');
});

test('TRIG Note EVERY: every note on its own track restarts it; before the first note it waits at the wave start', () => {
  const rows = [{ n: -1 }, { n: -1 }, { n: 48 }, { n: -1 }];   // the only note: row 2 = 0.25 s, then again at 0.75 s, 1.25 s ...
  const ev = pan(mkSong(rows, { 0: [L({ tm: 1 })] }));
  const before = ev.filter(e => e.t < 0.25 - 1e-9); assert.ok(before.length >= 8); before.forEach(e => assert.equal(e.v, saw(0, 100), 'held at its start before the first note: t=' + e.t));
  ev.filter(e => e.t >= 0.25 - 1e-9).forEach(e => { const x = ((e.t - 0.25) % 0.5) * 2; assert.equal(e.v, saw(x, 100), 'restarts at each note: t=' + e.t); });
  const ev2 = pan(mkSong(NOTES, { 0: [L({ tm: 1 })] }));
  ev2.forEach(e => { const x = (e.t % 0.25) * 2; assert.equal(e.v, saw(x, 100), 'a note every 0.25 s: t=' + e.t); });
});

test('TRIG Note FINISHED: a note restarts it only once its run is over', () => {
  const ev = pan(mkSong(NOTES, { 0: [L({ tm: 1, tf: 1 })] }));   // notes every 0.25 s, a run (cycle) is 0.5 s: every second note counts
  ev.forEach(e => { const x = (e.t % 0.5) * 2; assert.equal(e.v, saw(x, 100), 'restarts every 0.5 s: t=' + e.t); });
  const one = pan(mkSong(NOTES, { 0: [L({ tm: 1, tf: 1, md: 1 })] }));   // one-shot: finished at 0.5 s, then the next note starts it again
  one.forEach(e => { const x = (e.t % 0.5) * 2; assert.equal(e.v, saw(Math.min(x, 1), 100), 'one-shot t=' + e.t); });
  const slow = pan(mkSong(NOTES, { 0: [L({ tm: 1, tf: 1, md: 1, rt: 5 })] }), {}, 128);   // 4 beats = 2 s a run: the notes at 0.25 ... 1.75 s do nothing
  const s2 = slow.filter(e => e.t < 2 - 1e-9); s2.forEach(e => assert.equal(e.v, saw(e.t * 2 / 4, 100), 'not restarted by a note before it finishes: t=' + e.t));
});

test('TRIG Note: only its own track\'s notes count, not a muted or a skipped one', () => {
  const S = mkSong(NOTES, { 1: [{ id: 'pan:1', sh: 2, rt: 3, dp: 100, tm: 1 }] });   // track 1 plays nothing; track 0 has the notes
  const ev = play(S).filter(e => e.type === 'tpn' && e.track === 1);
  assert.ok(ev.length > 10); ev.forEach(e => assert.equal(e.v, saw(0, 100), 'a note on another track does not trigger it'));
  const S2 = mkSong(NOTES, { 0: [L({ tm: 1 })] }); S2.smute[0] = 1; S2.smute[1] = 1;   // song rows 0 and 1 muted: no notes, so nothing restarts it
  pan(S2).filter(e => e.t < 1 - 1e-9).forEach(e => assert.equal(e.v, saw(0, 100), 'muted notes do not trigger: t=' + e.t));
});

test('TRIG Command: RLF n restarts LFO n (00 every Command LFO); a note does not; other triggers are not touched', () => {
  const rows = [{ n: 48 }, { n: -1 }, { n: -1, c: cmd('RLF', 1) }, { n: -1 }];   // the note at 0, RLF 01 at 0.25 s of every song row
  const ev = pan(mkSong(rows, { 0: [L({ tm: 2 })] }));
  ev.filter(e => e.t < 0.25 - 1e-9).forEach(e => assert.equal(e.v, saw(0, 100), 'waits at its start: the note at 0 does not trigger a Command LFO'));
  ev.filter(e => e.t >= 0.25 - 1e-9).forEach(e => { const x = ((e.t - 0.25) % 0.5) * 2; assert.equal(e.v, saw(x, 100), 'RLF restarts it at 0.25 s, 0.75 s ...: t=' + e.t); });
  // RLF 2 reaches LFO 2 only; RLF 00 both; an LFO whose TRIG is not Command ignores RLF
  const two = (v, a, b) => play(mkSong([{ n: -1 }, { n: -1 }, { n: -1, c: cmd('RLF', v) }, { n: -1 }], { 0: [L({ id: 'pan:0', ...a }), L({ id: 'vol:0', ...b })] }), {}, 8);
  const at = (evs, type, t) => evs.filter(e => e.type === type && Math.abs(e.t - t) < 1e-9).map(e => e.v);
  const one = two(2, { tm: 2 }, { tm: 2 }), t1 = 0.25 + 0.125;
  assert.equal(at(one, 'tpn', t1)[0], saw(0, 100), 'RLF 2: LFO 1 still waits');
  assert.equal(at(one, 'tva', t1)[0], saw(0.25, 100), 'RLF 2: LFO 2 runs from 0.25 s (a quarter beat later = 0.25 of the cycle)');
  const all = two(0, { tm: 2 }, { tm: 2 }); assert.equal(at(all, 'tpn', t1)[0], saw(0.25, 100)); assert.equal(at(all, 'tva', t1)[0], saw(0.25, 100));
  const no = two(0, { tm: 1 }, {}); assert.equal(at(no, 'tpn', t1)[0], saw(0, 100), 'a Note-trigger LFO ignores RLF'); assert.notEqual(at(no, 'tva', t1)[0], saw(0, 100), 'a None LFO runs on');
});

test('TRIG Command one-shot: RLF starts a run, then it holds; a second RLF starts it again', () => {
  const rows = [{ n: -1 }, { n: -1 }, { n: -1, c: cmd('RLF', 1) }, { n: -1 }];
  const ev = pan(mkSong(rows, { 0: [L({ tm: 2, md: 1 })] }), {}, 64);
  ev.filter(e => e.t > 0.25 && e.t < 0.7).forEach(e => assert.equal(e.v, saw((e.t - 0.25) * 2, 100)));
  ev.filter(e => e.t >= 0.75 - 1e-9 && e.t < 1.25 - 1e-9).forEach(e => assert.equal(e.v, saw(Math.min((e.t - 0.75) * 2, 1), 100), 'second RLF at 0.75 s'));
});

test('LDn: sets the depth of LFO n of the track from that row on (any TRIG), others untouched', () => {
  const rows = [{ n: -1 }, { n: -1 }, { n: -1, c: cmd('LD2', 0x40), c2: cmd('LD1', 0) }, { n: -1 }];   // from 0.25 s: LFO 2 at depth 40, LFO 1 at 00
  const ev = play(mkSong(rows, { 0: [L(), L({ id: 'vol:0', dp: 200 })] }), {}, 16);
  const p = ev.filter(e => e.type === 'tpn'), v = ev.filter(e => e.type === 'tva');
  p.forEach(e => { const x = e.t * 2, d = e.t >= 0.25 - 1e-9 ? 0 : 100; assert.equal(e.v, saw(x - Math.floor(x), d), 'LFO 1 t=' + e.t); });
  v.forEach(e => { const x = e.t * 2, d = e.t >= 0.25 - 1e-9 ? 0x40 : 200; assert.equal(e.v, saw(x - Math.floor(x), d), 'LFO 2 t=' + e.t); });
  assert.ok(p.some(e => e.t > 0.3 && e.v === 128) && v.some(e => e.t < 0.2 && Math.abs(e.v - 128) > 50));
});

test('PLAY from a middle row: the clock starts at PLAY, a triggered LFO waits at its wave start until its first trigger in what is played', () => {
  const rows = [{ n: -1 }, { n: -1 }, { n: 48 }, { n: -1 }];   // the note at 0.25 s into each song row
  const S = mkSong(rows, { 0: [L({ tm: 1 }), L({ id: 'vol:0' }), L({ id: 'tpn:0', md: 1 })] });
  const ev = play(S, { row: 2 }, 16);   // plays song rows 2 and 3 only
  const p = ev.filter(e => e.type === 'tpn' && e.v !== undefined), tva = ev.filter(e => e.type === 'tva');
  assert.ok(p.length > 8);
  // the notes before the start row never ran: it is held until the first note after PLAY (0.25 s), then restarts on each
  ev.filter(e => e.type === 'tpn').slice(0, 1).forEach(e => assert.equal(e.v, saw(0, 100)));
  tva.forEach(e => { const x = e.t * 2; assert.equal(e.v, saw(x - Math.floor(x), 100), 'an untriggered LFO: beats since PLAY, as from the top'); });
  // the same PLAY twice is the same events
  assert.deepEqual(play(S, { row: 2 }, 16), ev);
  const a = tva, b = play(S, { row: 0 }, 16).filter(e => e.type === 'tva').slice(0, a.length); assert.ok(a.length >= 16); assert.deepEqual(a, b, 'the clock is beats since PLAY whatever the start row');
});

test('an older trigger folded later never replaces a newer one (NUD early / GRV): tb is the latest trigger beat', () => {
  const st = { tb: null, dp: null, q: [] };
  ctx.lfoPut(st, { b: 2, k: 0 }); ctx.lfoFold(st, 3); assert.equal(st.tb, 2);
  ctx.lfoPut(st, { b: 1, k: 0 }); ctx.lfoFold(st, 3); assert.equal(st.tb, 2, 'a trigger at beat 1 applied after beat 2 does not move it back');
  const st2 = { tb: 2, dp: null, q: [{ b: 1, k: 0 }] }, M = { sh: 2, rt: 3, dp: 100, tm: 1 };
  assert.equal(ctx.lfoVal(M, st2, 2.5, 4), ctx.lfoVal(M, { tb: 2, dp: null, q: [] }, 2.5, 4), 'the same in lfoVal\'s queue scan');
});

test('TRIG Note FINISHED: a queued trigger inside the run of an accepted one is dropped (late DEL, early NUD)', () => {
  // row 0: note with DEL 03 (3 ticks late = 0.0625 s at 6 ticks a line... 0.5 line), row 1: note with NUD FD (3 ticks early, back inside row 0's time)
  const rows = [{ n: 48, c: cmd('DEL', 17) }, { n: 50, c: cmd('NUD', 0xFD) }, { n: -1 }, { n: -1 }];
  const ev = pan(mkSong(rows, { 0: [L({ tm: 1, tf: 1, rt: 5 })] }), {}, 16);   // a 2 s run: only the first note counts
  assert.ok(ev.length > 8);
  const t1 = 0.125 - 3 * (0.125 / 6);   // the second note, 3 ticks early: the one that counts (the first, delayed to 0.1225 s, is queued inside its run and dropped)
  ev.filter(e => e.t < 1.9).forEach(e => assert.equal(e.v, e.t < 0.125 - 1e-9 ? saw(0, 100) : saw((e.t - t1) * 2 / 4, 100), 't=' + e.t));
});

test('TRIG Note under HUMAN TIME: the trigger is the note\'s own (shifted) time', () => {
  const rows = [{ n: -1 }, { n: -1 }, { n: 48 }, { n: -1 }];
  const S = mkSong(rows, { 0: [L({ tm: 1, rt: 5 })] }, 1); S.insts = [{ hut: 50 }];
  const evs = play(S, {}, 16), nt = evs.find(e => e.type === 'note');
  assert.ok(nt && Math.abs(nt.t - 0.25) > 1e-6 && Math.abs(nt.t - 0.25) <= 0.05 + 1e-9, 'the note moved: ' + (nt && nt.t));
  evs.filter(e => e.type === 'tpn' && e.track === 0 && e.t < 1.5).forEach(e => { const want = e.t < nt.t - 1e-9 ? saw(0, 100) : saw((e.t - nt.t) * 2 / 4, 100); assert.ok(Math.abs(e.v - want) <= 1, 't=' + e.t + ': ' + e.v + ' vs ' + want); });   // ±1: the random HUMAN TIME offset can land a value on a rounding edge
});

test('PHASE FREE (build 736): a FREE loop runs on o.freeBt + beats since PLAY and continues across PLAYs; SYNC restarts; renders (no freeBt) are 0', () => {
  const free = L({ ph: 1 }), sync = L(), A = n => pan(mkSong(NOTES, { 0: [n] }), {}, 16), B = (n, fb) => pan(mkSong(NOTES, { 0: [n] }), { freeBt: fb }, 16);
  assert.deepEqual(B(free, 0), A(free), 'freeBt 0 = no freeBt'); assert.deepEqual(A(free), A(sync), 'with no freeBt FREE = SYNC (renders)');
  const fb = 1.5, f2 = B(free, fb), s2 = B(sync, fb);   // PLAY, STOP after 1.5 beats, PLAY again: the clock hands 1.5 on
  f2.forEach(e => { const x = e.t * 2 + fb; assert.equal(e.v, saw(x - Math.floor(x), 100), 'FREE continues at 1.5 beats: t=' + e.t); });
  assert.deepEqual(s2, A(sync), 'SYNC restarts at PLAY whatever freeBt');
  assert.deepEqual(B(L({ ph: 1, md: 1 }), fb), A(L({ ph: 1, md: 1 })), 'a FREE one-shot is started by PLAY, not by the free clock');
  assert.deepEqual(B(L({ ph: 1, tm: 1 }), fb), f2, 'a FREE loop ignores its trigger, still');
  assert.deepEqual(B(free, NaN), A(free)); assert.deepEqual(B(free, -3), A(free), 'junk freeBt is 0');
});

test('FREE clock plumbing: the page hands freeBt to both sequencers, the core corrects it after a RESUME replay and reports it, STOP and a new song keep / reset it', () => {
  const html = H.read('index.html'), cp = H.read('core/core-processor.js');
  assert.match(html, /makeSeq\(S, mode, Object\.assign\(\{\}, o, \{live:true, freeBt\}\)\)/); assert.match(html, /if \(freeBt > 0\) oo\.freeBt = freeBt/);
  assert.match(html, /freeBt = Math\.max\(freeBt, \(tp\.fb0 \|\| 0\) \+ b\)/); assert.match(html, /tp\.paused = null; freeBt = 0;/);
  assert.match(cp, /seq\.fb0 -= seq\.bt/); assert.match(cp, /fb0:seq\.fb0/);
});
