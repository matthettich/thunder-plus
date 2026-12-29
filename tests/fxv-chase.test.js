// CHASE of FXS / FXV (22 Dec): a song started below the top (PLAY from a row, a loop, RESUME, RENDER FROM) carries over what the FXS / FXV commands of the rows
// above left: the last FXV value of each track, slot and setting is sent with the first step, and the sequencer starts with the track's FXS selection and its
// sweep starts (SWP). The yardstick: what the effects are set to from row N on is what playing from the top gives there. No browser: makeSeq is read from
// core/seq-core.js (run in a vm with a hand-built song, as eng-delivery.test.js does), chaseEvs is taken out of index.html, the core runs in its own scope.
'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), vm = require('vm');
const { execFileSync } = require('node:child_process');
const H = require('./helpers'), X = require('./helpers/extract');
const src = H.read('index.html');

const NT = 32, MT = 32;
function loadCore(text){
  const ctx = H.workletScope(); vm.runInContext(text, ctx, { filename: 'seq-core.js' });
  vm.runInContext("TFX = {eq:{ps:[{k:'treble',min:0,max:255},{k:'mid',min:0,max:100},{k:'bass',min:0,max:255}]}};", ctx);
  return ctx;
}
const NEW = loadCore(H.read('core/seq-core.js'));
const FXI = n => vm.runInContext(`FXC.indexOf('${n}')`, NEW);
const copy = o => JSON.parse(JSON.stringify(o));

/* A song of `rows` song rows; every track in `tracks` (MT: the master column) has its own 4-row phrase on each song row, a note on its first row (none on the
   master's). cmds = {track: {songRow: {phraseRow: [[cmd, value], ...]}}}. 120 bpm, 4 lines a beat: a step is 0.125 s, a song row 0.5 s. */
function mkSong({ rows = 6, tracks = [1], cmds = {}, lfo = {}, jmp = null }){
  const S = { bpm: 120, ticks: 6, ntr: 8, swing: 50, swingB: 2, lpb: 4, dlen: 4, plen: [], tune: new Array(12).fill(0), insts: [{ pad: 0 }], parts: [],
    song: Array.from({ length: 256 }, () => new Array(NT + 1).fill(-1)), chains: [], phrases: [],
    mix: Array.from({ length: NT }, () => ({ vol: 128, pan: 128, mute: false, solo: false })),
    tfx: Array.from({ length: NT }, () => [{ type: 'eq', treble: 128, mid: 50, bass: 128 }, { type: 'eq', treble: 128, mid: 50, bass: 128 }]), mfx: [{ type: 'eq', treble: 128, mid: 50, bass: 128 }, { type: 'eq', treble: 128, mid: 50, bass: 128 }],
    smute: new Array(256).fill(0), perf: { sc: [], mac: [], lk: {}, xa: 0, xb: 1, xf: 0, lfo } };
  for (const t of tracks) for (let y = 0; y < rows; y++){
    const ph = Array.from({ length: 4 }, (_, i) => { const r = [i === 0 && t !== MT ? 48 : -1, 0, 0, 0, 0, 0, -1, 0, -1, 0, -1, 0];
      (((cmds[t] || {})[y] || {})[i] || []).forEach(([c, v], k) => { r[6 + k * 2] = FXI(c); r[7 + k * 2] = v; }); return r; });
    S.phrases.push(ph); S.plen.push(4); S.chains.push([[S.phrases.length - 1, 0]]); S.song[y][t] = S.chains.length - 1; }
  return S;
}
// chaseEvs as the page has it, over the same sequencer (taken by name; its makeSeq and S are the scope's)
function chaser(ctx){ return vm.runInContext(`(() => { ${X.extract('index.html', ['CHASE_T', 'chaseEvs'])}\nreturn chaseEvs; })()`, ctx); }
function run(ctx, S, o = {}, steps = 400){
  ctx.__S = S; vm.runInContext('S = __S;', ctx);
  const sq = ctx.makeSeq(S, 'song', Object.assign({ row: 0, once: true, sim: true }, o)), out = [];
  for (let i = 0; i < steps && sq.alive(); i++){ const r = sq.step(); out.push({ t: r.t, row: Math.min(...r.pos.filter(Boolean).map(p => p.row).filter(v => v >= 0)), evs: copy(r.evs) }); }
  return out;
}
// A start at `row` as the page makes it: the CHASE run first (what it hands the sequencer: fx.fx0), then the sequencer from the row
function mid(ctx, S, row, o = {}){
  ctx.__S = S; vm.runInContext('S = __S;', ctx);
  const fx = {}, ch = copy(chaser(ctx)(row, 0, undefined, fx));
  return { fx0: fx.fx0 && copy(fx.fx0), ch, steps: run(ctx, S, Object.assign({ row }, fx.fx0 ? { fx0: copy(fx.fx0) } : {}, o)) };
}
const fxp = steps => steps.flatMap(s => s.evs).filter(e => e.type === 'fxp');
const key = e => e.track + ':' + e.slot + ':' + e.pi + (e.b == null ? '' : ':' + e.b);
// What every effect setting moved by the song is set to at time T (the last fxp of each track, slot and setting up to T, in the order sent)
const stateAt = (evs, T) => { const m = {}; for (const e of evs) if (e.t <= T + 1e-9) m[key(e)] = e.v; return m; };
// THE YARDSTICK: from row N on (every step, and halfway through it for the sweeps), a start at row N has the effects where playing from the top has them
function sameAsFromTheTop(S, row, msg){
  const top = run(NEW, copy(S)), m = mid(NEW, copy(S), row), i0 = top.findIndex(s => s.row >= row), t0 = top[i0].t;
  const A = fxp(top), B = fxp(m.steps);
  assert.ok(m.steps.length > 0 && top.length - i0 === m.steps.length, msg + ': the same steps from the row on');
  for (let i = 0; i < m.steps.length; i++) for (const d of [0, 0.03, 0.06, 0.1]) assert.deepEqual(stateAt(B, m.steps[i].t + d), stateAt(A, t0 + m.steps[i].t + d), `${msg}: step ${i} (+${d} s)`);
  return { top, m, A, B };
}

test('a start below the top: the last FXV of the rows above is sent with the first step, and a later FXV still moves what the earlier FXS picked', () => {
  // row 0: FXS 23 (slot 2, setting 3) and FXV 80; row 1: FXV 40; row 3: FXV C0 alone (it relies on the FXS of row 0)
  const S = mkSong({ cmds: { 1: { 0: { 0: [['FXS', 0x23], ['FXV', 0x80]] }, 1: { 2: [['FXV', 0x40]] }, 3: { 1: [['FXV', 0xC0]] } } } });
  const { m, B } = sameAsFromTheTop(S, 2, 'row 2');
  assert.deepEqual(B.filter(e => e.t === 0), [{ type: 'fxp', t: 0, track: 1, slot: 1, pi: 2, v: 0x40 }], 'the value in force, at the start');
  assert.deepEqual(B.filter(e => e.t > 0).map(e => [e.slot, e.pi, e.v]), [[1, 2, 0xC0]], 'row 3: slot 2 setting 3, not slot 1 setting 1');
  assert.ok(!m.ch.some(e => e.type === 'fxp'), 'the sequencer sends them (in step with its own FXV of the start row), not the CHASE list');
  sameAsFromTheTop(S, 1, 'row 1'); sameAsFromTheTop(S, 3, 'row 3'); sameAsFromTheTop(S, 4, 'row 4');
  // an FXV on the start row's own first line: it wins over the carried-over one (sent before it, at the same time)
  const S2 = mkSong({ cmds: { 1: { 0: { 0: [['FXV', 0x11]] }, 2: { 0: [['FXV', 0x99]] } } } }), r2 = sameAsFromTheTop(S2, 2, 'FXV on the start row');
  assert.deepEqual(r2.B.filter(e => e.t === 0).map(e => e.v), [0x11, 0x99]);
});
test('several slots and settings on one track, two tracks and the master column: each keeps its own', () => {
  const S = mkSong({ tracks: [1, 2, MT], cmds: {
    1: { 0: { 0: [['FXS', 0x11], ['FXV', 0x10]], 2: [['FXS', 0x22], ['FXV', 0x20]] }, 1: { 0: [['FXV', 0x21]] }, 4: { 0: [['FXV', 0x22]] } },
    2: { 1: { 3: [['FXS', 0x13], ['FXV', 0x77]] }, 3: { 0: [['FXV', 0x78]] } },
    [MT]: { 0: { 1: [['FXS', 0x12], ['FXV', 0x55]] }, 2: { 0: [['FXV', 0x56]] }, 5: { 0: [['FXV', 0x57]] } } } });
  for (let row = 1; row < 6; row++) sameAsFromTheTop(S, row, 'row ' + row);
  const m = mid(NEW, copy(S), 3), first = fxp(m.steps).filter(e => e.t === 0).map(e => [e.track, e.slot, e.pi, e.v]);
  assert.deepEqual(first.filter(e => e[0] === MT), [[MT, 0, 1, 0x56]], 'the master column');
  assert.deepEqual(first.filter(e => e[0] === 1), [[1, 0, 0, 0x10], [1, 1, 1, 0x21]]);
});
test('SWP: the first FXV after the start glides from the carried-over value, as it does from the top', () => {
  const S = mkSong({ cmds: { 1: { 0: { 0: [['FXS', 0x12], ['FXV', 0x20]] }, 2: { 0: [['SWP', 0x00], ['FXV', 0xA0]] }, 3: { 2: [['SWP', 0x04], ['FXV', 0x30]] } } } });
  const a = sameAsFromTheTop(S, 2, 'a sweep on the start row'), b = sameAsFromTheTop(S, 3, 'a sweep later');
  assert.ok(a.B.filter(e => e.t < 0.125).length > 3, 'a glide, not a jump');
  const shift = (evs, t0) => evs.filter(e => e.t >= t0 - 1e-9).map(e => [Math.round((e.t - t0) * 1e6), e.slot, e.pi, e.v]);
  assert.deepEqual(shift(b.B.filter(e => e.t > 0), 0), shift(a.A.filter(e => e.t > 1.5 + 1e-6), 1.5), 'row 3 on: the very events of a play from the top');
});
// TWO THINGS, CARRIED APART (review of #980): the last value the player was SENT for each slot and setting, and the sweep starts. The yardstick for both: the state from row N
// on, and the very events after the start's own hand-over, are those of a play from the top.
function sameEvents(S, row, msg){
  const r = sameAsFromTheTop(S, row, msg), i0 = r.top.findIndex(s => s.row >= row), t0 = r.top[i0].t, nc = r.m.fx0 ? r.m.fx0.reduce((n, q) => n + q[2].length, 0) : 0;
  const ev = (steps, off) => fxp(steps).map(e => [Math.round((e.t - off) * 1e6), e.track, e.slot, e.pi, e.v]);
  assert.deepEqual(ev(r.m.steps, 0).slice(nc), ev(r.top.slice(i0), t0), msg + ': the events after the hand-over');
  return r;
}
const gap = (S, t, ...rows) => { for (const y of rows) S.song[y][t] = -1; return S; }, muteAt = (S, t, ...rows) => { for (const y of rows) S.smute[y] |= 1 << t; return S; };
test('a muted block: its FXV was never sent, so it is not carried over as a value; but it moves the sweep start, as when played from the top', () => {
  const cmds = { 0: { 0: [['FXV', 0x20]] }, 1: { 0: [['FXV', 0xE0]] } };
  const a = sameEvents(muteAt(mkSong({ cmds: { 1: cmds } }), 1, 1), 2, 'no FXV after it');
  assert.deepEqual(a.B.map(e => e.v), [0x20]);
  const b = sameEvents(muteAt(mkSong({ cmds: { 1: Object.assign({ 2: { 1: [['SWP', 0], ['FXV', 0xA0]] } }, cmds) } }), 1, 1), 2, 'a sweep after it');
  assert.ok(b.B.length > 3, 'it glides');
  sameEvents(muteAt(mkSong({ cmds: { 1: { 1: cmds[1], 3: { 0: [['SWP', 0], ['FXV', 0x40]] } } } }), 1, 1), 2, 'only a muted FXV: no value, a sweep start');
  sameEvents(muteAt(mkSong({ cmds: { 1: { 1: { 0: [['FXS', 0x12], ['FXV', 0xE0]] }, 3: { 0: [['FXV', 0x40]] } } } }), 1, 1), 2, 'FXS of a muted block counts, as from the top');
});
test('a track that was silent and woke starts its sweeps afresh; the setting stays where it was last sent (a gap before the start, on it, after it, and a JMP)', () => {
  const c1 = { 0: { 0: [['FXS', 0x11], ['FXV', 0x20]] }, 2: { 0: [['SWP', 0], ['FXV', 0xA0]] } };
  sameEvents(gap(mkSong({ tracks: [1, 2], cmds: { 1: c1 } }), 1, 1), 2, 'the start row is the row it wakes on');
  const c2 = { 0: c1[0], 3: c1[2] };
  sameEvents(gap(mkSong({ tracks: [1, 2], cmds: { 1: c2 } }), 1, 1), 3, 'it woke on a row with no command');
  sameEvents(gap(mkSong({ tracks: [1, 2], cmds: { 1: c2 } }), 1, 1), 2, 'it wakes on the start row, the sweep comes later');
  sameEvents(gap(mkSong({ tracks: [1, 2], cmds: { 1: c2 } }), 1, 1, 2), 2, 'silent on the start row, wakes after it');
  sameEvents(gap(mkSong({ tracks: [1, 2], cmds: { 1: Object.assign({}, c2, { 2: { 1: [['FXV', 0x60]] } }) } }), 1, 1), 3, 'a new sweep start after it woke');
  sameEvents(mkSong({ tracks: [1, 2, MT], cmds: { 1: c2, [MT]: { 1: { 1: [['JMP', 3]] } } } }), 3, 'a JMP to the start row');
  sameEvents(mkSong({ tracks: [1, 2, MT], cmds: { 1: { 0: c1[0], 4: c1[2] }, [MT]: { 1: { 1: [['JMP', 3]] } } } }), 4, 'a JMP above the start row');
});
test('an LFO or a scene on an effect setting is not carried over as a value: only what FXV left is, and the running LFO sends its own', () => {
  const lfo = { 1: [{ id: 'fx:1:0:2', sh: 0, rt: 5, dp: 100 }] };
  const S = mkSong({ lfo, cmds: { 1: { 0: { 0: [['FXS', 0x12], ['FXV', 0x33]] } } } });
  const m = mid(NEW, copy(S), 2), plain = run(NEW, copy(S), { row: 2 });
  assert.deepEqual(m.fx0, [[1, [0, 1], [['0:1', 0x33]], [['0:1', 0x33]]]], 'the FXV state alone');
  const B = fxp(m.steps), P = fxp(plain);
  assert.deepEqual(B.filter(e => !(e.slot === 0 && e.pi === 1)), P, 'the LFO\'s own points, as without the chase (no stale point of the rows above)');
  assert.deepEqual(B.filter(e => e.slot === 0 && e.pi === 1), [{ type: 'fxp', t: 0, track: 1, slot: 0, pi: 1, v: 0x33 }]);
});
test('the row the start is on is not counted, a row whose chance or NTH said no is not counted, and a JMP keeps what it kept', t => {
  // FXV on the start row with SWP: the chase must not have read it (it would then jump instead of gliding)
  const S = mkSong({ cmds: { 1: { 0: { 0: [['FXV', 0x10]] }, 2: { 0: [['SWP', 0x00], ['FXV', 0xF0]] } } } });
  assert.deepEqual(mid(NEW, copy(S), 2).fx0, [[1, null, [['0:0', 0x10]], [['0:0', 0x10]]]]);
  // NTH 22 (the second pass of every two) on a row that plays once: its FXV does not run from the top, so it is not carried over either
  const S2 = mkSong({ cmds: { 1: { 0: { 0: [['FXV', 0x10]] }, 1: { 0: [['NTH', 0x22], ['FXV', 0xEE]] } } } });
  sameAsFromTheTop(S2, 2, 'a skipped FXV'); assert.deepEqual(mid(NEW, copy(S2), 2).fx0, [[1, null, [['0:0', 0x10]], [['0:0', 0x10]]]]);
  // played from the top, every song's events are what they were before this change (JMP included: it has no chase of its own)
  const S3 = mkSong({ tracks: [1, MT], cmds: { 1: { 0: { 0: [['FXS', 0x22], ['FXV', 0x10]] }, 2: { 1: [['SWP', 0x02], ['FXV', 0x90]] }, 4: { 0: [['FXV', 0x40]] } }, [MT]: { 3: { 3: [['JMP', 0x01]] } } } });
  let old = null; try { old = execFileSync('git', ['show', '9ee51881:core/seq-core.js'], { cwd: H.ROOT, encoding: 'utf8', maxBuffer: 1 << 26, stdio: ['ignore', 'pipe', 'ignore'] }); } catch (e){}
  if (!old) return t.diagnostic('build 868 is not in this checkout (a copy of the tree, or a shallow clone): the comparison with it did not run');
  const OLD = loadCore(old);
  for (const [Sx, o] of [[S, {}], [S2, {}], [S3, {}], [S3, { once: false }], [S3, { loop: { y0: 1, y1: 3 }, once: false }]])
    assert.deepEqual(run(NEW, copy(Sx), o, 120), run(OLD, copy(Sx), o, 120));
  // ... and a start below the top of a song with no FXS / FXV is what it was too: nothing is handed over, nothing is sent
  const S4 = mkSong({ tracks: [1, 2, MT], cmds: { 1: { 0: { 0: [['TVL', 0x80]] }, 2: { 0: [['CUT', 0x40]] } }, [MT]: { 1: { 0: [['VOL', 0x90]] } } } });
  const m4 = mid(NEW, copy(S4), 3); OLD.__S = copy(S4); vm.runInContext('S = __S;', OLD);
  assert.equal(m4.fx0, undefined); assert.deepEqual(m4.steps, run(OLD, copy(S4), { row: 3 })); assert.deepEqual(m4.ch, copy(chaser(OLD)(3, 0)));
});
test('what is handed over is plain data, and a sequencer given something else (or not started below the top) ignores it', () => {
  const S = mkSong({ cmds: { 1: { 0: { 0: [['FXS', 0x23], ['FXV', 0x80]] } } } }), m = mid(NEW, copy(S), 2);
  assert.deepEqual(m.fx0, [[1, [1, 2], [['1:2', 0x80]], [['1:2', 0x80]]]]); assert.deepEqual(copy(m.fx0), m.fx0);
  // by slot, then setting, whatever order the song set them in (the native sequencer keeps a table)
  const So = mkSong({ cmds: { 1: { 0: { 0: [['FXS', 0x23], ['FXV', 1]], 1: [['FXS', 0x21], ['FXV', 2]], 2: [['FXS', 0x1A], ['FXV', 3]], 3: [['FXS', 0x12], ['FXV', 4]] } } } });
  const Lo = [['0:1', 4], ['0:9', 3], ['1:0', 2], ['1:2', 1]]; assert.deepEqual(mid(NEW, copy(So), 1).fx0, [[1, [0, 1], Lo, Lo]]);
  const plain = run(NEW, copy(S), { row: 2 });
  for (const bad of [null, 7, 'x', {}, [[99, null, []]], [null], [[1]], [[1, 'x', 'y']]]) assert.deepEqual(run(NEW, copy(S), { row: 2, fx0: bad }), plain, JSON.stringify(bad));
  assert.deepEqual(run(NEW, copy(S), { row: 0, fx0: copy(m.fx0) }), run(NEW, copy(S), { row: 0 }), 'from the top: nothing to carry over');
});

// ---------- the core ----------
test('core: a RESUME replay keeps the FXV values it passed (and the ones handed over), and sets them at the start', () => {
  const C = H.workletScope(); vm.runInContext(H.read('core/seq-core.js'), C, { filename: 'seq-core.js' });
  C.__tcNodes = new Map(); vm.runInContext("TFX = {eq:{ps:[{k:'treble',min:0,max:255},{k:'mid',min:0,max:100},{k:'bass',min:0,max:255}], map:1}}; TFX_MAP.eq = f => [f.treble, f.mid, f.bass];", C);
  const core = new C.__registered['thunder-core'](), proc = {}; C.__tcNodes.set('fx:1', proc);
  // row 0: FXS 12 + FXV 20 (handed over: the page's CHASE run); row 2 line 1: FXS 13 + FXV 90 (passed by the replay); the song stopped on row 2 line 2
  const S = mkSong({ cmds: { 1: { 0: { 0: [['FXS', 0x12], ['FXV', 0x20]] }, 2: { 1: [['FXS', 0x13], ['FXV', 0x90]] }, 3: { 0: [['FXV', 0xA0]] } } } });
  const m = mid(NEW, copy(S), 2);
  C.__S = copy(S); vm.runInContext('S = __S;', C);
  core.play({ op: 'play', mode: 'song', o: { row: 2, once: true, fx0: m.fx0 }, rs: { ref: 1, row: 2, step: 2 }, t0: 5, gen: 1 });
  assert.deepEqual(copy(core.fxOv.get('1:0')), { mid: Math.round(100 * 0x20 / 255), bass: 0x90 }, 'both settings of the slot, as the page\'s player has them after its own replay');
  const q = proc.__q.filter(x => x[1].pset); assert.ok(q.length >= 2 && q.every(x => x[0] === 5), 'at the start time');
  assert.deepEqual(copy(q[q.length - 1][1].pset), { slot: 0, p: [128, Math.round(100 * 0x20 / 255), 0x90, 0, 0, 0, 0, 0, 0, 0, 0, 0] });
});

test('source guards: the page starts, replays and renders with the hand-over', () => {
  assert.match(src, /const CHASE_T = new Set\(\['fxc', 'chc', 'mvol', 'tvl', 'tpn', 'eng'\]\);/, 'fxp is not in the CHASE list: the sequencer sends what FXV left');
  assert.match(src, /const coreO = o => \{ const oo = \{\}; for \(const k of \[[^\]]*'fx0'[^\]]*\]\)/, 'the audio thread\'s sequencer gets it with PLAY and prep');
  assert.match(src, /chs = chaseEvs\(o\.row \| 0, 0, undefined, fx\); if \(fx\.fx0\) o = Object\.assign\(\{\}, o, \{fx0:fx\.fx0\}\);[^\n]*\n\s*const seq = makeSeq\(S, mode, Object\.assign\(\{\}, o, \{live:true, freeBt\}\)\);/, 'PLAY: the CHASE run first, then the sequencer with what it found');
  assert.equal((src.match(/rsFx\.set\(chaseK\(e\), e\)/g) || []).length, 2, 'RESUME and the hand-over keep the fxp they pass, each setting apart');
  assert.match(src, /const chaseK = e => e\.type === 'fxp' \? 'fxp:' \+ e\.track \+ ':' \+ e\.slot \+ ':' \+ e\.pi \+ ':' \+ \(e\.b == null \? '' : e\.b\) : /);
  assert.match(src, /chaseEvs\(o\.row \| 0, w\.t0, o\.seed, fx\)[^\n]*w\.seq\.fxIn\(fx\.fx0\)/, 'RENDER FROM');
});

// ---------- a real page (opt-in: TP_BROWSER_TESTS=1) ----------
const PW = process.env.PLAYWRIGHT || ['/opt/npm-tools/node_modules/playwright/index.mjs', require('path').join(H.ROOT, 'node_modules/playwright/index.mjs')].find(f => require('fs').existsSync(f));
const opt = { skip: !process.env.TP_BROWSER_TESTS ? 'opt-in: TP_BROWSER_TESTS=1' : false, timeout: 170000 };
test('in a real page: PLAY from row 2 sets the delay as the FXV of row 0 left it, on the page\'s sequencer and on the audio thread\'s; a later FXV still moves it', opt, async () => {
  process.env.PLAYWRIGHT = PW;
  const { boot, app } = await import('./sweep/ui-lib.mjs');
  const B = await boot({ width: 1440, height: 900 });
  try {
    await B.page.evaluate(t => window.__seqTest.load(t, 'ELECTRO.thunder'), H.read('sounds/ELECTRO.thunder'));
    // track 9's second slot is a delay. Row 0, line 0: FXS 21 + FXV 40. Row 2, line 6: FXV C0 (it relies on that FXS). 131 bpm: 0.69 s after row 2 starts
    assert.equal(await app(B.page, `(() => { const ph = y => S.phrases[S.chains[S.song[y][8]][0][0]], F = n => FXC.indexOf(n);
      const a = ph(0)[0]; a[6] = F('FXS'); a[7] = 0x21; a[8] = F('FXV'); a[9] = 0x40; const b = ph(2)[6]; b[6] = F('FXV'); b[7] = 0xC0; window.__ps = []; return S.tfx[8][1].type; })()`), 'delay');
    const spy = `(() => { const n = rt.pl.buses[8].fx; if (!n.__spy){ n.__spy = 1; const o = n.port.postMessage.bind(n.port); n.port.postMessage = m => { if (m && m.pset) window.__ps.push(m.pset); return o(m); }; } window.__ps = []; core.tally.clear(); return 1; })()`;
    const fxpN = () => app(B.page, `JSON.stringify([tp.core, window.__ps, core.tally.get('core fxp') || 0, core.tally.get('page fxp') || 0])`).then(JSON.parse);
    // (waits count the song's own clock: a loaded machine's audio runs slower than the wall clock)
    const until = async sec => { for (let i = 0; i < 600 && !(await app(B.page, `tp.on && ctx.currentTime - tp.t0 > ${sec}`)); i++) await B.page.waitForTimeout(100); await B.page.waitForTimeout(150); };
    const go = async (row, sec) => { await app(B.page, spy); await app(B.page, `tStart('song', {row:${row}}); 1`); await until(sec); return fxpN(); }, stop = async () => { await app(B.page, 'tStop(); 1'); await B.page.waitForTimeout(300); };
    await B.page.evaluate(() => window.__seqTest.coreOn(false)); await app(B.page, `tStart('song', {row:0}); 1`); await until(0.1); await stop();   // (the track's nodes exist from here)
    // the page's sequencer: what the delay is told
    const top = await go(0, 0.3); await stop(); assert.equal(top[0], false); assert.ok(top[1].length >= 1 && top[1][0].slot === 1, 'from the top: the FXV of row 0');
    const m = await go(2, 0.3); assert.deepEqual(m[1][0], top[1][0], 'from row 2: the same setting, at the start');
    await until(0.9); const m2 = await fxpN(); await stop();
    assert.equal(m2[1].length, 2, 'the later FXV'); assert.equal(m2[1][1].slot, 1); assert.notDeepEqual(m2[1][1].p, m2[1][0].p); assert.deepEqual(m2[1][1].p.slice(1), m2[1][0].p.slice(1), 'the same setting of the same slot moved again');
    // the audio thread's: it takes the carried-over value itself (its own sum of the slot's moved settings), the page sends nothing
    assert.equal(await B.page.evaluate(() => window.__seqTest.coreOn(true)), true);
    const c = await go(2, 0.3); assert.equal(c[0], true); assert.ok(c[2] >= 1 && c[3] === 0 && !c[1].length, 'the core set it: ' + JSON.stringify(c));
    await until(0.9); const c2 = await fxpN(); await stop(); assert.deepEqual(c2.slice(1), [[], 2, 0]);
    const errs = B.errors.filter(e => !/MIDI|requestMIDIAccess|AudioContext was not allowed|favicon|Failed to load resource/i.test(e)); assert.deepEqual(errs, []);
  } finally { await B.close(); }
});
